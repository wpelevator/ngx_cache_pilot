#ifndef _NGX_CACHE_PILOT_WALK_H_INCLUDED_
#define _NGX_CACHE_PILOT_WALK_H_INCLUDED_


#include <ngx_config.h>
#include <ngx_core.h>


/*
 * Called for every cache file.  dirfd and name address the file relative to
 * its directory, so operations on it cannot be redirected by a symlink that
 * replaces a parent directory.  path is the full name of the same file.
 * Returning NGX_ABORT stops the walk.
 */
typedef ngx_int_t (*ngx_http_cache_pilot_walk_pt)(void *data, int dirfd,
        const char *name, ngx_str_t *path, ngx_log_t *log);


/*
 * Walk a cache directory.  Unlike ngx_walk_tree() this never follows symbolic
 * links below the root and only reports regular files named like nginx cache
 * files.  The root itself may be a symbolic link.
 */
ngx_int_t ngx_http_cache_pilot_walk(ngx_str_t *root,
                                    ngx_http_cache_pilot_walk_pt handler,
                                    void *data, ngx_log_t *log);


/*
 * The same walk in batches.  walk_step() handles up to limit files (0 for all)
 * and returns NGX_AGAIN while more may remain, NGX_OK or NGX_ERROR when done,
 * or NGX_ABORT if the handler asked to stop.  walk_close() is always required.
 */
typedef struct ngx_http_cache_pilot_walker_s  ngx_http_cache_pilot_walker_t;

ngx_http_cache_pilot_walker_t *ngx_http_cache_pilot_walk_open(ngx_str_t *root,
        ngx_log_t *log);
ngx_int_t ngx_http_cache_pilot_walk_step(
    ngx_http_cache_pilot_walker_t *walker, ngx_uint_t limit,
    ngx_http_cache_pilot_walk_pt handler, void *data, ngx_log_t *log);
void ngx_http_cache_pilot_walk_close(ngx_http_cache_pilot_walker_t *walker);


#endif
