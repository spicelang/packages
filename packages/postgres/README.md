# postgres

Client for [PostgreSQL](https://www.postgresql.org), written in Spice. It speaks the frontend/backend protocol (version
3) itself, on top of `std/net/socket` and `std/net/tls`, so it needs no `libpq`.

- TLS (`DISABLE`, `PREFER`, `REQUIRE`, `VERIFY_CA`, `VERIFY_FULL`, like `sslmode` of libpq)
- Authentication with `SCRAM-SHA-256` (the default since PostgreSQL 14), `md5` and `password`
- Queries with `$1`, `$2`, ... parameters, bound by the server (nothing to escape, one round trip), scripts with
  several statements and results, and server-side prepared statements
- Results with column metadata (type OIDs), typed accessors and conversion to JSON
- Transactions (including the failed state), init commands and run-time parameters per connection, session reset
- A thread-safe connection pool
- Connection URLs (`postgres://user:password@host:5432/database?sslmode=require`)
- Every field of the error responses of the server (SQLSTATE, detail, hint, constraint, ...) and the condition names
  (`unique_violation`)

## Installation

```toml
[dependencies]
postgres = "^0.1.0"
```

```spice
import "spice_packages/postgres/postgres";
```

TLS and the cryptography of SCRAM (HMAC, PBKDF2) use OpenSSL, like `std/net/tls`, so its development files have to be
installed:

| Platform      | Package                                                       |
|---------------|---------------------------------------------------------------|
| Debian/Ubuntu | `libssl-dev`                                                  |
| Fedora        | `openssl-devel`                                               |
| macOS         | `brew install openssl` (add its `lib/pkgconfig` dir to `PKG_CONFIG_PATH`) |
| Windows       | `vcpkg install openssl:x64-windows` (add its `lib` dir to `LIBRARY_PATH`) |

## Quick start

```spice
import "std/data/vector";
import "spice_packages/postgres/postgres";

f<int> main() {
    PgOptions options = PgOptions("127.0.0.1", "app", "secret", "shop");
    PgConnection conn = PgConnection();
    if conn.connect(options).isErr() {
        printf("Could not connect: %s\n", conn.lastError.message.getRaw());
        return 1;
    }

    Result<PgResult> created = conn.query("CREATE TABLE IF NOT EXISTS products (id SERIAL PRIMARY KEY, name TEXT NOT NULL UNIQUE, price NUMERIC(10,2))");
    if created.isErr() {
        printf("Could not create the table: %s\n", conn.lastError.message.getRaw());
        return 1;
    }

    // Parameters for the $n placeholders
    Vector<PgParam> params = Vector<PgParam>();
    params.pushBack(PgParam("Chili flakes"));
    params.pushBack(PgParam(4.99));
    Result<PgResult> inserted = conn.query("INSERT INTO products (name, price) VALUES ($1, $2) RETURNING id", params);
    if inserted.isErr() {
        // E.g. 23505 unique_violation, if the product exists already
        printf("Insert failed: %s %s %s\n", conn.lastError.sqlState.getRaw(), conn.lastError.getName(), conn.lastError.message.getRaw());
    } else {
        printf("Inserted product %d\n", inserted.unwrap().getLong(0l, "id"));
    }

    Result<PgResult> selected = conn.query("SELECT id, name, price FROM products ORDER BY id");
    if selected.isOk() {
        const PgResult& products = selected.unwrap();
        for unsigned long row = 0l; row < products.getRowCount(); row++ {
            const String name = products.getString(row, "name");
            printf("%d: %s for %.2f\n", products.getLong(row, "id"), name.getRaw(), products.getDouble(row, "price"));
        }
        const String json = products.toJson(); // [{"id":1,"name":"Chili flakes","price":4.99}]
        printf("%s\n", json.getRaw());
    }
    conn.close();
}
```

## Connecting

`PgOptions` holds everything a connection needs. `PgOptions(host, user, password, database)` sets the most common
fields, `parsePgUrl` reads a connection URL:

| Field                     | Default                  | Meaning                                                                    |
|---------------------------|--------------------------|----------------------------------------------------------------------------|
| `host`, `port`            | `"127.0.0.1"`, `5432`    | Server (host name, IPv4 or IPv6 address)                                   |
| `user`, `password`        | `""`                     | Account                                                                    |
| `database`                | `""`                     | Database, `""` for the one named like the user                             |
| `sslMode`                 | `PgSslMode::PREFER`      | TLS mode, see below                                                        |
| `sslCaFile`               | `""`                     | PEM file of trusted CAs for `VERIFY_CA`/`VERIFY_FULL`, `""` for the CAs of the system |
| `applicationName`         | `""`                     | Shown in `pg_stat_activity` and the server log                             |
| `timeoutMillis`           | `0` (none)               | Limit for every read and write on the connection                           |
| `initCommands`            | none                     | Statements, that run on every new connection (`addInitCommand`)            |
| `startupNames`, `startupValues` | none               | Run-time parameters of the session, sent in the startup message (`setParameter("search_path", "app")`) |

