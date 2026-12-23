#ifndef _NGX_CACHE_PILOT_INDEX_H_INCLUDED_
#define _NGX_CACHE_PILOT_INDEX_H_INCLUDED_

#include <ngx_config.h>
#include <nginx.h>
#include <ngx_core.h>
#include <ngx_http.h>

#if (NGX_LINUX)
    #include <sys/stat.h>
    #include <dirent.h>
    #include <errno.h>
#endif

typedef struct ngx_http_cache_index_zone_s
    ngx_http_cache_index_zone_t;
typedef struct ngx_http_cache_index_store_s
    ngx_http_cache_index_store_t;

typedef struct {
    ngx_flag_t                    enable;
    ngx_flag_t                    configured;
    ngx_array_t                  *enable_values;
    ngx_flag_t                    soft;
    ngx_flag_t                    purge_all;
} ngx_http_cache_pilot_conf_t;

typedef enum {
    NGX_HTTP_CACHE_PILOT_PROTOCOL_UNSET = 0,
    NGX_HTTP_CACHE_PILOT_PROTOCOL_FASTCGI,
    NGX_HTTP_CACHE_PILOT_PROTOCOL_PROXY,
    NGX_HTTP_CACHE_PILOT_PROTOCOL_SCGI,
    NGX_HTTP_CACHE_PILOT_PROTOCOL_UWSGI
} ngx_http_cache_pilot_protocol_e;

typedef struct {
#if (NGX_HTTP_FASTCGI)
    ngx_http_cache_pilot_conf_t   fastcgi;
#endif
#if (NGX_HTTP_PROXY)
    ngx_http_cache_pilot_conf_t   proxy;
#endif
#if (NGX_HTTP_SCGI)
    ngx_http_cache_pilot_conf_t   scgi;
#endif
#if (NGX_HTTP_UWSGI)
    ngx_http_cache_pilot_conf_t   uwsgi;
#endif

    ngx_http_cache_pilot_conf_t  *conf;
    ngx_http_handler_pt           handler;
    ngx_http_handler_pt           original_handler;
    ngx_uint_t                    protocol;
    ngx_uint_t                    upstream_mask;

    ngx_uint_t                    resptype;
    ngx_flag_t                    resptype_configured;
    ngx_flag_t                    cache_index;
    ngx_array_t                  *cache_tag_headers;
    ngx_str_t                     purge_mode_header;

    /* cache_pilot_stats: zones registered for the metrics endpoint */
    ngx_array_t                  *stat_zones;  /* ngx_http_cache_pilot_stat_zone_t */
} ngx_http_cache_pilot_loc_conf_t;

typedef enum {
    NGX_HTTP_CACHE_PILOT_PURGE_PATH_UNSET = 0,
    NGX_HTTP_CACHE_PILOT_PURGE_PATH_EXACT_KEY_FANOUT,
    NGX_HTTP_CACHE_PILOT_PURGE_PATH_WILDCARD_INDEX,
    NGX_HTTP_CACHE_PILOT_PURGE_PATH_FILESYSTEM_FALLBACK,
    NGX_HTTP_CACHE_PILOT_PURGE_PATH_REUSED_PERSISTED_INDEX
} ngx_http_cache_pilot_purge_path_e;

typedef enum {
    NGX_HTTP_CACHE_PILOT_PURGE_STATS_EXACT = 0,
    NGX_HTTP_CACHE_PILOT_PURGE_STATS_WILDCARD,
    NGX_HTTP_CACHE_PILOT_PURGE_STATS_TAG,
    NGX_HTTP_CACHE_PILOT_PURGE_STATS_ALL
} ngx_http_cache_pilot_purge_stats_e;

