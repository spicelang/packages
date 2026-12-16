<p align="center">
  <img alt="Spice Logo" src="https://raw.githubusercontent.com/spicelang/spice/main/docs/docs/static/logo_large_white_background_blur.png" height="230" />
  <h3 align="center">Official Spice Packages</h3>
  <p align="center">Official packages for the Spice programming language.</p>
  <p align="center">
    <a target="_blank" href="https://github.com/spicelang/spice/releases/latest"><img alt="Latest Spice release" src="https://img.shields.io/github/v/release/spicelang/spice?include_prereleases&label=spice"></a>
    <a target="_blank" href="https://github.com/spicelang/packages/actions/workflows/ci.yml"><img alt="CI status" src="https://github.com/spicelang/packages/actions/workflows/ci.yml/badge.svg?branch=main"></a>
    <a target="_blank" href="./LICENSE"><img alt="License" src="https://img.shields.io/github/license/spicelang/packages"></a>
    <a target="_blank" href="https://discord.gg/D6sCsJyWPg"><img alt="Discord server" src="https://dcbadge.limes.pink/api/server/D6sCsJyWPg?style=flat"></a>
  </p>
</p>

---

This is the home repo of the official packages for the [Spice programming language](https://github.com/spicelang/spice).

## Packages

| Package                         | Description                                                                                     | Spice Rack                                               |
|---------------------------------|-------------------------------------------------------------------------------------------------|----------------------------------------------------------|
| [github](./packages/github)     | Client for the GitHub REST API (repositories, issues, pull requests, releases, Actions, search) | [github](https://rack.spicelang.com/packages/github)     |
| [gtk4](./packages/gtk4)         | Bindings for the GTK 4 GUI toolkit                                                              | [gtk4](https://rack.spicelang.com/packages/gtk4)         |
| [gzip](./packages/gzip)         | Compress and decompress gzip data, in pure Spice (DEFLATE, CRC-32)                              | [gzip](https://rack.spicelang.com/packages/gzip)         |
| [libcurl](./packages/libcurl)   | Bindings for libcurl, used for network transfers that need https                                | [libcurl](https://rack.spicelang.com/packages/libcurl)   |
| [llvm](./packages/llvm)         | Bindings for the LLVM C API, to build, optimize and emit LLVM IR                                | [llvm](https://rack.spicelang.com/packages/llvm)         |
| [manifest](./packages/manifest) | Model, validation and comment-preserving editing of `spice.toml`, the manifest of packages    | [manifest](https://rack.spicelang.com/packages/manifest) |
| [mysql](./packages/mysql)       | Client for MySQL and MariaDB, written in Spice (TLS, prepared statements, connection pool)      | [mysql](https://rack.spicelang.com/packages/mysql)       |
| [postgres](./packages/postgres) | Client for PostgreSQL, written in Spice (TLS, SCRAM-SHA-256, prepared statements, connection pool) | [postgres](https://rack.spicelang.com/packages/postgres) |
| [semver](./packages/semver)     | Semantic versions and version constraints (`^`, `~`, wildcards, ranges)                         | [semver](https://rack.spicelang.com/packages/semver)     |
| [sqlite](./packages/sqlite)     | Bindings for SQLite, an embedded, file-based SQL database                                       | [sqlite](https://rack.spicelang.com/packages/sqlite)     |
| [tar](./packages/tar)           | Read and write tar archives, in pure Spice (ustar, GNU long names, pax)                         | [tar](https://rack.spicelang.com/packages/tar)           |
| [targz](./packages/targz)       | Pack directories into tar.gz archives and extract them, in pure Spice                           | [targz](https://rack.spicelang.com/packages/targz)       |
| [template](./packages/template) | HTML template engine with a Jinja-like syntax (inheritance, macros, includes, filters)          | [template](https://rack.spicelang.com/packages/template) |
| [tpde](./packages/tpde)         | Bindings for TPDE, a fast LLVM IR to ELF object back end (Linux, x86_64 and aarch64)            | [tpde](https://rack.spicelang.com/packages/tpde)         |
| [zip](./packages/zip)           | Create and extract zip archives, in pure Spice (stored and deflated, Unix modes)                | [zip](https://rack.spicelang.com/packages/zip)           |

© ChilliBits 2026
