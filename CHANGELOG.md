# Changelog

## UNRELEASED

## 2.1.1 - 2026-12-23

Restart nginx after upgrading: a reload keeps the old module loaded.

### Added

- `unknown` count in the cache entry stats: entries loaded from disk and not stored or served since.

### Fixed

- Cache entry stats counted every stored response as `expired`, and none as `valid`.

## 2.1.0 - 2026-12-23

### Security

- Purges and index bootstrap no longer follow symbolic links inside the cache directory (CVE-2026-108981, inherited from `ngx_cache_purge`). Previously anyone able to write to the cache directory, such as an application running as the nginx user, could make `purge_all` delete files outside it, or soft and wildcard purges modify or remove them.
- Index bootstrap reads the whole cache key, so purging a key no longer also purges longer keys that extend it after a newline, and no longer reads cache tags from response bodies.

### Upgrade notes

- Restart nginx or do a binary upgrade after installing: a reload keeps the old module, and the symbolic link fix with it.
- Indexing is on by default for every purge-enabled location with a cache, now also when the cache is configured inside a `location`. No directive is needed. The default 32m index holds in the order of 70,000 files: raise `cache_pilot_index_zone_size` for larger caches, or set `cache_pilot_index off;` to opt a location out.
- Large purges are answered when they finish, so allow for that in the purge client's timeout.
- Cache subdirectories that are symbolic links are now skipped, and `purge_all` leaves files that are not nginx cache files in place.
- Cache tags are now case-sensitive when deduplicated, matching how they are purged.

### Added

- `Cache-Groups` (RFC 9875) response headers can be indexed as tags by adding the header to `cache_pilot_tag_headers`.
- Stats report indexed entries, free index memory and whether the index lost entries.
- README recipes for serving stale after a soft purge and for reporting `Cache-Status`.
- CI builds, tests, and benchmarks against nginx `1.30.9` (latest stable) and `1.31.11` (latest mainline); source builds and the full `Test::Nginx` suite pass on both versions.

### Changed

- A `PURGE` carrying a `Surrogate-Key`, `Cache-Tag`, `Cache-Groups` or configured tag header that the location cannot honour is declined with `412`, instead of purging by key or `purge_all`.
- One worker builds the index, in batches, while serving requests, and no longer waits for the cache loader.
- `purge_all`, wildcard and tag purges over many files run in batches, so they no longer block the worker. The request is answered when the purge is done.
- Tag purges read the cache files when the index is incomplete, instead of being declined with `412`.
- Wildcard purges use an ordered key index instead of scanning every entry, and ignore case like the filesystem walk.
- The source of the main module file is split into configuration, protocol, purge and response files.
- CI matrix covers the oldest validated nginx (`1.26.3`), latest stable (`1.30.9`), and latest mainline (`1.31.11`); intermediate `1.28.3` and `1.29.8` pins were dropped because no code special-cases those releases.
- Default local nginx version for development, dev-image builds, and dev-image tags changed from `1.25.5` to latest mainline (`1.31.11`).
- Corrected the documented dev image tag `ghcr.io/wpelevator/ngx-cache-pilot--dev:1.0.0-nginx-<nginx-version>` in the development workflow docs.
- Rewrote `README.md`: deduplicated sections that had accumulated over time, added a table of contents, explained what a distro nginx ABI is and how `Vary` turns one cache key into several cache files, and stated up front how the module differs from `ngx_cache_purge` (cache tags, soft purge, indexed fanout instead of a per-purge cache-directory walk, metrics endpoint). Removed a stale note claiming the trailing purge argument is stored as a literal string; every condition is compiled as a complex value.
- Run Launchpad publishing to `ppa:wpelevator/packages` automatically for semantic-version tag pushes and reject tags that do not match the upstream version in `debian/changelog`.

### Fixed

- Tag purges find a response as soon as it is stored, also while a slow client is still receiving it.
- A full index zone is logged once instead of on every response.
- Tags of FastCGI responses are read back from cache files.
- A purge that fails to delete or expire a matching file answers `500` instead of `200`.
- Entries for files removed by the cache manager are dropped from the index.
- Reloading with an index zone too small for the cache no longer leaves nginx without worker processes.
- Workers no longer crash-loop with `error_log ... debug` while waiting for the cache loader.
- Exact purges reach indexed `Vary` variants even when the purge request selects a variant that is not cached.
- Tag purges find responses whose tag headers are hidden with `proxy_hide_header`.
- Purge requests, uncacheable responses and failed upstream requests no longer overwrite or add index entries.
- Responses cached by subrequests (slices, SSI includes, background updates) are now indexed. The module's header filter was never installed.
- Purging tag `abc` works when the response also carries `Abc`.
- Soft exact purges with `Vary` variants no longer count one file twice.
- Exact hard and soft purges now clear cached upstream error nodes (`error_page` intercepted statuses and cached 502/504 entries) and any expired file underneath instead of failing with HTTP `500`.
- Inline purge protocol selection now matches the location's own `*_pass` upstream (and prefers a `*_pass` set inside an `if` block over a parent-copied one) instead of short-circuiting on fixed protocol table order.
- Publish Ubuntu 26.04 (`resolute`) PPA source uploads alongside `noble`.
- Document installing the module from `ppa:wpelevator/packages` in the packaged install instructions.
- Document the minimum supported nginx version of `1.21.4`.

### Removed

- Stop publishing Ubuntu 22.04 (`jammy`) PPA uploads. Jammy ships nginx `1.18.0`, which lacks the `ngx_rbtree_data()` API this module requires, and provides no `nginx-dev` or `nginx-abi-*` packages, so its builds could never produce an installable package.

## 2.0.0 - 2026-07-29

### Changed

- Purge misses are now idempotent: known not-found results return `200` with zero purged counters instead of `412`. Clients that need to detect no-op purges must inspect the response counters.

### Fixed

- Hardened purge-miss accounting so only explicit not-found declines are accepted as successful misses; unknown decline reasons still fail closed.
- Kept cache-key indexing correct for cache writes without tags.

## 1.2.0 - 2026-06-10

### Added

- Added Ubuntu PPA source-package publishing for Jammy and Noble.
- Added published development and packaging container images.
- Exposed cache-index health diagnostics and added benchmark summaries to pull requests.
- Expanded tests for conditional locations, purge accounting, index readiness, diagnostics, and response types.

### Changed

- Reused source artifacts between PPA uploads and prebuilt container images in CI.
- Removed the redundant runtime `NGINX_CACHE` guard because cache support is a build-time requirement.
- Documented release versioning and container-based packaging workflows.

### Fixed

- Inherited purge handlers correctly in child locations created by `if`.
- Corrected hard-purge accounting and stale cache-index cleanup.
- Marked the cache index ready after cache writes without tags.
- Improved Docker build performance.

## 1.1.0 - 2026-05-21

### Added

- Added a GitHub Codespaces development container for the build and test workflow.

### Changed

- Moved the `NGINX_CACHE` requirement check from runtime code to the NGINX module build configuration.

## 1.0.0 - 2026-04-21

- First reference release of the fork.
