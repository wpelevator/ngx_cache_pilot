/*
 * Cache index runtime.
 *
 * Replaces the Linux-only inotify watcher with an nginx-native hook:
 *
 *  - Log phase handler: fires after the response is fully sent.  If it was
 *    stored in the cache, the SHM index is updated directly from the response
 *    headers - no file re-reading, no inotify FD, no delay.  Subrequests have
 *    no log phase, so a header filter defers theirs to a pool cleanup.
 *
 * Cache manager expirations leave stale index entries; these are cleaned up
 * lazily when a tag purge attempts to delete an already-gone file (ENOENT is
 * already handled gracefully by the purge path).
 *
 * The cold-start bootstrap scan (reading existing cache files from disk) is
 * also handled here through the Linux-specific runtime helpers.
 */

#include "ngx_cache_pilot_internal.h"

#if (NGX_LINUX)
typedef struct {
    ngx_http_cache_index_store_t  *store;
    ngx_http_cache_index_zone_t   *zone;
} ngx_http_cache_index_scan_t;
#endif

static ngx_http_output_header_filter_pt  ngx_http_next_cache_pilot_index_header_filter;
static ngx_http_output_body_filter_pt  ngx_http_next_cache_pilot_index_body_filter;
static ngx_flag_t  ngx_http_cache_pilot_index_filters_installed;

static ngx_int_t ngx_http_cache_pilot_index_header_filter(ngx_http_request_t *r);
static ngx_flag_t ngx_http_cache_pilot_index_response_stored(
    ngx_http_request_t *r);
static ngx_int_t ngx_http_cache_pilot_index_list_tags(ngx_http_request_t *r,
        ngx_http_cache_pilot_loc_conf_t *cplcf, ngx_list_t *headers,
        ngx_array_t *tags);
static ngx_int_t ngx_http_cache_pilot_index_response_tags(
    ngx_http_request_t *r, ngx_http_cache_pilot_loc_conf_t *cplcf,
    ngx_array_t **tags);
static ngx_int_t ngx_http_cache_pilot_index_log_handler(ngx_http_request_t *r);


static ngx_int_t
ngx_http_cache_pilot_index_list_tags(ngx_http_request_t *r,
                                     ngx_http_cache_pilot_loc_conf_t *cplcf, ngx_list_t *headers,
                                     ngx_array_t *tags) {
    ngx_list_part_t  *part;
    ngx_table_elt_t  *header;
    ngx_str_t        *wanted;
    ngx_uint_t        i, j;

    part = &headers->part;
    header = part->elts;
    wanted = cplcf->cache_tag_headers->elts;

    for (i = 0; ; i++) {
        if (i >= part->nelts) {
            if (part->next == NULL) {
                break;
            }
            part = part->next;
            header = part->elts;
            i = 0;
        }

        for (j = 0; j < cplcf->cache_tag_headers->nelts; j++) {
            if (header[i].key.len != wanted[j].len
                    || ngx_strncasecmp(header[i].key.data, wanted[j].data,
                                       wanted[j].len) != 0) {
                continue;
            }

            if (ngx_http_cache_index_extract_header(r->pool, &wanted[j],
                                                    header[i].value.data, header[i].value.len,
                                                    tags, r->connection->log) != NGX_OK) {
                return NGX_ERROR;
            }
        }
    }

    return NGX_OK;
}


/*
 * Tags of a stored response: the upstream headers, which include those hidden
 * from the client, plus headers added by nginx itself.
 */
static ngx_int_t
ngx_http_cache_pilot_index_response_tags(ngx_http_request_t *r,
        ngx_http_cache_pilot_loc_conf_t *cplcf, ngx_array_t **tags) {
    *tags = ngx_array_create(r->pool, 4, sizeof(ngx_str_t));
    if (*tags == NULL) {
        return NGX_ERROR;
    }

    if (ngx_http_cache_pilot_index_list_tags(r, cplcf,
            &r->upstream->headers_in.headers, *tags) != NGX_OK) {
        return NGX_ERROR;
    }

    return ngx_http_cache_pilot_index_list_tags(r, cplcf,
            &r->headers_out.headers, *tags);
}


/*
 * "updated" is also set when nginx discards the temporary file, so repeat the
 * rule ngx_http_upstream_process_request() uses to keep a response.
 */
