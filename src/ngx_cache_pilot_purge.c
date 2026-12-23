/*
 * Copyright (c) 2009-2014, FRiCKLE <info@frickle.com>
 * Copyright (c) 2009-2014, Piotr Sikora <piotr.sikora@frickle.com>
 * All rights reserved.
 *
 * This project was fully funded by yo.se.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDERS OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/* Purging: single entries, and batched jobs over many files. */

#include "ngx_cache_pilot_internal.h"


static ngx_int_t
ngx_http_cache_pilot_file_cache_purge(void *data, int dirfd, const char *name,
                                      ngx_str_t *path, ngx_log_t *log);
static ngx_int_t
ngx_http_cache_pilot_file_cache_purge_partial(void *data, int dirfd,
        const char *name, ngx_str_t *path, ngx_log_t *log);
static ngx_thread_pool_t *ngx_http_cache_pilot_thread_pool(
    ngx_http_request_t *r);
static void ngx_http_cache_pilot_partial_thread(void *data, ngx_log_t *log);
static void ngx_http_cache_pilot_partial_completion(ngx_event_t *ev);
static ngx_int_t
ngx_http_cache_pilot_partial_match(ngx_http_cache_pilot_partial_ctx_t *data,
                                   int dirfd, const char *name,
                                   ngx_str_t *path, ngx_log_t *log);
static ngx_int_t
ngx_http_cache_pilot_filename_key(ngx_str_t *path, u_char *key);
static ngx_http_file_cache_node_t *
ngx_http_cache_pilot_lookup(ngx_http_file_cache_t *cache, u_char *key);
static ngx_int_t
ngx_http_cache_pilot_soft_path(ngx_http_file_cache_t *cache, int dirfd,
                               const char *name, ngx_str_t *path, ngx_log_t *log);
static void
ngx_http_cache_pilot_mark_node_deleted(ngx_http_file_cache_t *cache,
                                       ngx_http_file_cache_node_t *node);
static ngx_int_t
ngx_http_cache_pilot_delete_cache_file(ngx_http_file_cache_t *cache, int dirfd,
                                       const char *name, ngx_str_t *path, ngx_log_t *log);
static ngx_int_t
ngx_http_cache_pilot_delete_opened_file(ngx_http_file_cache_t *cache,
                                        ngx_http_cache_t *c, ngx_log_t *log);
static ngx_int_t
ngx_http_cache_pilot_by_file(ngx_http_file_cache_t *cache, int dirfd,
                             const char *name, ngx_str_t *path,
                             ngx_flag_t soft, ngx_log_t *log);
static void
ngx_http_cache_pilot_delete_index_path(
    ngx_http_cache_pilot_index_purge_ctx_t *ctx, ngx_str_t *path);
static ngx_int_t
ngx_http_cache_pilot_by_indexed_path(ngx_http_cache_pilot_index_purge_ctx_t *ctx,
                                     ngx_str_t *path, ngx_flag_t soft);
static ngx_flag_t
ngx_http_cache_pilot_index_complete(
    ngx_http_cache_pilot_index_purge_ctx_t *ctx);
static ngx_int_t
ngx_http_cache_pilot_cache_key_text(ngx_pool_t *pool, ngx_http_cache_t *c,
                                    ngx_str_t *key_text);
static ngx_int_t
ngx_http_cache_pilot_key_index_ready(ngx_http_request_t *r,
                                     ngx_http_file_cache_t *cache,
                                     ngx_http_cache_pilot_main_conf_t **pmcf,
                                     ngx_http_cache_index_zone_t **tag_zone,
                                     ngx_http_cache_index_store_t **reader);
static ngx_int_t
ngx_http_cache_pilot_clear_error(ngx_http_request_t *r);
static void
ngx_http_cache_pilot_release_updating(ngx_http_cache_t *c);


/*
 * A purge over many files: either a walk of the cache directory or a list of
 * files from the index.  It runs a batch per event loop iteration and the
 * request is answered once all of it is done.
 */
typedef struct {
    ngx_http_request_t                     *request;
    ngx_http_cache_pilot_partial_ctx_t      match;    /* cache, soft, purged */
    ngx_http_cache_pilot_purge_stats_e      type;

    ngx_http_cache_pilot_walker_t          *walker;
    ngx_http_cache_pilot_walk_pt            handler;

    ngx_array_t                            *paths;    /* NULL for a walk */
    ngx_uint_t                              next;
    ngx_http_cache_pilot_index_purge_ctx_t  index;

    /* tag scan */
    ngx_array_t                            *tags;
    ngx_array_t                            *tag_headers;

    ngx_event_t                             event;
} ngx_http_cache_pilot_job_t;

static ngx_int_t
ngx_http_cache_pilot_file_cache_purge(void *data, int dirfd, const char *name,
                                      ngx_str_t *path, ngx_log_t *log) {
    ngx_http_cache_pilot_partial_ctx_t *ctx = data;
    ngx_int_t                           rc;

    ngx_log_debug1(NGX_LOG_DEBUG_HTTP, log, 0,
                   "http file cache purge: \"%s\"", path->data);

    rc = ngx_http_cache_pilot_by_file(ctx->cache, dirfd, name, path,
                                      ctx->soft, log);
    if (rc == NGX_OK) {
        ctx->purged++;

    } else if (rc == NGX_ERROR) {
        ctx->failed = 1;
    }

    return rc;
}

#if (NGX_CACHE_PILOT_THREADS)
typedef struct {
    ngx_http_request_t                 *request;
    ngx_http_cache_pilot_partial_ctx_t  partial;
    ngx_int_t                           rc;
} ngx_http_cache_pilot_partial_task_ctx_t;
#endif

static ngx_int_t
ngx_http_cache_pilot_file_cache_purge_partial(void *data, int dirfd,
        const char *name, ngx_str_t *path, ngx_log_t *log) {
    if (!ngx_http_cache_pilot_partial_match(data, dirfd, name, path, log)) {
        return NGX_OK;
    }

    return ngx_http_cache_pilot_file_cache_purge(data, dirfd, name, path, log);
}

#if (NGX_CACHE_PILOT_THREADS)

static ngx_thread_pool_t *
ngx_http_cache_pilot_thread_pool(ngx_http_request_t *r) {
    ngx_str_t                  name;
    ngx_thread_pool_t         *tp;
    ngx_http_core_loc_conf_t  *clcf;
    static ngx_str_t           default_name = ngx_string("default");

    clcf = ngx_http_get_module_loc_conf(r, ngx_http_core_module);

    tp = clcf->thread_pool;
    if (tp != NULL) {
        return tp;
    }

    if (clcf->thread_pool_value != NULL) {
        if (ngx_http_complex_value(r, clcf->thread_pool_value, &name) != NGX_OK) {
            return NULL;
        }
    } else {
        name = default_name;
    }

    return ngx_thread_pool_get((ngx_cycle_t *) ngx_cycle, &name);
}

static void
ngx_http_cache_pilot_partial_thread(void *data, ngx_log_t *log) {
    ngx_http_cache_pilot_partial_task_ctx_t *ctx = data;

    ctx->rc = ngx_http_cache_pilot_walk(&ctx->partial.cache->path->name,
                                        ngx_http_cache_pilot_file_cache_purge_partial,
                                        &ctx->partial, log);
}

