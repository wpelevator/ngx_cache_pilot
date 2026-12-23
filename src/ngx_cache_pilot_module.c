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

#include "ngx_cache_pilot_internal.h"


char        *ngx_http_cache_pilot_mode_header_conf(ngx_conf_t *cf,
        ngx_command_t *cmd, void *conf);
ngx_int_t   ngx_http_cache_pilot_enabled(ngx_http_request_t *r,
        ngx_http_cache_pilot_conf_t *cpcf);
static ngx_flag_t ngx_http_cache_pilot_location_uses_cache(
    ngx_conf_t *cf);
static ngx_int_t ngx_http_cache_pilot_value_enabled(ngx_str_t *value);
void       *ngx_http_cache_pilot_create_main_conf(ngx_conf_t *cf);
char       *ngx_http_cache_pilot_init_main_conf(ngx_conf_t *cf, void *conf);
void       *ngx_http_cache_pilot_create_loc_conf(ngx_conf_t *cf);
char       *ngx_http_cache_pilot_merge_loc_conf(ngx_conf_t *cf,
        void *parent, void *child);
static ngx_int_t ngx_http_cache_pilot_init_module(ngx_cycle_t *cycle);
ngx_int_t   ngx_http_cache_pilot_init_process(ngx_cycle_t *cycle);
void        ngx_http_cache_pilot_exit_process(ngx_cycle_t *cycle);


static ngx_conf_enum_t  ngx_http_cache_pilot_response_types[] = {
    { ngx_string("json"), NGX_RESPONSE_TYPE_JSON },
    { ngx_string("text"), NGX_RESPONSE_TYPE_TEXT },
    { ngx_null_string,    0 }
};