static ngx_flag_t
ngx_http_cache_pilot_index_response_stored(ngx_http_request_t *r) {
    ngx_event_pipe_t  *p;

    p = r->upstream->pipe;
    if (p == NULL) {
        return 0;
    }

    if (p->upstream_done) {
        return 1;
    }

    return p->upstream_eof && p->length == -1
           && (r->upstream->headers_in.content_length_n == -1
               || r->upstream->headers_in.content_length_n
               == p->temp_file->offset - (off_t) r->cache->body_start);
}

/*
 * nginx keeps the expiry of a stored response in its file and leaves the node's
 * valid_sec for cached errors, so record it on the node for the stats.  The node
 * is looked up again by key, as it is not held once the request is finalized.
 * The expiry is only written over the value seen before, so that a soft purge
 * or a newer response made in the meantime stands.
 */
static void
ngx_http_cache_pilot_set_expiry(ngx_http_cache_t *c, time_t before,
                                time_t expiry) {
    ngx_http_file_cache_node_t  *node;

    ngx_shmtx_lock(&c->file_cache->shpool->mutex);

    node = ngx_http_cache_pilot_lookup(c->file_cache, c->key);
    if (node != NULL && node->exists && !node->error
            && node->valid_sec == before) {
        node->valid_sec = expiry > 0 ? expiry : NGX_HTTP_CACHE_PILOT_EXPIRED;
    }

    ngx_shmtx_unlock(&c->file_cache->shpool->mutex);
}

/*
 * Runs with the response header, while the node is held.  A hit can only fill a
 * gap, and takes the expiry from the file: c->valid_sec has been recalculated
 * from the stored headers by then.
 */
static void
ngx_http_cache_pilot_expiry_start(ngx_http_request_t *r) {
    ngx_http_cache_t                    *c;
    ngx_http_file_cache_header_t        *h;
    ngx_http_cache_pilot_request_ctx_t  *ctx;

    c = r->cache;
    if (c == NULL || c->file_cache == NULL || r->upstream == NULL
            || c->updated || c->node == NULL) {
        return;
    }

    if (r->cached
            && r->upstream->cache_status != NGX_HTTP_CACHE_REVALIDATED) {
        if (c->node->valid_sec == 0 && c->buf != NULL) {
            h = (ngx_http_file_cache_header_t *) c->buf->start;
            ngx_http_cache_pilot_set_expiry(c, 0, h->valid_sec);
        }

        return;
    }

    ctx = ngx_http_cache_pilot_get_request_ctx(r);
    if (ctx != NULL) {
        ctx->expiry_before = c->node->valid_sec;
        ctx->expiry_pending = 1;
    }
}

/*
 * Records a new expiry once: with the first output after the response is stored,
 * or at the end of the request.  A revalidated response has its new expiry only
 * at the end.
 */
static void
ngx_http_cache_pilot_expiry_finish(ngx_http_request_t *r, ngx_flag_t final) {
    ngx_http_cache_t                    *c;
    ngx_http_cache_pilot_request_ctx_t  *ctx;

    c = r->cache;
    ctx = ngx_http_get_module_ctx(r, ngx_http_cache_pilot_module);
    if (c == NULL || r->upstream == NULL || ctx == NULL
            || !ctx->expiry_pending) {
        return;
    }

    if (r->upstream->cache_status == NGX_HTTP_CACHE_REVALIDATED) {
        if (!final) {
            return;
        }

    } else if (r->cached || !c->updated || !r->upstream->cacheable
               || !ngx_http_cache_pilot_index_response_stored(r)) {
        return;
    }

    ctx->expiry_pending = 0;
    ngx_http_cache_pilot_set_expiry(c, ctx->expiry_before, c->valid_sec);
}

/*
 * Commit the SHM index entry for a freshly written cache file.  This happens
 * after the response is sent; the SHM write is in-memory and fast.
 *
 * Only requests that stored a response are indexed.  Cache hits, uncacheable
 * responses and purge requests must leave the existing entry alone.
 */