static void
ngx_http_cache_pilot_partial_completion(ngx_event_t *ev) {
    ngx_connection_t                        *c;
    ngx_http_request_t                      *r;
    ngx_http_cache_pilot_partial_task_ctx_t *ctx;

    ctx = ev->data;
    r = ctx->request;
    c = r->connection;

    ngx_http_set_log_request(c->log, r);

    if (ev->timedout) {
        ngx_log_error(NGX_LOG_ALERT, c->log, 0,
                      "partial purge thread operation took too long");
        ev->timedout = 0;
        return;
    }

    if (ev->timer_set) {
        ngx_del_timer(ev);
    }

    r->main->blocked--;
    r->aio = 0;

    if (r->done || ngx_http_cache_pilot_request_terminated(r)) {
        c->write->handler(c->write);
        return;
    }

    if (ctx->rc == NGX_OK && !ctx->partial.failed) {
        ngx_http_cache_pilot_record_purge(r,
                                          NGX_HTTP_CACHE_PILOT_PURGE_STATS_WILDCARD,
                                          ctx->partial.soft,
                                          ctx->partial.purged);

        ngx_http_cache_pilot_record_purge_request(
            r, NGX_HTTP_CACHE_PILOT_PURGE_STATS_WILDCARD, ctx->partial.soft);
        r->write_event_handler = ngx_http_request_empty_handler;
        ngx_http_finalize_request(r, ngx_http_cache_pilot_send_response(r));
        ngx_http_run_posted_requests(c);
        return;
    }

    ngx_http_finalize_request(r, NGX_HTTP_INTERNAL_SERVER_ERROR);
    ngx_http_run_posted_requests(c);
}

#endif /* NGX_CACHE_PILOT_THREADS */

static ngx_int_t
ngx_http_cache_pilot_partial_match(ngx_http_cache_pilot_partial_ctx_t *data,
                                   int dirfd, const char *name,
                                   ngx_str_t *path, ngx_log_t *log) {
    ngx_file_t    file;
    ssize_t       n;

    /* if key_partial is empty always match, because it is a '*' */
    if (data->key_len == 0) {
        ngx_log_debug(NGX_LOG_DEBUG_HTTP, log, 0,
                      "empty key_partial, forcing purge");
        return 1;
    }

    ngx_memzero(&file, sizeof(ngx_file_t));
    file.offset = file.sys_offset = 0;
    file.fd = openat(dirfd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (file.fd == NGX_INVALID_FILE) {
        if (ngx_errno != NGX_ENOENT && ngx_errno != NGX_ELOOP) {
            data->failed = 1;
        }

        return 0;
    }
    file.log = log;

    ngx_memzero(data->key_in_file, sizeof(u_char) * data->key_len);

    n = ngx_read_file(&file, data->key_in_file, sizeof(u_char) * data->key_len,
                      sizeof(ngx_http_file_cache_header_t) + sizeof(u_char) * 6);
    ngx_close_file(file.fd);

    if (n == NGX_ERROR || (size_t) n != sizeof(u_char) * data->key_len) {
        return 0;
    }

    ngx_log_debug2(NGX_LOG_DEBUG_HTTP, log, 0,
                   "http cache file \"%s\" key read: \"%s\"",
                   path->data, data->key_in_file);

    if (ngx_strncasecmp(data->key_in_file, data->key_partial,
                        data->key_len) == 0) {
        ngx_log_debug1(NGX_LOG_DEBUG_HTTP, log, 0,
                       "match found for file \"%s\"", path->data);
        return 1;
    }

    return 0;
}

static ngx_int_t
ngx_http_cache_pilot_filename_key(ngx_str_t *path, u_char *key) {
    u_char      *p;
    ngx_uint_t   i;
    ngx_uint_t   hi, lo;

    p = path->data + path->len;

    while (p > path->data && p[-1] != '/') {
        p--;
    }

    if ((size_t)(path->data + path->len - p) != 2 * NGX_HTTP_CACHE_KEY_LEN) {
        return NGX_DECLINED;
    }

    for (i = 0; i < NGX_HTTP_CACHE_KEY_LEN; i++) {
        hi = ngx_hextoi(p + i * 2, 1);
        lo = ngx_hextoi(p + i * 2 + 1, 1);

        if (hi == (ngx_uint_t) NGX_ERROR || lo == (ngx_uint_t) NGX_ERROR) {
            return NGX_DECLINED;
        }

        key[i] = (u_char)((hi << 4) | lo);
    }

    return NGX_OK;
}

static ngx_http_file_cache_node_t *
ngx_http_cache_pilot_lookup(ngx_http_file_cache_t *cache, u_char *key) {
    ngx_int_t                    rc;
    ngx_rbtree_key_t             node_key;
    ngx_rbtree_node_t           *node, *sentinel;
    ngx_http_file_cache_node_t  *fcn;

    ngx_memcpy((u_char *) &node_key, key, sizeof(ngx_rbtree_key_t));

    node = cache->sh->rbtree.root;
    sentinel = cache->sh->rbtree.sentinel;

    while (node != sentinel) {
        if (node_key < node->key) {
            node = node->left;
            continue;
        }

        if (node_key > node->key) {
            node = node->right;
            continue;
        }

        fcn = (ngx_http_file_cache_node_t *) node;

        rc = ngx_memcmp(&key[sizeof(ngx_rbtree_key_t)], fcn->key,
                        NGX_HTTP_CACHE_KEY_LEN - sizeof(ngx_rbtree_key_t));

        if (rc == 0) {
            return fcn;
        }

        node = (rc < 0) ? node->left : node->right;
    }

    return NULL;
}

static ngx_int_t
ngx_http_cache_pilot_soft_header(int dirfd, const char *name, ngx_str_t *path,
                                 ngx_log_t *log) {
    ngx_file_t                     file;
    ngx_http_file_cache_header_t   h;
    ssize_t                        n;

    ngx_memzero(&file, sizeof(ngx_file_t));
    file.name = *path;
    file.log = log;
    file.fd = openat(dirfd, name, O_RDWR | O_NOFOLLOW | O_NONBLOCK);

    if (file.fd == NGX_INVALID_FILE) {
        if (ngx_errno == NGX_ENOENT) {
            return NGX_DECLINED;
        }

        ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                      ngx_open_file_n " \"%s\" failed", path->data);
        return NGX_ERROR;
    }

    n = ngx_read_file(&file, (u_char *) &h, sizeof(h), 0);
    if (n == NGX_ERROR || (size_t) n != sizeof(h)) {
        ngx_close_file(file.fd);

        if (n == NGX_ERROR) {
            ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                          ngx_read_file_n " \"%s\" failed", path->data);
        } else {
            ngx_log_error(NGX_LOG_CRIT, log, 0,
                          "cache file \"%s\" header read was incomplete",
                          path->data);
        }

        return NGX_ERROR;
    }

    if (h.version != NGX_HTTP_CACHE_VERSION) {
        ngx_close_file(file.fd);

        ngx_log_error(NGX_LOG_CRIT, log, 0,
                      "cache file \"%s\" header version mismatch",
                      path->data);
        return NGX_ERROR;
    }

    h.valid_sec = 0;

    n = ngx_write_file(&file, (u_char *) &h, sizeof(h), 0);
    if (n == NGX_ERROR || (size_t) n != sizeof(h)) {
        ngx_close_file(file.fd);

        if (n == NGX_ERROR) {
            ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                          "ngx_write_file() \"%s\" failed", path->data);
        } else {
            ngx_log_error(NGX_LOG_CRIT, log, 0,
                          "cache file \"%s\" header write was incomplete",
                          path->data);
        }

        return NGX_ERROR;
    }

    ngx_close_file(file.fd);

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_pilot_soft_path(ngx_http_file_cache_t *cache, int dirfd,
                               const char *name, ngx_str_t *path,
                               ngx_log_t *log) {
    ngx_int_t                      rc;
    ngx_http_file_cache_node_t  *node;
    u_char                       key[NGX_HTTP_CACHE_KEY_LEN];

    /*
     * Update the on-disk header first.  Only expire the SHM node after the
     * disk write succeeds so that SHM and disk metadata stay consistent even
     * when the write fails (e.g. permission error, I/O error).
     */
    rc = ngx_http_cache_pilot_soft_header(dirfd, name, path, log);
    if (rc != NGX_OK) {
        return rc;
    }

    if (ngx_http_cache_pilot_filename_key(path, key) == NGX_OK) {
        ngx_shmtx_lock(&cache->shpool->mutex);

        node = ngx_http_cache_pilot_lookup(cache, key);
        if (node != NULL && node->exists) {
            node->valid_sec = 0;
        }

        ngx_shmtx_unlock(&cache->shpool->mutex);
    }

    return NGX_OK;
}

