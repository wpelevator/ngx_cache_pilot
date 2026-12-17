# vi:filetype=perl

use lib 'lib';
use Test::Nginx::Socket;

repeat_each(1);

plan tests => repeat_each() * 57;

our $http_config = <<'_EOC_';
    proxy_cache_path    /tmp/ngx_cache_pilot_proto_proxy keys_zone=proto_proxy:10m;
    scgi_cache_path     /tmp/ngx_cache_pilot_proto_scgi  keys_zone=proto_scgi:10m;
    proxy_temp_path     /tmp/ngx_cache_pilot_proto_temp  1 2;

    map $request_method $purge_method {
        PURGE   1;
        default 0;
    }
_EOC_

our $server_inherit_config = <<'_EOC_';
    # fastcgi precedes proxy in ngx_http_cache_pilot_protocols
    fastcgi_cache_purge  $purge_method;
    proxy_cache_purge    $purge_method;

    location /proxy_explicit {
        proxy_pass         $scheme://127.0.0.1:$server_port/origin;
        proxy_cache        proto_proxy;
        proxy_cache_key    $uri;
        proxy_cache_valid  3m;
        proxy_cache_purge  $purge_method;
        add_header         X-Cache-Status $upstream_cache_status always;
    }

    location /proxy_inherited {
        proxy_pass         $scheme://127.0.0.1:$server_port/origin;
        proxy_cache        proto_proxy;
        proxy_cache_key    $uri;
        proxy_cache_valid  3m;
        add_header         X-Cache-Status $upstream_cache_status always;
    }

    location /if_override {
        fastcgi_param      REQUEST_METHOD $request_method;
        fastcgi_pass       127.0.0.1:1;
        proxy_cache        proto_proxy;
        proxy_cache_key    $uri;
        proxy_cache_valid  3m;
        add_header         X-Cache-Status $upstream_cache_status always;

        if ($http_x_use_proxy) {
            proxy_pass     $scheme://127.0.0.1:$server_port/origin;
        }
    }

    location /cache_only {
        proxy_cache      proto_proxy;
        proxy_cache_key  $arg_key;
    }

    location /static {
        alias /etc/passwd;
    }

    location /origin {
        return 200 "origin-ok";
    }
_EOC_

our $cross_config = <<'_EOC_';
    location /cross_protocol {
        proxy_pass         $scheme://127.0.0.1:$server_port/origin;
        scgi_cache         proto_scgi;
        scgi_cache_key     $uri;
        scgi_cache_purge   $purge_method;
    }

    location /origin {
        return 200 "origin-ok";
    }
_EOC_

worker_connections(128);
timeout(10);
no_shuffle();
run_tests();

no_diff();

__DATA__

=== TEST 1: warm /proxy_explicit under inherited fastcgi_cache_purge
--- http_config eval: $::http_config
--- config eval: $::server_inherit_config
--- request
GET /proxy_explicit/one
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 2: /proxy_explicit uses proxy_cache_purge despite earlier fastcgi_cache_purge
--- request
PURGE /proxy_explicit/one
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*1,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 3: /proxy_explicit entry was purged
--- request
GET /proxy_explicit/one
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 4: warm /proxy_inherited
--- request
GET /proxy_inherited/two
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 5: inherited purge picks proxy_cache_purge via location proxy_pass
--- request
PURGE /proxy_inherited/two
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*1,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 6: /proxy_inherited entry was purged
--- request
GET /proxy_inherited/two
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 7: if block prefers its own proxy_pass over copied fastcgi_pass (GET)
--- request
GET /if_override/three
--- more_headers
X-Use-Proxy: 1
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 8: if block proxy_pass warms cache
--- request
GET /if_override/three
--- more_headers
X-Use-Proxy: 1
--- error_code: 200
--- response_headers
X-Cache-Status: HIT
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 9: if block prefers its own proxy_pass over copied fastcgi_pass (PURGE)
--- request
PURGE /if_override/three
--- more_headers
X-Use-Proxy: 1
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*1,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 10: if block purged entry is a MISS
--- request
GET /if_override/three
--- more_headers
X-Use-Proxy: 1
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 11: warm /proxy_inherited/five for cache-only purge test
--- request
GET /proxy_inherited/five
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 12: inherited purge works from a cache-only location
--- request
PURGE /cache_only?key=/proxy_inherited/five
--- error_code: 200
--- response_body_like: "exact":\s*\{"hard":\s*1,\s*"soft":\s*0\}
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 13: cache-only purge removed the target entry
--- request
GET /proxy_inherited/five
--- error_code: 200
--- response_headers
X-Cache-Status: MISS
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 14: server-level purge leaves static locations intact
--- request
GET /static
--- error_code: 200
--- response_body_like: root
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 15: local purge directive for another protocol still preserves GET
--- http_config eval: $::http_config
--- config eval: $::cross_config
--- request
GET /cross_protocol/four
--- error_code: 200
--- response_body: origin-ok
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 16: local scgi_cache_purge handles PURGE even when location has proxy_pass
--- http_config eval: $::http_config
--- config eval: $::cross_config
--- request
PURGE /cross_protocol/four
--- error_code: 200
--- response_body_like: "key":\s*"/cross_protocol/four"
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/
