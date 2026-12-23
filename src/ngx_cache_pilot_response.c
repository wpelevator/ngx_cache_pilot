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

/* Purge responses, request state and purge accounting. */

#include "ngx_cache_pilot_internal.h"


static const char ngx_http_cache_pilot_content_type_json[] = "application/json";
static const char ngx_http_cache_pilot_content_type_text[] = "text/plain";

static size_t ngx_http_cache_pilot_content_type_json_size = sizeof(ngx_http_cache_pilot_content_type_json);
static size_t ngx_http_cache_pilot_content_type_text_size = sizeof(ngx_http_cache_pilot_content_type_text);

static const char ngx_http_cache_pilot_body_templ_text[] = "Key:%s\n";

static size_t ngx_http_cache_pilot_body_templ_text_size = sizeof(ngx_http_cache_pilot_body_templ_text);

static size_t
ngx_http_cache_pilot_json_escaped_len(ngx_str_t *value);
static u_char *
ngx_http_cache_pilot_json_escape(u_char *dst, ngx_str_t *value);
static ngx_str_t
ngx_http_cache_pilot_response_path_value(ngx_http_request_t *r);
static ngx_str_t
ngx_http_cache_pilot_decline_reason_value(ngx_http_request_t *r);
static ngx_http_cache_pilot_metrics_shctx_t *
ngx_http_cache_pilot_metrics_ctx(ngx_http_cache_pilot_main_conf_t *pmcf);


