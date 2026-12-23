# vi:filetype=perl
#
# Safety regressions that need control over the nginx process: restarts over a
# populated cache, a startup that must not fail and, in one case, a master
# process.
#
# Nothing here depends on elapsed time. Single-process nginx builds the index
# before it serves the first request, a second request answered with HIT proves
# that the first one is on disk, and the only waits are for observable events.

use strict;
use warnings;

use File::Copy qw(copy);
use File::Find qw(find);
use File::Path qw(make_path);
use File::Temp qw(tempdir);
use HTTP::Tiny;
use IO::Socket::INET;
use POSIX qw(WNOHANG);
use Test::More;

my $nginx = $ENV{TEST_NGINX_BINARY} || 'nginx';
my $root  = tempdir('cache-pilot-safety-XXXXXX', TMPDIR => 1, CLEANUP => 1);
chmod 0755, $root;

my $http = HTTP::Tiny->new(timeout => 10);
my (%running, $origin_pid);

END {
    local $?;
    stop_nginx($_) for keys %running;
    if ($origin_pid) {
        kill 'TERM', $origin_pid;
        waitpid $origin_pid, 0;
    }
}

sub slurp {
    my ($path) = @_;
    open my $fh, '<:raw', $path or return '';
    local $/;
    return scalar <$fh>;
}

sub spew {
    my ($path, $data) = @_;
    open my $fh, '>:raw', $path or die "$path: $!";
    print {$fh} $data;
    close $fh or die "$path: $!";
}

sub listener {
    my ($port) = @_;
    return IO::Socket::INET->new(LocalAddr => "127.0.0.1:$port", Listen => 5,
        ReuseAddr => 1);
}

sub free_port {
    my $socket = listener(0) or die "no free port: $!";
    return $socket->sockport;
}

# Polls for a condition. The limit only stops a broken build from hanging.
sub wait_until {
    my ($condition) = @_;
    for (1 .. 600) {
        return 1 if $condition->();
        select undef, undef, undef, 0.05;
    }
    return 0;
}

# Returns false when nginx exits instead of listening.
sub start_nginx {
    my ($name, $port, $http_block, %opt) = @_;
    my $dir    = "$root/$name";
    my $master = $opt{master} ? 'on' : 'off';
    my $level  = $opt{level} || 'notice';
    my $user   = $opt{master} && $> == 0 ? 'user root;' : '';

    make_path("$dir/logs", "$dir/tmp");
    unlink "$dir/logs/error.log";
    spew("$dir/nginx.conf", <<"CONF");
$user
daemon off;
master_process $master;
worker_processes 1;
pid $dir/nginx.pid;
error_log $dir/logs/error.log $level;
events {}
http {
    access_log off;
    client_body_temp_path $dir/tmp/client;
    proxy_temp_path $dir/tmp/proxy;
    fastcgi_temp_path $dir/tmp/fastcgi;
    uwsgi_temp_path $dir/tmp/uwsgi;
    scgi_temp_path $dir/tmp/scgi;
    map \$request_method \$pm { PURGE 1; default 0; }
$http_block
}
CONF

    my $pid = fork() // die "fork: $!";
    if (!$pid) {
        exec $nginx, '-p', $dir, '-c', "$dir/nginx.conf"
            or POSIX::_exit(127);
    }
    $running{$name} = $pid;

    my $exited;
    wait_until(sub {
        return 1 if IO::Socket::INET->new(PeerAddr => "127.0.0.1:$port");
        return $exited = waitpid($pid, WNOHANG) == $pid;
    }) or die "nginx ($name) did not start";

    delete $running{$name} if $exited;
    return !$exited;
}

sub stop_nginx {
    my ($name) = @_;
    my $pid = delete $running{$name} or return;

    kill 'TERM', $pid;
    waitpid $pid, 0;
}

sub req {
    my ($method, $url, %headers) = @_;
    return $http->request($method, $url, { headers => \%headers });
}

sub cache_status {
    my ($url, %headers) = @_;
    return req('GET', $url, %headers)->{headers}{'x-cache'} // 'none';
}

# Cache a response and confirm that it has been stored.
sub prime {
    my ($url, %headers) = @_;
    cache_status($url, %headers);
    return is(cache_status($url, %headers), 'HIT', "cached $url");
}

sub cache_files {
    my ($dir) = @_;
    my @files;
    find(sub { push @files, $File::Find::name if !-l && -f _ && /^[0-9a-f]{32}$/ }, $dir);
    return @files;
}

# An origin that answers each URL in full once and then cuts responses short.
sub start_truncating_origin {
    my ($port) = @_;
    my $server = listener($port) or die "origin: $!";

    $origin_pid = fork() // die "fork: $!";
    if ($origin_pid) {
        close $server;
        return;
    }

    my %seen;
    while (my $client = $server->accept) {
        my $request = <$client>;
        next unless defined $request;
        while (my $line = <$client>) { last if $line =~ /^\r?$/; }
        my $again = $seen{$request}++;
        print {$client} "HTTP/1.1 200 OK\r\n",
            "Cache-Tag: ", ($again ? 'partial' : 'whole'), "\r\n",
            "Content-Length: ", ($again ? 100 : 5), "\r\n",
            "Connection: close\r\n\r\n",
            "hello";
        close $client;
    }
    POSIX::_exit(0);
}

