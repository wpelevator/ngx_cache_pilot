# vi:filetype=perl
#
# Behaviour that depends on what the origin does while a request is in flight.
# The origin holds a response until the test releases it, so nothing here
# depends on elapsed time.  Also covers the recipes in the README.

use strict;
use warnings;

use FindBin;
use IO::Socket::INET;
use POSIX ();
use Test::More;

use lib "$FindBin::Bin/lib";
use Pilot::Server;

my $port   = free_port();
my $origin = free_port();
my $fcgi   = free_port();
my $static = free_port();
my $main   = "http://127.0.0.1:$port";
my ($origin_pid, $fcgi_pid);

END {
    for my $pid (grep { $_ } $origin_pid, $fcgi_pid) {
        local $?;
        kill 'TERM', $pid;
        waitpid $pid, 0;
    }
}

# A FastCGI origin whose first response header is the tag.
sub start_fcgi {
    my $server = listener($fcgi) or die "fcgi: $!";

    $fcgi_pid = fork() // die "fork: $!";
    if ($fcgi_pid) {
        close $server;
        return;
    }

    while (my $client = $server->accept) {
        while (read($client, my $head, 8) == 8) {
            my (undef, $type, $id, $len, $pad) = unpack('CCnnC', $head);
            read($client, my $data, $len + $pad) if $len + $pad;
            last if $type == 5 && !$len;
        }
        my $record = sub {
            my ($type, $data) = @_;
            return pack('CCnnCC', 1, $type, 1, length $data, 0, 0) . $data;
        };
        print {$client}
            $record->(6, "Cache-Tag: fcgi\r\nContent-Type: text/plain\r\n\r\nok"),
            $record->(6, ''), $record->(3, "\0" x 8);
        close $client;
    }
    POSIX::_exit(0);
}