static void
ngx_http_cache_pilot_index_write(ngx_http_request_t *r, ngx_uint_t mode) {
#if (NGX_LINUX)
    ngx_http_cache_pilot_request_ctx_t  *ctx;
    ngx_http_cache_pilot_loc_conf_t  *cplcf;
    ngx_http_cache_index_store_t     *writer;
    ngx_http_cache_index_zone_t      *zone;
    ngx_http_upstream_t              *u;
    ngx_array_t                      *tags;
    ngx_str_t                         cache_key;
    ngx_str_t                        *key_parts;
    ngx_str_t                         zone_name;
    size_t                            key_len;
    ngx_uint_t                        i;

    u = r->upstream;

    if (r->cache == NULL || r->cache->file.name.len == 0 || u == NULL
            || !u->cacheable) {
        return;
    }

    if (mode == NGX_HTTP_CACHE_INDEX_STORED
            && (!r->cache->updated
                || !ngx_http_cache_pilot_index_response_stored(r))) {
        return;
    }

    cplcf = ngx_http_get_module_loc_conf(r, ngx_http_cache_pilot_module);
    if (!ngx_http_cache_index_location_enabled(cplcf)) {
        return;
    }

    zone = ngx_http_cache_index_lookup_zone(r->cache->file_cache);
    if (zone == NULL) {
        return;
    }

    if (ngx_http_cache_pilot_index_response_tags(r, cplcf, &tags) != NGX_OK) {
        return;
    }

    zone_name = zone->zone_name;

    writer = ngx_http_cache_index_store_writer();
    ctx = ngx_http_cache_pilot_get_request_ctx(r);
    if (writer == NULL || ctx == NULL) {
        return;
    }

    /* Assemble the full cache key by concatenating all key components.
     * This matches the "KEY: ..." line written into the cache file header. */
    key_len = 0;
    key_parts = r->cache->keys.elts;
    for (i = 0; i < r->cache->keys.nelts; i++) {
        key_len += key_parts[i].len;
    }

    cache_key.data = ngx_pnalloc(r->pool, key_len + 1);
    if (cache_key.data == NULL) {
        return;
    }

    cache_key.len = 0;
    for (i = 0; i < r->cache->keys.nelts; i++) {
        ngx_memcpy(cache_key.data + cache_key.len,
                   key_parts[i].data, key_parts[i].len);
        cache_key.len += key_parts[i].len;
    }
    cache_key.data[cache_key.len] = '\0';

    ngx_log_debug2(NGX_LOG_DEBUG_HTTP, r->connection->log, 0,
                   "cache_tag index update zone:\"%V\" path:\"%V\"",
                   &zone_name, &r->cache->file.name);

    if (ngx_http_cache_index_store_upsert_file_meta(writer, &zone_name,
            &r->cache->file.name, &cache_key,
            ngx_time(), 0, tags, mode, &ctx->index_seq,
            r->connection->log) != NGX_OK) {
        ngx_log_error(NGX_LOG_ERR, r->connection->log, 0,
                      "cache_tag index update failed for \"%V\"",
                      &r->cache->file.name);
    }

    ctx->index_done = mode == NGX_HTTP_CACHE_INDEX_STORED;
#else
    (void) r;
    (void) mode;
#endif
}


static void
ngx_http_cache_pilot_index_commit(ngx_http_request_t *r) {
    ngx_http_cache_pilot_request_ctx_t  *ctx;

    ngx_http_cache_pilot_expiry_finish(r, 1);

    ctx = ngx_http_get_module_ctx(r, ngx_http_cache_pilot_module);
    if (ctx != NULL && ctx->index_done) {
        return;
    }

    ngx_http_cache_pilot_index_write(r, NGX_HTTP_CACHE_INDEX_STORED);
}


#if (NGX_LINUX)

/*
 * Called as a response from the upstream is passed on.  nginx stores the file
 * without telling modules, and a slow client can hold the request open long
 * after that, so the entry is announced with the first output, before the file
 * can be in place, and confirmed as soon as it is seen to be stored.
 */
static void
ngx_http_cache_pilot_index_output(ngx_http_request_t *r) {
    ngx_http_cache_pilot_request_ctx_t  *ctx;

    if (r->cache == NULL || r->cached || r->upstream == NULL
            || r->upstream->pipe == NULL || !r->upstream->cacheable) {
        return;
    }

    ctx = ngx_http_get_module_ctx(r, ngx_http_cache_pilot_module);
    if (ctx != NULL && ctx->index_done) {
        return;
    }

    if (r->cache->updated && ngx_http_cache_pilot_index_response_stored(r)) {
        ngx_http_cache_pilot_index_write(r, NGX_HTTP_CACHE_INDEX_STORED);

    } else if (ctx == NULL || ctx->index_seq == 0) {
        ngx_http_cache_pilot_index_write(r, NGX_HTTP_CACHE_INDEX_PENDING);
    }
}

#endif