TLS modes: `DISABLE` (plain TCP), `PREFER` (TLS if the server supports it, without verifying its certificate),
`REQUIRE` (TLS, without verification), `VERIFY_CA` (certificate signed by a trusted CA) and `VERIFY_FULL` (also issued for
`host`). `conn.secure` tells if a connection uses TLS.

```spice
Result<PgOptions> parsed = parsePgUrl("postgres://rack:s%40cret@db:5432/rack?sslmode=require&application_name=rack&connect_timeout=10");
```

URL options (case-insensitive): `sslmode` (`disable`, `allow`, `prefer`, `require`, `verify-ca`, `verify-full`),
`sslrootcert`, `application_name`, `connect_timeout` (seconds) and `timeout` (ms). User, password and database may contain
`%XX` escapes. Both `postgres://` and `postgresql://` work.

The server decides how a user logs in (`pg_hba.conf`); the client follows with `SCRAM-SHA-256`, `md5` or the clear text
password (`password`, which you should only allow over TLS). `SCRAM-SHA-256-PLUS` (channel binding), GSSAPI, SSPI and
certificate authentication are not supported.

## Queries

| Method                                          | Description                                                                       |
|-------------------------------------------------|-----------------------------------------------------------------------------------|
| `query(sql)`                                    | Runs a statement (the simple query protocol) and returns its result; of a script, the first one |
| `query(sql, params)`                            | One statement with `$n` parameters, bound by the server (the extended query protocol) |
| `queryAll(sql)`                                 | All results of a script with several statements, e.g. a migration                 |
| `prepare(sql)`, `executeStatement(statement, params)`, `closeStatement(statement)` | A prepared statement, executed as often as needed |
| `begin()`, `commit()`, `rollback()`, `isInTransaction()`, `isTransactionFailed()` | Transactions                    |
| `ping()`, `resetSession()`                      | Connection check and session state (`DISCARD ALL`, then the init commands)        |
| `getParameter(name)`                            | A run-time parameter, that the server reported (`server_version`, `TimeZone`, ...) |
| `close()`                                       | Closes the connection (connections are not closed automatically)                 |

Parameters are `PgParam` values: `PgParam(42)`, `PgParam(42l)`, `PgParam(true)`, `PgParam(2.5)`, `PgParam("text")`,
`PgParam(someString)`, `pgNull()`, `pgUnsigned(18446744073709551615ul)` and `pgBlob(bytes)` for binary data (`bytea`). The
server receives them as text. Numbers, booleans and binary data come with their own type (`bigint`, `double precision`,
`boolean`, `bytea`; `pgUnsigned` is a `numeric`), strings and `NULL` come without one, so that the server infers it from the
statement: a string works for a `date`, `uuid` or `jsonb` column, as in `INSERT ... VALUES ($1)`. If it cannot infer one
(`SELECT $1`), cast: `SELECT $1::text`. Names, that cannot be parameters, can be quoted with `pgQuoteName`; `pgQuote`
quotes a string literal for statements that cannot have parameters (scripts).

`query(sql)` and `queryAll` use the simple query protocol and cannot take parameters, but allow several statements. These
run in one implicit transaction, so a failing statement undoes the ones before it.

A `PgResult` either has a result set (`hasResultSet`, `columns`, `rows`), or describes a statement without rows
(`commandTag`, `affectedRows`; the number of rows of `INSERT`, `UPDATE`, `DELETE`, `MERGE`, `SELECT`, `MOVE`, `FETCH`
and `COPY`):

| Member                                                            | Description                                           |
|-------------------------------------------------------------------|-------------------------------------------------------|
| `getRowCount()`, `getColumnCount()`, `getColumnIndex(name)`        | Size of the result set, index of a column (-1 if none) |
| `getString`, `getLong`, `getDouble`, `getBool`, `getBytes`, `isNull`, `getValue` | Value of a row (index) and column (index or name) |
| `toJson()`, `rowToJson(row)`                                      | Rows as JSON array of objects / one row as object     |
| `columns`                                                         | `PgColumn`s: `name`, `typeOid` (`PG_TYPE_*`), `tableOid`, `typeModifier`, `isInteger()`, `isNumeric()`, `isTemporal()`, `isBoolean()`, `isJson()`, `isBinary()` |

All values are kept as text, in the text format of PostgreSQL: `"42"`, `"4.99"`, `"2026-12-12 08:05:09+00"`, `"t"` for
`true`, `"{1,2,3}"` for arrays and `"\x0aff"` for `bytea` (`getBytes` decodes it). `PgValue` converts with `getLong`,
`getUnsignedLong`, `getDouble`, `getBool` and `getBytes`.

`toJson` types the values by their columns: booleans are JSON booleans, integers, `numeric` and floating point numbers are
JSON numbers (integers beyond 2^53, `NaN` and `Infinity` are strings, since JavaScript numbers cannot hold them), `json`
and `jsonb` columns are embedded, `NULL` is `null`, and everything else (strings, dates and times, arrays, `bytea`) is a
string.

## Errors

