#include "ngx_cache_pilot_index_store_internal.h"

#if (NGX_LINUX)

static ngx_http_cache_index_store_runtime_t ngx_http_cache_index_store_runtime;

static ngx_int_t ngx_http_cache_index_push_unique(ngx_pool_t *pool,
        ngx_array_t *tags, u_char *data, size_t len);
static ngx_int_t ngx_http_cache_index_path_known(ngx_str_t *path);
static ngx_int_t ngx_http_cache_index_parse_file(ngx_pool_t *pool,
        int dirfd, const char *name, ngx_str_t *path, ngx_array_t *headers, ngx_array_t **tags,
        ngx_str_t *cache_key_text, time_t *mtime, off_t *size, ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_init_zone(ngx_shm_zone_t *shm_zone,
        void *data);
static ngx_http_cache_index_store_t *ngx_http_cache_index_store_shm_open(
    ngx_http_cache_pilot_main_conf_t *pmcf, ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_shm_upsert_file_meta(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name,
    ngx_str_t *path, ngx_str_t *cache_key_text, time_t mtime, off_t size,
    ngx_array_t *tags, ngx_uint_t mode, ngx_uint_t *seq, ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_shm_delete_file(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name,
    ngx_str_t *path, ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_shm_collect_paths_by_tags(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool,
    ngx_str_t *zone_name, ngx_array_t *tags, ngx_array_t **paths,
    ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_shm_collect_paths_by_exact_key(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool,
    ngx_str_t *zone_name, ngx_str_t *key_text, ngx_array_t **paths,
    ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_shm_collect_paths_by_key_prefix(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool,
    ngx_str_t *zone_name, ngx_str_t *prefix, ngx_array_t **paths,
    ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_shm_get_zone_state(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name,
    ngx_http_cache_index_zone_state_t *state, ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_shm_get_stats(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name,
    ngx_http_cache_index_store_stats_t *stats, ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_store_shm_set_zone_state(
    ngx_http_cache_index_store_t *store, ngx_str_t *zone_name,
    ngx_http_cache_index_zone_state_t *state, ngx_log_t *log);
static void ngx_http_cache_index_store_normalize_zone_state(
    ngx_http_cache_index_zone_state_t *state, ngx_str_t *zone_name,
    ngx_log_t *log, const char *source);
typedef ngx_str_t (*ngx_http_cache_index_store_shm_node_string_pt)(
    ngx_rbtree_node_t *node);
typedef void *(*ngx_http_cache_index_store_shm_node_data_pt)(
    ngx_rbtree_node_t *node);
typedef ngx_int_t (*ngx_http_cache_index_store_shm_node_cmp_pt)(
    ngx_str_t *needle, void *entry);
static void ngx_http_cache_index_store_shm_insert_generic(
    ngx_rbtree_node_t *temp, ngx_rbtree_node_t *node,
    ngx_rbtree_node_t *sentinel,
    ngx_http_cache_index_store_shm_node_string_pt node_string,
    ngx_http_cache_index_store_shm_node_data_pt node_data,
    ngx_http_cache_index_store_shm_node_cmp_pt node_cmp);
static void *ngx_http_cache_index_store_shm_lookup_generic(
    ngx_rbtree_t *tree, uint32_t hash, ngx_str_t *needle,
    ngx_http_cache_index_store_shm_node_data_pt node_data,
    ngx_http_cache_index_store_shm_node_cmp_pt node_cmp);
static ngx_str_t ngx_http_cache_index_store_shm_path_node_string(
    ngx_rbtree_node_t *node);
static ngx_str_t ngx_http_cache_index_store_shm_key_node_string(
    ngx_rbtree_node_t *node);
static ngx_str_t ngx_http_cache_index_store_shm_tag_node_string(
    ngx_rbtree_node_t *node);
static void *ngx_http_cache_index_store_shm_path_node_data(
    ngx_rbtree_node_t *node);
static void *ngx_http_cache_index_store_shm_key_node_data(
    ngx_rbtree_node_t *node);
static void *ngx_http_cache_index_store_shm_tag_node_data(
    ngx_rbtree_node_t *node);
static ngx_int_t ngx_http_cache_index_store_shm_path_node_cmp(
    ngx_str_t *needle, void *entry);
static ngx_int_t ngx_http_cache_index_store_shm_key_node_cmp(
    ngx_str_t *needle, void *entry);
static ngx_int_t ngx_http_cache_index_store_shm_tag_node_cmp(
    ngx_str_t *needle, void *entry);
static void ngx_http_cache_index_store_shm_path_insert(
    ngx_rbtree_node_t *temp, ngx_rbtree_node_t *node,
    ngx_rbtree_node_t *sentinel);
static void ngx_http_cache_index_store_shm_key_insert(
    ngx_rbtree_node_t *temp, ngx_rbtree_node_t *node,
    ngx_rbtree_node_t *sentinel);
static void ngx_http_cache_index_store_shm_tag_insert(
    ngx_rbtree_node_t *temp, ngx_rbtree_node_t *node,
    ngx_rbtree_node_t *sentinel);
static ngx_http_cache_index_shm_zone_t *ngx_http_cache_index_store_shm_lookup_zone(
    ngx_http_cache_index_store_shctx_t *sh, ngx_str_t *zone_name);
static ngx_http_cache_index_shm_zone_t *ngx_http_cache_index_store_shm_get_zone_locked(
    ngx_http_cache_index_store_ctx_t *ctx, ngx_str_t *zone_name,
    ngx_flag_t create);
static ngx_http_cache_index_shm_key_entry_t *
ngx_http_cache_index_store_shm_lookup_key_entry(
    ngx_http_cache_index_shm_zone_t *zone, ngx_str_t *key);
static ngx_http_cache_index_shm_key_entry_t *
ngx_http_cache_index_store_shm_get_key_entry_locked(
    ngx_http_cache_index_store_ctx_t *ctx, ngx_http_cache_index_shm_zone_t *zone,
    ngx_str_t *key, ngx_flag_t create);
static ngx_http_cache_index_shm_tag_entry_t *
ngx_http_cache_index_store_shm_lookup_tag_entry(
    ngx_http_cache_index_shm_zone_t *zone, ngx_str_t *tag);
static ngx_http_cache_index_shm_tag_entry_t *
ngx_http_cache_index_store_shm_get_tag_entry_locked(
    ngx_http_cache_index_store_ctx_t *ctx, ngx_http_cache_index_shm_zone_t *zone,
    ngx_str_t *tag, ngx_flag_t create);
static ngx_http_cache_index_shm_file_t *ngx_http_cache_index_store_shm_lookup_file(
    ngx_http_cache_index_shm_zone_t *zone, ngx_str_t *path);
static ngx_int_t ngx_http_cache_index_store_shm_remove_file_locked(
    ngx_http_cache_index_store_ctx_t *ctx, ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_file_t *file);
static void *ngx_http_cache_index_store_shm_alloc_locked(
    ngx_http_cache_index_store_ctx_t *ctx, size_t size);
static u_char *ngx_http_cache_index_store_shm_file_path(
    ngx_http_cache_index_shm_file_t *file);
static u_char *ngx_http_cache_index_store_shm_file_key(
    ngx_http_cache_index_shm_file_t *file);
static void ngx_http_cache_index_store_shm_touch_zone_locked(
    ngx_http_cache_index_shm_zone_t *zone);
static uint32_t ngx_http_cache_index_store_shm_path_hash(ngx_str_t *path);
static ngx_int_t ngx_http_cache_index_store_shm_path_cmp(
    ngx_str_t *path, ngx_http_cache_index_shm_file_t *file);
static ngx_int_t ngx_http_cache_index_store_shm_key_cmp(
    ngx_str_t *key, ngx_http_cache_index_shm_key_entry_t *entry);
static ngx_int_t ngx_http_cache_index_store_shm_tag_cmp(
    ngx_str_t *tag, ngx_http_cache_index_shm_tag_entry_t *entry);
static ngx_int_t ngx_http_cache_index_store_shm_link_exact_key_locked(
    ngx_http_cache_index_store_ctx_t *ctx, ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_file_t *file);
static ngx_int_t ngx_http_cache_index_store_shm_link_tags_locked(
    ngx_http_cache_index_store_ctx_t *ctx, ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_file_t *file, ngx_array_t *tags);
static void ngx_http_cache_index_store_shm_free_empty_key_entry_locked(
    ngx_http_cache_index_store_ctx_t *ctx, ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_key_entry_t *entry);
static void ngx_http_cache_index_store_shm_free_empty_tag_entry_locked(
    ngx_http_cache_index_store_ctx_t *ctx, ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_tag_entry_t *entry);

ngx_int_t
ngx_http_cache_index_store_init_conf(ngx_conf_t *cf,
                                     ngx_http_cache_pilot_main_conf_t *pmcf) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_str_t                          zone_name = ngx_string("cache_pilot_index_v3");

    if (pmcf == NULL) {
        return NGX_OK;
    }

    ctx = ngx_pcalloc(cf->pool, sizeof(ngx_http_cache_index_store_ctx_t));
    if (ctx == NULL) {
        return NGX_ERROR;
    }

    pmcf->index_zone = ngx_shared_memory_add(cf, &zone_name,
                       pmcf->index_shm_size,
                       &ngx_http_cache_pilot_module);
    if (pmcf->index_zone == NULL) {
        return NGX_ERROR;
    }

    pmcf->index_zone->init = ngx_http_cache_index_store_init_zone;
    pmcf->index_zone->data = ctx;

    return NGX_OK;
}

/*
 * The index outlives a reload.  What it holds for a cache zone stands only
 * while that zone is indexed with the same tag headers; otherwise it is read
 * from the files again.
 */
void
ngx_http_cache_index_store_configure(ngx_http_cache_pilot_main_conf_t *pmcf,
                                     ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;
    ngx_http_cache_index_shm_file_t   *file;
    ngx_http_cache_index_zone_t       *wanted;
    ngx_queue_t                       *q, *f;
    ngx_str_t                         *header;
    uint32_t                           fingerprint;
    ngx_uint_t                         i, j, k;

    if (!ngx_http_cache_index_store_configured(pmcf) || pmcf->zones == NULL) {
        return;
    }

    ctx = pmcf->index_zone->data;
    wanted = pmcf->zones->elts;

    ngx_shmtx_lock(&ctx->shpool->mutex);

    for (i = 0; i < pmcf->zones->nelts; i++) {
        (void) ngx_http_cache_index_store_shm_get_zone_locked(ctx,
                &wanted[i].zone_name, 1);
    }

    for (q = ngx_queue_head(&ctx->sh->zones);
            q != ngx_queue_sentinel(&ctx->sh->zones);
            q = ngx_queue_next(q)) {
        zone = ngx_queue_data(q, ngx_http_cache_index_shm_zone_t, queue);
        fingerprint = 0;

        for (i = 0; i < pmcf->zones->nelts; i++) {
            if (wanted[i].zone_name.len != zone->name_len
                    || ngx_strncmp(wanted[i].zone_name.data, zone->name,
                                   zone->name_len) != 0) {
                continue;
            }

            ngx_crc32_init(fingerprint);
            header = wanted[i].headers->elts;
            for (j = 0; j < wanted[i].headers->nelts; j++) {
                for (k = 0; k < header[j].len; k++) {
                    u_char  c = ngx_tolower(header[j].data[k]);

                    ngx_crc32_update(&fingerprint, &c, 1);
                }
                ngx_crc32_update(&fingerprint, (u_char *) ",", 1);
            }
            ngx_crc32_final(fingerprint);
            break;
        }

        if (zone->fingerprint == fingerprint) {
            continue;
        }

        if (zone->bootstrap_complete) {
            ngx_log_error(NGX_LOG_NOTICE, log, 0,
                          "cache_tag indexing changed, rebuilding the index");
        }

        zone->fingerprint = fingerprint;
        zone->bootstrap_complete = 0;
        zone->incomplete = 0;

        for (f = ngx_queue_head(&zone->files);
                f != ngx_queue_sentinel(&zone->files);
                f = ngx_queue_next(f)) {
            file = ngx_queue_data(f, ngx_http_cache_index_shm_file_t, queue);
            file->live = 0;
            file->pending = 0;
        }
    }

    ngx_shmtx_unlock(&ctx->shpool->mutex);
}

ngx_flag_t
ngx_http_cache_index_store_configured(ngx_http_cache_pilot_main_conf_t *pmcf) {
    return pmcf != NULL && pmcf->index_zone != NULL;
}

ngx_http_cache_index_store_t *
ngx_http_cache_index_store_open_writer(ngx_http_cache_pilot_main_conf_t *pmcf,
                                       ngx_log_t *log) {
    if (!ngx_http_cache_index_store_configured(pmcf)) {
        return NULL;
    }

    return ngx_http_cache_index_store_shm_open(pmcf, log);
}

ngx_http_cache_index_store_t *
ngx_http_cache_index_store_open_reader(ngx_http_cache_pilot_main_conf_t *pmcf,
                                       ngx_log_t *log) {
    if (!ngx_http_cache_index_store_configured(pmcf)) {
        return NULL;
    }

    return ngx_http_cache_index_store_shm_open(pmcf, log);
}

ngx_int_t
ngx_http_cache_index_store_upsert_file_meta(ngx_http_cache_index_store_t *store,
        ngx_str_t *zone_name, ngx_str_t *path, ngx_str_t *cache_key_text,
        time_t mtime, off_t size, ngx_array_t *tags, ngx_uint_t mode, ngx_uint_t *seq,
        ngx_log_t *log) {
    return ngx_http_cache_index_store_shm_upsert_file_meta(store, zone_name, path,
            cache_key_text, mtime, size, tags, mode, seq, log);
}

ngx_int_t
ngx_http_cache_index_store_collect_paths_by_exact_key(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool,
    ngx_str_t *zone_name, ngx_str_t *key_text,
    ngx_array_t **paths, ngx_log_t *log) {
    return ngx_http_cache_index_store_shm_collect_paths_by_exact_key(store, pool,
            zone_name, key_text, paths, log);
}

ngx_int_t
ngx_http_cache_index_store_collect_paths_by_key_prefix(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool,
    ngx_str_t *zone_name, ngx_str_t *prefix,
    ngx_array_t **paths, ngx_log_t *log) {
    return ngx_http_cache_index_store_shm_collect_paths_by_key_prefix(store, pool,
            zone_name, prefix, paths, log);
}

ngx_int_t
ngx_http_cache_index_store_delete_file(ngx_http_cache_index_store_t *store,
                                       ngx_str_t *zone_name, ngx_str_t *path,
                                       ngx_log_t *log) {
    return ngx_http_cache_index_store_shm_delete_file(store, zone_name, path, log);
}

ngx_int_t
ngx_http_cache_index_store_collect_paths_by_tags(ngx_http_cache_index_store_t *store,
        ngx_pool_t *pool, ngx_str_t *zone_name, ngx_array_t *tags,
        ngx_array_t **paths, ngx_log_t *log) {
    return ngx_http_cache_index_store_shm_collect_paths_by_tags(store, pool,
            zone_name, tags, paths, log);
}

ngx_int_t
ngx_http_cache_index_store_get_zone_state(ngx_http_cache_index_store_t *store,
        ngx_str_t *zone_name,
        ngx_http_cache_index_zone_state_t *state,
        ngx_log_t *log) {
    return ngx_http_cache_index_store_shm_get_zone_state(store, zone_name, state,
            log);
}

ngx_int_t
ngx_http_cache_index_store_get_stats(ngx_http_cache_index_store_t *store,
                                     ngx_str_t *zone_name,
                                     ngx_http_cache_index_store_stats_t *stats,
                                     ngx_log_t *log) {
    return ngx_http_cache_index_store_shm_get_stats(store, zone_name, stats, log);
}

ngx_int_t
ngx_http_cache_index_store_set_zone_state(ngx_http_cache_index_store_t *store,
        ngx_str_t *zone_name,
        ngx_http_cache_index_zone_state_t *state,
        ngx_log_t *log) {
    return ngx_http_cache_index_store_shm_set_zone_state(store, zone_name, state,
            log);
}

ngx_int_t
ngx_http_cache_index_store_process_file(ngx_http_cache_index_store_t *store,
                                        ngx_str_t *zone_name, int dirfd,
                                        const char *name, ngx_str_t *path,
                                        ngx_array_t *headers,
                                        ngx_log_t *log) {
    ngx_pool_t   *pool;
    ngx_array_t  *tags;
    ngx_str_t     cache_key_text;
    time_t        mtime;
    off_t         size;
    ngx_int_t     parse_rc;
    ngx_int_t     rc;

    pool = ngx_create_pool(4096, log);
    if (pool == NULL) {
        return NGX_ERROR;
    }

    ngx_str_null(&cache_key_text);

    if (headers == NULL || headers->nelts == 0) {
        /* No configured tag headers: still parse for KEY: so the key index
         * is populated even when tag indexing is not in use. */
        parse_rc = ngx_http_cache_index_parse_file(pool, dirfd, name, path, NULL, &tags,
                   &cache_key_text, &mtime, &size,
                   log);
        if (parse_rc != NGX_OK) {
            ngx_log_debug3(NGX_LOG_DEBUG_HTTP, log, 0,
                           "cache_tag process_file skipped zone:\"%V\" path:\"%V\" rc:%i",
                           zone_name, path, parse_rc);
            ngx_destroy_pool(pool);
            return ngx_http_cache_index_store_delete_file(store, zone_name, path,
                    log);
        }

        ngx_log_debug5(NGX_LOG_DEBUG_HTTP, log, 0,
                       "cache_tag process_file zone:\"%V\" path:\"%V\" key_len:%uz tags:%ui headers:%ui",
                       zone_name, path, cache_key_text.len,
                       tags != NULL ? tags->nelts : 0,
                       headers != NULL ? headers->nelts : 0);

        rc = ngx_http_cache_index_store_upsert_file_meta(store, zone_name, path,
                &cache_key_text, mtime, size, NULL,
                NGX_HTTP_CACHE_INDEX_SCAN, NULL, log);
        ngx_destroy_pool(pool);
        return rc;
    }

    parse_rc = ngx_http_cache_index_parse_file(pool, dirfd, name, path, headers, &tags,
               &cache_key_text, &mtime, &size,
               log);
    if (parse_rc != NGX_OK) {
        ngx_log_debug3(NGX_LOG_DEBUG_HTTP, log, 0,
                       "cache_tag process_file skipped zone:\"%V\" path:\"%V\" rc:%i",
                       zone_name, path, parse_rc);
        ngx_destroy_pool(pool);
        return ngx_http_cache_index_store_delete_file(store, zone_name, path, log);
    }

    ngx_log_debug5(NGX_LOG_DEBUG_HTTP, log, 0,
                   "cache_tag process_file zone:\"%V\" path:\"%V\" key_len:%uz tags:%ui headers:%ui",
                   zone_name, path, cache_key_text.len,
                   tags != NULL ? tags->nelts : 0,
                   headers != NULL ? headers->nelts : 0);

    rc = ngx_http_cache_index_store_upsert_file_meta(store, zone_name, path,
            &cache_key_text, mtime, size, tags,
            NGX_HTTP_CACHE_INDEX_SCAN, NULL, log);
    ngx_destroy_pool(pool);

    return rc;
}

/* The tags stored in a cache file, for purging without the index. */
ngx_int_t
ngx_http_cache_index_store_file_tags(ngx_pool_t *pool, int dirfd,
                                     const char *name, ngx_str_t *path,
                                     ngx_array_t *headers, ngx_array_t **tags,
                                     ngx_log_t *log) {
    ngx_str_t  key;
    time_t     mtime;
    off_t      size;

    return ngx_http_cache_index_parse_file(pool, dirfd, name, path, headers,
                                           tags, &key, &mtime, &size, log);
}

ngx_int_t
ngx_http_cache_index_store_runtime_init(ngx_cycle_t *cycle,
                                        ngx_http_cache_pilot_main_conf_t *pmcf,
                                        ngx_flag_t owner) {
    ngx_memzero(&ngx_http_cache_index_store_runtime,
                sizeof(ngx_http_cache_index_store_runtime));

    ngx_http_cache_index_store_runtime.cycle = cycle;
    ngx_http_cache_index_store_runtime.owner = owner;

    if (!ngx_http_cache_index_store_configured(pmcf)) {
        return NGX_OK;
    }

    ngx_http_cache_index_store_runtime.reader =
        ngx_http_cache_index_store_open_reader(pmcf, cycle->log);
    if (ngx_http_cache_index_store_runtime.reader == NULL) {
        return NGX_ERROR;
    }

    if (owner) {
        ngx_http_cache_index_store_runtime.writer =
            ngx_http_cache_index_store_runtime.reader;
    }

    return NGX_OK;
}

void
ngx_http_cache_index_store_runtime_shutdown(void) {
    ngx_memzero(&ngx_http_cache_index_store_runtime,
                sizeof(ngx_http_cache_index_store_runtime));
}

ngx_http_cache_index_store_t *
ngx_http_cache_index_store_writer(void) {
    return ngx_http_cache_index_store_runtime.writer;
}

ngx_http_cache_index_store_t *
ngx_http_cache_index_store_reader(ngx_http_cache_pilot_main_conf_t *pmcf,
                                  ngx_log_t *log) {
    if (ngx_http_cache_index_store_runtime.reader != NULL) {
        return ngx_http_cache_index_store_runtime.reader;
    }

    ngx_http_cache_index_store_runtime.reader =
        ngx_http_cache_index_store_open_reader(pmcf, log);

    return ngx_http_cache_index_store_runtime.reader;
}

static ngx_int_t
ngx_http_cache_index_store_init_zone(ngx_shm_zone_t *shm_zone, void *data) {
    ngx_http_cache_index_store_ctx_t    *octx = data;
    ngx_http_cache_index_store_ctx_t    *ctx;
    ngx_http_cache_index_store_shctx_t  *sh;

    ctx = shm_zone->data;

    if (octx != NULL) {
        ctx->shpool = octx->shpool;
        ctx->sh = octx->sh;
        return NGX_OK;
    }

    ctx->shpool = (ngx_slab_pool_t *) shm_zone->shm.addr;
    /* A full zone is reported once, not on every allocation. */
    ctx->shpool->log_nomem = 0;
    if (shm_zone->shm.exists) {
        ctx->sh = ctx->shpool->data;
        return NGX_OK;
    }

    sh = ngx_slab_calloc(ctx->shpool, sizeof(ngx_http_cache_index_store_shctx_t));
    if (sh == NULL) {
        return NGX_ERROR;
    }

    ngx_queue_init(&sh->zones);

    ctx->shpool->data = sh;
    ctx->sh = sh;

    return NGX_OK;
}

static ngx_http_cache_index_store_t *
ngx_http_cache_index_store_shm_open(ngx_http_cache_pilot_main_conf_t *pmcf,
                                    ngx_log_t *log) {
    ngx_http_cache_index_store_t      *store;
    ngx_http_cache_index_store_ctx_t  *ctx;

    (void) log;

    if (pmcf == NULL || pmcf->index_zone == NULL || pmcf->index_zone->data == NULL) {
        return NULL;
    }

    ctx = pmcf->index_zone->data;
    if (ctx->shpool == NULL || ctx->sh == NULL) {
        return NULL;
    }

    store = ngx_pcalloc(ngx_cycle->pool, sizeof(ngx_http_cache_index_store_t));
    if (store == NULL) {
        return NULL;
    }

    store->ctx = ctx;

    return store;
}

static void
ngx_http_cache_index_store_shm_insert_generic(ngx_rbtree_node_t *temp,
        ngx_rbtree_node_t *node, ngx_rbtree_node_t *sentinel,
        ngx_http_cache_index_store_shm_node_string_pt node_string,
        ngx_http_cache_index_store_shm_node_data_pt node_data,
        ngx_http_cache_index_store_shm_node_cmp_pt node_cmp) {
    ngx_str_t   needle;
    ngx_int_t   rc;

    needle = node_string(node);

    for (;;) {
        if (node->key < temp->key) {
            if (temp->left == sentinel) {
                temp->left = node;
                break;
            }

            temp = temp->left;
            continue;
        }

        if (node->key > temp->key) {
            if (temp->right == sentinel) {
                temp->right = node;
                break;
            }

            temp = temp->right;
            continue;
        }

        rc = node_cmp(&needle, node_data(temp));
        if (rc < 0) {
            if (temp->left == sentinel) {
                temp->left = node;
                break;
            }

            temp = temp->left;
            continue;
        }

        if (temp->right == sentinel) {
            temp->right = node;
            break;
        }

        temp = temp->right;
    }

    node->parent = temp;
    node->left = sentinel;
    node->right = sentinel;
    ngx_rbt_red(node);
}

static ngx_str_t
ngx_http_cache_index_store_shm_path_node_string(ngx_rbtree_node_t *node) {
    ngx_http_cache_index_shm_file_t  *file;
    ngx_str_t                         path;

    file = ngx_rbtree_data(node, ngx_http_cache_index_shm_file_t, path_node);
    path.len = file->path_len;
    path.data = ngx_http_cache_index_store_shm_file_path(file);

    return path;
}

static ngx_str_t
ngx_http_cache_index_store_shm_key_node_string(ngx_rbtree_node_t *node) {
    ngx_http_cache_index_shm_key_entry_t  *entry;
    ngx_str_t                              key;

    entry = ngx_rbtree_data(node, ngx_http_cache_index_shm_key_entry_t, node);
    key.len = entry->key_len;
    key.data = entry->key;

    return key;
}

static ngx_str_t
ngx_http_cache_index_store_shm_tag_node_string(ngx_rbtree_node_t *node) {
    ngx_http_cache_index_shm_tag_entry_t  *entry;
    ngx_str_t                              tag;

    entry = ngx_rbtree_data(node, ngx_http_cache_index_shm_tag_entry_t, node);
    tag.len = entry->tag_len;
    tag.data = entry->tag;

    return tag;
}

static void *
ngx_http_cache_index_store_shm_path_node_data(ngx_rbtree_node_t *node) {
    return ngx_rbtree_data(node, ngx_http_cache_index_shm_file_t, path_node);
}

static void *
ngx_http_cache_index_store_shm_key_node_data(ngx_rbtree_node_t *node) {
    return ngx_rbtree_data(node, ngx_http_cache_index_shm_key_entry_t, node);
}

static void *
ngx_http_cache_index_store_shm_tag_node_data(ngx_rbtree_node_t *node) {
    return ngx_rbtree_data(node, ngx_http_cache_index_shm_tag_entry_t, node);
}

static ngx_int_t
ngx_http_cache_index_store_shm_path_node_cmp(ngx_str_t *needle, void *entry) {
    return ngx_http_cache_index_store_shm_path_cmp(needle, entry);
}

static ngx_int_t
ngx_http_cache_index_store_shm_key_node_cmp(ngx_str_t *needle, void *entry) {
    return ngx_http_cache_index_store_shm_key_cmp(needle, entry);
}

static ngx_int_t
ngx_http_cache_index_store_shm_tag_node_cmp(ngx_str_t *needle, void *entry) {
    return ngx_http_cache_index_store_shm_tag_cmp(needle, entry);
}

static void
ngx_http_cache_index_store_shm_path_insert(ngx_rbtree_node_t *temp,
        ngx_rbtree_node_t *node, ngx_rbtree_node_t *sentinel) {
    ngx_http_cache_index_store_shm_insert_generic(
        temp, node, sentinel,
        ngx_http_cache_index_store_shm_path_node_string,
        ngx_http_cache_index_store_shm_path_node_data,
        ngx_http_cache_index_store_shm_path_node_cmp);
}

static void
ngx_http_cache_index_store_shm_key_insert(ngx_rbtree_node_t *temp,
        ngx_rbtree_node_t *node, ngx_rbtree_node_t *sentinel) {
    ngx_http_cache_index_store_shm_insert_generic(
        temp, node, sentinel,
        ngx_http_cache_index_store_shm_key_node_string,
        ngx_http_cache_index_store_shm_key_node_data,
        ngx_http_cache_index_store_shm_key_node_cmp);
}

static void
ngx_http_cache_index_store_shm_tag_insert(ngx_rbtree_node_t *temp,
        ngx_rbtree_node_t *node, ngx_rbtree_node_t *sentinel) {
    ngx_http_cache_index_store_shm_insert_generic(
        temp, node, sentinel,
        ngx_http_cache_index_store_shm_tag_node_string,
        ngx_http_cache_index_store_shm_tag_node_data,
        ngx_http_cache_index_store_shm_tag_node_cmp);
}

static ngx_http_cache_index_shm_zone_t *
ngx_http_cache_index_store_shm_lookup_zone(ngx_http_cache_index_store_shctx_t *sh,
        ngx_str_t *zone_name) {
    ngx_queue_t                     *q;
    ngx_http_cache_index_shm_zone_t *zone;

    for (q = ngx_queue_head(&sh->zones);
            q != ngx_queue_sentinel(&sh->zones);
            q = ngx_queue_next(q)) {
        zone = ngx_queue_data(q, ngx_http_cache_index_shm_zone_t, queue);
        if (zone->name_len == zone_name->len
                && ngx_strncmp(zone->name, zone_name->data, zone_name->len) == 0) {
            return zone;
        }
    }

    return NULL;
}

static void *
ngx_http_cache_index_store_shm_alloc_locked(ngx_http_cache_index_store_ctx_t *ctx,
        size_t size) {
    void *p;

    p = ngx_slab_alloc_locked(ctx->shpool, size);
    if (p == NULL && ctx->sh != NULL) {
        ctx->sh->alloc_failures++;
    }

    return p;
}

static ngx_http_cache_index_shm_zone_t *
ngx_http_cache_index_store_shm_get_zone_locked(ngx_http_cache_index_store_ctx_t *ctx,
        ngx_str_t *zone_name,
        ngx_flag_t create) {
    ngx_http_cache_index_shm_zone_t *zone;
    size_t                           size;

    zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
    if (zone != NULL || !create) {
        return zone;
    }

    size = sizeof(ngx_http_cache_index_shm_zone_t) + zone_name->len;
    zone = ngx_http_cache_index_store_shm_alloc_locked(ctx, size);
    if (zone == NULL) {
        return NULL;
    }

    ngx_memzero(zone, sizeof(ngx_http_cache_index_shm_zone_t));
    zone->name_len = zone_name->len;
    ngx_memcpy(zone->name, zone_name->data, zone_name->len);
    zone->name[zone_name->len] = '\0';
    ngx_queue_init(&zone->files);
    ngx_rbtree_init(&zone->path_index, &zone->path_sentinel,
                    ngx_http_cache_index_store_shm_path_insert);
    ngx_rbtree_init(&zone->key_index, &zone->key_sentinel,
                    ngx_http_cache_index_store_shm_key_insert);
    ngx_rbtree_init(&zone->tag_index, &zone->tag_sentinel,
                    ngx_http_cache_index_store_shm_tag_insert);
    ngx_queue_insert_tail(&ctx->sh->zones, &zone->queue);

    return zone;
}

static void *
ngx_http_cache_index_store_shm_lookup_generic(ngx_rbtree_t *tree,
        uint32_t hash, ngx_str_t *needle,
        ngx_http_cache_index_store_shm_node_data_pt node_data,
        ngx_http_cache_index_store_shm_node_cmp_pt node_cmp) {
    ngx_rbtree_node_t  *node, *sentinel;
    ngx_int_t           rc;

    node = tree->root;
    sentinel = tree->sentinel;

    while (node != sentinel) {
        if (hash < node->key) {
            node = node->left;
            continue;
        }

        if (hash > node->key) {
            node = node->right;
            continue;
        }

        rc = node_cmp(needle, node_data(node));
        if (rc == 0) {
            return node_data(node);
        }

        node = rc < 0 ? node->left : node->right;
    }

    return NULL;
}

static ngx_http_cache_index_shm_key_entry_t *
ngx_http_cache_index_store_shm_lookup_key_entry(
    ngx_http_cache_index_shm_zone_t *zone, ngx_str_t *key) {
    return ngx_http_cache_index_store_shm_lookup_generic(
               &zone->key_index, 0, key,
               ngx_http_cache_index_store_shm_key_node_data,
               ngx_http_cache_index_store_shm_key_node_cmp);
}

static ngx_http_cache_index_shm_key_entry_t *
ngx_http_cache_index_store_shm_get_key_entry_locked(
    ngx_http_cache_index_store_ctx_t *ctx,
    ngx_http_cache_index_shm_zone_t *zone, ngx_str_t *key,
    ngx_flag_t create) {
    ngx_http_cache_index_shm_key_entry_t *entry;
    size_t                                size;

    entry = ngx_http_cache_index_store_shm_lookup_key_entry(zone, key);
    if (entry != NULL || !create) {
        return entry;
    }

    size = sizeof(ngx_http_cache_index_shm_key_entry_t) + key->len;
    entry = ngx_http_cache_index_store_shm_alloc_locked(ctx, size);
    if (entry == NULL) {
        return NULL;
    }

    ngx_memzero(entry, sizeof(ngx_http_cache_index_shm_key_entry_t));
    ngx_queue_init(&entry->files);
    entry->key_len = key->len;
    ngx_memcpy(entry->key, key->data, key->len);
    entry->key[key->len] = '\0';
    entry->node.key = 0;
    ngx_rbtree_insert(&zone->key_index, &entry->node);

    return entry;
}

static ngx_http_cache_index_shm_tag_entry_t *
ngx_http_cache_index_store_shm_lookup_tag_entry(
    ngx_http_cache_index_shm_zone_t *zone, ngx_str_t *tag) {
    uint32_t                             hash;

    hash = ngx_crc32_short(tag->data, tag->len);

    return ngx_http_cache_index_store_shm_lookup_generic(
               &zone->tag_index, hash, tag,
               ngx_http_cache_index_store_shm_tag_node_data,
               ngx_http_cache_index_store_shm_tag_node_cmp);
}

static ngx_http_cache_index_shm_tag_entry_t *
ngx_http_cache_index_store_shm_get_tag_entry_locked(
    ngx_http_cache_index_store_ctx_t *ctx,
    ngx_http_cache_index_shm_zone_t *zone, ngx_str_t *tag,
    ngx_flag_t create) {
    ngx_http_cache_index_shm_tag_entry_t *entry;
    size_t                                size;

    entry = ngx_http_cache_index_store_shm_lookup_tag_entry(zone, tag);
    if (entry != NULL || !create) {
        return entry;
    }

    size = sizeof(ngx_http_cache_index_shm_tag_entry_t) + tag->len;
    entry = ngx_http_cache_index_store_shm_alloc_locked(ctx, size);
    if (entry == NULL) {
        return NULL;
    }

    ngx_memzero(entry, sizeof(ngx_http_cache_index_shm_tag_entry_t));
    ngx_queue_init(&entry->files);
    entry->tag_len = tag->len;
    ngx_memcpy(entry->tag, tag->data, tag->len);
    entry->tag[tag->len] = '\0';
    entry->node.key = ngx_crc32_short(tag->data, tag->len);
    ngx_rbtree_insert(&zone->tag_index, &entry->node);

    return entry;
}

static ngx_http_cache_index_shm_file_t *
ngx_http_cache_index_store_shm_lookup_file(ngx_http_cache_index_shm_zone_t *zone,
        ngx_str_t *path) {
    return ngx_http_cache_index_store_shm_lookup_generic(
               &zone->path_index,
               ngx_http_cache_index_store_shm_path_hash(path), path,
               ngx_http_cache_index_store_shm_path_node_data,
               ngx_http_cache_index_store_shm_path_node_cmp);
}

static ngx_int_t
ngx_http_cache_index_store_shm_remove_file_locked(ngx_http_cache_index_store_ctx_t *ctx,
        ngx_http_cache_index_shm_zone_t *zone,
        ngx_http_cache_index_shm_file_t *file) {
    ngx_queue_t                        *q;
    ngx_queue_t                        *next;
    ngx_http_cache_index_shm_tag_member_t *member;

    if (file->key_entry != NULL) {
        ngx_queue_remove(&file->key_queue);
        ngx_http_cache_index_store_shm_free_empty_key_entry_locked(
            ctx, zone, file->key_entry);
        file->key_entry = NULL;
    }

    for (q = ngx_queue_head(&file->tag_members);
            q != ngx_queue_sentinel(&file->tag_members);
            q = next) {
        next = ngx_queue_next(q);
        member = ngx_queue_data(q, ngx_http_cache_index_shm_tag_member_t,
                                file_queue);
        ngx_queue_remove(&member->tag_queue);
        ngx_queue_remove(&member->file_queue);
        ngx_http_cache_index_store_shm_free_empty_tag_entry_locked(
            ctx, zone, member->tag_entry);
        ngx_slab_free_locked(ctx->shpool, member);
    }

    ngx_rbtree_delete(&zone->path_index, &file->path_node);
    ngx_queue_remove(&file->queue);
    ngx_slab_free_locked(ctx->shpool, file);
    zone->entries--;

    return NGX_OK;
}

static u_char *
ngx_http_cache_index_store_shm_file_path(ngx_http_cache_index_shm_file_t *file) {
    return file->data;
}

static u_char *
ngx_http_cache_index_store_shm_file_key(ngx_http_cache_index_shm_file_t *file) {
    return file->data + file->path_len + 1;
}

static void
ngx_http_cache_index_store_shm_touch_zone_locked(
    ngx_http_cache_index_shm_zone_t *zone) {
    zone->last_updated_at = ngx_time();
}

static uint32_t
ngx_http_cache_index_store_shm_path_hash(ngx_str_t *path) {
    return ngx_crc32_long(path->data, path->len);
}

static ngx_int_t
ngx_http_cache_index_store_shm_path_cmp(ngx_str_t *path,
                                        ngx_http_cache_index_shm_file_t *file) {
    return ngx_memn2cmp(path->data,
                        ngx_http_cache_index_store_shm_file_path(file),
                        path->len, file->path_len);
}

/* Case-insensitive order, as wildcard matching needs, with case as tie-break. */
static ngx_int_t
ngx_http_cache_index_store_shm_key_cmp(ngx_str_t *key,
                                       ngx_http_cache_index_shm_key_entry_t *entry) {
    ngx_int_t  rc;

    rc = ngx_strncasecmp(key->data, entry->key,
                         ngx_min(key->len, entry->key_len));
    if (rc != 0) {
        return rc;
    }

    /* Length before case, or the order would not be transitive. */
    if (key->len != entry->key_len) {
        return key->len < entry->key_len ? -1 : 1;
    }

    return ngx_memcmp(key->data, entry->key, key->len);
}

static ngx_int_t
ngx_http_cache_index_store_shm_tag_cmp(ngx_str_t *tag,
                                       ngx_http_cache_index_shm_tag_entry_t *entry) {
    return ngx_memn2cmp(tag->data, entry->tag, tag->len, entry->tag_len);
}

static ngx_int_t
ngx_http_cache_index_store_shm_link_exact_key_locked(
    ngx_http_cache_index_store_ctx_t *ctx,
    ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_file_t *file) {
    ngx_http_cache_index_shm_key_entry_t *entry;
    ngx_str_t                             key;

    if (file->key_len == 0) {
        return NGX_OK;
    }

    key.data = ngx_http_cache_index_store_shm_file_key(file);
    key.len = file->key_len;
    entry = ngx_http_cache_index_store_shm_get_key_entry_locked(ctx, zone, &key,
            1);
    if (entry == NULL) {
        return NGX_ERROR;
    }

    file->key_entry = entry;
    ngx_queue_insert_tail(&entry->files, &file->key_queue);

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_index_store_shm_link_tags_locked(
    ngx_http_cache_index_store_ctx_t *ctx,
    ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_file_t *file, ngx_array_t *tags) {
    ngx_http_cache_index_shm_tag_entry_t  *entry;
    ngx_http_cache_index_shm_tag_member_t *member;
    ngx_str_t                             *tag;
    ngx_uint_t                             i;

    if (tags == NULL || tags->nelts == 0) {
        return NGX_OK;
    }

    tag = tags->elts;
    for (i = 0; i < tags->nelts; i++) {
        entry = ngx_http_cache_index_store_shm_get_tag_entry_locked(ctx, zone,
                &tag[i], 1);
        if (entry == NULL) {
            return NGX_ERROR;
        }

        member = ngx_http_cache_index_store_shm_alloc_locked(ctx,
                 sizeof(ngx_http_cache_index_shm_tag_member_t));
        if (member == NULL) {
            return NGX_ERROR;
        }

        ngx_memzero(member, sizeof(ngx_http_cache_index_shm_tag_member_t));
        member->tag_entry = entry;
        member->file = file;
        ngx_queue_insert_tail(&entry->files, &member->tag_queue);
        ngx_queue_insert_tail(&file->tag_members, &member->file_queue);
    }

    return NGX_OK;
}

static void
ngx_http_cache_index_store_shm_free_empty_key_entry_locked(
    ngx_http_cache_index_store_ctx_t *ctx,
    ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_key_entry_t *entry) {
    if (!ngx_queue_empty(&entry->files)) {
        return;
    }

    ngx_rbtree_delete(&zone->key_index, &entry->node);
    ngx_slab_free_locked(ctx->shpool, entry);
}

static void
ngx_http_cache_index_store_shm_free_empty_tag_entry_locked(
    ngx_http_cache_index_store_ctx_t *ctx,
    ngx_http_cache_index_shm_zone_t *zone,
    ngx_http_cache_index_shm_tag_entry_t *entry) {
    if (!ngx_queue_empty(&entry->files)) {
        return;
    }

    ngx_rbtree_delete(&zone->tag_index, &entry->node);
    ngx_slab_free_locked(ctx->shpool, entry);
}

/* Add the tags of an entry that are not in the list yet. */
static ngx_int_t
ngx_http_cache_index_store_shm_copy_tags(ngx_http_cache_index_shm_file_t *file,
        ngx_array_t *tags) {
    ngx_queue_t                            *q;
    ngx_http_cache_index_shm_tag_member_t  *member;
    ngx_http_cache_index_shm_tag_entry_t   *entry;

    for (q = ngx_queue_head(&file->tag_members);
            q != ngx_queue_sentinel(&file->tag_members);
            q = ngx_queue_next(q)) {
        member = ngx_queue_data(q, ngx_http_cache_index_shm_tag_member_t,
                                file_queue);
        entry = member->tag_entry;

        if (ngx_http_cache_index_push_unique(tags->pool, tags, entry->tag,
                                             entry->tag_len) != NGX_OK) {
            return NGX_ERROR;
        }
    }

    return NGX_OK;
}

static void
ngx_http_cache_index_store_shm_set_incomplete(
    ngx_http_cache_index_shm_zone_t *zone, ngx_log_t *log) {
    if (!zone->incomplete) {
        ngx_log_error(NGX_LOG_ERR, log, 0,
                      "cache_tag index zone is full, purges for this cache "
                      "zone read the cache files; raise "
                      "cache_pilot_index_zone_size");
    }

    zone->incomplete = 1;
}

static ngx_int_t
ngx_http_cache_index_store_shm_upsert_file_meta(ngx_http_cache_index_store_t *store,
        ngx_str_t *zone_name, ngx_str_t *path, ngx_str_t *cache_key_text,
        time_t mtime, off_t size, ngx_array_t *tags, ngx_uint_t mode, ngx_uint_t *seq,
        ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;
    ngx_http_cache_index_shm_file_t   *file;
    ngx_str_t                         *tag;
    ngx_uint_t                         i;
    size_t                             alloc_size, tag_bytes, copied;
    u_char                            *p;
    ngx_flag_t                         pending, live, merge;
    ngx_uint_t                         old_seq;

    ctx = store->ctx;
    ngx_shmtx_lock(&ctx->shpool->mutex);

    zone = ngx_http_cache_index_store_shm_get_zone_locked(ctx, zone_name, 1);
    if (zone == NULL) {
        ngx_shmtx_unlock(&ctx->shpool->mutex);
        return NGX_ERROR;
    }

    pending = mode == NGX_HTTP_CACHE_INDEX_PENDING;
    live = mode != NGX_HTTP_CACHE_INDEX_SCAN;
    old_seq = 0;

    file = ngx_http_cache_index_store_shm_lookup_file(zone, path);
    if (file != NULL) {
        /* The scan may have read the file before a request replaced it. */
        if (mode == NGX_HTTP_CACHE_INDEX_SCAN && file->live && !file->pending) {
            ngx_shmtx_unlock(&ctx->shpool->mutex);
            return NGX_OK;
        }

        /*
         * Keep the old tags as well while it is unknown which response the
         * file holds: a request is still storing it, or another one has
         * written the entry since this one announced itself.
         */
        merge = pending
                || (mode == NGX_HTTP_CACHE_INDEX_SCAN && file->pending)
                || (mode == NGX_HTTP_CACHE_INDEX_STORED && seq != NULL
                    && *seq != 0 && file->seq != *seq);

        if (mode == NGX_HTTP_CACHE_INDEX_SCAN) {
            pending = file->pending;
            live = file->live;
        }

        old_seq = file->seq;

        if (merge && tags != NULL
                && ngx_http_cache_index_store_shm_copy_tags(file, tags)
                != NGX_OK) {
            ngx_shmtx_unlock(&ctx->shpool->mutex);
            return NGX_ERROR;
        }

        ngx_http_cache_index_store_shm_remove_file_locked(ctx, zone, file);
    }

    tag_bytes = 0;
    if (tags != NULL && tags->nelts > 0) {
        tag = tags->elts;
        for (i = 0; i < tags->nelts; i++) {
            tag_bytes += tag[i].len + 1;
        }
    }

    alloc_size = sizeof(ngx_http_cache_index_shm_file_t)
                 + path->len + 1
                 + cache_key_text->len + 1
                 + tag_bytes;

    file = ngx_http_cache_index_store_shm_alloc_locked(ctx, alloc_size);
    if (file == NULL) {
        ngx_http_cache_index_store_shm_set_incomplete(zone, log);
        ngx_shmtx_unlock(&ctx->shpool->mutex);
        return NGX_ERROR;
    }

    ngx_memzero(file, sizeof(ngx_http_cache_index_shm_file_t));
    file->live = live;
    file->pending = pending;
    file->seq = mode == NGX_HTTP_CACHE_INDEX_SCAN ? old_seq : ++ctx->sh->seq;
    if (mode == NGX_HTTP_CACHE_INDEX_PENDING && seq != NULL) {
        *seq = file->seq;
    }
    file->mtime = mtime;
    file->size = size;
    file->path_len = path->len;
    file->key_len = cache_key_text->len;
    file->tag_count = tags != NULL ? tags->nelts : 0;
    file->path_node.key = ngx_http_cache_index_store_shm_path_hash(path);
    ngx_queue_init(&file->tag_members);

    p = file->data;
    p = ngx_cpymem(p, path->data, path->len);
    *p++ = '\0';
    p = ngx_cpymem(p, cache_key_text->data, cache_key_text->len);
    *p++ = '\0';

    if (tags != NULL && tags->nelts > 0) {
        tag = tags->elts;
        copied = 0;
        for (i = 0; i < tags->nelts; i++) {
            p = ngx_cpymem(p, tag[i].data, tag[i].len);
            *p++ = '\0';
            copied += tag[i].len + 1;
        }

        (void) copied;
    }

    ngx_rbtree_insert(&zone->path_index, &file->path_node);
    ngx_queue_insert_tail(&zone->files, &file->queue);
    zone->entries++;

    if (ngx_http_cache_index_store_shm_link_exact_key_locked(ctx, zone, file)
            != NGX_OK) {
        ngx_http_cache_index_store_shm_remove_file_locked(ctx, zone, file);
        ngx_http_cache_index_store_shm_set_incomplete(zone, log);
        ngx_shmtx_unlock(&ctx->shpool->mutex);
        return NGX_ERROR;
    }

    if (ngx_http_cache_index_store_shm_link_tags_locked(ctx, zone, file, tags)
            != NGX_OK) {
        ngx_http_cache_index_store_shm_remove_file_locked(ctx, zone, file);
        ngx_http_cache_index_store_shm_set_incomplete(zone, log);
        ngx_shmtx_unlock(&ctx->shpool->mutex);
        return NGX_ERROR;
    }

    ngx_http_cache_index_store_shm_touch_zone_locked(zone);

    ngx_shmtx_unlock(&ctx->shpool->mutex);

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_index_store_shm_push_path(ngx_pool_t *pool, ngx_array_t *paths,
        ngx_http_cache_index_shm_file_t *file) {
    ngx_str_t  *path;

    path = ngx_array_push(paths);
    if (path == NULL) {
        return NGX_ERROR;
    }

    path->len = file->path_len;
    path->data = ngx_pnalloc(pool, path->len + 1);
    if (path->data == NULL) {
        return NGX_ERROR;
    }

    ngx_memcpy(path->data, ngx_http_cache_index_store_shm_file_path(file),
               path->len);
    path->data[path->len] = '\0';

    return NGX_OK;
}

/*
 * Drop entries whose cache file has gone, a batch per call.  The entries are
 * rotated to the back of the queue, which is the position of the sweep.  The
 * files are checked without the lock, so a slow disk does not stall other
 * workers, and a missing one is checked again under it: a request indexes a
 * file after renaming it into place.
 */
void
ngx_http_cache_index_store_sweep(ngx_http_cache_index_store_t *store,
                                 ngx_str_t *zone_name, ngx_uint_t batch) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;
    ngx_http_cache_index_shm_file_t   *file;
    ngx_pool_t                        *pool;
    ngx_array_t                       *paths;
    ngx_queue_t                       *q;
    ngx_str_t                         *path;
    struct stat                        sb;
    ngx_uint_t                         i, limit;

    pool = ngx_create_pool(4096, ngx_cycle->log);
    if (pool == NULL) {
        return;
    }

    paths = ngx_array_create(pool, batch, sizeof(ngx_str_t));
    if (paths == NULL) {
        ngx_destroy_pool(pool);
        return;
    }

    ctx = store->ctx;
    ngx_shmtx_lock(&ctx->shpool->mutex);

    zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
    if (zone != NULL) {
        /* A full pass takes ten minutes at most, within reason. */
        limit = ngx_max(batch, zone->entries / 600);
        limit = ngx_min(limit, ngx_min(20 * batch, zone->entries));

        for (i = 0; i < limit; i++) {
            q = ngx_queue_head(&zone->files);
            ngx_queue_remove(q);
            ngx_queue_insert_tail(&zone->files, q);

            file = ngx_queue_data(q, ngx_http_cache_index_shm_file_t, queue);

            /* A download that has not arrived after an hour never will. */
            if (file->pending && ngx_time() - file->mtime < 3600) {
                continue;
            }

            if (ngx_http_cache_index_store_shm_push_path(pool, paths, file)
                    != NGX_OK) {
                break;
            }
        }
    }

    ngx_shmtx_unlock(&ctx->shpool->mutex);

    path = paths->elts;
    for (i = 0; i < paths->nelts; i++) {
        if (stat((const char *) path[i].data, &sb) != -1
                || ngx_errno != NGX_ENOENT) {
            continue;
        }

        ngx_shmtx_lock(&ctx->shpool->mutex);

        zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
        file = zone == NULL ? NULL
               : ngx_http_cache_index_store_shm_lookup_file(zone, &path[i]);

        if (file != NULL
                && stat((const char *) path[i].data, &sb) == -1
                && ngx_errno == NGX_ENOENT) {
            ngx_http_cache_index_store_shm_remove_file_locked(ctx, zone, file);
        }

        ngx_shmtx_unlock(&ctx->shpool->mutex);
    }

    ngx_destroy_pool(pool);
}

static ngx_int_t
ngx_http_cache_index_store_shm_delete_file(ngx_http_cache_index_store_t *store,
        ngx_str_t *zone_name, ngx_str_t *path,
        ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;
    ngx_http_cache_index_shm_file_t   *file;

    (void) log;

    ctx = store->ctx;
    ngx_shmtx_lock(&ctx->shpool->mutex);

    zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
    if (zone != NULL) {
        file = ngx_http_cache_index_store_shm_lookup_file(zone, path);
        if (file != NULL && !file->pending) {
            ngx_http_cache_index_store_shm_remove_file_locked(ctx, zone, file);
            ngx_http_cache_index_store_shm_touch_zone_locked(zone);
        }
    }

    ngx_shmtx_unlock(&ctx->shpool->mutex);

    return NGX_OK;
}


static int ngx_libc_cdecl
ngx_http_cache_index_store_path_order(const void *one, const void *two) {
    const ngx_str_t  *a = one;
    const ngx_str_t  *b = two;

    return (int) ngx_memn2cmp(a->data, b->data, a->len, b->len);
}

/* A file carrying several of the requested tags must be listed once. */
static void
ngx_http_cache_index_store_unique_paths(ngx_array_t *paths) {
    ngx_str_t   *path;
    ngx_uint_t   i, n;

    if (paths->nelts < 2) {
        return;
    }

    path = paths->elts;
    ngx_qsort(path, paths->nelts, sizeof(ngx_str_t),
              ngx_http_cache_index_store_path_order);

    for (i = 1, n = 1; i < paths->nelts; i++) {
        if (ngx_http_cache_index_store_path_order(&path[i], &path[n - 1]) != 0) {
            path[n++] = path[i];
        }
    }

    paths->nelts = n;
}

static ngx_int_t
ngx_http_cache_index_store_shm_collect_paths_by_tags(ngx_http_cache_index_store_t *store,
        ngx_pool_t *pool, ngx_str_t *zone_name, ngx_array_t *tags,
        ngx_array_t **paths, ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;
    ngx_http_cache_index_shm_tag_entry_t *entry;
    ngx_http_cache_index_shm_tag_member_t *member;
    ngx_str_t                         *tag;
    ngx_queue_t                       *q;
    ngx_uint_t                         i;
    ngx_array_t                       *result;

    (void) log;

    result = ngx_array_create(pool, 4, sizeof(ngx_str_t));
    if (result == NULL) {
        return NGX_ERROR;
    }

    *paths = result;
    ctx = store->ctx;

    ngx_shmtx_lock(&ctx->shpool->mutex);
    zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
    if (zone != NULL && tags != NULL && tags->nelts > 0) {
        tag = tags->elts;
        for (i = 0; i < tags->nelts; i++) {
            entry = ngx_http_cache_index_store_shm_lookup_tag_entry(zone, &tag[i]);
            if (entry == NULL) {
                continue;
            }

            for (q = ngx_queue_head(&entry->files);
                    q != ngx_queue_sentinel(&entry->files);
                    q = ngx_queue_next(q)) {
                member = ngx_queue_data(q, ngx_http_cache_index_shm_tag_member_t,
                                        tag_queue);
                if (ngx_http_cache_index_store_shm_push_path(pool, result,
                        member->file) != NGX_OK) {
                    ngx_shmtx_unlock(&ctx->shpool->mutex);
                    return NGX_ERROR;
                }
            }
        }
    }
    ngx_shmtx_unlock(&ctx->shpool->mutex);

    /* Sorted outside the lock. */
    ngx_http_cache_index_store_unique_paths(result);

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_index_store_shm_collect_paths_by_exact_key(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool,
    ngx_str_t *zone_name, ngx_str_t *key_text, ngx_array_t **paths,
    ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;
    ngx_http_cache_index_shm_key_entry_t *entry;
    ngx_http_cache_index_shm_file_t   *file;
    ngx_queue_t                       *q;
    ngx_array_t                       *result;

    (void) log;

    result = ngx_array_create(pool, 4, sizeof(ngx_str_t));
    if (result == NULL) {
        return NGX_ERROR;
    }

    *paths = result;
    ctx = store->ctx;

    ngx_shmtx_lock(&ctx->shpool->mutex);
    zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
    if (zone != NULL) {
        entry = ngx_http_cache_index_store_shm_lookup_key_entry(zone, key_text);
        if (entry != NULL) {
            for (q = ngx_queue_head(&entry->files);
                    q != ngx_queue_sentinel(&entry->files);
                    q = ngx_queue_next(q)) {
                file = ngx_queue_data(q, ngx_http_cache_index_shm_file_t,
                                      key_queue);

                if (ngx_http_cache_index_store_shm_push_path(pool, result,
                        file) != NGX_OK) {
                    ngx_shmtx_unlock(&ctx->shpool->mutex);
                    return NGX_ERROR;
                }
            }
        }
    }
    ngx_shmtx_unlock(&ctx->shpool->mutex);

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_index_store_shm_collect_paths_by_key_prefix(
    ngx_http_cache_index_store_t *store, ngx_pool_t *pool,
    ngx_str_t *zone_name, ngx_str_t *prefix, ngx_array_t **paths,
    ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;
    ngx_http_cache_index_shm_file_t   *file;
    ngx_http_cache_index_shm_key_entry_t *entry;
    ngx_rbtree_node_t                 *node, *cur;
    ngx_queue_t                       *q;
    ngx_array_t                       *result;

    (void) log;

    result = ngx_array_create(pool, 4, sizeof(ngx_str_t));
    if (result == NULL) {
        return NGX_ERROR;
    }

    *paths = result;
    ctx = store->ctx;

    ngx_shmtx_lock(&ctx->shpool->mutex);
    zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
    node = NULL;

    if (zone != NULL) {
        /* Find the first key not below the prefix. */
        cur = zone->key_index.root;
        while (cur != zone->key_index.sentinel) {
            entry = ngx_rbtree_data(cur, ngx_http_cache_index_shm_key_entry_t,
                                    node);
            if (ngx_strncasecmp(entry->key, prefix->data,
                                ngx_min(entry->key_len, prefix->len)) < 0
                    || (entry->key_len < prefix->len
                        && ngx_strncasecmp(entry->key, prefix->data,
                                           entry->key_len) == 0)) {
                cur = cur->right;
            } else {
                node = cur;
                cur = cur->left;
            }
        }
    }

    for (/* void */ ; node != NULL;
                    node = ngx_rbtree_next(&zone->key_index, node)) {
        entry = ngx_rbtree_data(node, ngx_http_cache_index_shm_key_entry_t,
                                node);
        if (entry->key_len < prefix->len
                || ngx_strncasecmp(entry->key, prefix->data, prefix->len) != 0) {
            break;
        }

        for (q = ngx_queue_head(&entry->files);
                q != ngx_queue_sentinel(&entry->files);
                q = ngx_queue_next(q)) {
            file = ngx_queue_data(q, ngx_http_cache_index_shm_file_t,
                                  key_queue);

            if (ngx_http_cache_index_store_shm_push_path(pool, result, file)
                    != NGX_OK) {
                ngx_shmtx_unlock(&ctx->shpool->mutex);
                return NGX_ERROR;
            }
        }
    }
    ngx_shmtx_unlock(&ctx->shpool->mutex);

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_index_store_shm_get_zone_state(ngx_http_cache_index_store_t *store,
        ngx_str_t *zone_name, ngx_http_cache_index_zone_state_t *state,
        ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;

    (void) log;

    state->bootstrap_complete = 0;
    state->last_bootstrap_at = 0;
    state->last_updated_at = 0;
    state->incomplete = 0;

    ctx = store->ctx;
    ngx_shmtx_lock(&ctx->shpool->mutex);
    zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
    if (zone != NULL) {
        state->incomplete = zone->incomplete;

        if (!zone->incomplete) {
            state->bootstrap_complete = zone->bootstrap_complete;
            state->last_bootstrap_at = zone->last_bootstrap_at;
            state->last_updated_at = zone->last_updated_at;
        }
    }
    ngx_shmtx_unlock(&ctx->shpool->mutex);

    ngx_http_cache_index_store_normalize_zone_state(state, zone_name, log,
            "read");

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_index_store_shm_get_stats(ngx_http_cache_index_store_t *store,
        ngx_str_t *zone_name, ngx_http_cache_index_store_stats_t *stats,
        ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;

    ngx_http_cache_index_shm_zone_t   *zone;

    (void) log;

    if (store == NULL || stats == NULL) {
        return NGX_ERROR;
    }

    ngx_memzero(stats, sizeof(ngx_http_cache_index_store_stats_t));

    ctx = store->ctx;
    ngx_shmtx_lock(&ctx->shpool->mutex);

    if (ctx->sh == NULL) {
        ngx_shmtx_unlock(&ctx->shpool->mutex);
        return NGX_OK;
    }

    stats->alloc_failures = ctx->sh->alloc_failures;
    stats->free_bytes = ctx->shpool->pfree * ngx_pagesize;

    zone = ngx_http_cache_index_store_shm_lookup_zone(ctx->sh, zone_name);
    if (zone != NULL) {
        stats->entries = zone->entries;
        stats->incomplete = zone->incomplete;
    }

    ngx_shmtx_unlock(&ctx->shpool->mutex);

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_index_store_shm_set_zone_state(ngx_http_cache_index_store_t *store,
        ngx_str_t *zone_name, ngx_http_cache_index_zone_state_t *state,
        ngx_log_t *log) {
    ngx_http_cache_index_store_ctx_t  *ctx;
    ngx_http_cache_index_shm_zone_t   *zone;

    (void) log;

    ngx_http_cache_index_store_normalize_zone_state(state, zone_name, log,
            "write");

    ctx = store->ctx;
    ngx_shmtx_lock(&ctx->shpool->mutex);

    zone = ngx_http_cache_index_store_shm_get_zone_locked(ctx, zone_name, 1);
    if (zone == NULL) {
        ngx_shmtx_unlock(&ctx->shpool->mutex);
        return NGX_ERROR;
    }

    zone->bootstrap_complete = state->bootstrap_complete;
    zone->last_bootstrap_at = state->last_bootstrap_at;
    zone->last_updated_at = state->last_updated_at;

    ngx_shmtx_unlock(&ctx->shpool->mutex);

    return NGX_OK;
}

static void
ngx_http_cache_index_store_normalize_zone_state(
    ngx_http_cache_index_zone_state_t *state, ngx_str_t *zone_name,
    ngx_log_t *log, const char *source) {
    if (state == NULL) {
        return;
    }

    if (!state->bootstrap_complete) {
        if (state->last_bootstrap_at != 0 || state->last_updated_at != 0) {
            if (log != NULL) {
                ngx_log_error(NGX_LOG_WARN, log, 0,
                              "cache_tag: normalized zone state for \"%V\" on %s: "
                              "bootstrap_complete=0 requires zero timestamps",
                              zone_name, source);
            }

            state->last_bootstrap_at = 0;
            state->last_updated_at = 0;
        }

        return;
    }

    if (state->last_bootstrap_at == 0) {
        if (log != NULL) {
            ngx_log_error(NGX_LOG_WARN, log, 0,
                          "cache_tag: normalized zone state for \"%V\" on %s: "
                          "bootstrap_complete=1 requires last_bootstrap_at",
                          zone_name, source);
        }

        state->last_bootstrap_at = state->last_updated_at != 0
                                   ? state->last_updated_at : ngx_time();
    }

    if (state->last_updated_at < state->last_bootstrap_at) {
        if (log != NULL) {
            ngx_log_error(NGX_LOG_WARN, log, 0,
                          "cache_tag: normalized zone state for \"%V\" on %s: "
                          "last_updated_at must be >= last_bootstrap_at",
                          zone_name, source);
        }

        state->last_updated_at = state->last_bootstrap_at;
    }
}

ngx_int_t
ngx_http_cache_index_extract_tokens(ngx_pool_t *pool, u_char *value, size_t len,
                                    ngx_array_t *tags, ngx_log_t *log) {
    size_t  i, start, end;

    i = 0;
    while (i < len) {
        while (i < len && (value[i] == ' ' || value[i] == '\t'
                           || value[i] == '\r' || value[i] == '\n'
                           || value[i] == ',')) {
            i++;
        }

        start = i;

        while (i < len && value[i] != ' ' && value[i] != '\t'
                && value[i] != '\r' && value[i] != '\n'
                && value[i] != ',') {
            i++;
        }

        end = i;
        if (end > start) {
            if (tags->nelts >= NGX_HTTP_CACHE_TAG_MAX_TOKENS_PER_SCAN) {
                ngx_log_error(NGX_LOG_WARN, log, 0,
                              "cache tag: too many tags in response header, "
                              "truncating at %d",
                              NGX_HTTP_CACHE_TAG_MAX_TOKENS_PER_SCAN);
                break;
            }

            if (ngx_http_cache_index_push_unique(pool, tags, value + start,
                                                 end - start) != NGX_OK) {
                return NGX_ERROR;
            }
        }
    }

    return NGX_OK;
}

/*
 * Cache-Groups (RFC 9875) is a Structured Field list of strings.  Members that
 * are not strings, and parameters, are ignored.
 */
static ngx_int_t
ngx_http_cache_index_extract_strings(ngx_pool_t *pool, u_char *value,
                                     size_t len, ngx_array_t *tags,
                                     ngx_log_t *log) {
    u_char     *group, *last;
    size_t      i;
    ngx_flag_t  member;

    group = ngx_pnalloc(pool, len + 1);
    if (group == NULL) {
        return NGX_ERROR;
    }

    /* A string only counts where a list member starts. */
    member = 1;

    for (i = 0; i < len; i++) {
        if (value[i] == ',') {
            member = 1;
            continue;
        }

        if (value[i] == ' ' || value[i] == '\t') {
            continue;
        }

        if (value[i] != '"') {
            member = 0;
            continue;
        }

        last = group;
        for (i++; i < len && value[i] != '"'; i++) {
            if (value[i] == '\\' && i + 1 < len) {
                i++;
            }
            *last++ = value[i];
        }

        if (i >= len) {
            break;      /* unterminated */
        }

        if (!member) {
            continue;   /* the value of a parameter */
        }

        member = 0;

        if (tags->nelts >= NGX_HTTP_CACHE_TAG_MAX_TOKENS_PER_SCAN) {
            ngx_log_error(NGX_LOG_WARN, log, 0,
                          "cache tag: too many groups in header, "
                          "truncating at %d",
                          NGX_HTTP_CACHE_TAG_MAX_TOKENS_PER_SCAN);
            break;
        }

        if (ngx_http_cache_index_push_unique(pool, tags, group, last - group)
                != NGX_OK) {
            return NGX_ERROR;
        }
    }

    return NGX_OK;
}

ngx_int_t
ngx_http_cache_index_extract_header(ngx_pool_t *pool, ngx_str_t *name,
                                    u_char *value, size_t len,
                                    ngx_array_t *tags, ngx_log_t *log) {
    if (name->len == sizeof("Cache-Groups") - 1
            && ngx_strncasecmp(name->data, (u_char *) "Cache-Groups",
                               name->len) == 0) {
        return ngx_http_cache_index_extract_strings(pool, value, len, tags,
                log);
    }

    return ngx_http_cache_index_extract_tokens(pool, value, len, tags, log);
}

static ngx_int_t
ngx_http_cache_index_push_unique(ngx_pool_t *pool, ngx_array_t *tags,
                                 u_char *data, size_t len) {
    ngx_str_t   *tag;
    ngx_uint_t   i;

    if (len == 0) {
        return NGX_OK;
    }

    tag = tags->elts;
    for (i = 0; i < tags->nelts; i++) {
        if (tag[i].len == len
                && ngx_strncmp(tag[i].data, data, len) == 0) {
            return NGX_OK;
        }
    }

    tag = ngx_array_push(tags);
    if (tag == NULL) {
        return NGX_ERROR;
    }

    tag->data = ngx_pnalloc(pool, len);
    if (tag->data == NULL) {
        return NGX_ERROR;
    }

    ngx_memcpy(tag->data, data, len);
    tag->len = len;

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_index_path_known(ngx_str_t *path) {
    u_char  *p;

    p = path->data + path->len;
    while (p > path->data && p[-1] != '/') {
        p--;
    }

    return (size_t)(path->data + path->len - p) == 2 * NGX_HTTP_CACHE_KEY_LEN;
}

static ngx_int_t
ngx_http_cache_index_parse_file(ngx_pool_t *pool, int dirfd,
                                const char *name, ngx_str_t *path,
                                ngx_array_t *headers, ngx_array_t **tags,
                                ngx_str_t *cache_key_text,
                                time_t *mtime, off_t *size, ngx_log_t *log) {
    ngx_http_file_cache_header_t  *ch;
    struct stat          fi;
    ngx_file_t           file;
    u_char              *buf;
    ssize_t              n;
    size_t               max_read, i, j, line_end, value_start;
    size_t               key_start, headers_end;
    ngx_array_t         *result;
    ngx_str_t           *header;

    if (!ngx_http_cache_index_path_known(path)) {
        return NGX_DECLINED;
    }

    ngx_memzero(&file, sizeof(ngx_file_t));
    file.name = *path;
    file.log = log;
    file.fd = openat(dirfd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (file.fd == NGX_INVALID_FILE) {
        if (ngx_errno == NGX_ENOENT || ngx_errno == NGX_ELOOP) {
            return NGX_DECLINED;
        }

        ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                      ngx_open_file_n " \"%V\" failed", path);
        return NGX_ABORT;
    }

    if (fstat(file.fd, &fi) == -1 || fi.st_size <= 0) {
        ngx_close_file(file.fd);
        return NGX_DECLINED;
    }

    max_read = (size_t) ngx_min((off_t) 65536, fi.st_size);

    buf = ngx_pnalloc(pool, max_read);
    if (buf == NULL) {
        ngx_close_file(file.fd);
        return NGX_ERROR;
    }

    n = ngx_read_file(&file, buf, max_read, 0);
    ngx_close_file(file.fd);

    if (n == NGX_ERROR || n <= 0) {
        return NGX_DECLINED;
    }

    result = ngx_array_create(pool, 4, sizeof(ngx_str_t));
    if (result == NULL) {
        return NGX_ERROR;
    }

    /*
     * A cache file is a binary header, "\nKEY: <key>\n", the upstream headers
     * and then the body.  The header gives the offsets, so the key is read
     * whole (it can contain newlines) and the body is never scanned.
     */
    ch = (ngx_http_file_cache_header_t *) buf;
    key_start = sizeof(ngx_http_file_cache_header_t) + sizeof("\nKEY: ") - 1;

    if ((size_t) n < sizeof(ngx_http_file_cache_header_t)
            || ch->version != NGX_HTTP_CACHE_VERSION
            || ch->header_start <= key_start
            || ch->header_start > (size_t) n) {
        return NGX_DECLINED;
    }

    cache_key_text->len = ch->header_start - 1 - key_start;
    cache_key_text->data = ngx_pnalloc(pool, cache_key_text->len + 1);
    if (cache_key_text->data == NULL) {
        return NGX_ERROR;
    }
    ngx_memcpy(cache_key_text->data, buf + key_start, cache_key_text->len);
    cache_key_text->data[cache_key_text->len] = '\0';

    headers_end = ngx_min((size_t) ch->body_start, (size_t) n);

    /*
     * A FastCGI cache file holds the response as records.  Join the content of
     * the stdout ones in place, so headers read as they do elsewhere.
     */
    if ((size_t) ch->header_start + 8 <= headers_end
            && buf[ch->header_start] == 1 && buf[ch->header_start + 1] == 6) {
        size_t  from, to, length, padding;

        for (from = to = ch->header_start;
                from + 8 <= headers_end && buf[from] == 1;
                from += length + padding) {
            length = (buf[from + 4] << 8) + buf[from + 5];
            padding = buf[from + 6];

            if (buf[from + 1] == 6) {
                size_t  take = ngx_min(length, headers_end - from - 8);

                ngx_memmove(buf + to, buf + from + 8, take);
                to += take;
            }

            from += 8;
        }

        headers_end = to;
    }

    for (i = ch->header_start; i < headers_end; i++) {
        if (i != ch->header_start && buf[i - 1] != '\n') {
            continue;
        }

        if (headers == NULL) {
            continue;
        }

        header = headers->elts;
        for (j = 0; j < headers->nelts; j++) {
            if (i + header[j].len + 1 >= headers_end) {
                continue;
            }

            if (ngx_strncasecmp(buf + i, header[j].data, header[j].len) != 0
                    || buf[i + header[j].len] != ':') {
                continue;
            }

            value_start = i + header[j].len + 1;
            while (value_start < headers_end
                    && (buf[value_start] == ' ' || buf[value_start] == '\t')) {
                value_start++;
            }

            line_end = value_start;
            while (line_end < headers_end && buf[line_end] != '\n'
                    && buf[line_end] != '\r') {
                line_end++;
            }

            if (ngx_http_cache_index_extract_header(pool, &header[j],
                                                    buf + value_start,
                                                    line_end - value_start,
                                                    result, log) != NGX_OK) {
                return NGX_ERROR;
            }
        }
    }

    *mtime = fi.st_mtime;
    *size = fi.st_size;
    *tags = result;

    return NGX_OK;
}

#endif