typedef enum {
    NGX_HTTP_CACHE_PILOT_DECLINE_UNSET = 0,
    NGX_HTTP_CACHE_PILOT_DECLINE_INDEX_NOT_CONFIGURED,
    NGX_HTTP_CACHE_PILOT_DECLINE_UNSUPPORTED_PLATFORM,
    NGX_HTTP_CACHE_PILOT_DECLINE_FLUSH_PENDING_FAILED,
    NGX_HTTP_CACHE_PILOT_DECLINE_ZONE_NOT_REGISTERED,
    NGX_HTTP_CACHE_PILOT_DECLINE_READER_UNAVAILABLE,
    NGX_HTTP_CACHE_PILOT_DECLINE_INDEX_NOT_READY,
    NGX_HTTP_CACHE_PILOT_DECLINE_NOT_FOUND,
    NGX_HTTP_CACHE_PILOT_DECLINE_NO_TAGS
} ngx_http_cache_pilot_decline_reason_e;

typedef struct {
    ngx_uint_t                    purge_path;
    ngx_uint_t                    decline_reason;
    ngx_flag_t                    error_cleared;
    /* indexing of the response being stored */
    ngx_uint_t                    index_seq;
    ngx_flag_t                    index_done;
    /* expiry of the response being stored or revalidated, for the stats */
    time_t                        expiry_before;
    ngx_flag_t                    expiry_pending;
    ngx_uint_t                    purged_exact_hard;
    ngx_uint_t                    purged_exact_soft;
    ngx_uint_t                    purged_wildcard_hard;
    ngx_uint_t                    purged_wildcard_soft;
    ngx_uint_t                    purged_tag_hard;
    ngx_uint_t                    purged_tag_soft;
    ngx_uint_t                    purged_all_hard;
    ngx_uint_t                    purged_all_soft;
} ngx_http_cache_pilot_request_ctx_t;

/*
 * Forward declaration for ngx_http_cache_pilot_metrics_shctx_t.
 * Full definition is in ngx_cache_pilot_metrics.h.
 */
struct ngx_http_cache_pilot_metrics_shctx_s;
typedef struct ngx_http_cache_pilot_metrics_shctx_s
    ngx_http_cache_pilot_metrics_shctx_t;

/*
 * One cache zone registered for the stats endpoint.
 * Populated at config time from the upstream-module main confs.
 */
typedef struct {
    ngx_str_t              name;
    ngx_http_file_cache_t *cache;
} ngx_http_cache_pilot_stat_zone_t;

typedef struct {
    ngx_uint_t             alloc_failures;
    ngx_uint_t             entries;
    size_t                 free_bytes;
    ngx_flag_t             incomplete;
} ngx_http_cache_index_store_stats_t;

typedef struct {
    size_t                                 index_shm_size;
    ngx_shm_zone_t                        *index_zone;
    ngx_array_t                           *zones;
    /* Metrics shared-memory zone and pointer (set in init_process) */
    ngx_shm_zone_t                        *metrics_zone;
    ngx_http_cache_pilot_metrics_shctx_t  *metrics;
} ngx_http_cache_pilot_main_conf_t;

struct ngx_http_cache_index_zone_s {
    ngx_str_t                     zone_name;
    ngx_http_file_cache_t        *cache;
    ngx_array_t                  *headers;
};

#if (NGX_LINUX)

#include "ngx_cache_pilot_walk.h"

typedef struct {
    ngx_flag_t                    bootstrap_complete;
    time_t                        last_bootstrap_at;
    time_t                        last_updated_at;
    ngx_flag_t  incomplete;
} ngx_http_cache_index_zone_state_t;

typedef struct {
    ngx_rbtree_node_t             node;
    ngx_http_cache_index_zone_t    *zone;
    ngx_flag_t                    bootstrap_complete;
    time_t                        last_bootstrap_at;
    time_t                        last_updated_at;
} ngx_http_cache_index_zone_index_t;
#define NGX_HTTP_CACHE_INDEX_SHM_SIZE           (32 * 1024 * 1024)

#define NGX_HTTP_CACHE_TAG_MAX_TOKENS_PER_SCAN  1000

