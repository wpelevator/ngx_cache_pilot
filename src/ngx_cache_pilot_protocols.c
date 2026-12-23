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

/* Adapters for the fastcgi, proxy, scgi and uwsgi upstream modules. */

#include "ngx_cache_pilot_internal.h"


static ngx_http_cache_pilot_protocol_t *
ngx_http_cache_pilot_protocol_by_id(ngx_uint_t protocol_id);
static char *
ngx_http_cache_pilot_protocol_conf_set(ngx_conf_t *cf, size_t conf_offset);
static ngx_int_t
ngx_http_cache_pilot_protocol_handler(ngx_http_request_t *r);


# if (NGX_HTTP_FASTCGI)
extern ngx_module_t  ngx_http_fastcgi_module;

#  if (nginx_version >= 1007009)

typedef struct {
    ngx_array_t                    caches;  /* ngx_http_file_cache_t * */
} ngx_http_fastcgi_main_conf_t;

#  endif /* nginx_version >= 1007009 */

#  if (nginx_version >= 1007008)

typedef struct {
    ngx_array_t                   *flushes;
    ngx_array_t                   *lengths;
    ngx_array_t                   *values;
    ngx_uint_t                     number;
    ngx_hash_t                     hash;
} ngx_http_fastcgi_params_t;

#  endif /* nginx_version >= 1007008 */

typedef struct {
    ngx_http_upstream_conf_t       upstream;

    ngx_str_t                      index;

#  if (nginx_version >= 1007008)
    ngx_http_fastcgi_params_t      params;
    ngx_http_fastcgi_params_t      params_cache;
#  else
    ngx_array_t                   *flushes;
    ngx_array_t                   *params_len;
    ngx_array_t                   *params;
#  endif /* nginx_version >= 1007008 */

    ngx_array_t                   *params_source;
    ngx_array_t                   *catch_stderr;

    ngx_array_t                   *fastcgi_lengths;
    ngx_array_t                   *fastcgi_values;

#  if (nginx_version >= 8040) && (nginx_version < 1007008)
    ngx_hash_t                     headers_hash;
    ngx_uint_t                     header_params;
#  endif /* nginx_version >= 8040 && nginx_version < 1007008 */

#  if (nginx_version >= 1001004)
    ngx_flag_t                     keep_conn;
#  endif /* nginx_version >= 1001004 */

    ngx_http_complex_value_t       cache_key;

#  if (NGX_PCRE)
    ngx_regex_t                   *split_regex;
    ngx_str_t                      split_name;
#  endif /* NGX_PCRE */
} ngx_http_fastcgi_loc_conf_t;

char *
ngx_http_fastcgi_cache_purge_conf(ngx_conf_t *cf, ngx_command_t *cmd,
                                  void *conf) {
    (void) cmd;
    (void) conf;

    return ngx_http_cache_pilot_protocol_conf_set(
               cf, offsetof(ngx_http_cache_pilot_loc_conf_t, fastcgi));
}

ngx_int_t
ngx_http_fastcgi_cache_purge_handler(ngx_http_request_t *r) {
    return ngx_http_cache_pilot_protocol_handler(r);
}
# endif /* NGX_HTTP_FASTCGI */

# if (NGX_HTTP_PROXY)
extern ngx_module_t  ngx_http_proxy_module;

typedef struct {
    ngx_str_t                      key_start;
    ngx_str_t                      schema;
    ngx_str_t                      host_header;
    ngx_str_t                      port;
    ngx_str_t                      uri;
} ngx_http_proxy_vars_t;

#  if (nginx_version >= 1007009)

typedef struct {
    ngx_array_t                    caches;  /* ngx_http_file_cache_t * */
} ngx_http_proxy_main_conf_t;

#  endif /* nginx_version >= 1007009 */

#  if (nginx_version >= 1007008)

typedef struct {
    ngx_array_t                   *flushes;
    ngx_array_t                   *lengths;
    ngx_array_t                   *values;
    ngx_hash_t                     hash;
} ngx_http_proxy_headers_t;

#  endif /* nginx_version >= 1007008 */

