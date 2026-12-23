# vi:filetype=perl
#
# The cache index and purges that cover many files.  Nothing here depends on
# elapsed time; see AGENTS.md.

use strict;
use warnings;

use FindBin;
use IO::Socket::INET;
use Test::More;

use lib "$FindBin::Bin/lib";
use Pilot::Server;

# More than one batch of files.
my $MANY = 250;

my $port   = free_port();
my $origin = free_port();
my $main   = "http://127.0.0.1:$port";

my $conf = <<"CONF";
    proxy_cache_path $root/indexed keys_zone=indexed:10m;
    proxy_cache_path $root/plain keys_zone=plain:10m;
    cache_pilot_index_zone_size 16m;

    server {
        listen $origin;
        location /big-header {
            add_header X-Padding "${\ ('p' x 3000)}";
            add_header X-Padding-2 "${\ ('q' x 3000)}";
            return 200 "ok";
        }
        location / { add_header Cache-Tag group; add_header X-Tag other; return 200 "ok"; }
    }

    server {
        listen $port;
        proxy_cache_valid 200 10m;
        proxy_cache_key \$uri;
        proxy_buffer_size 16k;
        proxy_buffers 4 16k;
        add_header X-Cache \$upstream_cache_status;
        cache_pilot_purge_mode_header X-Mode;

        location / {
            proxy_pass http://127.0.0.1:$origin;
            proxy_cache indexed;
            proxy_cache_purge \$pm;
        }
        location /plain {
            proxy_pass http://127.0.0.1:$origin;
            proxy_cache plain;
            proxy_cache_purge \$pm;
            cache_pilot_index off;
        }
        location = /plain-all {
            proxy_pass http://127.0.0.1:$origin;
            proxy_cache plain;
            proxy_cache_purge \$pm purge_all;
            cache_pilot_index off;
        }
        location = /stats { cache_pilot_stats indexed; }
    }
CONF

sub fill {
    my ($prefix) = @_;
    cache_status("$main$prefix$_") for 1 .. $MANY;
}

sub index_stat {
    my ($field) = @_;
    my $body = req('GET', "$main/stats")->{content};
    return $body =~ /"index":\{[^}]*"$field":"?([a-z0-9]+)/ ? $1 : '';
}

start_nginx('main', $port, $conf) or BAIL_OUT('nginx does not start');