static ngx_command_t  ngx_http_cache_pilot_module_commands[] = {
    {
        ngx_string("cache_pilot_index_zone_size"),
        NGX_HTTP_MAIN_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_size_slot,
        NGX_HTTP_MAIN_CONF_OFFSET,
        offsetof(ngx_http_cache_pilot_main_conf_t, index_shm_size),
        NULL
    },
    {
        ngx_string("cache_pilot_tag_headers"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_1MORE,
        ngx_http_cache_index_headers_conf,
        NGX_HTTP_LOC_CONF_OFFSET,
        0,
        NULL
    },
    {
        ngx_string("cache_pilot_index"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_cache_pilot_loc_conf_t, cache_index),
        NULL
    },
# if (NGX_HTTP_FASTCGI)
    {
        ngx_string("fastcgi_cache_purge"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_1MORE,
        ngx_http_fastcgi_cache_purge_conf,
        NGX_HTTP_LOC_CONF_OFFSET,
        0,
        NULL
    },
# endif /* NGX_HTTP_FASTCGI */

# if (NGX_HTTP_PROXY)
    {
        ngx_string("proxy_cache_purge"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_1MORE,
        ngx_http_proxy_cache_purge_conf,
        NGX_HTTP_LOC_CONF_OFFSET,
        0,
        NULL
    },
# endif /* NGX_HTTP_PROXY */

# if (NGX_HTTP_SCGI)
    {
        ngx_string("scgi_cache_purge"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_1MORE,
        ngx_http_scgi_cache_purge_conf,
        NGX_HTTP_LOC_CONF_OFFSET,
        0,
        NULL
    },
# endif /* NGX_HTTP_SCGI */

# if (NGX_HTTP_UWSGI)
    {
        ngx_string("uwsgi_cache_purge"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_1MORE,
        ngx_http_uwsgi_cache_purge_conf,
        NGX_HTTP_LOC_CONF_OFFSET,
        0,
        NULL
    },
# endif /* NGX_HTTP_UWSGI */


    {
        ngx_string("cache_pilot_purge_response_type"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_enum_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_cache_pilot_loc_conf_t, resptype),
        &ngx_http_cache_pilot_response_types
    },
    {
        ngx_string("cache_pilot_purge_mode_header"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_http_cache_pilot_mode_header_conf,
        NGX_HTTP_LOC_CONF_OFFSET,
        0,
        NULL
    },
    {
        ngx_string("cache_pilot_stats"),
        NGX_HTTP_LOC_CONF|NGX_CONF_ANY,
        ngx_http_cache_pilot_stats_conf,
        NGX_HTTP_LOC_CONF_OFFSET,
        0,
        NULL
    },

    ngx_null_command
};

static ngx_http_module_t  ngx_http_cache_pilot_module_ctx = {
    NULL,                                  /* preconfiguration */
    ngx_http_cache_pilot_index_postconfiguration,  /* postconfiguration */

    ngx_http_cache_pilot_create_main_conf, /* create main configuration */
    ngx_http_cache_pilot_init_main_conf,   /* init main configuration */

    NULL,                                  /* create server configuration */
    NULL,                                  /* merge server configuration */

    ngx_http_cache_pilot_create_loc_conf,  /* create location configuration */
    ngx_http_cache_pilot_merge_loc_conf    /* merge location configuration */
};

ngx_module_t  ngx_http_cache_pilot_module = {
    NGX_MODULE_V1,
    &ngx_http_cache_pilot_module_ctx,      /* module context */
    ngx_http_cache_pilot_module_commands,  /* module directives */
    NGX_HTTP_MODULE,                       /* module type */
    NULL,                                  /* init master */
    ngx_http_cache_pilot_init_module,      /* init module */
    ngx_http_cache_pilot_init_process,     /* init process */
    NULL,                                  /* init thread */
    NULL,                                  /* exit thread */
    ngx_http_cache_pilot_exit_process,     /* exit process */
    NULL,                                  /* exit master */
    NGX_MODULE_V1_PADDING
};


char *
ngx_http_cache_pilot_mode_header_conf(ngx_conf_t *cf, ngx_command_t *cmd, void *conf) {
    ngx_http_cache_pilot_loc_conf_t   *cplcf;
    ngx_str_t                         *value;

    (void) cmd;

    cplcf = conf;

    if (cplcf->purge_mode_header.data != NULL && cf->cmd_type == NGX_HTTP_LOC_CONF) {
        return "is duplicate";
    }

    value = cf->args->elts;
    cplcf->purge_mode_header = value[1];

    return NGX_CONF_OK;
}


ngx_int_t
ngx_http_cache_pilot_access_handler(ngx_http_request_t *r) {
    ngx_http_cache_pilot_loc_conf_t   *cplcf;

    cplcf = ngx_http_get_module_loc_conf(r, ngx_http_cache_pilot_module);

    /* Safety check: if conf is not properly initialized, fall through to original handler */
    if (cplcf->conf == NULL || cplcf->conf == NGX_CONF_UNSET_PTR) {
        if (cplcf->original_handler) {
            return cplcf->original_handler(r);
        }
        return NGX_DECLINED;
    }

    if (ngx_http_cache_pilot_enabled(r, cplcf->conf) != NGX_OK) {
        if (cplcf->original_handler) {
            return cplcf->original_handler(r);
        }
        return NGX_DECLINED;
    }

    if (cplcf->handler == NULL) {
        return NGX_HTTP_NOT_FOUND;
    }

    return cplcf->handler(r);
}

ngx_int_t
ngx_http_cache_pilot_enabled(ngx_http_request_t *r,
                             ngx_http_cache_pilot_conf_t *cpcf) {
    ngx_http_complex_value_t  *cv;
    ngx_str_t                  value;
    ngx_uint_t                 i;

    if (cpcf->enable_values == NULL) {
        return NGX_DECLINED;
    }

    cv = cpcf->enable_values->elts;
    for (i = 0; i < cpcf->enable_values->nelts; i++) {
        if (ngx_http_complex_value(r, &cv[i], &value) != NGX_OK) {
            return NGX_DECLINED;
        }

        if (ngx_http_cache_pilot_value_enabled(&value) == NGX_OK) {
            return NGX_OK;
        }
    }

    return NGX_DECLINED;
}

static ngx_int_t
ngx_http_cache_pilot_value_enabled(ngx_str_t *value) {
    if (value->len == 0) {
        return NGX_DECLINED;
    }

    if (value->len == 1 && value->data[0] == '0') {
        return NGX_DECLINED;
    }

    if (value->len == 3
            && ngx_strncasecmp(value->data, (u_char *) "off", 3) == 0) {
        return NGX_DECLINED;
    }

    return NGX_OK;
}
















# if (nginx_version >= 1007009)

/*
 * Based on: ngx_http_upstream.c/ngx_http_upstream_cache_get
 * Copyright (C) Igor Sysoev
 * Copyright (C) Nginx, Inc.
 */
ngx_int_t
ngx_http_cache_pilot_cache_get(ngx_http_request_t *r, ngx_http_upstream_t *u,
                               ngx_http_file_cache_t **cache) {
    ngx_str_t               *name, val;
    ngx_uint_t               i;
    ngx_http_file_cache_t  **caches;

    if (u->conf->cache_zone) {
        *cache = u->conf->cache_zone->data;
        return NGX_OK;
    }

    if (ngx_http_complex_value(r, u->conf->cache_value, &val) != NGX_OK) {
        return NGX_ERROR;
    }

    if (val.len == 0
            || (val.len == 3 && ngx_strncmp(val.data, "off", 3) == 0)) {
        return NGX_DECLINED;
    }

    caches = u->caches->elts;

    for (i = 0; i < u->caches->nelts; i++) {
        name = &caches[i]->shm_zone->shm.name;

        if (name->len == val.len
                && ngx_strncmp(name->data, val.data, val.len) == 0) {
            *cache = caches[i];
            return NGX_OK;
        }
    }

    ngx_log_error(NGX_LOG_ERR, r->connection->log, 0,
                  "cache \"%V\" not found", &val);

    return NGX_ERROR;
}

# endif /* nginx_version >= 1007009 */

ngx_int_t
ngx_http_cache_pilot_init(ngx_http_request_t *r, ngx_http_file_cache_t *cache,
                          ngx_http_complex_value_t *cache_key) {
    ngx_http_cache_t  *c;
    ngx_str_t         *key;
    ngx_int_t          rc;

    rc = ngx_http_discard_request_body(r);
    if (rc != NGX_OK) {
        return NGX_ERROR;
    }

    c = ngx_pcalloc(r->pool, sizeof(ngx_http_cache_t));
    if (c == NULL) {
        return NGX_ERROR;
    }

    rc = ngx_array_init(&c->keys, r->pool, 1, sizeof(ngx_str_t));
    if (rc != NGX_OK) {
        return NGX_ERROR;
    }

    key = ngx_array_push(&c->keys);
    if (key == NULL) {
        return NGX_ERROR;
    }

    rc = ngx_http_complex_value(r, cache_key, key);
    if (rc != NGX_OK) {
        return NGX_ERROR;
    }

    r->cache = c;
    /* The header of a stored response can be as large as the buffer it used. */
    c->body_start = r->upstream != NULL && r->upstream->conf != NULL
                    ? r->upstream->conf->buffer_size : ngx_pagesize;
    c->file_cache = cache;
    c->file.log = r->connection->log;

    ngx_http_file_cache_create_key(r);

    return NGX_OK;
}

static ngx_int_t
ngx_http_cache_pilot_init_module(ngx_cycle_t *cycle) {
    if (ngx_get_conf(cycle->conf_ctx, ngx_http_module) != NULL) {
        ngx_http_cache_pilot_index_init_filters();
        ngx_http_cache_index_store_configure(
            ngx_http_cycle_get_module_main_conf(cycle,
                                                ngx_http_cache_pilot_module),
            cycle->log);
    }

    return NGX_OK;
}

ngx_int_t
ngx_http_cache_pilot_init_process(ngx_cycle_t *cycle) {
    ngx_http_cache_pilot_main_conf_t *pmcf;

    pmcf = ngx_http_cycle_get_module_main_conf(cycle,
            ngx_http_cache_pilot_module);
    if (pmcf == NULL) {
        return NGX_OK;
    }

    /* Covers workers started after a reload that failed. */
    ngx_http_cache_pilot_index_init_filters();

    /* Resolve the metrics pointer from the shm zone (set after shm init). */
    if (pmcf->metrics_zone != NULL) {
        pmcf->metrics = pmcf->metrics_zone->data;
    }

#if !(NGX_LINUX)
    return NGX_OK;
#else
    if (!ngx_http_cache_index_store_configured(pmcf)) {
        return NGX_OK;
    }

    return ngx_http_cache_index_process_init(cycle, pmcf);
#endif
}

void
ngx_http_cache_pilot_exit_process(ngx_cycle_t *cycle) {
    (void) cycle;
    ngx_http_cache_index_process_exit();
}

char *
ngx_http_cache_pilot_conf(ngx_conf_t *cf, ngx_http_cache_pilot_conf_t *cpcf) {
    ngx_http_compile_complex_value_t   ccv;
    ngx_http_complex_value_t          *cv;
    ngx_str_t                         *value;
    ngx_uint_t                         position, last_cond;

    value = cf->args->elts;

    if (cf->args->nelts < 2) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid syntax, expected "
                           "\"string ... [soft] [purge_all]\"");
        return NGX_CONF_ERROR;
    }

    cpcf->enable = 1;
    cpcf->configured = 1;
    position = cf->args->nelts;

    for (;;) {
        if (position > 2 && !cpcf->purge_all
                && ngx_strcmp(value[position - 1].data, "purge_all") == 0) {
            cpcf->purge_all = 1;
            position--;
            continue;
        }

        if (position > 2 && !cpcf->soft
                && ngx_strcmp(value[position - 1].data, "soft") == 0) {
            cpcf->soft = 1;
            position--;
            continue;
        }

        break;
    }

    if (position < 2) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid syntax, expected at least one purge condition before "
                           "\"soft\" or \"purge_all\"");
        return NGX_CONF_ERROR;
    }

    last_cond = position - 1;
    cpcf->enable_values = ngx_array_create(cf->pool, last_cond, sizeof(ngx_http_complex_value_t));
    if (cpcf->enable_values == NULL) {
        return NGX_CONF_ERROR;
    }

    for (position = 1; position <= last_cond; position++) {
        cv = ngx_array_push(cpcf->enable_values);
        if (cv == NULL) {
            return NGX_CONF_ERROR;
        }

        ngx_memzero(&ccv, sizeof(ngx_http_compile_complex_value_t));
        ccv.cf = cf;
        ccv.value = &value[position];
        ccv.complex_value = cv;

        if (ngx_http_compile_complex_value(&ccv) != NGX_OK) {
            return NGX_CONF_ERROR;
        }
    }

    return NGX_CONF_OK;
}

void
ngx_http_cache_pilot_merge_conf(ngx_http_cache_pilot_conf_t *conf,
                                ngx_http_cache_pilot_conf_t *prev) {
    if (conf->enable == NGX_CONF_UNSET) {
        if (prev->enable == 1) {
            conf->enable = prev->enable;
            conf->configured = 0;
            conf->enable_values = prev->enable_values;
            conf->soft = prev->soft;
            conf->purge_all = prev->purge_all;
        } else {
            conf->enable = 0;
            conf->configured = 0;
        }
    }
}

ngx_int_t
ngx_http_cache_pilot_complex_value_set(ngx_http_complex_value_t *cv) {
    return cv->lengths != NULL || cv->value.len != 0;
}

void *
ngx_http_cache_pilot_create_main_conf(ngx_conf_t *cf) {
    ngx_http_cache_pilot_main_conf_t  *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_http_cache_pilot_main_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    conf->zones = ngx_array_create(cf->pool, 4, sizeof(ngx_http_cache_index_zone_t));
    if (conf->zones == NULL) {
        return NULL;
    }

    conf->index_shm_size = NGX_CONF_UNSET_SIZE;

    return conf;
}

char *
ngx_http_cache_pilot_init_main_conf(ngx_conf_t *cf, void *conf) {
    ngx_http_cache_pilot_main_conf_t  *pmcf = conf;

    /* Locations are indexed by default only once the size is chosen. */
    pmcf->index_by_default = pmcf->index_shm_size != NGX_CONF_UNSET_SIZE;
    ngx_conf_init_size_value(pmcf->index_shm_size, NGX_HTTP_CACHE_INDEX_SHM_SIZE);

#if (NGX_LINUX)
    if (ngx_http_cache_index_store_init_conf(cf, pmcf) != NGX_OK) {
        return NGX_CONF_ERROR;
    }
#endif

    if (ngx_http_cache_pilot_metrics_init_conf(cf, pmcf) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    return NGX_CONF_OK;
}

void *
ngx_http_cache_pilot_create_loc_conf(ngx_conf_t *cf) {
    ngx_http_cache_pilot_loc_conf_t  *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_http_cache_pilot_loc_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    /*
     * set by ngx_pcalloc():
     *
     *     conf->*.enable_values = NULL
     *     conf->handler = NULL
     *     conf->original_handler = NULL
     */

# if (NGX_HTTP_FASTCGI)
    conf->fastcgi.enable = NGX_CONF_UNSET;
    conf->fastcgi.configured = NGX_CONF_UNSET;
# endif /* NGX_HTTP_FASTCGI */
# if (NGX_HTTP_PROXY)
    conf->proxy.enable = NGX_CONF_UNSET;
    conf->proxy.configured = NGX_CONF_UNSET;
# endif /* NGX_HTTP_PROXY */
# if (NGX_HTTP_SCGI)
    conf->scgi.enable = NGX_CONF_UNSET;
    conf->scgi.configured = NGX_CONF_UNSET;
# endif /* NGX_HTTP_SCGI */
# if (NGX_HTTP_UWSGI)
    conf->uwsgi.enable = NGX_CONF_UNSET;
    conf->uwsgi.configured = NGX_CONF_UNSET;
# endif /* NGX_HTTP_UWSGI */

    conf->resptype = NGX_CONF_UNSET_UINT;
    conf->protocol = NGX_CONF_UNSET_UINT;
    conf->cache_index = NGX_CONF_UNSET;
    conf->purge_mode_header.len = 0;
    conf->purge_mode_header.data = NULL;

    conf->conf = NGX_CONF_UNSET_PTR;

    return conf;
}

static ngx_flag_t
ngx_http_cache_pilot_location_uses_cache(ngx_conf_t *cf) {
    ngx_http_cache_pilot_protocol_t  *protocol;

    for (protocol = ngx_http_cache_pilot_protocols;
            protocol->module != NULL;
            protocol++) {
        if (protocol->has_cache(protocol->config_loc_conf(cf))) {
            return 1;
        }
    }

    return 0;
}

char *
ngx_http_cache_pilot_merge_loc_conf(ngx_conf_t *cf, void *parent, void *child) {
    ngx_http_cache_pilot_loc_conf_t  *prev = parent;
    ngx_http_cache_pilot_loc_conf_t  *conf = child;
    ngx_http_cache_pilot_main_conf_t *pmcf;
    ngx_http_core_loc_conf_t         *clcf;
    ngx_http_cache_pilot_protocol_t  *protocol;
    ngx_http_cache_pilot_conf_t      *protocol_conf;
    ngx_http_cache_pilot_conf_t      *prev_protocol_conf;
    ngx_str_t                        *header;
    ngx_uint_t                        resptype;
    ngx_flag_t                        has_local_purge_handler;
    ngx_flag_t                        has_matching_upstream_purge;
    ngx_flag_t                        has_matching_cache_purge;
    ngx_flag_t                        has_pass;
    ngx_uint_t                        cache_mask;
    ngx_http_complex_value_t         *cache_key;
    char                             *attach_rc;

    clcf = ngx_http_conf_get_module_loc_conf(cf, ngx_http_core_module);
    pmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_cache_pilot_module);

    /* Stays unset on levels without a cache, so that locations can decide. */
    if (conf->cache_index == NGX_CONF_UNSET) {
        conf->cache_index = prev->cache_index;
    }

    if (conf->cache_index == NGX_CONF_UNSET
            && pmcf->index_by_default
            && ngx_http_cache_index_store_configured(pmcf)
            && ngx_http_cache_pilot_location_uses_cache(cf)) {
        conf->cache_index = 1;
    }

    resptype = conf->resptype;
    ngx_conf_merge_uint_value(conf->resptype, prev->resptype, NGX_RESPONSE_TYPE_JSON);
    conf->resptype_configured = resptype != NGX_CONF_UNSET_UINT;
    ngx_conf_merge_str_value(conf->purge_mode_header, prev->purge_mode_header, "");

    if (conf->cache_tag_headers == NULL) {
        conf->cache_tag_headers = prev->cache_tag_headers;
    }

    if (conf->cache_tag_headers == NULL) {
        conf->cache_tag_headers = ngx_array_create(cf->pool, 2, sizeof(ngx_str_t));
        if (conf->cache_tag_headers == NULL) {
            return NGX_CONF_ERROR;
        }

        header = ngx_array_push(conf->cache_tag_headers);
        if (header == NULL) {
            return NGX_CONF_ERROR;
        }
        ngx_str_set(header, "Surrogate-Key");

        header = ngx_array_push(conf->cache_tag_headers);
        if (header == NULL) {
            return NGX_CONF_ERROR;
        }
        ngx_str_set(header, "Cache-Tag");
    }

    has_local_purge_handler = (conf->conf != NGX_CONF_UNSET_PTR);
    conf->upstream_mask = 0;
    cache_mask = 0;

    for (protocol = ngx_http_cache_pilot_protocols;
            protocol->module != NULL;
            protocol++) {
        void *protocol_loc_conf;

        protocol_conf = ngx_http_cache_pilot_protocol_conf_slot(conf, protocol);
        prev_protocol_conf = ngx_http_cache_pilot_protocol_conf_slot(prev,
                             protocol);

        if (protocol_conf->enable == 1) {
            has_local_purge_handler = 1;
        }

        ngx_http_cache_pilot_merge_conf(protocol_conf, prev_protocol_conf);

        protocol_loc_conf = protocol->config_loc_conf(cf);
        if (protocol->has_pass(protocol_loc_conf)) {
            conf->upstream_mask |= (1U << protocol->id);
        }

        cache_key = protocol->cache_key(protocol_loc_conf);
        if (protocol->has_cache(protocol_loc_conf)
                && ngx_http_cache_pilot_complex_value_set(cache_key)) {
            cache_mask |= (1U << protocol->id);
        }
    }

    /* An "if" copies the parent's upstreams; prefer its own *_pass. */
    if (clcf->noname && (conf->upstream_mask & ~prev->upstream_mask)) {
        conf->upstream_mask &= ~prev->upstream_mask;
    }

    has_matching_upstream_purge = 0;
    has_matching_cache_purge = 0;
    for (protocol = ngx_http_cache_pilot_protocols;
            protocol->module != NULL;
            protocol++) {
        protocol_conf = ngx_http_cache_pilot_protocol_conf_slot(conf, protocol);
        if (!protocol_conf->enable) {
            continue;
        }

        if (conf->upstream_mask & (1U << protocol->id)) {
            has_matching_upstream_purge = 1;
        }

        if (cache_mask & (1U << protocol->id)) {
            has_matching_cache_purge = 1;
        }
    }

    /*
     * A matching upstream wins, then an explicit local directive.  A location
     * without an upstream or a local directive prefers a matching cache
     * protocol before falling back to an inherited purge.
     */
    for (protocol = ngx_http_cache_pilot_protocols;
            protocol->module != NULL;
            protocol++) {
        protocol_conf = ngx_http_cache_pilot_protocol_conf_slot(conf, protocol);
        has_pass = (conf->upstream_mask & (1U << protocol->id)) != 0;

        if (protocol_conf->enable
                && (has_pass
                    || (!has_matching_upstream_purge
                        && protocol_conf->configured == 1)
                    || (conf->upstream_mask == 0 && !has_local_purge_handler
                        && (clcf->noname
                            ? (prev->protocol == protocol->id)
                            : ((cache_mask & (1U << protocol->id))
                               || !has_matching_cache_purge))))) {
            attach_rc = ngx_http_cache_pilot_protocol_attach(
                            cf, conf, clcf, protocol->config_loc_conf(cf),
                            protocol, has_pass, prev->original_handler);
            if (attach_rc != NGX_CONF_OK) {
                return attach_rc;
            }
            if (conf->conf != NGX_CONF_UNSET_PTR) {
                return NGX_CONF_OK;
            }
        }
    }

    if (conf->upstream_mask == 0) {
        ngx_conf_merge_ptr_value(conf->conf, prev->conf, NULL);
        ngx_conf_merge_uint_value(conf->protocol, prev->protocol,
                                  NGX_HTTP_CACHE_PILOT_PROTOCOL_UNSET);

        if (conf->handler == NULL) {
            conf->handler = prev->handler;
        }

        if (conf->original_handler == NULL) {
            conf->original_handler = prev->original_handler;
        }
    } else {
        if (conf->conf == NGX_CONF_UNSET_PTR) {
            conf->conf = NULL;
        }
        if (conf->protocol == NGX_CONF_UNSET_UINT) {
            conf->protocol = NGX_HTTP_CACHE_PILOT_PROTOCOL_UNSET;
        }
    }

    return NGX_CONF_OK;
}
