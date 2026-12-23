#include "ngx_cache_pilot_walk.h"

#include <ngx_http.h>


/* nginx supports three levels below the cache path; leave some headroom. */
#define NGX_HTTP_CACHE_PILOT_WALK_MAX_DEPTH  8


static ngx_flag_t
ngx_http_cache_pilot_walk_is_cache_file(const char *name) {
    ngx_uint_t  i;

    for (i = 0; i < 2 * NGX_HTTP_CACHE_KEY_LEN; i++) {
        if (!((name[i] >= '0' && name[i] <= '9')
                || (name[i] >= 'a' && name[i] <= 'f'))) {
            return 0;
        }
    }

    return name[i] == '\0';
}


typedef struct {
    DIR        *dir;
    ngx_str_t   path;
} ngx_http_cache_pilot_walk_level_t;

struct ngx_http_cache_pilot_walker_s {
    ngx_http_cache_pilot_walk_level_t  levels[NGX_HTTP_CACHE_PILOT_WALK_MAX_DEPTH
            + 1];
    ngx_uint_t   depth;    /* number of open levels */
    ngx_flag_t   failed;
};


/* Takes ownership of fd and of path->data. */
static ngx_int_t
ngx_http_cache_pilot_walk_push(ngx_http_cache_pilot_walker_t *walker, int fd,
                               ngx_str_t *path, ngx_log_t *log) {
    DIR  *dir;

    dir = fdopendir(fd);
    if (dir == NULL) {
        ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                      "fdopendir() \"%V\" failed", path);
        close(fd);
        ngx_free(path->data);
        return NGX_ERROR;
    }

    walker->levels[walker->depth].dir = dir;
    walker->levels[walker->depth].path = *path;
    walker->depth++;

    return NGX_OK;
}


static void
ngx_http_cache_pilot_walk_pop(ngx_http_cache_pilot_walker_t *walker) {
    walker->depth--;
    closedir(walker->levels[walker->depth].dir);
    ngx_free(walker->levels[walker->depth].path.data);
}


ngx_http_cache_pilot_walker_t *
ngx_http_cache_pilot_walk_open(ngx_str_t *root, ngx_log_t *log) {
    ngx_http_cache_pilot_walker_t  *walker;
    ngx_str_t                       path;
    int                             fd;

    fd = open((const char *) root->data, O_RDONLY | O_DIRECTORY);
    if (fd == -1) {
        ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                      "open() \"%V\" failed", root);
        return NULL;
    }

    walker = ngx_calloc(sizeof(ngx_http_cache_pilot_walker_t), log);
    path.len = root->len;
    path.data = ngx_alloc(root->len + 1, log);

    if (walker == NULL || path.data == NULL) {
        close(fd);
        ngx_free(walker);
        ngx_free(path.data);
        return NULL;
    }

    ngx_memcpy(path.data, root->data, root->len);
    path.data[root->len] = '\0';

    if (ngx_http_cache_pilot_walk_push(walker, fd, &path, log) != NGX_OK) {
        ngx_free(walker);
        return NULL;
    }

    return walker;
}


void
ngx_http_cache_pilot_walk_close(ngx_http_cache_pilot_walker_t *walker) {
    while (walker->depth > 0) {
        ngx_http_cache_pilot_walk_pop(walker);
    }

    ngx_free(walker);
}


ngx_int_t
ngx_http_cache_pilot_walk_step(ngx_http_cache_pilot_walker_t *walker,
                               ngx_uint_t limit,
                               ngx_http_cache_pilot_walk_pt handler,
                               void *data, ngx_log_t *log) {
    ngx_http_cache_pilot_walk_level_t  *level;
    struct dirent                      *entry;
    struct stat                         sb;
    ngx_str_t                           child;
    ngx_int_t                           rc;
    ngx_uint_t                          handled;
    size_t                              len;
    int                                 child_fd;

    handled = 0;

    while (walker->depth > 0) {
        if (limit != 0 && handled >= limit) {
            return NGX_AGAIN;
        }

        level = &walker->levels[walker->depth - 1];

        entry = readdir(level->dir);
        if (entry == NULL) {
            ngx_http_cache_pilot_walk_pop(walker);
            continue;
        }

        if (ngx_strcmp(entry->d_name, ".") == 0
                || ngx_strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        /* Entries removed while walking are expected. */
        if (fstatat(dirfd(level->dir), entry->d_name, &sb, AT_SYMLINK_NOFOLLOW)
                == -1) {
            continue;
        }

        if (!S_ISDIR(sb.st_mode)
                && !(S_ISREG(sb.st_mode)
                     && ngx_http_cache_pilot_walk_is_cache_file(entry->d_name))) {
            continue;
        }

        len = ngx_strlen(entry->d_name);
        child.len = level->path.len + 1 + len;
        child.data = ngx_alloc(child.len + 1, log);
        if (child.data == NULL) {
            return NGX_ERROR;
        }

        ngx_snprintf(child.data, child.len + 1, "%V/%s%Z", &level->path,
                     entry->d_name);

        if (!S_ISDIR(sb.st_mode)) {
            rc = handler(data, dirfd(level->dir), entry->d_name, &child, log);
            ngx_free(child.data);
            handled++;

            if (rc == NGX_ABORT) {
                return NGX_ABORT;
            }

            continue;
        }

        /*
         * A failure on one directory does not stop the others.  Unreadable
         * directories are reported, file handler errors are only logged by
         * the handler.
         */
        if (walker->depth > NGX_HTTP_CACHE_PILOT_WALK_MAX_DEPTH) {
            ngx_log_error(NGX_LOG_CRIT, log, 0,
                          "cache directory \"%V\" is nested too deeply",
                          &child);
            walker->failed = 1;
            ngx_free(child.data);
            continue;
        }

        child_fd = openat(dirfd(level->dir), entry->d_name,
                          O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (child_fd == -1) {
            /* Removed or replaced since the fstatat() is expected. */
            if (ngx_errno != NGX_ENOENT && ngx_errno != NGX_ENOTDIR
                    && ngx_errno != NGX_ELOOP) {
                ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                              "openat() \"%V\" failed", &child);
                walker->failed = 1;
            }

            ngx_free(child.data);
            continue;
        }

        if (ngx_http_cache_pilot_walk_push(walker, child_fd, &child, log)
                != NGX_OK) {
            walker->failed = 1;
        }
    }

    return walker->failed ? NGX_ERROR : NGX_OK;
}


ngx_int_t
ngx_http_cache_pilot_walk(ngx_str_t *root,
                          ngx_http_cache_pilot_walk_pt handler,
                          void *data, ngx_log_t *log) {
    ngx_http_cache_pilot_walker_t  *walker;
    ngx_int_t                       rc;

    walker = ngx_http_cache_pilot_walk_open(root, log);
    if (walker == NULL) {
        return NGX_ERROR;
    }

    rc = ngx_http_cache_pilot_walk_step(walker, 0, handler, data, log);
    ngx_http_cache_pilot_walk_close(walker);

    return rc == NGX_OK ? NGX_OK : NGX_ERROR;
}
