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


/* Takes ownership of fd. */
static ngx_int_t
ngx_http_cache_pilot_walk_dir(int fd, ngx_str_t *path, ngx_uint_t depth,
                              ngx_http_cache_pilot_walk_pt handler,
                              void *data, ngx_log_t *log) {
    DIR            *dir;
    struct dirent  *entry;
    struct stat     sb;
    ngx_str_t       child;
    ngx_int_t       rc;
    size_t          len;
    int             child_fd;
    ngx_flag_t      failed;

    dir = fdopendir(fd);
    if (dir == NULL) {
        ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                      "fdopendir() \"%V\" failed", path);
        close(fd);
        return NGX_ERROR;
    }

    rc = NGX_OK;
    failed = 0;

    while (rc != NGX_ABORT && (entry = readdir(dir)) != NULL) {
        if (ngx_strcmp(entry->d_name, ".") == 0
                || ngx_strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        /* Entries removed while walking are expected. */
        if (fstatat(dirfd(dir), entry->d_name, &sb, AT_SYMLINK_NOFOLLOW)
                == -1) {
            continue;
        }

        if (!S_ISDIR(sb.st_mode)
                && !(S_ISREG(sb.st_mode)
                     && ngx_http_cache_pilot_walk_is_cache_file(entry->d_name))) {
            continue;
        }

        len = ngx_strlen(entry->d_name);
        child.len = path->len + 1 + len;
        child.data = ngx_alloc(child.len + 1, log);
        if (child.data == NULL) {
            rc = NGX_ABORT;
            break;
        }

        ngx_snprintf(child.data, child.len + 1, "%V/%s%Z", path,
                     entry->d_name);

        if (S_ISDIR(sb.st_mode)) {
            child_fd = -1;

            if (depth >= NGX_HTTP_CACHE_PILOT_WALK_MAX_DEPTH) {
                ngx_log_error(NGX_LOG_CRIT, log, 0,
                              "cache directory \"%V\" is nested too deeply",
                              &child);
                failed = 1;

            } else {
                child_fd = openat(dirfd(dir), entry->d_name,
                                  O_RDONLY | O_DIRECTORY | O_NOFOLLOW);

                /* Removed or replaced since the fstatat() is expected. */
                if (child_fd == -1 && ngx_errno != NGX_ENOENT
                        && ngx_errno != NGX_ENOTDIR && ngx_errno != NGX_ELOOP) {
                    ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                                  "openat() \"%V\" failed", &child);
                    failed = 1;
                }
            }

            if (child_fd != -1) {
                rc = ngx_http_cache_pilot_walk_dir(child_fd, &child, depth + 1,
                                                   handler, data, log);
                if (rc == NGX_ERROR) {
                    failed = 1;
                }
            }

        } else {
            rc = handler(data, dirfd(dir), entry->d_name, &child, log);
        }

        ngx_free(child.data);
    }

    closedir(dir);

    /*
     * A failure on one entry does not stop the others.  Unreadable directories
     * are reported, file handler errors are only logged by the handler.
     */
    if (rc == NGX_ABORT) {
        return NGX_ABORT;
    }

    return failed ? NGX_ERROR : NGX_OK;
}


ngx_int_t
ngx_http_cache_pilot_walk(ngx_str_t *root,
                          ngx_http_cache_pilot_walk_pt handler,
                          void *data, ngx_log_t *log) {
    int  fd;

    fd = open((const char *) root->data, O_RDONLY | O_DIRECTORY);
    if (fd == -1) {
        ngx_log_error(NGX_LOG_CRIT, log, ngx_errno,
                      "open() \"%V\" failed", root);
        return NGX_ERROR;
    }

    return ngx_http_cache_pilot_walk_dir(fd, root, 0, handler, data, log)
           == NGX_OK ? NGX_OK : NGX_ERROR;
}