ngx_int_t
ngx_http_cache_pilot_send_response(ngx_http_request_t *r) {
    ngx_chain_t   out;
    ngx_buf_t    *b;
    ngx_http_cache_pilot_request_ctx_t  *ctx;
    ngx_str_t     escaped_key;
    ngx_str_t     purge_path;
    ngx_str_t    *key;
    ngx_int_t     rc;
    size_t        len;
    u_char       *buf;
    u_char       *buf_keydata;
    u_char       *last;
    const char   *resp_ct;
    size_t        resp_ct_size;

    ngx_http_cache_pilot_loc_conf_t   *cplcf;
    cplcf = ngx_http_get_module_loc_conf(r, ngx_http_cache_pilot_module);

    if (r->cache->keys.nelts == 0) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    key = r->cache->keys.elts;
    ctx = ngx_http_cache_pilot_get_request_ctx(r);
    purge_path = ngx_http_cache_pilot_response_path_value(r);
    escaped_key.len = key[0].len;
    escaped_key.data = key[0].data;

    switch (cplcf->resptype) {

    case NGX_RESPONSE_TYPE_JSON:
        resp_ct = ngx_http_cache_pilot_content_type_json;
        resp_ct_size = ngx_http_cache_pilot_content_type_json_size;
        break;

    case NGX_RESPONSE_TYPE_TEXT:
        resp_ct = ngx_http_cache_pilot_content_type_text;
        resp_ct_size = ngx_http_cache_pilot_content_type_text_size;
        break;

    default:
        resp_ct = ngx_http_cache_pilot_content_type_json;
        resp_ct_size = ngx_http_cache_pilot_content_type_json_size;
        break;
    }

    if (cplcf->resptype == NGX_RESPONSE_TYPE_TEXT) {
        len = key[0].len;
    } else {
        len = ngx_http_cache_pilot_json_escaped_len(&key[0]);
    }

    buf_keydata = ngx_pcalloc(r->pool, len + 1);
    if (buf_keydata == NULL) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    if (cplcf->resptype == NGX_RESPONSE_TYPE_TEXT) {
        (void) ngx_cpymem(buf_keydata, key[0].data, key[0].len);
    } else {
        escaped_key.data = buf_keydata;
        escaped_key.len = ngx_http_cache_pilot_json_escape(buf_keydata, &key[0])
                          - buf_keydata;
    }

    r->headers_out.content_type.len = resp_ct_size - 1;
    r->headers_out.content_type.data = (u_char *) resp_ct;

    len = ngx_http_cache_pilot_body_templ_text_size
          + (cplcf->resptype == NGX_RESPONSE_TYPE_TEXT ? key[0].len
             : escaped_key.len)
          + purge_path.len
          + 256;
    buf = ngx_pcalloc(r->pool, len + 1);
    if (buf == NULL) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    if (cplcf->resptype == NGX_RESPONSE_TYPE_TEXT) {
        last = ngx_snprintf(buf, len + 1, ngx_http_cache_pilot_body_templ_text,
                            buf_keydata);
    } else if (purge_path.len > 0) {
        last = ngx_snprintf(buf, len + 1,
                            "{\"key\": \"%s\", \"cache_pilot\": {\"purge_path\": \"%V\", \"purged\": {\"exact\": {\"hard\": %ui, \"soft\": %ui}, \"wildcard\": {\"hard\": %ui, \"soft\": %ui}, \"tag\": {\"hard\": %ui, \"soft\": %ui}, \"all\": {\"hard\": %ui, \"soft\": %ui}}}}",
                            buf_keydata, &purge_path,
                            ctx != NULL ? ctx->purged_exact_hard : 0,
                            ctx != NULL ? ctx->purged_exact_soft : 0,
                            ctx != NULL ? ctx->purged_wildcard_hard : 0,
                            ctx != NULL ? ctx->purged_wildcard_soft : 0,
                            ctx != NULL ? ctx->purged_tag_hard : 0,
                            ctx != NULL ? ctx->purged_tag_soft : 0,
                            ctx != NULL ? ctx->purged_all_hard : 0,
                            ctx != NULL ? ctx->purged_all_soft : 0);
    } else {
        last = ngx_snprintf(buf, len + 1,
                            "{\"key\": \"%s\", \"cache_pilot\": {\"purged\": {\"exact\": {\"hard\": %ui, \"soft\": %ui}, \"wildcard\": {\"hard\": %ui, \"soft\": %ui}, \"tag\": {\"hard\": %ui, \"soft\": %ui}, \"all\": {\"hard\": %ui, \"soft\": %ui}}}}",
                            buf_keydata,
                            ctx != NULL ? ctx->purged_exact_hard : 0,
                            ctx != NULL ? ctx->purged_exact_soft : 0,
                            ctx != NULL ? ctx->purged_wildcard_hard : 0,
                            ctx != NULL ? ctx->purged_wildcard_soft : 0,
                            ctx != NULL ? ctx->purged_tag_hard : 0,
                            ctx != NULL ? ctx->purged_tag_soft : 0,
                            ctx != NULL ? ctx->purged_all_hard : 0,
                            ctx != NULL ? ctx->purged_all_soft : 0);
    }

    len = last - buf;

    r->headers_out.status = NGX_HTTP_OK;
    r->headers_out.content_length_n = len;

    if (r->method == NGX_HTTP_HEAD) {
        rc = ngx_http_send_header(r);
        if (rc == NGX_ERROR || rc > NGX_OK || r->header_only) {
            return rc;
        }
    }

    b = ngx_create_temp_buf(r->pool, len);
    if (b == NULL) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }


    out.buf = b;
    out.next = NULL;

    b->last = ngx_cpymem(b->last, buf, len);
    b->last_buf = 1;

    rc = ngx_http_send_header(r);
    if (rc == NGX_ERROR || rc > NGX_OK || r->header_only) {
        return rc;
    }

    return ngx_http_output_filter(r, &out);
}

ngx_int_t
ngx_http_cache_pilot_send_decline_response(ngx_http_request_t *r) {
    ngx_buf_t    *b;
    ngx_chain_t   out;
    ngx_int_t     rc;
    ngx_str_t     reason;
    u_char       *last;
    size_t        len;

    reason = ngx_http_cache_pilot_decline_reason_value(r);
    len = sizeof("{\"cache_pilot\":{\"declined\":true,\"reason\":\"\"}}") - 1
          + reason.len;

    b = ngx_create_temp_buf(r->pool, len);
    if (b == NULL) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    last = ngx_snprintf(b->last, len,
                        "{\"cache_pilot\":{\"declined\":true,\"reason\":\"%V\"}}",
                        &reason);
    b->last = last;
    b->last_buf = 1;

    r->headers_out.status = NGX_HTTP_PRECONDITION_FAILED;
    r->headers_out.content_length_n = b->last - b->pos;
    r->headers_out.content_type.len = ngx_http_cache_pilot_content_type_json_size - 1;
    r->headers_out.content_type.data =
        (u_char *) ngx_http_cache_pilot_content_type_json;

    if (r->method == NGX_HTTP_HEAD) {
        return ngx_http_send_header(r);
    }

    out.buf = b;
    out.next = NULL;

    rc = ngx_http_send_header(r);
    if (rc == NGX_ERROR || rc > NGX_OK || r->header_only) {
        return rc;
    }

    return ngx_http_output_filter(r, &out);
}