my $main_port      = free_port();
my $origin_port    = free_port();
my $truncated_port = free_port();
my $main           = "http://127.0.0.1:$main_port";

my $main_conf = <<"CONF";
    proxy_cache_path $root/main-cache levels=1:2 keys_zone=main:10m;
    proxy_cache_path $root/default-cache keys_zone=def:10m;
    proxy_cache_path $root/sym-cache levels=1:2 keys_zone=sym:10m;
    cache_pilot_index_zone_size 8m;

    server {
        listen $origin_port;
        location /vary { add_header Vary Accept-Encoding; return 200 "ok"; }
        location /body { return 200 "x\\nCache-Tag: frombody\\n"; }
        location /page {
            default_type text/html;
            return 200 '<!--# include virtual="/frag-included" -->';
        }
        location /case { add_header Surrogate-Key "Abc abc"; return 200 "ok"; }
        location / { add_header Cache-Tag group; return 200 "ok"; }
    }

    server {
        listen $main_port;
        proxy_cache_valid 200 10m;
        proxy_cache_key \$uri;
        add_header X-Cache \$upstream_cache_status;
        cache_pilot_purge_mode_header X-Mode;

        location / {
            proxy_pass http://127.0.0.1:$origin_port;
            proxy_cache main;
            proxy_cache_purge \$pm;
            cache_pilot_index on;
        }
        location = /page {
            proxy_pass http://127.0.0.1:$origin_port;
            ssi on;
        }
        location /truncated {
            proxy_pass http://127.0.0.1:$truncated_port;
            proxy_cache main;
            proxy_cache_bypass \$http_x_refresh;
            proxy_cache_purge \$pm;
            cache_pilot_index on;
        }
        location /hidden {
            proxy_pass http://127.0.0.1:$origin_port;
            proxy_cache main;
            proxy_cache_purge \$pm;
            proxy_hide_header Cache-Tag;
            cache_pilot_index on;
        }
        location /default {
            proxy_pass http://127.0.0.1:$origin_port;
            proxy_cache def;
            proxy_cache_purge \$pm;
        }
        location /sym {
            proxy_pass http://127.0.0.1:$origin_port;
            proxy_cache sym;
            proxy_cache_purge \$pm;
            cache_pilot_index off;
        }
        location = /sym-all {
            proxy_pass http://127.0.0.1:$origin_port;
            proxy_cache sym;
            proxy_cache_purge \$pm purge_all;
            cache_pilot_index off;
        }
    }
CONF

start_truncating_origin($truncated_port);
start_nginx('main', $main_port, $main_conf) or BAIL_OUT('nginx does not start');

subtest 'symlinks in the cache directory are never followed' => sub {
    my $cache  = "$root/sym-cache";
    my $victim = "$root/victim";
    make_path($victim);

    for my $case (['purge_all', '/sym-all', 'hard'],
                  ['soft purge_all', '/sym-all', 'soft'],
                  ['wildcard', '/sym/*', 'hard'],
                  ['soft wildcard', '/sym/*', 'soft']) {
        my ($name, $uri, $mode) = @$case;

        unlink "$cache/linked-dir", "$cache/" . ('b' x 32);
        req('PURGE', "$main/sym/a");
        prime("$main/sym/a");
        my ($entry) = cache_files($cache);

        my $in_dir  = "$victim/" . ('a' x 32);
        my $by_link = "$victim/target";
        copy($entry, $in_dir)  or die $!;
        copy($entry, $by_link) or die $!;
        spew("$victim/notes.txt", 'precious');
        spew("$cache/keep.txt", 'not a cache file');
        symlink $victim, "$cache/linked-dir" or die $!;
        symlink $by_link, "$cache/" . ('b' x 32) or die $!;
        my $before = slurp($by_link);

        my $res = req('PURGE', "$main$uri", ($mode eq 'soft' ? ('X-Mode' => 'soft') : ()));
        is($res->{status}, 200, "$name: purge succeeds");

        is(slurp("$victim/notes.txt"), 'precious', "$name: outside file kept");
        ok(slurp($in_dir) eq $before, "$name: file behind directory link untouched");
        ok(slurp($by_link) eq $before, "$name: file link target untouched");
        ok(-e "$cache/keep.txt", "$name: non-cache file kept");
        isnt(cache_status("$main/sym/a"), 'HIT', "$name: cache entry was purged");
    }
};

subtest 'indexing is on by default for cached locations' => sub {
    prime("$main/default");
    req('PURGE', "$main/default-purge", 'Cache-Tag' => 'group');
    is(cache_status("$main/default"), 'MISS', 'tag purge removed it');
};

subtest 'exact purge reaches variants the purging client does not send' => sub {
    for my $mode (qw(hard soft)) {
        my $url = "$main/vary-$mode";
        prime($url, 'Accept-Encoding' => 'gzip');
        my $res = req('PURGE', $url, ($mode eq 'soft' ? ('X-Mode' => 'soft') : ()));
        like($res->{content}, qr/"exact": \{[^}]*"$mode": 1\b/, "$mode: one entry counted");
        isnt(cache_status($url, 'Accept-Encoding' => 'gzip'), 'HIT', "$mode: variant gone");
    }
};

