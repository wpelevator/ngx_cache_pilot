# vi:filetype=perl

use lib 'lib';
use Test::Nginx::Socket;

repeat_each(1);

plan tests => repeat_each() * 98;

our $http_config = <<'_EOC_';
    proxy_cache_path  /tmp/ngx_cache_pilot_stats_cache  keys_zone=stats_test:10m;
    proxy_cache_path  /tmp/ngx_cache_pilot_stats_cache2 keys_zone=stats_test2:10m;
    proxy_cache_path  /tmp/ngx_cache_pilot_stats_walk_cache keys_zone=stats_walk_test:10m;
    proxy_temp_path   /tmp/ngx_cache_pilot_stats_temp 1 2;
_EOC_

our $config = <<'_EOC_';
    location /proxy {
        proxy_pass         $scheme://127.0.0.1:$server_port/etc/passwd;
        proxy_cache        stats_test;
        proxy_cache_key    $uri$is_args$args;
        proxy_cache_valid  3m;
        add_header         X-Cache-Status $upstream_cache_status;
    }

    location ~ /purge(/.*) {
        proxy_cache        stats_test;
        proxy_cache_key    $1$is_args$args;
        proxy_cache_purge  1;
    }

    location ~ /purge_soft(/.*) {
        proxy_cache        stats_test;
        proxy_cache_key    $1$is_args$args;
        proxy_cache_purge  1 soft;
    }

    location /proxy_walk {
        proxy_pass         $scheme://127.0.0.1:$server_port/etc/passwd;
        proxy_cache        stats_walk_test;
        proxy_cache_key    $uri$is_args$args;
        proxy_cache_valid  3m;
        add_header         X-Cache-Status $upstream_cache_status;
    }

    location /purge_walk_all {
        proxy_pass         $scheme://127.0.0.1:$server_port/etc/passwd;
        proxy_cache        stats_walk_test;
        proxy_cache_key    $uri$is_args$args;
        proxy_cache_purge  1 purge_all;
    }

    location = /etc/passwd {
        alias /etc/passwd;
    }

    location = /_stats {
        cache_pilot_stats;
    }

    location = /_stats_filtered {
        cache_pilot_stats stats_test;
    }

_EOC_

worker_connections(128);
no_shuffle();
run_tests();

no_diff();

__DATA__

