# vi:filetype=perl
#
# Behaviour that depends on what the origin does while a request is in flight.
# The origin holds a response until the test releases it, so nothing here
# depends on elapsed time.  Also covers the recipes in the README.

use strict;
use warnings;

use FindBin;
use POSIX ();
use Test::More;

use lib "$FindBin::Bin/lib";
use Pilot::Server;

my $port   = free_port();
my $origin = free_port();
my $main   = "http://127.0.0.1:$port";
my $origin_pid;

END {
    if ($origin_pid) {
        local $?;
        kill 'TERM', $origin_pid;
        waitpid $origin_pid, 0;
    }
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

start_origin();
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