# Answers with a version number that grows per path.  While a "hold" file for a
# path exists, the response waits and a "held" file says that it is waiting.
sub start_origin {
    my $server = listener($origin) or die "origin: $!";

    $origin_pid = fork() // die "fork: $!";
    if ($origin_pid) {
        close $server;
        return;
    }

    local $SIG{CHLD} = 'IGNORE';
    my %version;

    while (my $client = $server->accept) {
        my ($path) = (<$client> // '') =~ m{^\S+ /(\S*)} or next;
        while (my $line = <$client>) { last if $line =~ /^\r?$/; }
        my $version = ++$version{$path};

        if (fork()) {
            close $client;
            next;
        }

        (my $name = $path) =~ s{/}{_}g;
        if (-e "$root/hold-$name") {
            spew("$root/held-$name", '1');
            wait_until(sub { !-e "$root/hold-$name" });
        }

        my $type = 'text/plain';
        my $body = "version $version";
        my $tags = "Cache-Tag: group\r\n";

        if ($path eq 'page') {
            $type = 'text/html';
            $body = '<!--# include virtual="/fragment" -->'
                  . '<!--# include virtual="/slow" -->';
        } elsif ($path =~ /^groups/) {
            $tags = qq{Cache-Groups: "alpha", "with space";x="param", token\r\n};
        }

        print {$client} "HTTP/1.1 200 OK\r\nContent-Type: $type\r\n", $tags,
            "Content-Length: ", length($body), "\r\nConnection: close\r\n\r\n",
            $body;
        POSIX::_exit(0);
    }
    POSIX::_exit(0);
}

my $conf = <<"CONF";
    proxy_cache_path $root/cache keys_zone=main:10m;
    cache_pilot_index_zone_size 8m;
    cache_pilot_tag_headers Surrogate-Key Cache-Tag Cache-Groups;
    fastcgi_cache_path $root/fcgi keys_zone=fcgi:10m;

    server {
        listen $static;
        root $root;
        add_header Cache-Tag large;
    }

    map \$upstream_cache_status \$cache_status {
        HIT         "nginx; hit";
        STALE       "nginx; hit; detail=stale";
        UPDATING    "nginx; hit; detail=updating";
        MISS        "nginx; fwd=miss";
        BYPASS      "nginx; fwd=bypass";
        EXPIRED     "nginx; fwd=stale";
        REVALIDATED "nginx; fwd=stale; fwd-status=304";
    }

    server {
        listen $port;
        proxy_cache_valid 200 10m;
        proxy_cache_key \$uri;
        add_header X-Cache \$upstream_cache_status;
        add_header Cache-Status \$cache_status;
        cache_pilot_purge_mode_header X-Mode;

        location /fcgi {
            fastcgi_pass 127.0.0.1:$fcgi;
            fastcgi_cache fcgi;
            fastcgi_cache_key \$uri;
            fastcgi_cache_valid 200 10m;
            fastcgi_cache_purge \$pm;
        }
        location /large {
            proxy_pass http://127.0.0.1:$static;
            proxy_cache main;
            proxy_cache_purge \$pm;
        }
        location / {
            proxy_pass http://127.0.0.1:$origin;
            proxy_cache main;
            proxy_cache_bypass \$http_x_refresh;
            proxy_cache_purge \$pm;
        }
        location = /everything {
            proxy_pass http://127.0.0.1:$origin;
            proxy_cache main;
            proxy_cache_purge \$pm purge_all;
        }
        location = /page {
            proxy_pass http://127.0.0.1:$origin;
            ssi on;
        }
        location /stale {
            proxy_pass http://127.0.0.1:$origin;
            proxy_cache main;
            proxy_cache_purge \$pm;
            proxy_cache_use_stale updating error timeout;
            proxy_cache_background_update on;
            proxy_cache_lock on;
        }
    }
CONF

# A client request that runs on while the test does something else.
sub request_in_background {
    my ($url, %headers) = @_;
    my $pid = fork() // die "fork: $!";
    if (!$pid) {
        req('GET', $url, %headers);
        POSIX::_exit(0);
    }
    return $pid;
}

sub hold {
    my ($name) = @_;
    unlink "$root/held-$name";
    spew("$root/hold-$name", '1');
}

sub held {
    my ($name) = @_;
    return wait_until(sub { -e "$root/held-$name" });
}

sub release {
    my ($name) = @_;
    unlink "$root/hold-$name";
}

spew("$root/large", 'x' x (30 * 1024 * 1024));
chmod 0644, "$root/large";
start_origin();
start_fcgi();
start_nginx('main', $port, $conf) or BAIL_OUT('nginx does not start');

subtest 'Cache-Groups are purged by group name' => sub {
    for my $group ('alpha', 'with space') {
        req('PURGE', "$main/groups/a");
        prime("$main/groups/a");
        my $res = req('PURGE', "$main/zz", 'Cache-Groups' => qq{"$group"});
        like($res->{content}, qr/"tag": \{"hard": 1\b/, "$group: purged");
    }

    prime("$main/groups/b");
    for my $not_a_group ('"token"', '"param"') {
        my $res = req('PURGE', "$main/zz", 'Cache-Groups' => $not_a_group);
        like($res->{content}, qr/"tag": \{"hard": 0\b/, "$not_a_group is not a group");
    }
};

subtest 'a tag header with no usable tag never widens the purge' => sub {
    prime("$main/groups/c");
    for my $uri ('/groups/c', '/everything') {
        my $res = req('PURGE', "$main$uri", 'Cache-Groups' => 'alpha');
        is($res->{status}, 412, "$uri: declined");
        is(cache_status("$main/groups/c"), 'HIT', "$uri: nothing purged");
    }
};

subtest 'a subrequest is indexed while its parent is still running' => sub {
    hold('slow');
    my $client = request_in_background("$main/page");
    ok(held('slow'), 'the second include is waiting');
    ok(wait_until(sub { cache_status("$main/fragment") eq 'HIT' }),
        'the first include is cached');

    my $res = req('PURGE', "$main/zz", 'Cache-Tag' => 'group');
    release('slow');
    waitpid $client, 0;

    isnt(cache_status("$main/fragment"), 'HIT', 'the tag purge reached it');
};

subtest 'a soft purge serves the stale copy while one request refreshes it' => sub {
    prime("$main/stale/a");
    is(req('GET', "$main/stale/a")->{headers}{'cache-status'}, 'nginx; hit',
        'Cache-Status for a hit');

    req('PURGE', "$main/stale/a", 'X-Mode' => 'soft');
    hold('stale_a');
    my $res = req('GET', "$main/stale/a");
    is($res->{content}, 'version 1', 'stale copy served without waiting');
    like($res->{headers}{'cache-status'}, qr/detail=(stale|updating)/, 'marked stale');
    ok(held('stale_a'), 'refresh runs in the background');
    release('stale_a');

    ok(wait_until(sub { req('GET', "$main/stale/a")->{content} eq 'version 2' }),
        'refreshed copy served');
};

subtest 'a response is purgeable by tag while a slow client still reads it' => sub {
    # Sends the request and reads nothing.
    my $slow = IO::Socket::INET->new(PeerAddr => "127.0.0.1:$port") or die $!;
    my $before = cache_files("$root/cache");
    print {$slow} "GET /large HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n";
    ok(wait_until(sub { cache_files("$root/cache") > $before }), 'stored');

    my $res = req('PURGE', "$main/zz", 'Cache-Tag' => 'large');
    like($res->{content}, qr/"tag": \{"hard": 1\b/, 'purged');
    isnt(cache_status("$main/large"), 'HIT', 'entry gone');
    close $slow;
};

subtest 'FastCGI tags are read back from cache files' => sub {
    prime("$main/fcgi/a");
    stop_nginx('main');
    start_nginx('main', $port, $conf) or BAIL_OUT('nginx does not restart');
    my $res = req('PURGE', "$main/fcgi/zz", 'Cache-Tag' => 'fcgi');
    like($res->{content}, qr/"tag": \{"hard": 1\b/, 'purged after a restart');
};

# A known limitation, described in the README.
TODO: {
    local $TODO = 'a response in flight during a purge is stored afterwards';

    subtest 'a purge also covers a response that is being fetched' => sub {
        prime("$main/race");
        hold('race');
        my $client = request_in_background("$main/race", 'X-Refresh' => 1);
        ok(held('race'), 'refresh is waiting on the origin');

        req('PURGE', "$main/race");
        release('race');
        waitpid $client, 0;

        isnt(cache_status("$main/race"), 'HIT', 'the old response is not stored');
    };
}

done_testing();
