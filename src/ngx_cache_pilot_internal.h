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

/* Declarations shared by the configuration, protocol, purge and response code. */

#ifndef _NGX_CACHE_PILOT_INTERNAL_H_INCLUDED_
#define _NGX_CACHE_PILOT_INTERNAL_H_INCLUDED_

#include <ngx_config.h>
#include <nginx.h>
#include <ngx_core.h>
#include <ngx_http.h>
#include "ngx_cache_pilot_index.h"
#include "ngx_cache_pilot_metrics.h"
#include "ngx_cache_pilot_walk.h"

#ifndef nginx_version
    #error This module cannot be build against an unknown nginx version.
#endif

#if (nginx_version >= 1025004)
    #define ngx_http_cache_pilot_request_terminated(r) ((r)->main->terminated)
#else
    #define ngx_http_cache_pilot_request_terminated(r) 0
#endif

/* A node valid_sec in the past; 0 means the expiry is not known. */
#define NGX_HTTP_CACHE_PILOT_EXPIRED 1

#define NGX_RESPONSE_TYPE_JSON 1
#define NGX_RESPONSE_TYPE_TEXT 2

typedef struct ngx_http_cache_pilot_partial_ctx_s
    ngx_http_cache_pilot_partial_ctx_t;

typedef struct ngx_http_cache_pilot_protocol_s
    ngx_http_cache_pilot_protocol_t;

typedef struct ngx_http_cache_pilot_index_purge_ctx_s
    ngx_http_cache_pilot_index_purge_ctx_t;

struct ngx_http_cache_pilot_partial_ctx_s {
    ngx_http_file_cache_t *cache;
    u_char *key_partial;
    u_char *key_in_file;
    ngx_uint_t key_len;
    ngx_uint_t purged;
    ngx_flag_t soft;
    ngx_flag_t failed;    /* a file that should have been purged was not */
};

struct ngx_http_cache_pilot_index_purge_ctx_s {
    ngx_http_file_cache_t          *cache;
    ngx_http_cache_index_zone_t    *zone;
    ngx_http_cache_index_store_t   *reader;
    ngx_log_t                      *log;
};

struct ngx_http_cache_pilot_protocol_s {
    ngx_uint_t                    id;
    ngx_str_t                     directive;
    const char                   *cache_key_error;
    const char                   *cache_error;
    ngx_module_t                 *module;
    size_t                        conf_offset;
    void *(*request_loc_conf)(ngx_http_request_t *r);
    void *(*config_loc_conf)(ngx_conf_t *cf);
    ngx_http_upstream_conf_t *(*upstream_conf)(void *protocol_loc_conf);
    ngx_http_complex_value_t *(*cache_key)(void *protocol_loc_conf);
    ngx_flag_t (*has_pass)(void *protocol_loc_conf);
    ngx_flag_t (*has_cache)(void *protocol_loc_conf);
    ngx_http_file_cache_t *(*cache)(void *protocol_loc_conf);
#  if (nginx_version >= 1007009)
    ngx_int_t (*cache_get)(ngx_http_request_t *r, void *protocol_loc_conf,
                           ngx_http_upstream_t *u,
                           ngx_http_file_cache_t **cache);
#  endif
};

ngx_int_t ngx_http_cache_pilot_access_handler(ngx_http_request_t *r);
ngx_int_t ngx_http_cache_pilot_cache_get(
    ngx_http_request_t *r, ngx_http_upstream_t *u, ngx_http_file_cache_t **cache);
ngx_int_t ngx_http_cache_pilot_complex_value_set(ngx_http_complex_value_t *cv);
char *ngx_http_cache_pilot_conf(
    ngx_conf_t *cf, ngx_http_cache_pilot_conf_t *cpcf);
ngx_uint_t ngx_http_cache_pilot_decline_reason(ngx_http_request_t *r);
ngx_int_t ngx_http_cache_pilot_dispatch_special(
    ngx_http_request_t *r, ngx_http_file_cache_t *cache, ngx_http_cache_pilot_loc_conf_t *cplcf, ngx_flag_t *handled);
ngx_http_cache_pilot_request_ctx_t *ngx_http_cache_pilot_get_request_ctx(
    ngx_http_request_t *r);
void ngx_http_cache_pilot_handler(ngx_http_request_t *r);
#if (NGX_HTTP_CACHE)
ngx_http_file_cache_node_t *ngx_http_cache_pilot_lookup(
    ngx_http_file_cache_t *cache, u_char *key);
#endif
ngx_int_t ngx_http_cache_pilot_init(
    ngx_http_request_t *r, ngx_http_file_cache_t *cache, ngx_http_complex_value_t *cache_key);
char *ngx_http_cache_pilot_protocol_attach(
    ngx_conf_t *cf, ngx_http_cache_pilot_loc_conf_t *conf, ngx_http_core_loc_conf_t *clcf, void *protocol_loc_conf,
    ngx_http_cache_pilot_protocol_t *protocol, ngx_flag_t has_pass, ngx_http_handler_pt prev_original_handler);
ngx_http_cache_pilot_conf_t *ngx_http_cache_pilot_protocol_conf_slot(
    ngx_http_cache_pilot_loc_conf_t *conf, ngx_http_cache_pilot_protocol_t *protocol);
void ngx_http_cache_pilot_record_key_index_exact_fanout(ngx_http_request_t *r);
void ngx_http_cache_pilot_record_key_index_wildcard_hit(ngx_http_request_t *r);
void ngx_http_cache_pilot_record_purge(
    ngx_http_request_t *r, ngx_http_cache_pilot_purge_stats_e purge_type, ngx_flag_t soft, ngx_uint_t count);
void ngx_http_cache_pilot_record_purge_request(
    ngx_http_request_t *r, ngx_http_cache_pilot_purge_stats_e purge_type, ngx_flag_t soft);
ngx_int_t ngx_http_cache_pilot_request_mode(
    ngx_http_request_t *r, ngx_flag_t default_soft);
ngx_int_t ngx_http_cache_pilot_send_decline_response(ngx_http_request_t *r);
ngx_int_t ngx_http_cache_pilot_send_response(ngx_http_request_t *r);
void ngx_http_cache_pilot_set_decline_reason(
    ngx_http_request_t *r, ngx_http_cache_pilot_decline_reason_e reason);
void ngx_http_cache_pilot_set_response_path(
    ngx_http_request_t *r, ngx_http_cache_pilot_purge_path_e purge_path);
char *ngx_http_fastcgi_cache_purge_conf(
    ngx_conf_t *cf, ngx_command_t *cmd, void *conf);
char *ngx_http_proxy_cache_purge_conf(
    ngx_conf_t *cf, ngx_command_t *cmd, void *conf);
char *ngx_http_scgi_cache_purge_conf(
    ngx_conf_t *cf, ngx_command_t *cmd, void *conf);
char *ngx_http_uwsgi_cache_purge_conf(
    ngx_conf_t *cf, ngx_command_t *cmd, void *conf);

char *ngx_http_cache_pilot_stats_conf(ngx_conf_t *cf, ngx_command_t *cmd,
                                      void *conf);
ngx_int_t ngx_http_cache_pilot_exact_purge(ngx_http_request_t *r);
ngx_int_t ngx_http_cache_pilot_exact_purge_soft(ngx_http_request_t *r);
ngx_int_t ngx_http_cache_pilot_is_partial(ngx_http_request_t *r);

extern ngx_http_cache_pilot_protocol_t  ngx_http_cache_pilot_protocols[];

#endif