static void
ngx_http_cache_pilot_mark_node_deleted(ngx_http_file_cache_t *cache,
                                       ngx_http_file_cache_node_t *node) {
#  if (nginx_version >= 1000001)
    cache->sh->size -= node->fs_size;
    node->fs_size = 0;
#  else
    cache->sh->size -= (node->length + cache->bsize - 1) / cache->bsize;
    node->length = 0;
#  endif
    node->exists = 0;
#  if (nginx_version >= 8001) \
       || ((nginx_version < 8000) && (nginx_version >= 7060))
    node->updating = 0;
#  endif
}

static ngx_int_t
ngx_http_cache_pilot_delete_cache_file(ngx_http_file_cache_t *cache, int dirfd,
                                       const char *name, ngx_str_t *path,
                                       ngx_log_t *log) {
    ngx_http_file_cache_node_t  *node;
    struct stat                  sb;
    u_char                       key[NGX_HTTP_CACHE_KEY_LEN];

    if (fstatat(dirfd, name, &sb, AT_SYMLINK_NOFOLLOW) == -1) {
        return ngx_errno == NGX_ENOENT ? NGX_DECLINED : NGX_ERROR;
    }

    if (ngx_http_cache_pilot_filename_key(path, key) == NGX_OK) {
        ngx_shmtx_lock(&cache->shpool->mutex);

        node = ngx_http_cache_pilot_lookup(cache, key);
        if (node != NULL && node->exists) {
            ngx_http_cache_pilot_mark_node_deleted(cache, node);
        }

        ngx_shmtx_unlock(&cache->shpool->mutex);
    }

    if (unlinkat(dirfd, name, 0) == -1) {
        if (ngx_errno == NGX_ENOENT) {
            return NGX_DECLINED;
        }

        ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                      ngx_delete_file_n " \"%s\" failed", path->data);
        return NGX_ERROR;
    }

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_pilot_delete_opened_file(ngx_http_file_cache_t *cache,
                                        ngx_http_cache_t *c, ngx_log_t *log) {
    ngx_shmtx_lock(&cache->shpool->mutex);

    if (!c->node->exists) {
        ngx_shmtx_unlock(&cache->shpool->mutex);
        return NGX_DECLINED;
    }

    ngx_http_cache_pilot_mark_node_deleted(cache, c->node);

    ngx_shmtx_unlock(&cache->shpool->mutex);

    if (ngx_delete_file(c->file.name.data) == NGX_FILE_ERROR) {
        ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                      ngx_delete_file_n " \"%s\" failed", c->file.name.data);
    }

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_pilot_by_file(ngx_http_file_cache_t *cache, int dirfd,
                             const char *name, ngx_str_t *path,
                             ngx_flag_t soft, ngx_log_t *log) {
    if (soft) {
        return ngx_http_cache_pilot_soft_path(cache, dirfd, name, path, log);
    }

    return ngx_http_cache_pilot_delete_cache_file(cache, dirfd, name, path, log);
}

ngx_int_t
ngx_http_cache_pilot_by_path(ngx_http_file_cache_t *cache, ngx_str_t *path,
                             ngx_flag_t soft, ngx_log_t *log) {
    return ngx_http_cache_pilot_by_file(cache, AT_FDCWD,
                                        (const char *) path->data, path, soft,
                                        log);
}

static void
ngx_http_cache_pilot_delete_index_path(
    ngx_http_cache_pilot_index_purge_ctx_t *ctx, ngx_str_t *path) {
#if (NGX_LINUX)
    if (ctx == NULL || ctx->reader == NULL || ctx->zone == NULL) {
        return;
    }

    if (ngx_http_cache_index_store_delete_file(ctx->reader, &ctx->zone->zone_name,
            path, ctx->log)
            != NGX_OK) {
        ngx_log_error(NGX_LOG_ERR, ctx->log, 0,
                      "cache_tag purge continuing after shm index delete failure");
    }
#else
    (void) ctx;
    (void) path;
#endif
}

static ngx_int_t
ngx_http_cache_pilot_by_indexed_path(ngx_http_cache_pilot_index_purge_ctx_t *ctx,
                                     ngx_str_t *path, ngx_flag_t soft) {
    ngx_int_t  rc;

    rc = ngx_http_cache_pilot_by_path(ctx->cache, path, soft, ctx->log);

    if (!soft && (rc == NGX_OK || rc == NGX_DECLINED)) {
        ngx_http_cache_pilot_delete_index_path(ctx, path);
    }

    return rc;
}

static ngx_flag_t
ngx_http_cache_pilot_index_complete(
    ngx_http_cache_pilot_index_purge_ctx_t *ctx) {
#if (NGX_LINUX)
    ngx_http_cache_index_zone_state_t  state;

    return ngx_http_cache_index_store_get_zone_state(ctx->reader,
            &ctx->zone->zone_name, &state, ctx->log) == NGX_OK
           && state.bootstrap_complete;
#else
    (void) ctx;
    return 0;
#endif
}