static ngx_int_t
ngx_http_cache_pilot_index_log_handler(ngx_http_request_t *r) {
    ngx_http_cache_pilot_index_commit(r);

    return NGX_OK;
}


static void
ngx_http_cache_pilot_index_cleanup(void *data) {
    ngx_http_cache_pilot_index_commit(*(ngx_http_request_t **) data);
}


/*
 * Subrequests (slices, SSI includes, background updates) fill the cache but
 * skip the log phase, so commit theirs when the request pool is destroyed.
 */
static ngx_int_t
ngx_http_cache_pilot_index_header_filter(ngx_http_request_t *r) {
    ngx_pool_cleanup_t   *cln;

    ngx_http_cache_pilot_expiry_start(r);

    if (r != r->main && r->cache != NULL && r->upstream != NULL
            && r->upstream->cacheable) {
        cln = ngx_pool_cleanup_add(r->pool, sizeof(ngx_http_request_t *));
        if (cln == NULL) {
            return NGX_ERROR;
        }

        *(ngx_http_request_t **) cln->data = r;
        cln->handler = ngx_http_cache_pilot_index_cleanup;
    }

    return ngx_http_next_cache_pilot_index_header_filter(r);
}


static ngx_int_t
ngx_http_cache_pilot_index_body_filter(ngx_http_request_t *r, ngx_chain_t *in) {
    ngx_http_cache_pilot_expiry_finish(r, 0);

#if (NGX_LINUX)
    ngx_http_cache_pilot_index_output(r);
#endif

    return ngx_http_next_cache_pilot_index_body_filter(r, in);
}


/*
 * Register the log phase handler.
 * Called from the postconfiguration slot in the module context.
 */
ngx_int_t
ngx_http_cache_pilot_index_postconfiguration(ngx_conf_t *cf) {
    ngx_http_handler_pt        *h;
    ngx_http_core_main_conf_t  *cmcf;

    /* Parsing a configuration rebuilds the filter chain without ours. */
    ngx_http_cache_pilot_index_filters_installed = 0;

    cmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_core_module);

    h = ngx_array_push(&cmcf->phases[NGX_HTTP_LOG_PHASE].handlers);
    if (h == NULL) {
        return NGX_ERROR;
    }

    *h = ngx_http_cache_pilot_index_log_handler;

    return NGX_OK;
}


/*
 * The header filter cannot be installed from postconfiguration: the module runs
 * before nginx's own header filter module, which starts the chain afresh.
 */
void
ngx_http_cache_pilot_index_init_filters(void) {
    if (ngx_http_cache_pilot_index_filters_installed) {
        return;
    }

    ngx_http_cache_pilot_index_filters_installed = 1;
    ngx_http_next_cache_pilot_index_header_filter = ngx_http_top_header_filter;
    ngx_http_top_header_filter = ngx_http_cache_pilot_index_header_filter;
    ngx_http_next_cache_pilot_index_body_filter = ngx_http_top_body_filter;
    ngx_http_top_body_filter = ngx_http_cache_pilot_index_body_filter;
}


#if (NGX_LINUX)

static ngx_http_cache_index_watch_runtime_t ngx_http_cache_index_watch_runtime;
static ngx_connection_t  ngx_http_cache_index_dummy_connection;

static void ngx_http_cache_index_zone_insert(ngx_rbtree_node_t *temp,
        ngx_rbtree_node_t *node, ngx_rbtree_node_t *sentinel);
static ngx_http_cache_index_zone_index_t *ngx_http_cache_index_lookup_zone_index(
    ngx_http_file_cache_t *cache);
static void ngx_http_cache_index_zone_state_cache_set(ngx_http_file_cache_t *cache,
        ngx_http_cache_index_zone_state_t *state);
static ngx_int_t ngx_http_cache_index_zone_state_cache_sync(ngx_cycle_t *cycle,
        ngx_http_cache_pilot_main_conf_t *pmcf);
static ngx_int_t ngx_http_cache_index_scan_file(void *data, int dirfd,
        const char *name, ngx_str_t *path, ngx_log_t *log);
static ngx_int_t ngx_http_cache_index_runtime_init_zones(
    ngx_cycle_t *cycle, ngx_http_cache_pilot_main_conf_t *pmcf);
static ngx_int_t ngx_http_cache_index_try_bootstrap_zones(ngx_cycle_t *cycle,
        ngx_http_cache_pilot_main_conf_t *pmcf);