typedef struct {
    ngx_http_upstream_conf_t       upstream;

#  if (nginx_version >= 1007008)
    ngx_array_t                   *body_flushes;
    ngx_array_t                   *body_lengths;
    ngx_array_t                   *body_values;
    ngx_str_t                      body_source;

    ngx_http_proxy_headers_t       headers;
    ngx_http_proxy_headers_t       headers_cache;
#  else
    ngx_array_t                   *flushes;
    ngx_array_t                   *body_set_len;
    ngx_array_t                   *body_set;
    ngx_array_t                   *headers_set_len;
    ngx_array_t                   *headers_set;
    ngx_hash_t                     headers_set_hash;
#  endif /* nginx_version >= 1007008 */

    ngx_array_t                   *headers_source;
#  if (nginx_version >= 1029004)
    ngx_uint_t                     host_set;
#  endif /* nginx_version >= 1029004 */
#  if (nginx_version < 8040)
    ngx_array_t                   *headers_names;
#  endif /* nginx_version < 8040 */

    ngx_array_t                   *proxy_lengths;
    ngx_array_t                   *proxy_values;

    ngx_array_t                   *redirects;
#  if (nginx_version >= 1001015)
    ngx_array_t                   *cookie_domains;
    ngx_array_t                   *cookie_paths;
#  endif /* nginx_version >= 1001015 */
#  if (nginx_version >= 1019003)
    ngx_array_t                   *cookie_flags;
#  endif /* nginx_version >= 1019003 */
#  if (nginx_version < 1007008)
    ngx_str_t                      body_source;
#  endif /* nginx_version < 1007008 */

#  if (nginx_version >= 1011006)
    ngx_http_complex_value_t      *method;
#  else
    ngx_str_t                      method;
#  endif /* nginx_version >= 1011006 */
    ngx_str_t                      location;
    ngx_str_t                      url;

    ngx_http_complex_value_t       cache_key;

    ngx_http_proxy_vars_t          vars;

    ngx_flag_t                     redirect;

#  if (nginx_version >= 1001004)
    ngx_uint_t                     http_version;
#  endif /* nginx_version >= 1001004 */

    ngx_uint_t                     headers_hash_max_size;
    ngx_uint_t                     headers_hash_bucket_size;

#  if (NGX_HTTP_SSL)
#    if (nginx_version >= 1005006)
    ngx_uint_t                     ssl;
    ngx_uint_t                     ssl_protocols;
    ngx_str_t                      ssl_ciphers;
#    endif /* nginx_version >= 1005006 */
#    if (nginx_version >= 1007000)
    ngx_uint_t                     ssl_verify_depth;
    ngx_str_t                      ssl_trusted_certificate;
    ngx_str_t                      ssl_crl;
#    endif /* nginx_version >= 1007000 */
#    if ((nginx_version >= 1007008) && (nginx_version < 1021000))
    ngx_str_t                      ssl_certificate;
    ngx_str_t                      ssl_certificate_key;
    ngx_array_t                   *ssl_passwords;
#    endif /* nginx_version >= 1007008 && nginx_version < 1021000 */
#    if (nginx_version >= 1019004)
    ngx_array_t                   *ssl_conf_commands;
#    endif /*nginx_version >= 1019004 */
#  endif
} ngx_http_proxy_loc_conf_t;

char *
ngx_http_proxy_cache_purge_conf(ngx_conf_t *cf, ngx_command_t *cmd, void *conf) {
    (void) cmd;
    (void) conf;

    return ngx_http_cache_pilot_protocol_conf_set(
               cf, offsetof(ngx_http_cache_pilot_loc_conf_t, proxy));
}

ngx_int_t
ngx_http_proxy_cache_purge_handler(ngx_http_request_t *r) {
    return ngx_http_cache_pilot_protocol_handler(r);
}
# endif /* NGX_HTTP_PROXY */

# if (NGX_HTTP_SCGI)
extern ngx_module_t  ngx_http_scgi_module;

#  if (nginx_version >= 1007009)

typedef struct {
    ngx_array_t                caches;  /* ngx_http_file_cache_t * */
} ngx_http_scgi_main_conf_t;

#  endif /* nginx_version >= 1007009 */

#  if (nginx_version >= 1007008)

typedef struct {
    ngx_array_t               *flushes;
    ngx_array_t               *lengths;
    ngx_array_t               *values;
    ngx_uint_t                 number;
    ngx_hash_t                 hash;
} ngx_http_scgi_params_t;

#  endif /* nginx_version >= 1007008 */

typedef struct {
    ngx_http_upstream_conf_t   upstream;

#  if (nginx_version >= 1007008)
    ngx_http_scgi_params_t     params;
    ngx_http_scgi_params_t     params_cache;
    ngx_array_t               *params_source;
#  else
    ngx_array_t               *flushes;
    ngx_array_t               *params_len;
    ngx_array_t               *params;
    ngx_array_t               *params_source;

    ngx_hash_t                 headers_hash;
    ngx_uint_t                 header_params;
#  endif /* nginx_version >= 1007008 */

    ngx_array_t               *scgi_lengths;
    ngx_array_t               *scgi_values;

    ngx_http_complex_value_t   cache_key;
} ngx_http_scgi_loc_conf_t;

char *
ngx_http_scgi_cache_purge_conf(ngx_conf_t *cf, ngx_command_t *cmd, void *conf) {
    (void) cmd;
    (void) conf;

    return ngx_http_cache_pilot_protocol_conf_set(
               cf, offsetof(ngx_http_cache_pilot_loc_conf_t, scgi));
}

ngx_int_t
ngx_http_scgi_cache_purge_handler(ngx_http_request_t *r) {
    return ngx_http_cache_pilot_protocol_handler(r);
}
# endif /* NGX_HTTP_SCGI */

# if (NGX_HTTP_UWSGI)
extern ngx_module_t  ngx_http_uwsgi_module;

#  if (nginx_version >= 1007009)

typedef struct {
    ngx_array_t                caches;  /* ngx_http_file_cache_t * */
} ngx_http_uwsgi_main_conf_t;

#  endif /* nginx_version >= 1007009 */