void
ngx_http_cache_pilot_set_response_path(ngx_http_request_t *r,
                                       ngx_http_cache_pilot_purge_path_e purge_path) {
    ngx_http_cache_pilot_request_ctx_t  *ctx;

    ctx = ngx_http_cache_pilot_get_request_ctx(r);
    if (ctx == NULL) {
        return;
    }

    ctx->purge_path = purge_path;
}

void
ngx_http_cache_pilot_set_decline_reason(ngx_http_request_t *r,
                                        ngx_http_cache_pilot_decline_reason_e reason) {
    ngx_http_cache_pilot_request_ctx_t  *ctx;

    ctx = ngx_http_cache_pilot_get_request_ctx(r);
    if (ctx == NULL) {
        return;
    }

    ctx->decline_reason = reason;
}

void
ngx_http_cache_pilot_record_response_purge(ngx_http_request_t *r,
        ngx_http_cache_pilot_purge_stats_e purge_type,
        ngx_flag_t soft,
        ngx_uint_t count) {
    ngx_http_cache_pilot_record_purge(r, purge_type, soft, count);
}

void
ngx_http_cache_pilot_record_purge(ngx_http_request_t *r,
                                  ngx_http_cache_pilot_purge_stats_e purge_type,
                                  ngx_flag_t soft,
                                  ngx_uint_t count) {
    ngx_http_cache_pilot_request_ctx_t  *ctx;
    ngx_http_cache_pilot_main_conf_t    *pmcf;

    if (count == 0) {
        return;
    }

    ctx = ngx_http_cache_pilot_get_request_ctx(r);
    if (ctx == NULL) {
        return;
    }

    pmcf = ngx_http_get_module_main_conf(r, ngx_http_cache_pilot_module);

    switch (purge_type) {
    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_EXACT:
        if (soft) {
            NGX_CACHE_PILOT_METRICS_ADD(ngx_http_cache_pilot_metrics_ctx(pmcf),
                                        purged_exact_soft, count);
            ctx->purged_exact_soft += count;
        } else {
            NGX_CACHE_PILOT_METRICS_ADD(ngx_http_cache_pilot_metrics_ctx(pmcf),
                                        purged_exact_hard, count);
            ctx->purged_exact_hard += count;
        }
        break;

    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_WILDCARD:
        if (soft) {
            NGX_CACHE_PILOT_METRICS_ADD(ngx_http_cache_pilot_metrics_ctx(pmcf),
                                        purged_wildcard_soft, count);
            ctx->purged_wildcard_soft += count;
        } else {
            NGX_CACHE_PILOT_METRICS_ADD(ngx_http_cache_pilot_metrics_ctx(pmcf),
                                        purged_wildcard_hard, count);
            ctx->purged_wildcard_hard += count;
        }
        break;

    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_TAG:
        if (soft) {
            NGX_CACHE_PILOT_METRICS_ADD(ngx_http_cache_pilot_metrics_ctx(pmcf),
                                        purged_tag_soft, count);
            ctx->purged_tag_soft += count;
        } else {
            NGX_CACHE_PILOT_METRICS_ADD(ngx_http_cache_pilot_metrics_ctx(pmcf),
                                        purged_tag_hard, count);
            ctx->purged_tag_hard += count;
        }
        break;

    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_ALL:
        if (soft) {
            NGX_CACHE_PILOT_METRICS_ADD(ngx_http_cache_pilot_metrics_ctx(pmcf),
                                        purged_all_soft, count);
            ctx->purged_all_soft += count;
        } else {
            NGX_CACHE_PILOT_METRICS_ADD(ngx_http_cache_pilot_metrics_ctx(pmcf),
                                        purged_all_hard, count);
            ctx->purged_all_hard += count;
        }
        break;
    }
}