ngx_http_cache_index_zone_t *
ngx_http_cache_index_lookup_zone(ngx_http_file_cache_t *cache) {
    ngx_http_cache_index_zone_index_t  *index;

    index = ngx_http_cache_index_lookup_zone_index(cache);
    if (index == NULL) {
        return NULL;
    }

    return index->zone;
}

ngx_flag_t
ngx_http_cache_index_zone_bootstrap_complete(ngx_http_file_cache_t *cache) {
    ngx_http_cache_index_zone_index_t *index;

    index = ngx_http_cache_index_lookup_zone_index(cache);
    if (index == NULL) {
        return 0;
    }

    return index->bootstrap_complete;
}

ngx_flag_t
ngx_http_cache_index_zone_bootstrap_complete_sync(
    ngx_http_cache_pilot_main_conf_t *pmcf,
    ngx_http_file_cache_t *cache,
    ngx_log_t *log) {
    ngx_http_cache_index_zone_t        *zone;
    ngx_http_cache_index_store_t       *reader;
    ngx_http_cache_index_zone_state_t   state;

    if (ngx_http_cache_index_zone_bootstrap_complete(cache)) {
        return 1;
    }

    if (pmcf == NULL || cache == NULL) {
        return 0;
    }

    zone = ngx_http_cache_index_lookup_zone(cache);
    if (zone == NULL) {
        return 0;
    }

    reader = ngx_http_cache_index_store_reader(pmcf, log);
    if (reader == NULL) {
        return 0;
    }

    state.bootstrap_complete = 0;
    state.last_bootstrap_at = 0;
    state.last_updated_at = 0;

    if (ngx_http_cache_index_store_get_zone_state(reader, &zone->zone_name,
            &state, log) != NGX_OK) {
        return 0;
    }

    ngx_http_cache_index_zone_state_cache_set(cache, &state);

    return state.bootstrap_complete ? 1 : 0;
}

static void
ngx_http_cache_index_zone_insert(ngx_rbtree_node_t *temp, ngx_rbtree_node_t *node,
                                 ngx_rbtree_node_t *sentinel) {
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

        if (((ngx_http_cache_index_zone_index_t *) node)->zone->cache
                < ((ngx_http_cache_index_zone_index_t *) temp)->zone->cache) {
            if (temp->left == sentinel) {
                temp->left = node;
                break;
            }
            temp = temp->left;
        } else {
            if (temp->right == sentinel) {
                temp->right = node;
                break;
            }
            temp = temp->right;
        }
    }

    node->parent = temp;
    node->left = sentinel;
    node->right = sentinel;
    ngx_rbt_red(node);
}

static ngx_http_cache_index_zone_index_t *
ngx_http_cache_index_lookup_zone_index(ngx_http_file_cache_t *cache) {
    ngx_rbtree_node_t                *node, *sentinel;
    ngx_rbtree_key_t                  key;
    ngx_http_cache_index_zone_index_t *index;

    node = ngx_http_cache_index_watch_runtime.zone_index.root;
    sentinel = ngx_http_cache_index_watch_runtime.zone_index.sentinel;
    key = (ngx_rbtree_key_t)(uintptr_t) cache;

    while (node != sentinel) {
        if (key < node->key) {
            node = node->left;
            continue;
        }

        if (key > node->key) {
            node = node->right;
            continue;
        }

        index = (ngx_http_cache_index_zone_index_t *) node;
        if (index->zone->cache == cache) {
            return index;
        }

        node = cache < index->zone->cache ? node->left : node->right;
    }

    return NULL;
}

static ngx_int_t
ngx_http_cache_index_scan_file(void *data, int dirfd, const char *name,
                               ngx_str_t *path, ngx_log_t *log) {
    ngx_http_cache_index_scan_t  *scan = data;

    if (ngx_http_cache_index_store_process_file(scan->store,
            &scan->zone->zone_name, dirfd, name, path, scan->zone->headers, log)
            == NGX_ERROR) {
        return NGX_ABORT;
    }

    return NGX_OK;
}


/*
 * Bootstrap runs in one process, a batch of files per timer tick.  In a
 * single-process setup nothing is being served yet, so it runs to completion.
 */