/* Files handled per event loop iteration by scans and purges. */
/* Who is writing an index entry. */
#define NGX_HTTP_CACHE_INDEX_SCAN    0    /* bootstrap, from the file */
#define NGX_HTTP_CACHE_INDEX_PENDING 1    /* a request, before storing */
#define NGX_HTTP_CACHE_INDEX_STORED  2    /* a request, after storing */

#define NGX_HTTP_CACHE_PILOT_BATCH              100

typedef struct {
    ngx_uint_t                    initialized;
    ngx_cycle_t                  *cycle;
    ngx_rbtree_t                  zone_index;
    ngx_rbtree_node_t             zone_sentinel;
    ngx_event_t                   bootstrap_ev;
    ngx_event_t                   sweep_ev;
    ngx_uint_t                    bootstrap_zone;
    ngx_http_cache_pilot_walker_t *walker;
} ngx_http_cache_index_watch_runtime_t;

typedef struct {
    ngx_cycle_t                  *cycle;
    ngx_http_cache_index_store_t   *writer;
    ngx_http_cache_index_store_t   *reader;
    ngx_flag_t                    owner;
} ngx_http_cache_index_store_runtime_t;

#endif

extern ngx_module_t ngx_http_cache_pilot_module;

ngx_int_t ngx_http_cache_pilot_index_postconfiguration(ngx_conf_t *cf);
void ngx_http_cache_pilot_index_init_filters(void);

char *ngx_http_cache_index_headers_conf(ngx_conf_t *cf, ngx_command_t *cmd,
                                        void *conf);
ngx_flag_t ngx_http_cache_index_location_enabled(
    ngx_http_cache_pilot_loc_conf_t *cplcf);
void ngx_http_cache_pilot_set_response_path(ngx_http_request_t *r,
        ngx_http_cache_pilot_purge_path_e purge_path);
void ngx_http_cache_pilot_set_decline_reason(ngx_http_request_t *r,
        ngx_http_cache_pilot_decline_reason_e reason);
void ngx_http_cache_pilot_record_response_purge(ngx_http_request_t *r,
        ngx_http_cache_pilot_purge_stats_e purge_type, ngx_flag_t soft,
        ngx_uint_t count);
ngx_int_t ngx_http_cache_index_request_headers(ngx_http_request_t *r,
        ngx_array_t **tags);
ngx_int_t ngx_http_cache_index_extract_tokens(ngx_pool_t *pool, u_char *value,
        size_t len, ngx_array_t *tags,
        ngx_log_t *log);
ngx_int_t ngx_http_cache_index_extract_header(ngx_pool_t *pool,
        ngx_str_t *name, u_char *value, size_t len, ngx_array_t *tags,
        ngx_log_t *log);
ngx_int_t ngx_http_cache_index_register_cache(ngx_conf_t *cf,
        ngx_http_file_cache_t *cache,
        ngx_array_t *headers);
ngx_int_t ngx_http_cache_index_purge(ngx_http_request_t *r,
                                     ngx_http_file_cache_t *cache,
                                     ngx_array_t *tags);
ngx_int_t ngx_http_cache_index_process_init(ngx_cycle_t *cycle,
        ngx_http_cache_pilot_main_conf_t *pmcf);
void ngx_http_cache_index_process_exit(void);
ngx_int_t ngx_http_cache_pilot_by_path(ngx_http_file_cache_t *cache,
                                       ngx_str_t *path, ngx_flag_t soft,
                                       ngx_log_t *log);

ngx_int_t ngx_http_cache_pilot_purge_indexed_tags(ngx_http_request_t *r,
        ngx_http_file_cache_t *cache, ngx_http_cache_index_zone_t *zone,
        ngx_http_cache_index_store_t *reader, ngx_array_t *paths,
        ngx_flag_t soft);