=== TEST 1: stats endpoint returns JSON by default
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_like: "version"
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 2: stats endpoint returns Prometheus text via ?format=prometheus
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats?format=prometheus
--- error_code: 200
--- response_headers
Content-Type: text/plain; version=0.0.4; charset=utf-8
--- response_body_like: nginx_cache_pilot_purges_total
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 3: stats endpoint returns Prometheus text via Accept: text/plain
--- http_config eval: $::http_config
--- config eval: $::config
--- more_headers
Accept: text/plain
--- request
GET /_stats
--- error_code: 200
--- response_headers
Content-Type: text/plain; version=0.0.4; charset=utf-8
--- response_body_like: nginx_cache_pilot_purges_total
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 4: stats endpoint returns JSON via ?format=json
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats?format=json
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_like: "index_store":\{"alloc_failures":[0-9]+\}.*"zones".*"index":\{"state":"[^"]+","state_code":[0-9]+,"max_size":33554432,.*"last_bootstrap_at":[0-9]+,.*"last_updated_at":[0-9]+
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 5: stats response sets Cache-Control: no-store
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats
--- error_code: 200
--- response_headers
Cache-Control: no-store
--- response_body_like: "version"
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 6: non-GET returns 405
--- http_config eval: $::http_config
--- config eval: $::config
--- request
POST /_stats
--- error_code: 405
--- response_headers
Content-Type: text/html
--- response_body_like: 405
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 7: JSON response contains purges counters for all types
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_like: "purges".*"exact".*"wildcard".*"tag".*"all".*"purged".*"exact".*"hard".*"soft".*"wildcard".*"tag".*"all"
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 9: JSON response contains zone metrics
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_like: "max_size".*"cold".*"entries"
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 10: exact.hard counter increments after purge
--- http_config eval: $::http_config
--- config eval: $::config
--- request eval
[
    'GET /proxy/passwd?t=stats',
    'PURGE /purge/proxy/passwd?t=stats',
    'GET /_stats',
]
--- error_code eval
[200, 200, 200]
--- response_headers eval
[
    'Content-Type: text/plain',
    'Content-Type: application/json',
    'Content-Type: application/json',
]
--- response_body_like eval
[
    'root',
    '{"key": ',
    '"exact":\{"hard":[1-9].*"purged":\{"exact":\{"hard":[1-9][0-9]*,"soft":0\},"wildcard":\{"hard":0,"soft":0\},"tag":\{"hard":0,"soft":0\},"all":\{"hard":0,"soft":0\}\}',
]
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 11: accepted exact soft miss increments operation counter only
--- http_config eval: $::http_config
--- config eval: $::config
--- request eval
[
    'PURGE /purge_soft/missing?t=stats-soft-miss',
    'GET /_stats',
]
--- error_code eval
[200, 200]
--- response_body_like eval
[
    '"purged": \{"exact": \{"hard": 0, "soft": 0\}',
    '"purges":\{"exact":\{"hard":0,"soft":1\}.*"purged":\{"exact":\{"hard":0,"soft":0\}',
]
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 12: Prometheus output contains zone label for configured zone
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats?format=prometheus
--- error_code: 200
--- response_headers
Content-Type: text/plain; version=0.0.4; charset=utf-8
--- response_body_like eval
[
    '(?s)nginx_cache_pilot_purged_entries_total\{type="exact",mode="hard"\}.*nginx_cache_pilot_index_alloc_failures_total [0-9]+.*nginx_cache_pilot_index_last_bootstrap_at_seconds\{zone="stats_test"\}',
    '# HELP nginx_cache_pilot_index_not_ready',
]
--- response_body_unlike: nginx_cache_pilot_index_alloc_failures_total\{zone=
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 13: zone filter includes named zone
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats_filtered
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_like: "stats_test"
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 14: zone filter excludes zones not listed
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats_filtered
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_unlike: "stats_test2"
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 15: entries are counted immediately after caching (JSON)
--- http_config eval: $::http_config
--- config eval: $::config
--- request eval
[
    'GET /proxy/passwd?t=valid_check',
    'GET /_stats',
]
--- error_code eval
[200, 200]
--- response_body_like eval
[
    'root',
    '"entries":\{"total":1,"valid":[0-9]+,"expired":[0-9]+,"updating":0,"unknown":[0-9]+\}',
]
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 16: entry counts are reported in Prometheus format
--- http_config eval: $::http_config
--- config eval: $::config
--- request eval
[
    'GET /proxy/passwd?t=prom_valid_check',
    'GET /_stats?format=prometheus',
]
--- error_code eval
[200, 200]
--- response_body_like eval
[
    'root',
    'nginx_cache_pilot_zone_entries\{zone="stats_test",state="(valid|expired)"\} [1-9]',
]
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 17: cold state is reported for zone snapshots in JSON
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats
--- error_code: 200
--- response_headers
Content-Type: application/json
--- response_body_like: "stats_test":\{.*"cold":(true|false).*,"entries":\{"total":[0-9]+,"valid":[0-9]+,"expired":[0-9]+,"updating":[0-9]+,"unknown":[0-9]+\}
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 18: cold state is reported for zone snapshots in Prometheus
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats?format=prometheus
--- error_code: 200
--- response_headers
Content-Type: text/plain; version=0.0.4; charset=utf-8
--- response_body_like: nginx_cache_pilot_zone_cold\{zone="stats_test"\} [01]
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/



=== TEST 19: Prometheus exposes all entry state variants
--- http_config eval: $::http_config
--- config eval: $::config
--- request
GET /_stats?format=prometheus
--- error_code: 200
--- response_headers
Content-Type: text/plain; version=0.0.4; charset=utf-8
--- response_body_like: (?s)nginx_cache_pilot_zone_entries\{zone="stats_test",state="valid"\} [0-9]+.*nginx_cache_pilot_zone_entries\{zone="stats_test",state="expired"\} [0-9]+.*nginx_cache_pilot_zone_entries\{zone="stats_test",state="updating"\} [0-9]+
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/


=== TEST 20: hard purge_all clears nginx cache accounting for walked files
--- http_config eval: $::http_config
--- config eval: $::config
--- request eval
[
    'GET /proxy_walk/passwd?t=walk_a',
    'GET /proxy_walk/passwd?t=walk_b',
    'PURGE /purge_walk_all',
    'GET /_stats',
]
--- error_code eval
[200, 200, 200, 200]
--- response_body_like eval
[
    'root',
    'root',
    '{"key": ',
    '"stats_walk_test":\{"size":0,[^}]*"entries":\{"total":0,"valid":0,"expired":0,"updating":0,"unknown":0\}',
]
--- timeout: 10
--- no_error_log eval
qr/\[(warn|error|crit|alert|emerg)\]/
