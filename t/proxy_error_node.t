# vi:filetype=perl

use lib 'lib';
use Test::Nginx::Socket;

repeat_each(1);

plan tests => repeat_each() * 62;

our $http_config = <<'_EOC_';
    proxy_cache_path  /tmp/ngx_cache_pilot_err_cache keys_zone=err_cache:10m;
    proxy_temp_path   /tmp/ngx_cache_pilot_err_temp 1 2;

    map $request_method $purge_method {
        PURGE   1;
        default 0;
    }
_EOC_

our $config = <<'_EOC_';
    location /cache {
        proxy_pass              $scheme://127.0.0.1:$server_port/origin$is_args$args;
        proxy_cache             err_cache;
        proxy_cache_key         "$uri";
        proxy_cache_valid       200 3m;
        proxy_cache_valid       any 3m;
        proxy_cache_use_stale   http_502;
        proxy_intercept_errors  on;
        error_page              404 = @fallback;
        proxy_cache_purge       $purge_method;
        add_header              X-Cache-Status $upstream_cache_status always;
    }

    location /cache_soft {
        proxy_pass              $scheme://127.0.0.1:$server_port/origin$is_args$args;
        proxy_cache             err_cache;
        proxy_cache_key         "$uri";
        proxy_cache_valid       200 3m;
        proxy_cache_valid       any 3m;
        proxy_intercept_errors  on;
        error_page              404 = @fallback;
        proxy_cache_purge       $purge_method soft;
        add_header              X-Cache-Status $upstream_cache_status always;
    }

    location ~ ^/purge_soft(/.*)$ {
        proxy_cache        err_cache;
        proxy_cache_key    "$1";
        proxy_cache_purge  $purge_method soft;
    }

    location @fallback {
        add_header  X-Cache-Status $upstream_cache_status always;
        return 200 "fallback";
    }

    location /origin {
        if ($arg_up = 1) {
            return 200 "origin";
        }
        if ($arg_up = 2) {
            return 502;
        }
        return 404 "missing";
    }
_EOC_

our $config_502 = <<'_EOC_';
    location /cache_502 {
        proxy_pass         http://127.0.0.1:1/;
        proxy_cache        err_cache;
        proxy_cache_key    "$uri";
        proxy_cache_valid  502 3m;
        proxy_cache_purge  $purge_method;
        add_header         X-Cache-Status $upstream_cache_status always;
    }
_EOC_

worker_connections(128);
timeout(10);
no_shuffle();
run_tests();

no_diff();

__DATA__

=== TEST 1: warm cached upstream 404 error node via error_page
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /cache/err1?up=0
--- error_code: 200
--- response_body: fallback
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 2: cached upstream 404 error node is served from cache
--- request
GET /cache/err1?up=1
--- error_code: 200
--- response_headers
X-Cache-Status: HIT
--- response_body: fallback
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 3: exact hard PURGE clears cached upstream error node instead of 500
--- request
PURGE /cache/err1
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_like: "exact":\s*\{"hard":\s*0,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 4: subsequent GET after purging error node reaches origin
--- request
GET /cache/err1?up=1
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 5: cache a new error node for repeat-purge idempotency check
--- request
GET /cache/err2?up=0
--- error_code: 200
--- response_body: fallback
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 6: first PURGE clears error node
--- request
PURGE /cache/err2
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*0,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 7: second PURGE on cleared error node is an idempotent miss
--- request
PURGE /cache/err2
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*0,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 8: warm normal file then soft-purge it to prepare expired file under error node
--- request
GET /cache/err4?up=1
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 9: soft-purge normal file so it is expired on disk
--- request
PURGE /purge_soft/cache/err4
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*0,\s*"soft":\s*1\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 10: cache error node over the expired file
--- request
GET /cache/err4?up=0
--- error_code: 200
--- response_headers
X-Cache-Status: EXPIRED
--- response_body: fallback
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 11: hard PURGE clears error node and removes the expired file underneath
--- request
PURGE /cache/err4
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*1,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 12: purged entry with use_stale http_502 no longer serves stale file
--- request
GET /cache/err4?up=2
--- error_code: 502
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 13: warm memory-only error node for soft PURGE check
--- request
GET /cache_soft/err5?up=0
--- error_code: 200
--- response_body: fallback
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 14: soft PURGE clears memory-only error node instead of 500
--- request
PURGE /cache_soft/err5
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*0,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 15: subsequent GET after soft-purging error node reaches origin
--- request
GET /cache_soft/err5?up=1
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 16: warm cached 502 memory-only error node without error_page
--- http_config eval: $::http_config
--- config eval: $::config_502
--- request
GET /cache_502/err3
--- error_code: 502
--- no_error_log
[alert]



=== TEST 17: cached 502 error node is a HIT
--- request
GET /cache_502/err3
--- error_code: 502
--- response_headers
X-Cache-Status: HIT
--- no_error_log
[alert]



=== TEST 18: exact PURGE clears cached 502 error node instead of 500
--- request
PURGE /cache_502/err3
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_like: "exact":\s*\{"hard":\s*0,\s*"soft":\s*0\}
--- no_error_log
[alert]



=== TEST 19: repeat PURGE of cleared 502 error node is an idempotent miss
--- request
PURGE /cache_502/err3
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*0,\s*"soft":\s*0\}
--- no_error_log
[alert]