#  if (nginx_version >= 1007008)

typedef struct {
    ngx_array_t               *flushes;
    ngx_array_t               *lengths;
    ngx_array_t               *values;
    ngx_uint_t                 number;
    ngx_hash_t                 hash;
} ngx_http_uwsgi_params_t;

#  endif /* nginx_version >= 1007008 */

typedef struct {
    ngx_http_upstream_conf_t   upstream;

#  if (nginx_version >= 1007008)
    ngx_http_uwsgi_params_t    params;
    ngx_http_uwsgi_params_t    params_cache;
    ngx_array_t               *params_source;
#  else
    ngx_array_t               *flushes;
    ngx_array_t               *params_len;
    ngx_array_t               *params;
    ngx_array_t               *params_source;

    ngx_hash_t                 headers_hash;
    ngx_uint_t                 header_params;
#  endif /* nginx_version >= 1007008 */

    ngx_array_t               *uwsgi_lengths;
    ngx_array_t               *uwsgi_values;

    ngx_http_complex_value_t   cache_key;

    ngx_str_t                  uwsgi_string;

    ngx_uint_t                 modifier1;
    ngx_uint_t                 modifier2;

#  if (NGX_HTTP_SSL)
#    if (nginx_version >= 1005008)
    ngx_uint_t                 ssl;
    ngx_uint_t                 ssl_protocols;
    ngx_str_t                  ssl_ciphers;
#    endif /* nginx_version >= 1005008 */
#    if (nginx_version >= 1007000)
    ngx_uint_t                 ssl_verify_depth;
    ngx_str_t                  ssl_trusted_certificate;
    ngx_str_t                  ssl_crl;
#    endif /* nginx_version >= 1007000 */
#    if ((nginx_version >= 1007008) && (nginx_version < 1021000))
    ngx_str_t                  ssl_certificate;
    ngx_str_t                  ssl_certificate_key;
    ngx_array_t               *ssl_passwords;
#    endif /* nginx_version >= 1007008 && nginx_version < 1021000 */
#    if (nginx_version >= 1019004)
    ngx_array_t               *ssl_conf_commands;
#    endif /*nginx_version >= 1019004 */
#  endif
} ngx_http_uwsgi_loc_conf_t;


#if (NGX_HTTP_FASTCGI)
static void *
ngx_http_fastcgi_cache_pilot_request_loc_conf(ngx_http_request_t *r) {
    return ngx_http_get_module_loc_conf(r, ngx_http_fastcgi_module);
}

static void *
ngx_http_fastcgi_cache_pilot_config_loc_conf(ngx_conf_t *cf) {
    return ngx_http_conf_get_module_loc_conf(cf, ngx_http_fastcgi_module);
}

static ngx_http_upstream_conf_t *
ngx_http_fastcgi_cache_pilot_upstream_conf(void *protocol_loc_conf) {
    ngx_http_fastcgi_loc_conf_t  *flcf;

    flcf = protocol_loc_conf;

    return &flcf->upstream;
}

static ngx_http_complex_value_t *
ngx_http_fastcgi_cache_pilot_cache_key(void *protocol_loc_conf) {
    ngx_http_fastcgi_loc_conf_t  *flcf;

    flcf = protocol_loc_conf;

    return &flcf->cache_key;
}

static ngx_flag_t
ngx_http_fastcgi_cache_pilot_has_pass(void *protocol_loc_conf) {
    ngx_http_fastcgi_loc_conf_t  *flcf;

    flcf = protocol_loc_conf;

    return flcf->upstream.upstream || flcf->fastcgi_lengths;
}

static ngx_flag_t
ngx_http_fastcgi_cache_pilot_has_cache(void *protocol_loc_conf) {
    ngx_http_fastcgi_loc_conf_t  *flcf;

    flcf = protocol_loc_conf;

#  if (nginx_version >= 1007009)
    return flcf->upstream.cache > 0
           || flcf->upstream.cache_zone != NULL
           || flcf->upstream.cache_value != NULL;
#  else
    return flcf->upstream.cache != NGX_CONF_UNSET_PTR
           && flcf->upstream.cache != NULL;
#  endif
}

static ngx_http_file_cache_t *
ngx_http_fastcgi_cache_pilot_cache(void *protocol_loc_conf) {
    ngx_http_fastcgi_loc_conf_t  *flcf;

    flcf = protocol_loc_conf;

#  if (nginx_version >= 1007009)
    return flcf->upstream.cache_zone ? flcf->upstream.cache_zone->data : NULL;
#  else
    return flcf->upstream.cache ? flcf->upstream.cache->data : NULL;
#  endif
}

#  if (nginx_version >= 1007009)
static ngx_int_t
ngx_http_fastcgi_cache_pilot_cache_get_request(ngx_http_request_t *r,
        void *protocol_loc_conf,
        ngx_http_upstream_t *u,
        ngx_http_file_cache_t **cache) {
    ngx_http_fastcgi_main_conf_t  *fmcf;

    (void) protocol_loc_conf;

    fmcf = ngx_http_get_module_main_conf(r, ngx_http_fastcgi_module);
    u->caches = &fmcf->caches;

    return ngx_http_cache_pilot_cache_get(r, u, cache);
}
#  endif
#endif

