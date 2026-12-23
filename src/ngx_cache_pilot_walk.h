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


#endif