void
ngx_http_cache_pilot_record_purge_request(ngx_http_request_t *r,
        ngx_http_cache_pilot_purge_stats_e purge_type, ngx_flag_t soft) {
    ngx_http_cache_pilot_main_conf_t     *pmcf;
    ngx_http_cache_pilot_metrics_shctx_t *metrics;

    pmcf = ngx_http_get_module_main_conf(r, ngx_http_cache_pilot_module);
    metrics = ngx_http_cache_pilot_metrics_ctx(pmcf);

    switch (purge_type) {
    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_EXACT:
        if (soft) {
            NGX_CACHE_PILOT_METRICS_INC(metrics, purges_exact_soft);
        } else {
            NGX_CACHE_PILOT_METRICS_INC(metrics, purges_exact_hard);
        }
        break;

    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_WILDCARD:
        if (soft) {
            NGX_CACHE_PILOT_METRICS_INC(metrics, purges_wildcard_soft);
        } else {
            NGX_CACHE_PILOT_METRICS_INC(metrics, purges_wildcard_hard);
        }
        break;

    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_TAG:
        if (soft) {
            NGX_CACHE_PILOT_METRICS_INC(metrics, purges_tag_soft);
        } else {
            NGX_CACHE_PILOT_METRICS_INC(metrics, purges_tag_hard);
        }
        break;

    case NGX_HTTP_CACHE_PILOT_PURGE_STATS_ALL:
        if (soft) {
            NGX_CACHE_PILOT_METRICS_INC(metrics, purges_all_soft);
        } else {
            NGX_CACHE_PILOT_METRICS_INC(metrics, purges_all_hard);
        }
        break;
    }
}

void
ngx_http_cache_pilot_record_key_index_exact_fanout(ngx_http_request_t *r) {
    ngx_http_cache_pilot_main_conf_t     *pmcf;
    ngx_http_cache_pilot_metrics_shctx_t *metrics;

    pmcf = ngx_http_get_module_main_conf(r, ngx_http_cache_pilot_module);
    metrics = ngx_http_cache_pilot_metrics_ctx(pmcf);

    NGX_CACHE_PILOT_METRICS_INC(metrics, key_index_exact_fanout);
}

void
ngx_http_cache_pilot_record_key_index_wildcard_hit(ngx_http_request_t *r) {
    ngx_http_cache_pilot_main_conf_t     *pmcf;
    ngx_http_cache_pilot_metrics_shctx_t *metrics;

    pmcf = ngx_http_get_module_main_conf(r, ngx_http_cache_pilot_module);
    metrics = ngx_http_cache_pilot_metrics_ctx(pmcf);

    NGX_CACHE_PILOT_METRICS_INC(metrics, key_index_wildcard_hits);
}

static size_t
ngx_http_cache_pilot_json_escaped_len(ngx_str_t *value) {
    size_t      len;
    ngx_uint_t  i;

    len = value->len;

    for (i = 0; i < value->len; i++) {
        if (value->data[i] == '"' || value->data[i] == '\\') {
            len++;
            continue;
        }

        if (value->data[i] < 0x20) {
            len += 5;
        }
    }

    return len;
}

static u_char *
ngx_http_cache_pilot_json_escape(u_char *dst, ngx_str_t *value) {
    static u_char  hex[] = "0123456789abcdef";
    ngx_uint_t     i;
    u_char         ch;

    for (i = 0; i < value->len; i++) {
        ch = value->data[i];

        if (ch == '"' || ch == '\\') {
            *dst++ = '\\';
            *dst++ = ch;
            continue;
        }

        if (ch < 0x20) {
            *dst++ = '\\';
            *dst++ = 'u';
            *dst++ = '0';
            *dst++ = '0';
            *dst++ = hex[ch >> 4];
            *dst++ = hex[ch & 0x0f];
            continue;
        }

        *dst++ = ch;
    }

    return dst;
}

ngx_http_cache_pilot_request_ctx_t *
ngx_http_cache_pilot_get_request_ctx(ngx_http_request_t *r) {
    ngx_http_cache_pilot_request_ctx_t  *ctx;

    ctx = ngx_http_get_module_ctx(r, ngx_http_cache_pilot_module);
    if (ctx != NULL) {
        return ctx;
    }

    ctx = ngx_pcalloc(r->pool, sizeof(ngx_http_cache_pilot_request_ctx_t));
    if (ctx == NULL) {
        return NULL;
    }

    ngx_http_set_ctx(r, ctx, ngx_http_cache_pilot_module);

    return ctx;
}