#if (NGX_HTTP_PROXY)
static void *
ngx_http_proxy_cache_pilot_request_loc_conf(ngx_http_request_t *r) {
    return ngx_http_get_module_loc_conf(r, ngx_http_proxy_module);
}

static void *
ngx_http_proxy_cache_pilot_config_loc_conf(ngx_conf_t *cf) {
    return ngx_http_conf_get_module_loc_conf(cf, ngx_http_proxy_module);
}

static ngx_http_upstream_conf_t *
ngx_http_proxy_cache_pilot_upstream_conf(void *protocol_loc_conf) {
    ngx_http_proxy_loc_conf_t  *plcf;

    plcf = protocol_loc_conf;

    return &plcf->upstream;
}

static ngx_http_complex_value_t *
ngx_http_proxy_cache_pilot_cache_key(void *protocol_loc_conf) {
    ngx_http_proxy_loc_conf_t  *plcf;

    plcf = protocol_loc_conf;

    return &plcf->cache_key;
}

static ngx_flag_t
ngx_http_proxy_cache_pilot_has_pass(void *protocol_loc_conf) {
    ngx_http_proxy_loc_conf_t  *plcf;

    plcf = protocol_loc_conf;

    return plcf->upstream.upstream || plcf->proxy_lengths;
}

static ngx_flag_t
ngx_http_proxy_cache_pilot_has_cache(void *protocol_loc_conf) {
    ngx_http_proxy_loc_conf_t  *plcf;

    plcf = protocol_loc_conf;

#  if (nginx_version >= 1007009)
    return plcf->upstream.cache > 0
           || plcf->upstream.cache_zone != NULL
           || plcf->upstream.cache_value != NULL;
#  else
    return plcf->upstream.cache != NGX_CONF_UNSET_PTR
           && plcf->upstream.cache != NULL;
#  endif
}

static ngx_http_file_cache_t *
ngx_http_proxy_cache_pilot_cache(void *protocol_loc_conf) {
    ngx_http_proxy_loc_conf_t  *plcf;

    plcf = protocol_loc_conf;

#  if (nginx_version >= 1007009)
    return plcf->upstream.cache_zone ? plcf->upstream.cache_zone->data : NULL;
#  else
    return plcf->upstream.cache ? plcf->upstream.cache->data : NULL;
#  endif
}

#  if (nginx_version >= 1007009)
static ngx_int_t
ngx_http_proxy_cache_pilot_cache_get_request(ngx_http_request_t *r,
        void *protocol_loc_conf,
        ngx_http_upstream_t *u,
        ngx_http_file_cache_t **cache) {
    ngx_http_proxy_main_conf_t  *pmcf;

    (void) protocol_loc_conf;

    pmcf = ngx_http_get_module_main_conf(r, ngx_http_proxy_module);
    u->caches = &pmcf->caches;

    return ngx_http_cache_pilot_cache_get(r, u, cache);
}
#  endif
#endif

#if (NGX_HTTP_SCGI)
static void *
ngx_http_scgi_cache_pilot_request_loc_conf(ngx_http_request_t *r) {
    return ngx_http_get_module_loc_conf(r, ngx_http_scgi_module);
}

static void *
ngx_http_scgi_cache_pilot_config_loc_conf(ngx_conf_t *cf) {
    return ngx_http_conf_get_module_loc_conf(cf, ngx_http_scgi_module);
}

static ngx_http_upstream_conf_t *
ngx_http_scgi_cache_pilot_upstream_conf(void *protocol_loc_conf) {
    ngx_http_scgi_loc_conf_t  *slcf;

    slcf = protocol_loc_conf;

    return &slcf->upstream;
}

static ngx_http_complex_value_t *
ngx_http_scgi_cache_pilot_cache_key(void *protocol_loc_conf) {
    ngx_http_scgi_loc_conf_t  *slcf;

    slcf = protocol_loc_conf;

    return &slcf->cache_key;
}

static ngx_flag_t
ngx_http_scgi_cache_pilot_has_pass(void *protocol_loc_conf) {
    ngx_http_scgi_loc_conf_t  *slcf;

    slcf = protocol_loc_conf;

    return slcf->upstream.upstream || slcf->scgi_lengths;
}

static ngx_flag_t
ngx_http_scgi_cache_pilot_has_cache(void *protocol_loc_conf) {
    ngx_http_scgi_loc_conf_t  *slcf;

    slcf = protocol_loc_conf;

#  if (nginx_version >= 1007009)
    return slcf->upstream.cache > 0
           || slcf->upstream.cache_zone != NULL
           || slcf->upstream.cache_value != NULL;
#  else
    return slcf->upstream.cache != NGX_CONF_UNSET_PTR
           && slcf->upstream.cache != NULL;
#  endif
}

static ngx_http_file_cache_t *
ngx_http_scgi_cache_pilot_cache(void *protocol_loc_conf) {
    ngx_http_scgi_loc_conf_t  *slcf;

    slcf = protocol_loc_conf;

#  if (nginx_version >= 1007009)
    return slcf->upstream.cache_zone ? slcf->upstream.cache_zone->data : NULL;
#  else
    return slcf->upstream.cache ? slcf->upstream.cache->data : NULL;
#  endif
}