static ngx_int_t
ngx_http_cache_pilot_cache_key_text(ngx_pool_t *pool, ngx_http_cache_t *c,
                                    ngx_str_t *key_text) {
    ngx_str_t   *keys;
    ngx_uint_t   i;
    size_t       len;
    u_char      *p;

    key_text->len = 0;
    key_text->data = NULL;

    if (pool == NULL || c == NULL || c->keys.nelts == 0) {
        return NGX_DECLINED;
    }

    keys = c->keys.elts;
    len = 0;
    for (i = 0; i < c->keys.nelts; i++) {
        len += keys[i].len;
    }

    key_text->data = ngx_pnalloc(pool, len + 1);
    if (key_text->data == NULL) {
        return NGX_ERROR;
    }

    p = key_text->data;
    for (i = 0; i < c->keys.nelts; i++) {
        p = ngx_cpymem(p, keys[i].data, keys[i].len);
    }

    key_text->len = len;
    key_text->data[len] = '\0';

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_pilot_key_index_ready(ngx_http_request_t *r,
                                     ngx_http_file_cache_t *cache,
                                     ngx_http_cache_pilot_main_conf_t **pmcf,
                                     ngx_http_cache_index_zone_t **tag_zone,
                                     ngx_http_cache_index_store_t **reader) {
    *pmcf = ngx_http_get_module_main_conf(r, ngx_http_cache_pilot_module);
    *tag_zone = NULL;
    *reader = NULL;

    if (!ngx_http_cache_index_store_configured(*pmcf)) {
        ngx_http_cache_pilot_set_decline_reason(
            r, NGX_HTTP_CACHE_PILOT_DECLINE_INDEX_NOT_CONFIGURED);
        return NGX_DECLINED;
    }

#if !(NGX_LINUX)
    (void) cache;
    ngx_http_cache_pilot_set_decline_reason(
        r, NGX_HTTP_CACHE_PILOT_DECLINE_UNSUPPORTED_PLATFORM);
    return NGX_DECLINED;
#else
    if (ngx_http_cache_index_flush_pending((ngx_cycle_t *) ngx_cycle) != NGX_OK) {
        ngx_http_cache_pilot_set_decline_reason(
            r, NGX_HTTP_CACHE_PILOT_DECLINE_FLUSH_PENDING_FAILED);
        return NGX_DECLINED;
    }

    *tag_zone = ngx_http_cache_index_lookup_zone(cache);
    if (*tag_zone == NULL) {
        ngx_http_cache_pilot_set_decline_reason(
            r, NGX_HTTP_CACHE_PILOT_DECLINE_ZONE_NOT_REGISTERED);
        return NGX_DECLINED;
    }

    *reader = ngx_http_cache_index_store_reader(*pmcf, r->connection->log);
    if (*reader == NULL) {
        *reader = ngx_http_cache_index_store_writer();
        if (*reader == NULL) {
            ngx_http_cache_pilot_set_decline_reason(
                r, NGX_HTTP_CACHE_PILOT_DECLINE_READER_UNAVAILABLE);
            return NGX_DECLINED;
        }
    }

    return NGX_OK;
#endif
}

/*
 * Vary-aware key purge behavior:
 *
 * - Exact-key purge always removes/expires the directly resolved cache file.
 * - When key-index state is ready for the zone, exact-key purge can fan out
 *   to sibling files sharing the same cache key (for example Vary variants).
 * - When key-index is unavailable or not yet ready, exact-key purge does not
 *   fall back to a full cache tree walk.
 *
 * Cache tags remain the most robust way to target arbitrary variant groups.
 */

void
ngx_http_cache_pilot_handler(ngx_http_request_t *r) {
    ngx_http_cache_pilot_loc_conf_t     *cplcf;
    ngx_int_t                           rc;
    ngx_array_t                        *tags;
    ngx_int_t                           mode;

#  if (NGX_HAVE_FILE_AIO)
    if (r->aio) {
        return;
    }
#  endif

    cplcf = ngx_http_get_module_loc_conf(r, ngx_http_cache_pilot_module);
    rc = NGX_OK;
    tags = NULL;
    mode = ngx_http_cache_pilot_request_mode(r, cplcf->conf->soft);

    if (ngx_http_cache_index_location_enabled(cplcf)
            && ngx_http_cache_index_request_headers(r, &tags) == NGX_OK
            && tags != NULL
            && tags->nelts > 0) {
        rc = NGX_OK;
    } else if (!cplcf->conf->purge_all && !ngx_http_cache_pilot_is_partial(r)) {
        if (mode) {
            rc = ngx_http_cache_pilot_exact_purge_soft(r);
        } else {
            rc = ngx_http_cache_pilot_exact_purge(r);
        }

        ngx_log_debug2(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                       "http file cache purge: %i, \"%s\"",
                       rc, r->cache->file.name.data);
    }

    switch (rc) {
    case NGX_OK:
        r->write_event_handler = ngx_http_request_empty_handler;
        ngx_http_finalize_request(r, ngx_http_cache_pilot_send_response(r));
        return;
    case NGX_DECLINED:
        if (ngx_http_cache_pilot_decline_reason(r)
                == NGX_HTTP_CACHE_PILOT_DECLINE_NOT_FOUND) {
            ngx_http_cache_pilot_record_purge_request(
                r, NGX_HTTP_CACHE_PILOT_PURGE_STATS_EXACT, mode);
            ngx_http_finalize_request(r, ngx_http_cache_pilot_send_response(r));
            return;
        }

        if (cplcf->resptype_configured
                && cplcf->resptype == NGX_RESPONSE_TYPE_JSON) {
            ngx_http_finalize_request(r,
                                      ngx_http_cache_pilot_send_decline_response(r));
            return;
        }

        ngx_http_finalize_request(r, NGX_HTTP_PRECONDITION_FAILED);
        return;
#  if (NGX_HAVE_FILE_AIO)
    case NGX_AGAIN:
        r->write_event_handler = ngx_http_cache_pilot_handler;
        return;
#  endif
    default:
        ngx_http_finalize_request(r, NGX_HTTP_INTERNAL_SERVER_ERROR);
    }
}

/*
 * NGINX can keep an upstream error (an intercepted status with error_page, or
 * a cached 502/504) as a state of the node in the keys zone.  While it is
 * valid, ngx_http_file_cache_open() returns that status (c->error) instead of
 * opening any file underneath it.  Clear the error state so a second open can
 * purge any remaining file or treat a memory-only error node as cleared.
 */
static ngx_int_t
ngx_http_cache_pilot_clear_error(ngx_http_request_t *r) {
    ngx_http_file_cache_t  *cache;
    ngx_http_cache_t       *c;
    ngx_int_t               rc;

    c = r->cache;
    if (c == NULL || c->node == NULL) {
        return NGX_DECLINED;
    }

    cache = c->file_cache;
    rc = NGX_DECLINED;

    ngx_shmtx_lock(&cache->shpool->mutex);

    if (c->node->error) {
        c->node->error = 0;
        c->node->valid_sec = 0;
        c->node->valid_msec = 0;
        rc = NGX_OK;
    }

    ngx_shmtx_unlock(&cache->shpool->mutex);

    c->error = 0;
    c->valid_sec = 0;
    c->valid_msec = 0;

    return rc;
}

/*
 * Purge the other files indexed under the request's cache key, such as Vary
 * variants.  An incomplete index is still used: this only ever adds purges.
 */
static ngx_int_t
ngx_http_cache_pilot_purge_variants(ngx_http_request_t *r, ngx_flag_t soft,
                                    ngx_uint_t *purged) {
    ngx_http_cache_t                        *c;
    ngx_http_cache_pilot_main_conf_t        *pmcf;
    ngx_http_cache_pilot_index_purge_ctx_t   index_ctx;
    ngx_array_t                             *paths;
    ngx_str_t                               *path;
    ngx_str_t                                key_text;
    ngx_uint_t                               i;
    ngx_int_t                                rc;

    c = r->cache;
    *purged = 0;
    index_ctx.cache = c->file_cache;
    index_ctx.zone = NULL;
    index_ctx.reader = NULL;
    index_ctx.log = r->connection->log;

    if (ngx_http_cache_pilot_key_index_ready(r, c->file_cache, &pmcf,
            &index_ctx.zone, &index_ctx.reader) != NGX_OK
            || ngx_http_cache_pilot_cache_key_text(r->pool, c, &key_text)
            != NGX_OK) {
        return NGX_OK;
    }

    paths = NULL;
    if (ngx_http_cache_index_store_collect_paths_by_exact_key(index_ctx.reader,
            r->pool, &index_ctx.zone->zone_name, &key_text, &paths,
            r->connection->log) != NGX_OK || paths == NULL) {
        return NGX_OK;
    }

    path = paths->elts;
    for (i = 0; i < paths->nelts; i++) {
        /* The file the request resolved to is handled by the caller. */
        if (path[i].len == c->file.name.len
                && ngx_strncmp(path[i].data, c->file.name.data, path[i].len)
                == 0) {
            continue;
        }

        rc = ngx_http_cache_pilot_by_indexed_path(&index_ctx, &path[i], soft);
        if (rc == NGX_OK) {
            (*purged)++;

        } else if (rc != NGX_DECLINED) {
            return NGX_ERROR;
        }
    }

    return NGX_OK;
}

static void
ngx_http_cache_pilot_record_exact(ngx_http_request_t *r, ngx_flag_t soft,
                                  ngx_uint_t variants, ngx_uint_t purged) {
    ngx_http_cache_pilot_record_purge_request(
        r, NGX_HTTP_CACHE_PILOT_PURGE_STATS_EXACT, soft);

    if (variants > 0) {
        ngx_http_cache_pilot_set_response_path(r,
                                               NGX_HTTP_CACHE_PILOT_PURGE_PATH_EXACT_KEY_FANOUT);
        ngx_http_cache_pilot_record_key_index_exact_fanout(r);
    }

    ngx_http_cache_pilot_record_purge(r,
                                      NGX_HTTP_CACHE_PILOT_PURGE_STATS_EXACT,
                                      soft, purged);
}

/*
 * The file the purging request resolves to is not cached.  Variants selected
 * by other request headers can still be.
 */
static ngx_int_t
ngx_http_cache_pilot_exact_missing(ngx_http_request_t *r, ngx_flag_t soft,
                                   ngx_flag_t error_cleared) {
    ngx_uint_t  variants;

    if (ngx_http_cache_pilot_purge_variants(r, soft, &variants) != NGX_OK) {
        return NGX_ERROR;
    }

    if (variants > 0) {
        ngx_http_cache_pilot_record_exact(r, soft, variants, variants);
        return NGX_OK;
    }

    if (error_cleared) {
        ngx_http_cache_pilot_record_purge_request(
            r, NGX_HTTP_CACHE_PILOT_PURGE_STATS_EXACT, soft);
        return NGX_OK;
    }

    ngx_http_cache_pilot_set_decline_reason(
        r, NGX_HTTP_CACHE_PILOT_DECLINE_NOT_FOUND);
    return NGX_DECLINED;
}

ngx_int_t
ngx_http_cache_pilot_exact_purge(ngx_http_request_t *r) {
    ngx_http_file_cache_t              *cache;
    ngx_http_cache_t                   *c;
    ngx_http_cache_pilot_request_ctx_t *ctx;
    ngx_int_t                           orc;
    ngx_uint_t                          variants;

    ctx = ngx_http_cache_pilot_get_request_ctx(r);
    if (ctx == NULL) {
        return NGX_ERROR;
    }

    orc = ngx_http_file_cache_open(r);

    if (r->cache->error != 0 && orc == (ngx_int_t) r->cache->error) {
        if (ngx_http_cache_pilot_clear_error(r) == NGX_OK) {
            ctx->error_cleared = 1;
        }

        orc = ngx_http_file_cache_open(r);
    }

    switch (orc) {
    case NGX_OK:
    case NGX_HTTP_CACHE_STALE:
#  if (nginx_version >= 8001) \
       || ((nginx_version < 8000) && (nginx_version >= 7060))
    case NGX_HTTP_CACHE_UPDATING:
#  endif
        break;
    case NGX_DECLINED:
        return ngx_http_cache_pilot_exact_missing(r, 0, ctx->error_cleared);
#  if (NGX_HAVE_FILE_AIO)
    case NGX_AGAIN:
        return NGX_AGAIN;
#  endif
    default:
        return NGX_ERROR;
    }

    c = r->cache;
    cache = c->file_cache;

    if (ngx_http_cache_pilot_delete_opened_file(cache, c, r->connection->log)
            == NGX_DECLINED) {
        ngx_http_cache_pilot_release_updating(c);
        return ngx_http_cache_pilot_exact_missing(r, 0, ctx->error_cleared);
    }

    /* file deleted from cache */
    {
        ngx_http_cache_pilot_main_conf_t       *pmcf;
        ngx_http_cache_pilot_index_purge_ctx_t  index_ctx;

        index_ctx.cache = cache;
        index_ctx.zone = NULL;
        index_ctx.reader = NULL;
        index_ctx.log = r->connection->log;

        if (ngx_http_cache_pilot_key_index_ready(r, cache, &pmcf,
                &index_ctx.zone, &index_ctx.reader) == NGX_OK) {
            ngx_http_cache_pilot_delete_index_path(&index_ctx, &c->file.name);
        }
    }

    if (ngx_http_cache_pilot_purge_variants(r, 0, &variants) != NGX_OK) {
        ngx_http_cache_pilot_release_updating(c);
        return NGX_ERROR;
    }

    ngx_http_cache_pilot_record_exact(r, 0, variants, 1 + variants);
    ngx_http_cache_pilot_release_updating(c);

    return NGX_OK;
}

ngx_int_t
ngx_http_cache_pilot_exact_purge_soft(ngx_http_request_t *r) {
    ngx_uint_t             variants;
    ngx_int_t              rc;
    ngx_int_t              cache_open_state;
    ngx_http_file_cache_t  *cache;
    ngx_http_cache_t       *c;
    ngx_flag_t                       saw_updating;
    ngx_http_cache_pilot_request_ctx_t *ctx;

    ctx = ngx_http_cache_pilot_get_request_ctx(r);
    if (ctx == NULL) {
        return NGX_ERROR;
    }

    cache_open_state = ngx_http_file_cache_open(r);

    if (r->cache->error != 0
            && cache_open_state == (ngx_int_t) r->cache->error) {
        if (ngx_http_cache_pilot_clear_error(r) == NGX_OK) {
            ctx->error_cleared = 1;
        }

        cache_open_state = ngx_http_file_cache_open(r);
    }

    switch (cache_open_state) {
    case NGX_OK:
    case NGX_HTTP_CACHE_STALE:
#  if (nginx_version >= 8001) \
       || ((nginx_version < 8000) && (nginx_version >= 7060))
    case NGX_HTTP_CACHE_UPDATING:
#  endif
        break;
    case NGX_DECLINED:
        return ngx_http_cache_pilot_exact_missing(r, 1, ctx->error_cleared);
#  if (NGX_HAVE_FILE_AIO)
    case NGX_AGAIN:
        return NGX_AGAIN;
#  endif
    default:
        return NGX_ERROR;
    }

    c = r->cache;
    cache = c->file_cache;
    saw_updating = 0;

#  if (nginx_version >= 8001) \
       || ((nginx_version < 8000) && (nginx_version >= 7060))
    if (cache_open_state == NGX_HTTP_CACHE_UPDATING) {
        saw_updating = 1;
    }
#  endif

    ngx_shmtx_lock(&cache->shpool->mutex);

    if (!c->node->exists) {
        ngx_shmtx_unlock(&cache->shpool->mutex);
        ngx_http_cache_pilot_release_updating(c);
        return ngx_http_cache_pilot_exact_missing(r, 1, ctx->error_cleared);
    }

    ngx_shmtx_unlock(&cache->shpool->mutex);

    /*
     * Update the on-disk header before expiring the SHM node.  If the write
     * fails, the SHM node is left untouched so SHM and disk stay consistent.
     */
    rc = ngx_http_cache_pilot_soft_header(AT_FDCWD,
                                          (const char *) c->file.name.data,
                                          &c->file.name, r->connection->log);
    if (rc == NGX_DECLINED) {
        ngx_http_cache_pilot_release_updating(c);
        return ngx_http_cache_pilot_exact_missing(r, 1, ctx->error_cleared);
    }

    if (rc != NGX_OK) {
        ngx_http_cache_pilot_release_updating(c);
        return rc;
    }

    ngx_shmtx_lock(&cache->shpool->mutex);
    c->valid_sec = 0;
    c->node->valid_sec = 0;
    ngx_shmtx_unlock(&cache->shpool->mutex);

    if (saw_updating && !c->updating) {
        ngx_log_error(NGX_LOG_WARN, r->connection->log, 0,
                      "soft purge touched an updating cache entry without lock ownership; "
                      "enable proxy_cache_lock and proxy_cache_use_stale updating to prevent backend bursts");
    }

    if (ngx_http_cache_pilot_purge_variants(r, 1, &variants) != NGX_OK) {
        ngx_http_cache_pilot_release_updating(c);
        return NGX_ERROR;
    }

    ngx_http_cache_pilot_record_exact(r, 1, variants, 1 + variants);
    ngx_http_cache_pilot_release_updating(c);

    return NGX_OK;
}

static void
ngx_http_cache_pilot_release_updating(ngx_http_cache_t *c) {
    ngx_http_file_cache_t  *cache;

    if (c == NULL || c->node == NULL || !c->updating) {
        return;
    }

    cache = c->file_cache;

    ngx_shmtx_lock(&cache->shpool->mutex);

    if (c->node != NULL && c->node->updating && c->node->lock_time == c->lock_time) {
        c->node->updating = 0;
    }

    ngx_shmtx_unlock(&cache->shpool->mutex);

    c->updating = 0;
}


static void
ngx_http_cache_pilot_job_cleanup(void *data) {
    ngx_http_cache_pilot_job_t  *job = data;

    if (job->walker != NULL) {
        ngx_http_cache_pilot_walk_close(job->walker);
        job->walker = NULL;
    }

    if (job->event.timer_set) {
        ngx_del_timer(&job->event);
    }
}


static ngx_http_cache_pilot_job_t *
ngx_http_cache_pilot_job_create(ngx_http_request_t *r,
                                ngx_http_file_cache_t *cache,
                                ngx_http_cache_pilot_purge_stats_e type,
                                ngx_flag_t soft) {
    ngx_http_cache_pilot_job_t  *job;
    ngx_pool_cleanup_t          *cln;

    cln = ngx_pool_cleanup_add(r->pool, sizeof(ngx_http_cache_pilot_job_t));
    if (cln == NULL) {
        return NULL;
    }

    job = cln->data;
    ngx_memzero(job, sizeof(ngx_http_cache_pilot_job_t));
    cln->handler = ngx_http_cache_pilot_job_cleanup;

    job->request = r;
    job->type = type;
    job->match.cache = cache;
    job->match.soft = soft;
    job->index.cache = cache;
    job->index.log = r->connection->log;

    return job;
}


static ngx_int_t
ngx_http_cache_pilot_job_walk(ngx_http_cache_pilot_job_t *job,
                              ngx_http_cache_pilot_walk_pt handler) {
    job->paths = NULL;
    job->handler = handler;
    job->walker = ngx_http_cache_pilot_walk_open(&job->match.cache->path->name,
                  job->request->connection->log);

    return job->walker == NULL ? NGX_ERROR : NGX_OK;
}


/* One batch.  NGX_AGAIN while there is more. */
static ngx_int_t
ngx_http_cache_pilot_job_batch(ngx_http_cache_pilot_job_t *job) {
    ngx_str_t   *path;
    ngx_uint_t   i;
    ngx_int_t    rc;

    if (job->paths == NULL) {
        return ngx_http_cache_pilot_walk_step(job->walker,
                                              NGX_HTTP_CACHE_PILOT_BATCH,
                                              job->handler, &job->match,
                                              ngx_cycle->log);
    }

    path = job->paths->elts;
    for (i = 0;
            i < NGX_HTTP_CACHE_PILOT_BATCH && job->next < job->paths->nelts;
            i++, job->next++) {
        rc = ngx_http_cache_pilot_by_indexed_path(&job->index, &path[job->next],
                job->match.soft);
        if (rc == NGX_OK) {
            job->match.purged++;

        } else if (rc != NGX_DECLINED) {
            return NGX_ERROR;
        }
    }

    return job->next < job->paths->nelts ? NGX_AGAIN : NGX_OK;
}


/* Accounts for a finished job. */
static ngx_int_t
ngx_http_cache_pilot_job_finish(ngx_http_cache_pilot_job_t *job) {
    ngx_http_request_t  *r = job->request;
    ngx_flag_t           indexed;

    indexed = job->paths != NULL;

    if (job->walker != NULL) {
        ngx_http_cache_pilot_walk_close(job->walker);
        job->walker = NULL;
    }

    switch (job->type) {

    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_WILDCARD:
        if (indexed) {
            ngx_http_cache_pilot_set_response_path(r,
                                                   NGX_HTTP_CACHE_PILOT_PURGE_PATH_WILDCARD_INDEX);
            ngx_http_cache_pilot_record_key_index_wildcard_hit(r);
        }
        break;

    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_TAG:
        if (job->match.purged == 0) {
            ngx_http_cache_pilot_set_decline_reason(
                r, NGX_HTTP_CACHE_PILOT_DECLINE_NOT_FOUND);

        } else if (indexed) {
            ngx_http_cache_pilot_set_response_path(r,
                                                   NGX_HTTP_CACHE_PILOT_PURGE_PATH_REUSED_PERSISTED_INDEX);
        }
        break;

    default:
        break;
    }

    ngx_http_cache_pilot_record_purge(r, job->type, job->match.soft,
                                      job->match.purged);
    ngx_http_cache_pilot_record_purge_request(r, job->type, job->match.soft);

    /* Some matching files are still there. */
    return job->match.failed ? NGX_ERROR : NGX_OK;
}


static void
ngx_http_cache_pilot_job_handler(ngx_event_t *ev) {
    ngx_http_cache_pilot_job_t  *job;
    ngx_http_request_t          *r;
    ngx_connection_t            *c;
    ngx_int_t                    rc;

    job = (ngx_http_cache_pilot_job_t *)
          ((u_char *) ev - offsetof(ngx_http_cache_pilot_job_t, event));
    r = job->request;
    c = r->connection;

    ngx_http_set_log_request(c->log, r);

    rc = ngx_http_cache_pilot_job_batch(job);
    if (rc == NGX_AGAIN) {
        ngx_add_timer(ev, 1);
        return;
    }

    if (rc == NGX_OK) {
        rc = ngx_http_cache_pilot_job_finish(job);
    }

    ngx_http_finalize_request(r, rc == NGX_OK
                              ? ngx_http_cache_pilot_send_response(r)
                              : NGX_HTTP_INTERNAL_SERVER_ERROR);
    ngx_http_run_posted_requests(c);
}


/*
 * Run the first batch now.  Returns NGX_OK if that was all of it, or NGX_DONE
 * if the job goes on and will answer the request.
 */
static ngx_int_t
ngx_http_cache_pilot_job_start(ngx_http_cache_pilot_job_t *job) {
    ngx_http_request_t  *r = job->request;
    ngx_int_t            rc;

    rc = ngx_http_cache_pilot_job_batch(job);

    if (rc == NGX_OK) {
        return ngx_http_cache_pilot_job_finish(job);
    }

    if (rc != NGX_AGAIN) {
        return NGX_ERROR;
    }

    r->write_event_handler = ngx_http_request_empty_handler;

    job->event.handler = ngx_http_cache_pilot_job_handler;
    job->event.log = r->connection->log;
    /* Timer debug logging reads the descriptor of a connection. */
    job->event.data = r->connection;
    ngx_add_timer(&job->event, 1);

    return NGX_DONE;
}


ngx_int_t
ngx_http_cache_pilot_purge_indexed_tags(ngx_http_request_t *r,
                                        ngx_http_file_cache_t *cache,
                                        ngx_http_cache_index_zone_t *zone,
                                        ngx_http_cache_index_store_t *reader,
                                        ngx_array_t *paths, ngx_flag_t soft) {
    ngx_http_cache_pilot_job_t  *job;

    job = ngx_http_cache_pilot_job_create(r, cache,
                                          NGX_HTTP_CACHE_PILOT_PURGE_STATS_TAG,
                                          soft);
    if (job == NULL) {
        return NGX_ERROR;
    }

    job->paths = paths;
    job->index.zone = zone;
    job->index.reader = reader;

    return ngx_http_cache_pilot_job_start(job);
}


#if (NGX_LINUX)

static ngx_int_t
ngx_http_cache_pilot_file_cache_purge_tagged(void *data, int dirfd,
        const char *name, ngx_str_t *path, ngx_log_t *log) {
    ngx_http_cache_pilot_job_t  *job;
    ngx_pool_t                  *pool;
    ngx_array_t                 *tags;
    ngx_str_t                   *have, *want;
    ngx_uint_t                   i, j;
    ngx_flag_t                   matched;
    ngx_int_t                    rc;

    job = (ngx_http_cache_pilot_job_t *)
          ((u_char *) data - offsetof(ngx_http_cache_pilot_job_t, match));

    pool = ngx_create_pool(4096, log);
    if (pool == NULL) {
        return NGX_ABORT;
    }

    matched = 0;

    rc = ngx_http_cache_index_store_file_tags(pool, dirfd, name, path,
            job->tag_headers, &tags, log);
    if (rc == NGX_ABORT || rc == NGX_ERROR) {
        job->match.failed = 1;
    }

    if (rc == NGX_OK) {
        have = tags->elts;
        want = job->tags->elts;

        for (i = 0; !matched && i < tags->nelts; i++) {
            for (j = 0; j < job->tags->nelts; j++) {
                if (have[i].len == want[j].len
                        && ngx_strncmp(have[i].data, want[j].data,
                                       want[j].len) == 0) {
                    matched = 1;
                    break;
                }
            }
        }
    }

    ngx_destroy_pool(pool);

    if (!matched) {
        return NGX_OK;
    }

    return ngx_http_cache_pilot_file_cache_purge(data, dirfd, name, path, log);
}

#endif


ngx_int_t
ngx_http_cache_pilot_purge_scanned_tags(ngx_http_request_t *r,
                                        ngx_http_file_cache_t *cache,
                                        ngx_http_cache_index_zone_t *zone,
                                        ngx_array_t *tags, ngx_flag_t soft) {
#if (NGX_LINUX)
    ngx_http_cache_pilot_job_t  *job;

    job = ngx_http_cache_pilot_job_create(r, cache,
                                          NGX_HTTP_CACHE_PILOT_PURGE_STATS_TAG,
                                          soft);
    if (job == NULL
            || ngx_http_cache_pilot_job_walk(job,
                    ngx_http_cache_pilot_file_cache_purge_tagged) != NGX_OK) {
        return NGX_ERROR;
    }

    job->tags = tags;
    job->tag_headers = zone->headers;

    ngx_http_cache_pilot_set_response_path(r,
                                           NGX_HTTP_CACHE_PILOT_PURGE_PATH_FILESYSTEM_FALLBACK);

    return ngx_http_cache_pilot_job_start(job);
#else
    (void) r;
    (void) cache;
    (void) zone;
    (void) tags;
    (void) soft;
    return NGX_DECLINED;
#endif
}


ngx_int_t
ngx_http_cache_pilot_all(ngx_http_request_t *r, ngx_http_file_cache_t *cache) {
    ngx_http_cache_pilot_loc_conf_t    *cplcf;
    ngx_http_cache_pilot_job_t         *job;

    ngx_log_debug(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                  "purge_all http in %s",
                  cache->path->name.data);

    cplcf = ngx_http_get_module_loc_conf(r, ngx_http_cache_pilot_module);

    job = ngx_http_cache_pilot_job_create(r, cache,
                                          NGX_HTTP_CACHE_PILOT_PURGE_STATS_ALL,
                                          cplcf->conf->soft);
    if (job == NULL
            || ngx_http_cache_pilot_job_walk(job,
                    ngx_http_cache_pilot_file_cache_purge) != NGX_OK) {
        return NGX_ERROR;
    }

    return ngx_http_cache_pilot_job_start(job);
}

ngx_int_t
ngx_http_cache_pilot_partial(ngx_http_request_t *r, ngx_http_file_cache_t *cache) {
    ngx_http_cache_pilot_loc_conf_t     *cplcf;
    ngx_http_cache_pilot_job_t          *job;
    ngx_str_t                           *keys;
    ngx_str_t                            key;
    ngx_str_t                            key_prefix;
    ngx_int_t                            soft;
    ngx_http_cache_pilot_main_conf_t    *pmcf_idx;
    ngx_http_cache_pilot_index_purge_ctx_t index_ctx;
    ngx_array_t                         *idx_paths;
    ngx_uint_t                           i;
    ngx_uint_t                           prefix_len;
    u_char                              *prefix_p;
#if (NGX_CACHE_PILOT_THREADS)
    ngx_thread_pool_t                   *tp;
    ngx_thread_task_t                   *task;
    ngx_http_cache_pilot_partial_task_ctx_t *tctx;
#endif

    ngx_log_debug(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                  "purge_partial http in %s",
                  cache->path->name.data);

    if (r->cache->keys.nelts == 0) {
        return NGX_ERROR;
    }

    /* Only check the first key, and discard '*' at the end */
    keys = r->cache->keys.elts;
    key = keys[0];
    if (key.len == 0) {
        return NGX_ERROR;
    }
    key.len--;

    prefix_len = 0;
    for (i = 0; i < r->cache->keys.nelts; i++) {
        prefix_len += keys[i].len;
    }

    if (keys[0].len > 0 && keys[0].data[keys[0].len - 1] == '*') {
        prefix_len--;
    }

    if (prefix_len == 0) {
        return NGX_ERROR;
    }

    key_prefix.data = ngx_pnalloc(r->pool, prefix_len);
    if (key_prefix.data == NULL) {
        return NGX_ERROR;
    }

    prefix_p = key_prefix.data;
    for (i = 0; i < r->cache->keys.nelts; i++) {
        size_t copy_len;

        copy_len = keys[i].len;
        if (i == 0 && copy_len > 0 && keys[i].data[copy_len - 1] == '*') {
            copy_len--;
        }

        prefix_p = ngx_cpymem(prefix_p, keys[i].data, copy_len);
    }

    key_prefix.len = prefix_len;

    cplcf = ngx_http_get_module_loc_conf(r, ngx_http_cache_pilot_module);
    soft = ngx_http_cache_pilot_request_mode(r, cplcf->conf->soft);
    index_ctx.cache = cache;
    index_ctx.zone = NULL;
    index_ctx.reader = NULL;
    index_ctx.log = r->connection->log;

    /* Index-first path: use key-prefix index to avoid filesystem walk. */
    if (ngx_http_cache_pilot_key_index_ready(r, cache, &pmcf_idx,
            &index_ctx.zone, &index_ctx.reader) == NGX_OK
            && ngx_http_cache_pilot_index_complete(&index_ctx)) {
        idx_paths = NULL;
        if (ngx_http_cache_index_store_collect_paths_by_key_prefix(index_ctx.reader,
                r->pool, &index_ctx.zone->zone_name, &key_prefix,
                &idx_paths, r->connection->log) == NGX_OK
                && idx_paths != NULL && idx_paths->nelts > 0) {
            ngx_log_debug3(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                           "cache_tag wildcard index candidate zone:\"%V\" prefix:\"%V\" matches:%ui",
                           &index_ctx.zone->zone_name, &key_prefix, idx_paths->nelts);

            job = ngx_http_cache_pilot_job_create(r, cache,
                                                  NGX_HTTP_CACHE_PILOT_PURGE_STATS_WILDCARD, soft);
            if (job == NULL) {
                return NGX_ERROR;
            }

            job->paths = idx_paths;
            job->index = index_ctx;

            return ngx_http_cache_pilot_job_start(job);
        }

        ngx_log_debug2(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                       "cache_tag wildcard index empty zone:\"%V\" prefix:\"%V\"",
                       &index_ctx.zone->zone_name, &key_prefix);
    }

#if (NGX_CACHE_PILOT_THREADS)
    /* If a thread pool is available, offload the blocking directory walk.
     * Falls through to the synchronous path when no pool is configured. */
    tp = ngx_http_cache_pilot_thread_pool(r);
    if (tp != NULL) {
        task = ngx_thread_task_alloc(r->pool,
                                     sizeof(ngx_http_cache_pilot_partial_task_ctx_t));
        if (task == NULL) {
            return NGX_ERROR;
        }

        tctx = task->ctx;
        ngx_memzero(tctx, sizeof(ngx_http_cache_pilot_partial_task_ctx_t));
        tctx->request = r;
        tctx->partial.cache = cache;
        tctx->partial.key_len = key.len;
        tctx->partial.soft = soft;

        if (key.len > 0) {
            tctx->partial.key_partial = key.data;
            tctx->partial.key_in_file = ngx_pnalloc(r->pool,
                                                    sizeof(u_char) * key.len);
            if (tctx->partial.key_in_file == NULL) {
                return NGX_ERROR;
            }
        }

        tctx->rc = NGX_ERROR;
        task->handler = ngx_http_cache_pilot_partial_thread;
        task->event.data = tctx;
        task->event.handler = ngx_http_cache_pilot_partial_completion;
        task->event.log = r->connection->log;
        task->event.cancelable = 1;

        if (ngx_thread_task_post(tp, task) != NGX_OK) {
            return NGX_ERROR;
        }

        ngx_add_timer(&task->event, 60000);
        r->main->blocked++;
        r->aio = 1;

        ngx_http_cache_pilot_set_response_path(r,
                                               NGX_HTTP_CACHE_PILOT_PURGE_PATH_FILESYSTEM_FALLBACK);

        return NGX_DONE;
    }
#endif

    /* Without a thread pool the walk runs in batches on the event loop. */
    job = ngx_http_cache_pilot_job_create(r, cache,
                                          NGX_HTTP_CACHE_PILOT_PURGE_STATS_WILDCARD, soft);
    if (job == NULL) {
        return NGX_ERROR;
    }

    job->match.key_len = key.len;

    if (key.len > 0) {
        job->match.key_partial = key.data;
        job->match.key_in_file = ngx_pnalloc(r->pool, sizeof(u_char) * key.len);
        if (job->match.key_in_file == NULL) {
            return NGX_ERROR;
        }
    }

    if (ngx_http_cache_pilot_job_walk(job,
                                      ngx_http_cache_pilot_file_cache_purge_partial) != NGX_OK) {
        return NGX_ERROR;
    }

    ngx_log_debug1(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                   "cache_tag wildcard fallback walk prefix:\"%V\"",
                   &key_prefix);

    ngx_http_cache_pilot_set_response_path(r,
                                           NGX_HTTP_CACHE_PILOT_PURGE_PATH_FILESYSTEM_FALLBACK);

    return ngx_http_cache_pilot_job_start(job);
}

ngx_int_t
ngx_http_cache_pilot_is_partial(ngx_http_request_t *r) {
    ngx_str_t *key;
    ngx_http_cache_t  *c;

    c = r->cache;
    key = c->keys.elts;

    /* Only check the first key */
    return c->keys.nelts > 0
           && key[0].len > 0
           && key[0].data[key[0].len - 1] == '*';
}

ngx_int_t
ngx_http_cache_pilot_dispatch_special(ngx_http_request_t *r,
                                      ngx_http_file_cache_t *cache,
                                      ngx_http_cache_pilot_loc_conf_t *cplcf,
                                      ngx_flag_t *handled) {
    ngx_array_t  *tags;
    ngx_int_t     rc;

    *handled = 0;

    tags = NULL;
    rc = ngx_http_cache_index_request_headers(r, &tags);
    if (rc == NGX_ERROR) {
        return NGX_ERROR;
    }

    /* A tag purge that cannot be done must not turn into another purge. */
    if (rc == NGX_ABORT) {
        ngx_http_cache_pilot_set_decline_reason(r,
                                                ngx_http_cache_index_location_enabled(cplcf)
                                                ? NGX_HTTP_CACHE_PILOT_DECLINE_NO_TAGS
                                                : NGX_HTTP_CACHE_PILOT_DECLINE_INDEX_NOT_CONFIGURED);
        *handled = 1;
        return NGX_DECLINED;
    }

    if (rc == NGX_OK) {
        *handled = 1;
        return ngx_http_cache_index_purge(r, cache, tags);
    }

    if (cplcf->conf->purge_all) {
        *handled = 1;
        return ngx_http_cache_pilot_all(r, cache);
    }

    if (ngx_http_cache_pilot_is_partial(r)) {
        ngx_log_debug(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                      "http file cache purge with partial enabled");
        *handled = 1;
        return ngx_http_cache_pilot_partial(r, cache);
    }

    return NGX_OK;
}