ngx_int_t ngx_http_cache_pilot_purge_scanned_tags(ngx_http_request_t *r,
        ngx_http_file_cache_t *cache, ngx_http_cache_index_zone_t *zone,
        ngx_array_t *tags, ngx_flag_t soft);

#if (NGX_LINUX)
void ngx_http_cache_index_store_configure(ngx_http_cache_pilot_main_conf_t *pmcf,
        ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_init_conf(
    ngx_conf_t *cf, ngx_http_cache_pilot_main_conf_t *pmcf);
ngx_http_cache_index_store_t *ngx_http_cache_index_store_open_writer(
    ngx_http_cache_pilot_main_conf_t *pmcf, ngx_log_t *log);
ngx_http_cache_index_store_t *ngx_http_cache_index_store_open_reader(
    ngx_http_cache_pilot_main_conf_t *pmcf, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_upsert_file_meta(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name, ngx_str_t *path,
    ngx_str_t *cache_key_text, time_t mtime, off_t size, ngx_array_t *tags,
    ngx_uint_t mode,
    ngx_uint_t *seq, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_collect_paths_by_exact_key(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool, ngx_str_t *zone_name,
    ngx_str_t *key_text, ngx_array_t **paths, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_collect_paths_by_key_prefix(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool, ngx_str_t *zone_name,
    ngx_str_t *prefix, ngx_array_t **paths, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_delete_file(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name, ngx_str_t *path,
    ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_collect_paths_by_tags(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool, ngx_str_t *zone_name,
    ngx_array_t *tags, ngx_array_t **paths, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_get_zone_state(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name,
    ngx_http_cache_index_zone_state_t *state, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_get_stats(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name,
    ngx_http_cache_index_store_stats_t *stats, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_set_zone_state(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name,
    ngx_http_cache_index_zone_state_t *state, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_process_file(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name, int dirfd,
    const char *name, ngx_str_t *path, ngx_array_t *headers, ngx_log_t *log);
ngx_int_t ngx_http_cache_index_store_file_tags(ngx_pool_t *pool, int dirfd,
        const char *name, ngx_str_t *path, ngx_array_t *headers,
        ngx_array_t **tags, ngx_log_t *log);
void ngx_http_cache_index_store_sweep(ngx_http_cache_index_store_t *store,
                                      ngx_str_t *zone_name, ngx_uint_t limit);
ngx_int_t ngx_http_cache_index_store_runtime_init(
    ngx_cycle_t *cycle, ngx_http_cache_pilot_main_conf_t *pmcf,
    ngx_flag_t owner);
void ngx_http_cache_index_store_runtime_shutdown(void);
ngx_http_cache_index_store_t *ngx_http_cache_index_store_writer(void);
ngx_http_cache_index_store_t *ngx_http_cache_index_store_reader(
    ngx_http_cache_pilot_main_conf_t *pmcf, ngx_log_t *log);

ngx_http_cache_index_zone_t *ngx_http_cache_index_lookup_zone(
    ngx_http_file_cache_t *cache);
ngx_flag_t ngx_http_cache_index_zone_bootstrap_complete(
    ngx_http_file_cache_t *cache);
ngx_flag_t ngx_http_cache_index_zone_bootstrap_complete_sync(
    ngx_http_cache_pilot_main_conf_t *pmcf,
    ngx_http_file_cache_t *cache,
    ngx_log_t *log);
ngx_int_t ngx_http_cache_index_init_runtime(ngx_cycle_t *cycle,
        ngx_http_cache_pilot_main_conf_t *pmcf);
ngx_int_t ngx_http_cache_index_flush_pending(ngx_cycle_t *cycle);
void ngx_http_cache_index_shutdown_runtime(void);
ngx_flag_t ngx_http_cache_index_store_configured(
    ngx_http_cache_pilot_main_conf_t *pmcf);
#endif

ngx_int_t ngx_http_cache_pilot_request_mode(ngx_http_request_t *r,
        ngx_flag_t default_soft);

#endif