subtest 'tags hidden from the client are still indexed' => sub {
    prime("$main/hidden");
    req('PURGE', "$main/zz", 'Cache-Tag' => 'group');
    is(cache_status("$main/hidden"), 'MISS', 'tag purge removed it');
};

subtest 'a purge does not erase the tags of its target' => sub {
    prime("$main/soft-then-tag");
    req('PURGE', "$main/soft-then-tag", 'X-Mode' => 'soft');
    req('PURGE', "$main/zz", 'Cache-Tag' => 'group');
    is(cache_status("$main/soft-then-tag"), 'MISS', 'tag purge removed it');
};

subtest 'tags that differ only by case are both kept' => sub {
    prime("$main/case");
    req('PURGE', "$main/zz", 'Surrogate-Key' => 'abc');
    is(cache_status("$main/case"), 'MISS', 'lowercase tag removed it');
};

subtest 'responses cached by subrequests are indexed' => sub {
    req('GET', "$main/page");
    is(cache_status("$main/frag-included"), 'HIT', 'the include was cached');
    prime("$main/frag-direct");
    req('PURGE', "$main/frag*");
    isnt(cache_status("$main/frag-included"), 'HIT', 'wildcard purge removed it');
};

subtest 'a truncated response does not replace the tags of the stored one' => sub {
    prime("$main/truncated");
    req('GET', "$main/truncated", 'X-Refresh' => 1);
    my $res = req('PURGE', "$main/zz", 'Cache-Tag' => 'whole');
    like($res->{content}, qr/"tag": \{"hard": 1\b/, 'stored entry still found by its tag');
};

# A fresh start rebuilds the index from the files on disk.
prime("$main/body");
prime("$main/key");
prime("$main/key%0Aother");
stop_nginx('main');
start_nginx('main', $main_port, $main_conf) or BAIL_OUT('nginx does not restart');

subtest 'bootstrap does not read tags from the response body' => sub {
    is(req('PURGE', "$main/zz", 'Cache-Tag' => 'frombody')->{status}, 200, 'purge accepted');
    is(cache_status("$main/body"), 'HIT', 'entry kept');
};

subtest 'bootstrap keeps the whole cache key' => sub {
    req('PURGE', "$main/key");
    is(cache_status("$main/key%0Aother"), 'HIT', 'longer key kept');
};

stop_nginx('main');

my $small_port   = free_port();
my $backend_port = free_port();
my $small        = "http://127.0.0.1:$small_port";

sub small_conf {
    my ($size) = @_;
    return <<"CONF";
    proxy_cache_path $root/small-cache keys_zone=small:10m;
    cache_pilot_index_zone_size $size;

    server {
        listen $backend_port;
        location / { add_header Cache-Tag group; return 200 "ok"; }
    }

    server {
        listen $small_port;
        location / {
            proxy_pass http://127.0.0.1:$backend_port;
            proxy_cache small;
            proxy_cache_key \$uri;
            proxy_cache_valid 200 10m;
            proxy_cache_purge \$pm;
            add_header X-Cache \$upstream_cache_status;
            cache_pilot_index on;
        }
    }
CONF
}

subtest 'an index zone that is too small does not stop nginx' => sub {
    start_nginx('small', $small_port, small_conf('8m')) or BAIL_OUT('nginx does not start');
    req('GET', "$small/f$_") for 1 .. 599;
    prime("$small/f600");
    stop_nginx('small');

    ok(start_nginx('small', $small_port, small_conf('64k')), 'nginx starts');
    is(req('GET', "$small/f1")->{status}, 200, 'requests are served');
    like(slurp("$root/small/logs/error.log"), qr/ngx_slab_alloc\(\) failed/,
        'the index zone did run out');
    is(req('PURGE', "$small/zz", 'Cache-Tag' => 'group')->{status}, 412,
        'tag purge is declined, not reported as done');
    req('PURGE', "$small/f*");
    is(scalar cache_files("$root/small-cache"), 0, 'wildcard purge falls back to the walk');
    stop_nginx('small');
};

# With a master process the cache is cold at startup, so bootstrap is deferred
# to a timer. Adding that timer is what used to crash with debug logging.
subtest 'workers survive deferring the bootstrap with debug logging' => sub {
    plan skip_all => 'nginx built without --with-debug'
        unless `\Q$nginx\E -V 2>&1` =~ /--with-debug/;

    start_nginx('debug', $small_port, small_conf('8m'), master => 1, level => 'debug')
        or BAIL_OUT('nginx does not start');

    my $log = "$root/debug/logs/error.log";
    ok(wait_until(sub { slurp($log) =~ /event timer add: -1:|exited on signal/ }),
        'bootstrap timer was added');
    is(req('GET', "$small/f1")->{status}, 200, 'requests are served');
    stop_nginx('debug');
    unlike(slurp($log), qr/exited on signal/, 'no crashed process');
};

done_testing();