static ngx_str_t
ngx_http_cache_pilot_response_path_value(ngx_http_request_t *r) {
    static ngx_str_t  values[] = {
        ngx_null_string,
        ngx_string("exact-key-fanout"),
        ngx_string("key-prefix-index"),
        ngx_string("filesystem-fallback"),
        ngx_string("reused-persisted-index")
    };

    ngx_http_cache_pilot_request_ctx_t  *ctx;
    ngx_str_t                            empty;
    ngx_uint_t                           nelts;

    empty.len = 0;
    empty.data = NULL;

    ctx = ngx_http_get_module_ctx(r, ngx_http_cache_pilot_module);
    nelts = sizeof(values) / sizeof(values[0]);

    if (ctx == NULL || ctx->purge_path >= nelts) {
        return empty;
    }

    return values[ctx->purge_path];
}

static ngx_str_t
ngx_http_cache_pilot_decline_reason_value(ngx_http_request_t *r) {
    static ngx_str_t  values[] = {
        ngx_null_string,
        ngx_string("index_not_configured"),
        ngx_string("unsupported_platform"),
        ngx_string("flush_pending_failed"),
        ngx_string("zone_not_registered"),
        ngx_string("reader_unavailable"),
        ngx_string("index_not_ready"),
        ngx_string("not_found"),
        ngx_string("no_tags")
    };

    ngx_http_cache_pilot_request_ctx_t  *ctx;
    ngx_str_t                            reason;
    ngx_uint_t                           nelts;

    ctx = ngx_http_get_module_ctx(r, ngx_http_cache_pilot_module);
    nelts = sizeof(values) / sizeof(values[0]);

    if (ctx == NULL || ctx->decline_reason == NGX_HTTP_CACHE_PILOT_DECLINE_UNSET
            || ctx->decline_reason >= nelts) {
        ngx_str_set(&reason, "unknown");
        return reason;
    }

    return values[ctx->decline_reason];
}

ngx_uint_t
ngx_http_cache_pilot_decline_reason(ngx_http_request_t *r) {
    ngx_http_cache_pilot_request_ctx_t  *ctx;

    ctx = ngx_http_get_module_ctx(r, ngx_http_cache_pilot_module);
    if (ctx == NULL
            || ctx->decline_reason == NGX_HTTP_CACHE_PILOT_DECLINE_UNSET) {
        return NGX_HTTP_CACHE_PILOT_DECLINE_UNSET;
    }

    return ctx->decline_reason;
}

static ngx_http_cache_pilot_metrics_shctx_t *
ngx_http_cache_pilot_metrics_ctx(ngx_http_cache_pilot_main_conf_t *pmcf) {
    if (pmcf == NULL) {
        return NULL;
    }

    if (pmcf->metrics == NULL && pmcf->metrics_zone != NULL) {
        pmcf->metrics = pmcf->metrics_zone->data;
    }

    return pmcf->metrics;
}

ngx_int_t
ngx_http_cache_pilot_request_mode(ngx_http_request_t *r, ngx_flag_t default_soft) {
    ngx_http_cache_pilot_loc_conf_t  *cplcf;
    ngx_list_part_t  *part;
    ngx_table_elt_t  *header;
    ngx_uint_t        i;

    cplcf = ngx_http_get_module_loc_conf(r, ngx_http_cache_pilot_module);
    if (cplcf == NULL || cplcf->purge_mode_header.len == 0) {
        return default_soft;
    }

    part = &r->headers_in.headers.part;
    header = part->elts;

    for (i = 0; ; i++) {
        if (i >= part->nelts) {
            if (part->next == NULL) {
                break;
            }

            part = part->next;
            header = part->elts;
            i = 0;
        }

        if (header[i].key.len != cplcf->purge_mode_header.len) {
            continue;
        }

        if (ngx_strncasecmp(header[i].key.data, cplcf->purge_mode_header.data,
                            cplcf->purge_mode_header.len) != 0) {
            continue;
        }

        if ((header[i].value.len == 1 && header[i].value.data[0] == '1')
                || (header[i].value.len == 4
                    && ngx_strncasecmp(header[i].value.data,
                                       (u_char *) "soft", 4) == 0)
                || (header[i].value.len == 4
                    && ngx_strncasecmp(header[i].value.data,
                                       (u_char *) "true", 4) == 0)) {
            return 1;
        }

        return 0;
    }

    return default_soft;
}