#  if (nginx_version >= 1007009)
static ngx_int_t
ngx_http_scgi_cache_pilot_cache_get_request(ngx_http_request_t *r,
        void *protocol_loc_conf,
        ngx_http_upstream_t *u,
        ngx_http_file_cache_t **cache) {
    ngx_http_scgi_main_conf_t  *smcf;

    (void) protocol_loc_conf;

    smcf = ngx_http_get_module_main_conf(r, ngx_http_scgi_module);
    u->caches = &smcf->caches;

    return ngx_http_cache_pilot_cache_get(r, u, cache);
}
#  endif
#endif

#if (NGX_HTTP_UWSGI)
static void *
ngx_http_uwsgi_cache_pilot_request_loc_conf(ngx_http_request_t *r) {
    return ngx_http_get_module_loc_conf(r, ngx_http_uwsgi_module);
}

static void *
ngx_http_uwsgi_cache_pilot_config_loc_conf(ngx_conf_t *cf) {
    return ngx_http_conf_get_module_loc_conf(cf, ngx_http_uwsgi_module);
}

static ngx_http_upstream_conf_t *
ngx_http_uwsgi_cache_pilot_upstream_conf(void *protocol_loc_conf) {
    ngx_http_uwsgi_loc_conf_t  *ulcf;

    ulcf = protocol_loc_conf;

    return &ulcf->upstream;
}

static ngx_http_complex_value_t *
ngx_http_uwsgi_cache_pilot_cache_key(void *protocol_loc_conf) {
    ngx_http_uwsgi_loc_conf_t  *ulcf;

    ulcf = protocol_loc_conf;

    return &ulcf->cache_key;
}

static ngx_flag_t
ngx_http_uwsgi_cache_pilot_has_pass(void *protocol_loc_conf) {
    ngx_http_uwsgi_loc_conf_t  *ulcf;

    ulcf = protocol_loc_conf;

    return ulcf->upstream.upstream || ulcf->uwsgi_lengths;
}

static ngx_flag_t
ngx_http_uwsgi_cache_pilot_has_cache(void *protocol_loc_conf) {
    ngx_http_uwsgi_loc_conf_t  *ulcf;

    ulcf = protocol_loc_conf;

#  if (nginx_version >= 1007009)
    return ulcf->upstream.cache > 0
           || ulcf->upstream.cache_zone != NULL
           || ulcf->upstream.cache_value != NULL;
#  else
    return ulcf->upstream.cache != NGX_CONF_UNSET_PTR
           && ulcf->upstream.cache != NULL;
#  endif
}

static ngx_http_file_cache_t *
ngx_http_uwsgi_cache_pilot_cache(void *protocol_loc_conf) {
    ngx_http_uwsgi_loc_conf_t  *ulcf;

    ulcf = protocol_loc_conf;

#  if (nginx_version >= 1007009)
    return ulcf->upstream.cache_zone ? ulcf->upstream.cache_zone->data : NULL;
#  else
    return ulcf->upstream.cache ? ulcf->upstream.cache->data : NULL;
#  endif
}

#  if (nginx_version >= 1007009)
static ngx_int_t
ngx_http_uwsgi_cache_pilot_cache_get_request(ngx_http_request_t *r,
        void *protocol_loc_conf,
        ngx_http_upstream_t *u,
        ngx_http_file_cache_t **cache) {
    ngx_http_uwsgi_main_conf_t  *umcf;

    (void) protocol_loc_conf;

    umcf = ngx_http_get_module_main_conf(r, ngx_http_uwsgi_module);
    u->caches = &umcf->caches;

    return ngx_http_cache_pilot_cache_get(r, u, cache);
}
#  endif
#endif