subtest 'purges over many files complete before they are answered' => sub {
    for my $case (['indexed wildcard', '/w/', '/w/*', 'wildcard', 'indexed'],
                  ['indexed tags', '/t/', '/zz', 'tag', 'indexed'],
                  ['walked wildcard', '/plain/w/', '/plain/w/*', 'wildcard', 'plain'],
                  ['purge_all', '/plain/a/', '/plain-all', 'all', 'plain']) {
        my ($name, $prefix, $uri, $type, $zone) = @$case;

        fill($prefix);
        is(cache_status("$main$prefix$MANY"), 'HIT', "$name: cached");
        my $res = req('PURGE', "$main$uri",
            ($type eq 'tag' ? ('Cache-Tag' => 'group') : ()));
        like($res->{content}, qr/"$type": \{"hard": $MANY\b/, "$name: all counted");
        is(scalar cache_files("$root/$zone"), 0, "$name: all removed");
    }
};

subtest 'the index ignores case in wildcards, as the walk does' => sub {
    prime("$main/CaSe/a");
    prime("$main/casement");
    my $res = req('PURGE', "$main/case/*");
    like($res->{content}, qr/"key-prefix-index".*"wildcard": \{"hard": 1\b/, 'one match');
    isnt(cache_status("$main/CaSe/a"), 'HIT', 'entry gone');
    is(cache_status("$main/casement"), 'HIT', 'neighbour kept');
};

subtest 'wildcards find every key among mixed cases and lengths' => sub {
    req('PURGE', "$main/*");
    my @names = ('');
    my @all;
    for (1 .. 4) {
        @names = map { my $n = $_; map { "$n$_" } qw(a A b B) } @names;
        push @all, @names;
    }
    prime("$main/k/$_") for @all;

    for my $prefix (qw(ab ba bb)) {
        my $want = grep { lc($_) =~ /^$prefix/ } @all;
        my $res = req('PURGE', "$main/k/$prefix*");
        like($res->{content}, qr/"wildcard": \{"hard": $want\b/, "$prefix*: all $want");
    }
};

subtest 'entries for files that have gone are dropped' => sub {
    req('PURGE', "$main/*");
    prime("$main/evicted");
    is(index_stat('entries'), 1, 'one entry indexed');
    unlink cache_files("$root/indexed");
    ok(wait_until(sub { index_stat('entries') eq '0' }), 'entry dropped');
};

subtest 'stats report the state of the index' => sub {
    is(index_stat('state'), 'ready', 'ready');
    is(index_stat('incomplete'), 'false', 'complete');
    cmp_ok(index_stat('free_bytes'), '>', 0, 'free memory');

    my $text = req('GET', "$main/stats?format=prometheus")->{content};
    like($text, qr/nginx_cache_pilot_index_entries\{zone="indexed"\} \d+\n/, 'entries gauge');
    like($text, qr/nginx_cache_pilot_index_incomplete\{zone="indexed"\} 0\n/, 'incomplete gauge');
};

prime("$main/big-header");
stop_nginx('main');
start_nginx('main', $port, $conf) or BAIL_OUT('nginx does not restart');

subtest 'an entry with large headers can be purged after a restart' => sub {
    is(req('PURGE', "$main/big-header")->{status}, 200, 'purged');
    isnt(cache_status("$main/big-header"), 'HIT', 'entry gone');
};

stop_nginx('main');

subtest 'one worker builds the index, without waiting for the cache loader' => sub {
    start_nginx('main', $port, $conf, master => 1) or BAIL_OUT('nginx does not start');
    fill('/m/');
    stop_nginx('main');

    start_nginx('main', $port, $conf, master => 1, workers => 4, level => 'debug')
        or BAIL_OUT('nginx does not restart');
    ok(wait_until(sub { index_stat('state') eq 'ready' }), 'index ready');
    my @scans = slurp("$root/main/logs/error.log") =~ /cache_tag bootstrap zone "indexed"/g;
    is(scalar @scans, 1, 'scanned once');

    my $res = req('PURGE', "$main/zz", 'Cache-Tag' => 'group');
    like($res->{content}, qr/"tag": \{"hard": (\d+)/, 'tag purge');
    is(scalar cache_files("$root/indexed"), 1, 'only the untagged entry is left');
    stop_nginx('main');
    unlike(slurp("$root/main/logs/error.log"), qr/exited on signal/, 'no crashed process');
};

subtest 'a tag header that cannot be honoured never widens the purge' => sub {
    start_nginx('main', $port, $conf) or BAIL_OUT('nginx does not restart');
    prime("$main/plain/keep");
    for my $uri ('/plain-all', '/plain/keep') {
        my $res = req('PURGE', "$main$uri", 'Cache-Tag' => 'nothing');
        is($res->{status}, 412, "$uri: declined");
        is(cache_status("$main/plain/keep"), 'HIT', "$uri: nothing purged");
    }
    stop_nginx('main');
};

subtest 'changed tag headers are indexed after a reload' => sub {
    (my $custom = $conf) =~ s/cache_pilot_index_zone_size 16m;/$&\n    cache_pilot_tag_headers X-Tag;/;
    start_nginx('main', $port, $conf, master => 1) or BAIL_OUT('nginx does not start');
    req('PURGE', "$main/*");
    prime("$main/big-header/r");
    prime("$main/r");
    ok(wait_until(sub { index_stat('state') eq 'ready' }), 'index ready');

    ok(reload_nginx('main', $custom), 'reloaded');
    ok(wait_until(sub { index_stat('state') eq 'ready' }), 'index ready again');
    my $res = req('PURGE', "$main/zz", 'X-Tag' => 'other');
    like($res->{content}, qr/"tag": \{"hard": 1\b/, 'entries are found by the new header');
    stop_nginx('main');
};

subtest 'locations are indexed without any index directive' => sub {
    my $block = <<"CONF";
    proxy_cache_path $root/defaults keys_zone=defaults:1m;
    server { listen $origin; location / { add_header Cache-Tag group; return 200 "ok"; } }
    server {
        listen $port;
        proxy_cache_valid 200 10m;
        proxy_cache_key \$uri;
        add_header X-Cache \$upstream_cache_status;
        location / {
            proxy_pass http://127.0.0.1:$origin;
            proxy_cache defaults;
            proxy_cache_purge \$pm;
        }
    }
CONF
    start_nginx('defaults', $port, $block) or BAIL_OUT('nginx does not start');
    prime("$main/a");
    my $res = req('PURGE', "$main/zz", 'Cache-Tag' => 'group');
    like($res->{content}, qr/"reused-persisted-index".*"tag": \{"hard": 1\b/,
        'purged from the index');
    stop_nginx('defaults');
};

subtest 'stats tell valid entries from expired ones' => sub {
    my $block = <<"CONF";
    proxy_cache_path $root/expiry keys_zone=expiry:1m;
    server { listen $origin; location / { add_header Cache-Tag group; return 200 "ok"; } }
    server {
        listen $port;
        proxy_cache_valid 200 10m;
        proxy_cache_key \$uri;
        add_header X-Cache \$upstream_cache_status;
        cache_pilot_purge_mode_header X-Mode;
        location = /stats { cache_pilot_stats expiry; }
        location / {
            proxy_pass http://127.0.0.1:$origin;
            proxy_cache expiry;
            proxy_cache_purge \$pm;
        }
    }
CONF
    my $counts = sub {
        my ($valid, $expired, $name) = @_;
        like(req('GET', "$main/stats")->{content},
            qr/"valid":$valid,"expired":$expired,"updating":0,"unknown":0\}/, $name);
    };

    start_nginx('expiry', $port, $block) or BAIL_OUT('nginx does not start');
    prime("$main/$_") for qw(a b c);
    $counts->(3, 0, 'stored responses are valid');

    req('PURGE', "$main/a", 'X-Mode' => 'soft');
    $counts->(2, 1, 'exact soft purge');
    req('PURGE', "$main/b*", 'X-Mode' => 'soft');
    $counts->(1, 2, 'wildcard soft purge');
    req('PURGE', "$main/zz", 'Cache-Tag' => 'group', 'X-Mode' => 'soft');
    $counts->(0, 3, 'tag soft purge');

    is(cache_status("$main/a"), 'EXPIRED', 'fetched again');
    $counts->(1, 2, 'valid again once stored');

    stop_nginx('expiry');
    start_nginx('expiry', $port, $block) or BAIL_OUT('nginx does not restart');
    is(cache_status("$main/a"), 'HIT', 'kept across a restart');
    is(cache_status("$main/b"), 'EXPIRED', 'still purged after a restart');
    $counts->(2, 0, 'entries read from disk are counted by their files');
    stop_nginx('expiry');
};

subtest 'stats stay right through revalidation, restarts and slow clients' => sub {
    mkdir "$root/www" or die $!;
    spew("$root/www/$_", "content of $_") for qw(a bg aged);
    spew("$root/www/large", 'x' x (30 * 1024 * 1024));
    my $dead = free_port();
    my $block = sub {
        my ($upstream) = @_;
        return <<"CONF";
    proxy_cache_path $root/reval keys_zone=reval:1m;
    server {
        listen $origin;
        root $root/www;
        location = /aged { add_header Cache-Control max-age=600; }
    }
    server {
        listen $port;
        proxy_cache reval;
        proxy_cache_valid 200 10m;
        proxy_cache_key \$uri;
        proxy_cache_revalidate on;
        proxy_cache_purge \$pm;
        proxy_cache_use_stale error timeout;
        add_header X-Cache \$upstream_cache_status;
        cache_pilot_purge_mode_header X-Mode;
        location = /stats { cache_pilot_stats reval; }
        location / { proxy_pass http://127.0.0.1:$upstream; }
        location = /bg {
            proxy_pass http://127.0.0.1:$upstream;
            proxy_cache_use_stale updating;
            proxy_cache_background_update on;
        }
    }
CONF
    };
    my $counts = sub {
        my ($valid, $expired, $name) = @_;
        my $want = qr/"valid":$valid,"expired":$expired,"updating":0,"unknown":0\}/;
        ok(wait_until(sub { req('GET', "$main/stats")->{content} =~ $want }), $name);
    };
    my $soft = sub { req('PURGE', "$main$_[0]", 'X-Mode' => 'soft') };

    start_nginx('reval', $port, $block->($origin)) or BAIL_OUT('nginx does not start');
    prime("$main/a");

    $soft->('/a');
    is(cache_status("$main/a"), 'REVALIDATED', 'revalidated');
    $counts->(1, 0, 'valid after revalidation');

    my $modified = req('GET', "$main/a")->{headers}{'last-modified'};
    $soft->('/a');
    is(req('GET', "$main/a", 'If-Modified-Since' => $modified)->{status}, 304,
        'the client has it already');
    $counts->(1, 0, 'valid after revalidating for a conditional request');

    prime("$main/bg");
    $soft->('/bg');
    is(cache_status("$main/bg"), 'STALE', 'stale while refreshing');
    ok(wait_until(sub { cache_status("$main/bg") eq 'HIT' }), 'refreshed');
    $counts->(2, 0, 'valid after a background update');

    prime("$main/aged");
    $soft->('/aged');
    stop_nginx('reval');
    start_nginx('reval', $port, $block->($dead)) or BAIL_OUT('nginx does not restart');
    is(cache_status("$main/aged"), 'STALE', 'origin is away');
    is(req('HEAD', "$main/a")->{headers}{'x-cache'}, 'HIT', 'HEAD hit');
    $counts->(1, 1, 'hits after a restart count the expiry in the file');
    stop_nginx('reval');

    start_nginx('reval', $port, $block->($origin)) or BAIL_OUT('nginx does not restart');
    my $slow = IO::Socket::INET->new(PeerAddr => "127.0.0.1:$port") or die $!;
    my $before = cache_files("$root/reval");
    print {$slow} "GET /large HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n";
    ok(wait_until(sub { cache_files("$root/reval") > $before }), 'stored');
    $soft->('/large');
    1 while sysread($slow, my $chunk, 1 << 20);
    close $slow;
    like(req('GET', "$main/stats")->{content},
        qr/"valid":0,"expired":1,"updating":0,"unknown":\d/,
        'a purge during a slow download stays');
    stop_nginx('reval');
};

subtest 'a purge that cannot delete a file is not reported as done' => sub {
    plan skip_all => 'needs root to start an unprivileged worker' if $> != 0;
    my $files = "$root/failed";
    my $block = <<"CONF";
    proxy_cache_path $files keys_zone=failed:1m;
    server {
        listen $port;
        proxy_cache failed;
        proxy_cache_valid 200 10m;
        proxy_cache_key \$uri;
        add_header X-Cache \$upstream_cache_status;
        location / { proxy_pass http://127.0.0.1:$origin; proxy_cache_purge \$pm; }
        location = /all { proxy_pass http://127.0.0.1:$origin; proxy_cache_purge \$pm purge_all; }
    }
    server { listen $origin; location / { return 200 "ok"; } }
CONF
    start_nginx('failed', $port, $block, master => 1, unprivileged => 1)
        or BAIL_OUT('nginx does not start');
    prime("$main/stuck");
    chmod 0555, $files;
    for my $uri ('/all', '/stu*') {
        is(req('PURGE', "$main$uri")->{status}, 500, "$uri: reported as failed");
    }
    chmod 0755, $files;
    stop_nginx('failed');
};

done_testing();