static void
ngx_http_cache_index_bootstrap_timer_handler(ngx_event_t *ev) {
    ngx_cycle_t                      *cycle;
    ngx_http_cache_pilot_main_conf_t *pmcf;
    ngx_int_t                         rc;

    cycle = ngx_http_cache_index_watch_runtime.cycle;
    if (cycle == NULL || ngx_exiting) {
        return;
    }

    pmcf = ngx_http_cycle_get_module_main_conf(cycle, ngx_http_cache_pilot_module);

    rc = ngx_http_cache_index_try_bootstrap_zones(cycle, pmcf);

    if (rc == NGX_BUSY) {
        ngx_add_timer(ev, 1);

    } else if (rc == NGX_ERROR) {
        ngx_log_error(NGX_LOG_ERR, cycle->log, 0,
                      "cache_tag deferred bootstrap failed; will not retry");
    }
}


static void
ngx_http_cache_index_sweep_timer_handler(ngx_event_t *ev) {
    ngx_cycle_t                      *cycle;
    ngx_http_cache_pilot_main_conf_t *pmcf;
    ngx_http_cache_index_store_t     *writer;
    ngx_http_cache_index_zone_t      *zone;
    ngx_uint_t                        i;

    cycle = ngx_http_cache_index_watch_runtime.cycle;
    writer = ngx_http_cache_index_store_writer();
    if (cycle == NULL || writer == NULL || ngx_exiting) {
        return;
    }

    pmcf = ngx_http_cycle_get_module_main_conf(cycle, ngx_http_cache_pilot_module);
    zone = pmcf->zones->elts;

    for (i = 0; i < pmcf->zones->nelts; i++) {
        ngx_http_cache_index_store_sweep(writer, &zone[i].zone_name,
                                         NGX_HTTP_CACHE_PILOT_BATCH);
    }

    ngx_add_timer(ev, 1000);
}


static void
ngx_http_cache_index_start_timer(ngx_event_t *ev, ngx_event_handler_pt handler,
                                 ngx_log_t *log, ngx_msec_t delay) {
    ev->handler = handler;
    ev->log = log;
    /* Do not hold up a graceful shutdown. */
    ev->cancelable = 1;
    /* Timer debug logging reads the descriptor of a connection. */
    ngx_http_cache_index_dummy_connection.fd = (ngx_socket_t) -1;
    ev->data = &ngx_http_cache_index_dummy_connection;
    ngx_add_timer(ev, delay);
}


ngx_int_t
ngx_http_cache_index_init_runtime(ngx_cycle_t *cycle,
                                  ngx_http_cache_pilot_main_conf_t *pmcf) {
    ngx_int_t  rc;

    ngx_memzero(&ngx_http_cache_index_watch_runtime,
                sizeof(ngx_http_cache_index_watch_runtime));

    ngx_rbtree_init(&ngx_http_cache_index_watch_runtime.zone_index,
                    &ngx_http_cache_index_watch_runtime.zone_sentinel,
                    (ngx_rbtree_insert_pt) ngx_http_cache_index_zone_insert);

    ngx_http_cache_index_watch_runtime.cycle = cycle;

    if (ngx_http_cache_index_runtime_init_zones(cycle, pmcf) != NGX_OK) {
        return NGX_ERROR;
    }

    if (ngx_http_cache_index_store_runtime_init(cycle, pmcf, 1) != NGX_OK) {
        return NGX_ERROR;
    }

    if (ngx_http_cache_index_zone_state_cache_sync(cycle, pmcf) != NGX_OK) {
        return NGX_ERROR;
    }

    /* One process builds and maintains the index; the others only use it. */
    if (ngx_process != NGX_PROCESS_SINGLE
            && (ngx_process != NGX_PROCESS_WORKER || ngx_worker != 0)) {
        return NGX_OK;
    }

    if (pmcf == NULL || pmcf->zones == NULL || pmcf->zones->nelts == 0) {
        return NGX_OK;
    }

    /*
     * A master process leaves bootstrap to a timer, so that the worker serves
     * requests meanwhile.  It reads the files itself, so it does not wait for
     * the cache loader.
     */
    if (ngx_process == NGX_PROCESS_SINGLE) {
        do {
            rc = ngx_http_cache_index_try_bootstrap_zones(cycle, pmcf);
        } while (rc == NGX_BUSY);

        if (rc == NGX_ERROR) {
            return NGX_ERROR;
        }

    } else {
        ngx_http_cache_index_start_timer(
            &ngx_http_cache_index_watch_runtime.bootstrap_ev,
            ngx_http_cache_index_bootstrap_timer_handler, cycle->log, 1);
    }

    ngx_http_cache_index_start_timer(
        &ngx_http_cache_index_watch_runtime.sweep_ev,
        ngx_http_cache_index_sweep_timer_handler, cycle->log, 1000);

    ngx_http_cache_index_watch_runtime.initialized = 1;

    return NGX_OK;
}