Every method, that talks to the server, returns a `Result`. On failure, the code of its `Error` is the SQLSTATE packed into
an integer (`getPgErrorCode(String("23505"))`) and its message is a short static description. `conn.lastError` holds the
details until the next call:

```spice
Result<PgResult> inserted = conn.query("INSERT INTO products (name) VALUES ($1)", params);
if inserted.isErr() {
    if conn.lastError.sqlState == PG_UNIQUE_VIOLATION {
        printf("Duplicate: %s\n", conn.lastError.detail.getRaw());     // Key (name)=(Chili) already exists.
        printf("Constraint: %s\n", conn.lastError.constraint.getRaw()); // products_name_key
    }
    printf("%s (%s, %s)\n", conn.lastError.message.getRaw(), conn.lastError.getName(), conn.lastError.sqlState.getRaw());
}
```

`PgError` has `sqlState`, `severity`, `message`, `detail`, `hint`, `schema`, `table`, `column`, `dataType`, `constraint`,
`where` and `position` (of the error in the statement), the fields of the error response of the server.
`lastError.getName()` (or `getPgErrorName(sqlState)`) gives the condition name of common SQLSTATEs, e.g.
`unique_violation`, `foreign_key_violation`, `undefined_table`, `deadlock_detected`, `invalid_password`. Constants exist
for the common ones (`PG_UNIQUE_VIOLATION`, `PG_SERIALIZATION_FAILURE`, `PG_UNDEFINED_TABLE`, ...). The client reports its
own failures with SQLSTATEs as well: `08001` (cannot connect or establish TLS), `08003` (not connected), `08006`
(connection lost or timeout), `08P01` (malformed message), `07001` (wrong number of parameters), `0A000` (unsupported
authentication method). After a lost connection, `isConnected()` is false; `connect` opens it again.

Notices and warnings of the server (`RAISE NOTICE`) do not fail a call; the last one is in `conn.lastNotice`.

After an error inside a transaction, the server rejects every statement but `ROLLBACK` (`25P02`); `isTransactionFailed()`
tells when that is the case.

## Prepared statements

```spice
Result<PgStatement> prepared = conn.prepare("SELECT name FROM products WHERE price < $1");
if prepared.isOk() {
    const PgStatement& statement = prepared.unwrap(); // statement.paramTypes, statement.columns
    Vector<PgParam> params = Vector<PgParam>();
    params.pushBack(PgParam(5.0));
    Result<PgResult> cheap = conn.executeStatement(statement, params);
    const Result<bool> _ = conn.closeStatement(statement);
}
```

The server infers the types of the parameters from the statement (`statement.paramTypes`), and the plan is reused. The
statement lives as long as the connection; a pooled connection keeps it only until `resetSession`.

## Connection pool

```spice
PgPool pool = PgPool(options, 10l);  // At most 10 open connections
PgConnection conn = PgConnection();
if pool.acquire(conn).isOk() {       // Waits, if all connections are in use
    Result<PgResult> selected = conn.query("SELECT 1");
    pool.release(conn);               // conn must not be used afterwards
}
pool.close();
```

The pool is thread-safe; share it by reference or pointer, not by copy. `acquire` reuses an idle connection, opens a new
one up to the limit, or waits until one is released. If no connection can be opened, it fails with the details in the
`lastError` of the given connection. Connections, that broke or still have a transaction open, are closed on release
instead of being reused. Idle connections are pinged before they are handed out again, after `pingAfterIdleMillis`
(30 seconds), so connections, that the server closed meanwhile (`idle_session_timeout`, restarts), are replaced.
`getOpenCount` and `getIdleCount` tell the state of the pool.

## Limitations

- TCP only, no Unix sockets. The connection timeout of the operating system applies to `connect`; `timeoutMillis` limits
  the reads and writes afterwards (a timeout loses the connection, there is no query cancellation).
- Result sets are read completely into memory; there are no cursors (use `DECLARE` and `FETCH` in a transaction).
- All values travel in the text format; the binary format and custom types are not decoded.
- `COPY ... FROM STDIN` is refused (the statement fails), `COPY ... TO STDOUT` data is discarded; use `INSERT`. `LISTEN`
  works, but notifications are skipped. Replication connections are not supported.
- The password is used as it is (no SASLprep normalization), which only matters for non-ASCII passwords.
- A `PgConnection` must only be used by one thread at a time; use a `PgPool` to share connections between threads.

## Tests

`spice test postgres-test.spice` runs the unit tests and, if `PG_TEST_HOST` is set, the integration tests against a real
server (see the top of `postgres-test.spice` for the env vars). CI runs them against PostgreSQL 17, with TLS and users for
the `md5` and `password` authentication methods (see the `postgres` setup step of the workflow). A plain server is enough
to run most of them:

```sh
docker run -d --name postgres-test -p 5432:5432 -e POSTGRES_PASSWORD=root -e POSTGRES_USER=spice -e POSTGRES_DB=spice_test postgres:17
PG_TEST_HOST=127.0.0.1 PG_TEST_USER=spice PG_TEST_PASSWORD=root PG_TEST_DATABASE=spice_test spice test -O0 postgres-test.spice
```