ngx_http_cache_pilot_protocol_t  ngx_http_cache_pilot_protocols[] = {
#if (NGX_HTTP_FASTCGI)
    {
        NGX_HTTP_CACHE_PILOT_PROTOCOL_FASTCGI,
        ngx_string("fastcgi_cache_purge"),
        "\"fastcgi_cache_purge\" requires \"fastcgi_cache_key\" on this location",
        "\"fastcgi_cache_purge\" requires \"fastcgi_cache\" on this location",
        &ngx_http_fastcgi_module,
        offsetof(ngx_http_cache_pilot_loc_conf_t, fastcgi),
        ngx_http_fastcgi_cache_pilot_request_loc_conf,
        ngx_http_fastcgi_cache_pilot_config_loc_conf,
        ngx_http_fastcgi_cache_pilot_upstream_conf,
        ngx_http_fastcgi_cache_pilot_cache_key,
        ngx_http_fastcgi_cache_pilot_has_pass,
        ngx_http_fastcgi_cache_pilot_has_cache,
        ngx_http_fastcgi_cache_pilot_cache,
#  if (nginx_version >= 1007009)
        ngx_http_fastcgi_cache_pilot_cache_get_request
#  endif
    },
#endif
#if (NGX_HTTP_PROXY)
    {
        NGX_HTTP_CACHE_PILOT_PROTOCOL_PROXY,
        ngx_string("proxy_cache_purge"),
        "\"proxy_cache_purge\" requires \"proxy_cache_key\" on this location",
        "\"proxy_cache_purge\" requires \"proxy_cache\" on this location",
        &ngx_http_proxy_module,
        offsetof(ngx_http_cache_pilot_loc_conf_t, proxy),
        ngx_http_proxy_cache_pilot_request_loc_conf,
        ngx_http_proxy_cache_pilot_config_loc_conf,
        ngx_http_proxy_cache_pilot_upstream_conf,
        ngx_http_proxy_cache_pilot_cache_key,
        ngx_http_proxy_cache_pilot_has_pass,
        ngx_http_proxy_cache_pilot_has_cache,
        ngx_http_proxy_cache_pilot_cache,
#  if (nginx_version >= 1007009)
        ngx_http_proxy_cache_pilot_cache_get_request
#  endif
    },
#endif
#if (NGX_HTTP_SCGI)
    {
        NGX_HTTP_CACHE_PILOT_PROTOCOL_SCGI,
        ngx_string("scgi_cache_purge"),
        "\"scgi_cache_purge\" requires \"scgi_cache_key\" on this location",
        "\"scgi_cache_purge\" requires \"scgi_cache\" on this location",
        &ngx_http_scgi_module,
        offsetof(ngx_http_cache_pilot_loc_conf_t, scgi),
        ngx_http_scgi_cache_pilot_request_loc_conf,
        ngx_http_scgi_cache_pilot_config_loc_conf,
        ngx_http_scgi_cache_pilot_upstream_conf,
        ngx_http_scgi_cache_pilot_cache_key,
        ngx_http_scgi_cache_pilot_has_pass,
        ngx_http_scgi_cache_pilot_has_cache,
        ngx_http_scgi_cache_pilot_cache,
#  if (nginx_version >= 1007009)
        ngx_http_scgi_cache_pilot_cache_get_request
#  endif
    },
#endif
#if (NGX_HTTP_UWSGI)
    {
        NGX_HTTP_CACHE_PILOT_PROTOCOL_UWSGI,
        ngx_string("uwsgi_cache_purge"),
        "\"uwsgi_cache_purge\" requires \"uwsgi_cache_key\" on this location",
        "\"uwsgi_cache_purge\" requires \"uwsgi_cache\" on this location",
        &ngx_http_uwsgi_module,
        offsetof(ngx_http_cache_pilot_loc_conf_t, uwsgi),
        ngx_http_uwsgi_cache_pilot_request_loc_conf,
        ngx_http_uwsgi_cache_pilot_config_loc_conf,
        ngx_http_uwsgi_cache_pilot_upstream_conf,
        ngx_http_uwsgi_cache_pilot_cache_key,
        ngx_http_uwsgi_cache_pilot_has_pass,
        ngx_http_uwsgi_cache_pilot_has_cache,
        ngx_http_uwsgi_cache_pilot_cache,
#  if (nginx_version >= 1007009)
        ngx_http_uwsgi_cache_pilot_cache_get_request
#  endif
    },
#endif
    {
        NGX_HTTP_CACHE_PILOT_PROTOCOL_UNSET,
        ngx_null_string,
        NULL,
        NULL,
        NULL,
        0,
        NULL,
        NULL,
        NULL,
        NULL,
        NULL,
        NULL,
        NULL,
#  if (nginx_version >= 1007009)
        NULL
#  endif
    }
};

static ngx_http_cache_pilot_protocol_t *
ngx_http_cache_pilot_protocol_by_id(ngx_uint_t protocol_id) {
    ngx_http_cache_pilot_protocol_t  *protocol;

    for (protocol = ngx_http_cache_pilot_protocols;
            protocol->module != NULL;
            protocol++) {
        if (protocol->id == protocol_id) {
            return protocol;
        }
    }

    return NULL;
}

ngx_http_cache_pilot_conf_t *
ngx_http_cache_pilot_protocol_conf_slot(ngx_http_cache_pilot_loc_conf_t *conf,
                                        ngx_http_cache_pilot_protocol_t *protocol) {
    return (ngx_http_cache_pilot_conf_t *)((u_char *) conf + protocol->conf_offset);
}

static char *
ngx_http_cache_pilot_protocol_conf_set(ngx_conf_t *cf, size_t conf_offset) {
    ngx_http_cache_pilot_loc_conf_t  *cplcf;
    ngx_http_cache_pilot_conf_t      *protocol_conf;

    cplcf = ngx_http_conf_get_module_loc_conf(cf, ngx_http_cache_pilot_module);
    protocol_conf = (ngx_http_cache_pilot_conf_t *)((u_char *) cplcf + conf_offset);

    if (protocol_conf->enable != NGX_CONF_UNSET) {
        return "is duplicate";
    }

    return ngx_http_cache_pilot_conf(cf, protocol_conf);
}