/*
 * Bootstrap is now driven by a timer started in ngx_http_cache_index_init_runtime().
 * This function is kept as a cheap guard so callers compile without change.
 */
ngx_int_t
ngx_http_cache_index_flush_pending(ngx_cycle_t *cycle) {
    (void) cycle;
    return NGX_OK;
}

void
ngx_http_cache_index_shutdown_runtime(void) {
    if (ngx_http_cache_index_watch_runtime.bootstrap_ev.timer_set) {
        ngx_del_timer(&ngx_http_cache_index_watch_runtime.bootstrap_ev);
    }

    if (ngx_http_cache_index_watch_runtime.sweep_ev.timer_set) {
        ngx_del_timer(&ngx_http_cache_index_watch_runtime.sweep_ev);
    }

    if (ngx_http_cache_index_watch_runtime.walker != NULL) {
        ngx_http_cache_pilot_walk_close(
            ngx_http_cache_index_watch_runtime.walker);
    }

    ngx_http_cache_index_store_runtime_shutdown();

    ngx_memzero(&ngx_http_cache_index_watch_runtime,
                sizeof(ngx_http_cache_index_watch_runtime));
}

static ngx_int_t
ngx_http_cache_index_runtime_init_zones(ngx_cycle_t *cycle,
                                        ngx_http_cache_pilot_main_conf_t *pmcf) {
    ngx_http_cache_index_zone_t        *zone;
    ngx_http_cache_index_zone_index_t  *index;
    ngx_uint_t                          i;

    if (pmcf == NULL || pmcf->zones == NULL) {
        return NGX_OK;
    }

    zone = pmcf->zones->elts;
    for (i = 0; i < pmcf->zones->nelts; i++) {
        index = ngx_pcalloc(cycle->pool, sizeof(ngx_http_cache_index_zone_index_t));
        if (index == NULL) {
            return NGX_ERROR;
        }

        index->zone = &zone[i];
        index->bootstrap_complete = 0;
        index->last_bootstrap_at = 0;
        index->last_updated_at = 0;
        index->node.key = (ngx_rbtree_key_t)(uintptr_t) zone[i].cache;
        ngx_rbtree_insert(&ngx_http_cache_index_watch_runtime.zone_index,
                          &index->node);
    }

    return NGX_OK;
}

static void
ngx_http_cache_index_zone_state_cache_set(ngx_http_file_cache_t *cache,
        ngx_http_cache_index_zone_state_t *state) {
    ngx_http_cache_index_zone_index_t *index;

    if (cache == NULL || state == NULL) {
        return;
    }

    index = ngx_http_cache_index_lookup_zone_index(cache);
    if (index == NULL) {
        return;
    }

    index->bootstrap_complete = state->bootstrap_complete;
    index->last_bootstrap_at = state->last_bootstrap_at;
    index->last_updated_at = state->last_updated_at;
}

static ngx_int_t
ngx_http_cache_index_zone_state_cache_sync(ngx_cycle_t *cycle,
        ngx_http_cache_pilot_main_conf_t *pmcf) {
    ngx_http_cache_index_store_t       *reader;
    ngx_http_cache_index_zone_t        *zone;
    ngx_http_cache_index_zone_state_t   state;
    ngx_uint_t                          i;

    if (pmcf == NULL || pmcf->zones == NULL || pmcf->zones->nelts == 0) {
        return NGX_OK;
    }

    zone = pmcf->zones->elts;

    reader = ngx_http_cache_index_store_reader(pmcf, cycle->log);
    if (reader == NULL) {
        ngx_log_error(NGX_LOG_NOTICE, cycle->log, 0,
                      "cache_tag: index reader not ready at startup, "
                      "assuming zones are not bootstrapped yet");

        state.bootstrap_complete = 0;
        state.last_bootstrap_at = 0;
        state.last_updated_at = 0;

        for (i = 0; i < pmcf->zones->nelts; i++) {
            if (zone[i].cache == NULL) {
                continue;
            }

            ngx_http_cache_index_zone_state_cache_set(zone[i].cache, &state);
        }

        return NGX_OK;
    }

    for (i = 0; i < pmcf->zones->nelts; i++) {
        if (zone[i].cache == NULL) {
            continue;
        }

        state.bootstrap_complete = 0;
        state.last_bootstrap_at = 0;
        state.last_updated_at = 0;
        if (ngx_http_cache_index_store_get_zone_state(reader, &zone[i].zone_name,
                &state, cycle->log) != NGX_OK) {
            ngx_log_error(NGX_LOG_WARN, cycle->log, 0,
                          "cache_tag: cannot read initial zone state for \"%V\", "
                          "assuming not bootstrapped", &zone[i].zone_name);
            state.bootstrap_complete = 0;
            state.last_bootstrap_at = 0;
            state.last_updated_at = 0;
        }

        ngx_http_cache_index_zone_state_cache_set(zone[i].cache, &state);
    }

    return NGX_OK;
}