static ngx_int_t
ngx_http_cache_pilot_protocol_handler(ngx_http_request_t *r) {
    ngx_http_file_cache_t               *cache;
    ngx_http_cache_pilot_loc_conf_t     *cplcf;
    ngx_http_cache_pilot_protocol_t     *protocol;
    ngx_flag_t                           handled;
    ngx_int_t                            rc;
    void                                *protocol_loc_conf;

    cplcf = ngx_http_get_module_loc_conf(r, ngx_http_cache_pilot_module);
    protocol = ngx_http_cache_pilot_protocol_by_id(cplcf->protocol);
    if (protocol == NULL) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    if (ngx_http_upstream_create(r) != NGX_OK) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    protocol_loc_conf = protocol->request_loc_conf(r);
    r->upstream->conf = protocol->upstream_conf(protocol_loc_conf);

#if (nginx_version >= 1007009)
    rc = protocol->cache_get(r, protocol_loc_conf, r->upstream, &cache);
    if (rc != NGX_OK) {
        return rc;
    }
#else
    cache = protocol->cache(protocol_loc_conf);
#endif

    if (ngx_http_cache_pilot_init(r, cache,
                                  protocol->cache_key(protocol_loc_conf))
            != NGX_OK) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    handled = 0;
    rc = ngx_http_cache_pilot_dispatch_special(r, cache, cplcf, &handled);
    if (handled) {
        if (rc == NGX_DONE) {
#if (nginx_version >= 8011)
            r->main->count++;
#endif
            return NGX_DONE;
        }

        if (rc == NGX_DECLINED) {
            if (ngx_http_cache_pilot_decline_reason(r)
                    == NGX_HTTP_CACHE_PILOT_DECLINE_NOT_FOUND) {
                return ngx_http_cache_pilot_send_response(r);
            }

            return NGX_HTTP_PRECONDITION_FAILED;
        }

        if (rc != NGX_OK) {
            return NGX_HTTP_INTERNAL_SERVER_ERROR;
        }
    }

#if (nginx_version >= 8011)
    r->main->count++;
#endif

    ngx_http_cache_pilot_handler(r);

    return NGX_DONE;
}

char *
ngx_http_cache_pilot_protocol_attach(ngx_conf_t *cf,
                                     ngx_http_cache_pilot_loc_conf_t *conf,
                                     ngx_http_core_loc_conf_t *clcf,
                                     void *protocol_loc_conf,
                                     ngx_http_cache_pilot_protocol_t *protocol,
                                     ngx_flag_t has_pass,
                                     ngx_http_handler_pt prev_original_handler) {
    ngx_http_cache_pilot_conf_t  *protocol_conf;
    ngx_flag_t                    has_cache_key;
    ngx_flag_t                    has_cache;

    protocol_conf = ngx_http_cache_pilot_protocol_conf_slot(conf, protocol);
    has_cache_key = ngx_http_cache_pilot_complex_value_set(
                        protocol->cache_key(protocol_loc_conf));
    has_cache = protocol->has_cache(protocol_loc_conf);

    if (!has_pass && !has_cache && !has_cache_key) {
        if (!protocol_conf->configured || clcf->name.len == 0) {
            return NGX_CONF_OK;
        }
    }

    if (!protocol_conf->configured && !has_pass
            && !(has_cache && has_cache_key)) {
        return NGX_CONF_OK;
    }

    conf->conf = protocol_conf;
    conf->protocol = protocol->id;

    if (clcf->handler == ngx_http_cache_pilot_access_handler
            && prev_original_handler != NULL) {
        conf->original_handler = prev_original_handler;
    } else if (clcf->noname && !protocol_conf->configured
               && clcf->handler == NULL && prev_original_handler != NULL) {
        conf->original_handler = prev_original_handler;
    } else {
        conf->original_handler = clcf->handler;
    }

    clcf->handler = ngx_http_cache_pilot_access_handler;

    if (has_pass) {
        conf->handler = (has_cache && has_cache_key)
                        ? ngx_http_cache_pilot_protocol_handler : NULL;

        if (conf->cache_index == 1 && conf->handler != NULL
                && ngx_http_cache_index_register_cache(
                    cf, protocol->cache(protocol_loc_conf),
                    conf->cache_tag_headers) != NGX_OK) {
            return NGX_CONF_ERROR;
        }

        return NGX_CONF_OK;
    }

    if (!has_cache_key) {
        return (char *) protocol->cache_key_error;
    }

    if (!has_cache) {
        return (char *) protocol->cache_error;
    }

    conf->handler = ngx_http_cache_pilot_protocol_handler;

    if (conf->cache_index == 1 && ngx_http_cache_index_register_cache(
                cf, protocol->cache(protocol_loc_conf),
                conf->cache_tag_headers) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    return NGX_CONF_OK;
}

char *
ngx_http_uwsgi_cache_purge_conf(ngx_conf_t *cf, ngx_command_t *cmd, void *conf) {
    (void) cmd;
    (void) conf;

    return ngx_http_cache_pilot_protocol_conf_set(
               cf, offsetof(ngx_http_cache_pilot_loc_conf_t, uwsgi));
}


ngx_int_t
ngx_http_uwsgi_cache_purge_handler(ngx_http_request_t *r) {
    return ngx_http_cache_pilot_protocol_handler(r);
}
# endif /* NGX_HTTP_UWSGI */


static ngx_int_t
ngx_http_cache_pilot_stats_add_caches(ngx_http_cache_pilot_loc_conf_t *cplcf,
                                      ngx_array_t *cache_array,
                                      ngx_str_t *filters,
                                      ngx_uint_t nfilters) {
    ngx_http_cache_pilot_stat_zone_t *sz;
    ngx_http_file_cache_t           **caches, *cache;
    ngx_uint_t                        i, j, found;

    if (cache_array == NULL) {
        return NGX_OK;
    }

    caches = cache_array->elts;

    for (i = 0; i < cache_array->nelts; i++) {
        cache = caches[i];

        if (cache == NULL || cache->shm_zone == NULL) {
            continue;
        }

        found = 0;
        sz = cplcf->stat_zones->elts;
        for (j = 0; j < cplcf->stat_zones->nelts; j++) {
            if (sz[j].cache == cache) {
                found = 1;
                break;
            }
        }

        if (found) {
            continue;
        }

        if (nfilters > 0) {
            found = 0;

            for (j = 0; j < nfilters; j++) {
                if (filters[j].len == cache->shm_zone->shm.name.len
                        && ngx_strncmp(filters[j].data,
                                       cache->shm_zone->shm.name.data,
                                       filters[j].len) == 0) {
                    found = 1;
                    break;
                }
            }

            if (!found) {
                continue;
            }
        }

        sz = ngx_array_push(cplcf->stat_zones);
        if (sz == NULL) {
            return NGX_ERROR;
        }

        sz->name  = cache->shm_zone->shm.name;
        sz->cache = cache;
    }

    return NGX_OK;
}

char *
ngx_http_cache_pilot_stats_conf(ngx_conf_t *cf, ngx_command_t *cmd, void *conf) {
    ngx_http_core_loc_conf_t         *clcf;
    ngx_http_cache_pilot_loc_conf_t  *cplcf;
    ngx_str_t                        *filters;
    ngx_uint_t                        nfilters;

    (void) cmd;

    clcf  = ngx_http_conf_get_module_loc_conf(cf, ngx_http_core_module);
    cplcf = conf;

    if (cplcf->stat_zones != NULL) {
        return "is duplicate";
    }

    cplcf->stat_zones = ngx_array_create(cf->pool, 4,
                                         sizeof(ngx_http_cache_pilot_stat_zone_t));
    if (cplcf->stat_zones == NULL) {
        return NGX_CONF_ERROR;
    }

    /*
    * Optional zone name filters: cache_pilot_stats zone1 zone2 ...
     * If no filter args are given, all discovered zones are included.
     */
    filters  = cf->args->nelts > 1 ? (ngx_str_t *) cf->args->elts + 1 : NULL;
    nfilters = cf->args->nelts > 1 ? cf->args->nelts - 1 : 0;

#if (NGX_HTTP_CACHE) && (nginx_version >= 1007009)

# if (NGX_HTTP_FASTCGI)
    {
        ngx_http_fastcgi_main_conf_t *fmcf;

        fmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_fastcgi_module);

        if (fmcf != NULL
                && ngx_http_cache_pilot_stats_add_caches(cplcf, &fmcf->caches,
                        filters, nfilters)
                != NGX_OK) {
            return NGX_CONF_ERROR;
        }
    }
# endif /* NGX_HTTP_FASTCGI */

# if (NGX_HTTP_PROXY)
    {
        ngx_http_proxy_main_conf_t *pmcf_proxy;

        pmcf_proxy = ngx_http_conf_get_module_main_conf(cf, ngx_http_proxy_module);

        if (pmcf_proxy != NULL
                && ngx_http_cache_pilot_stats_add_caches(cplcf,
                        &pmcf_proxy->caches,
                        filters, nfilters)
                != NGX_OK) {
            return NGX_CONF_ERROR;
        }
    }
# endif /* NGX_HTTP_PROXY */

# if (NGX_HTTP_SCGI)
    {
        ngx_http_scgi_main_conf_t *smcf;

        smcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_scgi_module);

        if (smcf != NULL
                && ngx_http_cache_pilot_stats_add_caches(cplcf, &smcf->caches,
                        filters, nfilters)
                != NGX_OK) {
            return NGX_CONF_ERROR;
        }
    }
# endif /* NGX_HTTP_SCGI */

# if (NGX_HTTP_UWSGI)
    {
        ngx_http_uwsgi_main_conf_t *umcf;

        umcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_uwsgi_module);

        if (umcf != NULL
                && ngx_http_cache_pilot_stats_add_caches(cplcf, &umcf->caches,
                        filters, nfilters)
                != NGX_OK) {
            return NGX_CONF_ERROR;
        }
    }
# endif /* NGX_HTTP_UWSGI */

#endif /* NGX_HTTP_CACHE && nginx_version >= 1007009 */

    clcf->handler = ngx_http_cache_pilot_metrics_handler;

    return NGX_CONF_OK;
}