/*
 * Bootstrap one batch of the current zone.  Returns:
 *   NGX_OK     – all zones are bootstrapped (or none need it)
 *   NGX_BUSY   – there is more to do now
 *   NGX_ERROR  – a fatal store error occurred
 */
static ngx_int_t
ngx_http_cache_index_try_bootstrap_zones(ngx_cycle_t *cycle,
        ngx_http_cache_pilot_main_conf_t *pmcf) {
    ngx_http_cache_index_watch_runtime_t  *rt;
    ngx_http_cache_index_zone_t           *zone;
    ngx_http_cache_index_store_t          *writer;
    ngx_http_cache_index_zone_state_t      state;
    ngx_http_cache_index_scan_t            scan;
    ngx_int_t                              rc;

    writer = ngx_http_cache_index_store_writer();
    if (writer == NULL || pmcf == NULL || pmcf->zones == NULL) {
        return NGX_OK;
    }

    rt = &ngx_http_cache_index_watch_runtime;

    for (/* void */ ; rt->bootstrap_zone < pmcf->zones->nelts;
                    rt->bootstrap_zone++) {
        zone = (ngx_http_cache_index_zone_t *) pmcf->zones->elts
               + rt->bootstrap_zone;

        if (zone->cache == NULL || zone->cache->path == NULL) {
            continue;
        }

        if (ngx_http_cache_index_store_get_zone_state(writer, &zone->zone_name,
                &state, cycle->log) != NGX_OK) {
            return NGX_ERROR;
        }

        /* A zone that lost entries stays unready until it is recreated. */
        if (state.incomplete || state.bootstrap_complete) {
            ngx_http_cache_index_zone_state_cache_set(zone->cache, &state);
            continue;
        }

        if (rt->walker == NULL) {
            ngx_log_error(NGX_LOG_NOTICE, cycle->log, 0,
                          "cache_tag bootstrap zone \"%V\"", &zone->zone_name);

            rt->walker = ngx_http_cache_pilot_walk_open(&zone->cache->path->name,
                         cycle->log);
            if (rt->walker == NULL) {
                continue;
            }
        }

        scan.store = writer;
        scan.zone = zone;

        rc = ngx_http_cache_pilot_walk_step(rt->walker,
                                            NGX_HTTP_CACHE_PILOT_BATCH,
                                            ngx_http_cache_index_scan_file,
                                            &scan, cycle->log);
        if (rc == NGX_AGAIN) {
            return NGX_BUSY;
        }

        ngx_http_cache_pilot_walk_close(rt->walker);
        rt->walker = NULL;

        /*
         * A zone that cannot be indexed, usually because the index zone is
         * too small, stays unready: purges walk the cache instead.  It must
         * not stop the process.
         */
        if (rc != NGX_OK) {
            ngx_log_error(NGX_LOG_ERR, cycle->log, 0,
                          "cache_tag bootstrap failed for zone \"%V\", "
                          "consider a larger cache_pilot_index_zone_size",
                          &zone->zone_name);
            continue;
        }

        state.bootstrap_complete = 1;
        state.last_bootstrap_at = ngx_time();
        state.last_updated_at = state.last_bootstrap_at;
        if (ngx_http_cache_index_store_set_zone_state(writer, &zone->zone_name,
                &state, cycle->log) != NGX_OK) {
            continue;
        }

        ngx_http_cache_index_zone_state_cache_set(zone->cache, &state);

        ngx_log_error(NGX_LOG_NOTICE, cycle->log, 0,
                      "cache_tag bootstrap finished for zone \"%V\"",
                      &zone->zone_name);
    }

    return NGX_OK;
}

#endif
