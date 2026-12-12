# mysql

Client for [MySQL](https://www.mysql.com) and [MariaDB](https://mariadb.org), written in Spice. It speaks the MySQL
client/server protocol itself, on top of `std/net/socket` and `std/net/tls`, so it needs no MySQL client library.

- TLS (`DISABLED`, `PREFERRED`, `REQUIRED`, `VERIFY_CA`, `VERIFY_IDENTITY`, like `--ssl-mode` of the `mysql` CLI)
- Authentication with `caching_sha2_password` (the default since MySQL 8, including the full authentication over TLS or
  with the RSA public key of the server), `mysql_native_password` (MariaDB) and `sha256_password`
- Queries with `?` parameters, substituted and escaped by the client (one round trip, works for every statement), and
  server-side prepared statements (binary protocol)
- Multiple statements per query and multiple result sets, transactions, init commands per connection, session reset
- Results with column metadata, typed accessors and conversion to JSON
- A thread-safe connection pool
- Connection URLs (`mysql://user:password@host:3306/database?sslMode=required`)
- Error numbers, SQL states and symbolic names (`ER_DUP_ENTRY`) of the server

## Installation

```toml
[dependencies]
mysql = "^0.1.0"
```

```spice
import "spice_packages/mysql/mysql";
```

TLS and the RSA encryption of passwords use OpenSSL, like `std/net/tls`, so its development files have to be installed:

| Platform      | Package                                                       |
|---------------|---------------------------------------------------------------|
| Debian/Ubuntu | `libssl-dev`                                                  |
| Fedora        | `openssl-devel`                                               |
| macOS         | `brew install openssl` (add its `lib/pkgconfig` dir to `PKG_CONFIG_PATH`) |
| Windows       | `vcpkg install openssl:x64-windows` (add its `lib` dir to `LIBRARY_PATH`) |

## Quick start

```spice
import "std/data/vector";
import "spice_packages/mysql/mysql";

f<int> main() {
    MysqlOptions options = MysqlOptions("127.0.0.1", "app", "secret", "shop");
    MysqlConnection conn = MysqlConnection();
    if conn.connect(options).isErr() {
        printf("Could not connect: %s\n", conn.lastError.message.getRaw());
        return 1;
    }

    Result<MysqlResult> created = conn.query("CREATE TABLE IF NOT EXISTS products (id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(100) NOT NULL UNIQUE, price DECIMAL(10,2))");
    if created.isErr() {
        printf("Could not create the table: %s\n", conn.lastError.message.getRaw());
        return 1;
    }

    // Parameters for the ? placeholders
    Vector<MysqlParam> params = Vector<MysqlParam>();
    params.pushBack(MysqlParam("Chili flakes"));
    params.pushBack(MysqlParam(4.99));
    Result<MysqlResult> inserted = conn.query("INSERT INTO products (name, price) VALUES (?, ?)", params);
    if inserted.isErr() {
        // E.g. 1062 ER_DUP_ENTRY, if the product exists already
        printf("Insert failed: %d %s %s\n", conn.lastError.code, conn.lastError.getName(), conn.lastError.message.getRaw());
    } else {
        printf("Inserted product %d\n", inserted.unwrap().insertId);
    }

    Result<MysqlResult> selected = conn.query("SELECT id, name, price FROM products ORDER BY id");
    if selected.isOk() {
        const MysqlResult& products = selected.unwrap();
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

`MysqlOptions` holds everything a connection needs. `MysqlOptions(host, user, password, database)` sets the most
common fields, `parseMysqlUrl` reads a connection URL:

| Field                     | Default                    | Meaning                                                                    |
|---------------------------|----------------------------|----------------------------------------------------------------------------|
| `host`, `port`            | `"127.0.0.1"`, `3306`      | Server (host name, IPv4 or IPv6 address)                                   |
| `user`, `password`        | `""`                       | Account                                                                    |
| `database`                | `""`                       | Default database                                                           |
| `collation`               | utf8mb4_general_ci (45)    | Character set and collation of the connection (`MYSQL_COLLATION_*`)        |
| `sslMode`                 | `MysqlSslMode::PREFERRED`  | TLS mode, see below                                                        |
| `sslCaFile`               | `""`                       | PEM file of trusted CAs for `VERIFY_CA`/`VERIFY_IDENTITY`, `""` for the CAs of the system |
| `allowPublicKeyRetrieval` | `false`                    | Request the RSA public key of the server to send the password without TLS  |
| `serverPublicKey`         | `""`                       | RSA public key of the server (PEM), so it does not have to be requested    |
| `multipleStatements`      | `false`                    | Allow several statements, separated by `;`, in one query                   |
| `foundRows`               | `false`                    | `affectedRows` of an `UPDATE` counts the matched instead of the changed rows |
| `timeoutMillis`           | `0` (none)                 | Limit for every read and write on the connection                           |
| `initCommands`            | none                       | Statements, that run on every new connection (`addInitCommand`)            |

TLS modes: `DISABLED` (plain TCP), `PREFERRED` (TLS if the server supports it, without verifying its certificate),
`REQUIRED` (TLS, without verification), `VERIFY_CA` (certificate signed by a trusted CA), `VERIFY_IDENTITY` (also issued
for `host`). `conn.secure` tells if a connection uses TLS.

`caching_sha2_password` checks a hash of the password, which the server caches after the first successful login. Until
then (and after a restart or `FLUSH PRIVILEGES`), the server needs the password itself. The client sends it only over
TLS, or encrypted with the RSA public key of the server: give the key in `serverPublicKey`, or allow the client to
request it with `allowPublicKeyRetrieval` (the key is not authenticated then, so only do this in trusted networks).
Without TLS and without either option, the login fails with `CR_AUTH_PLUGIN_ERR`.

```spice
Result<MysqlOptions> parsed = parseMysqlUrl("mysql://rack:s%40cret@db:3306/rack?sslMode=required&timeout=10000");
```

URL options (case-insensitive, also with dashes or underscores): `sslMode`, `sslCa`, `allowPublicKeyRetrieval`,
`multipleStatements`, `foundRows`, `timeout` (ms), `collation` (id) and `charset` (`utf8mb4`, `utf8`, `latin1`,
`binary`). User, password and database may contain `%XX` escapes.

## Queries

| Method                                          | Description                                                                       |
|-------------------------------------------------|-----------------------------------------------------------------------------------|
| `query(sql)`                                    | Runs a statement and returns its result (the first one, if there are several)     |
| `query(sql, params)`                            | The same, with the `?` placeholders replaced by the parameters as escaped literals |
| `queryAll(sql)`                                 | All results of several statements, e.g. a migration script                        |
| `execute(sql, params)`                          | Prepares, executes and frees a statement on the server                            |
| `prepare(sql)`, `executeStatement(statement, params)`, `closeStatement(statement)` | A prepared statement, executed as often as needed |
| `begin()`, `commit()`, `rollback()`, `isInTransaction()` | Transactions                                                             |
| `ping()`, `selectDatabase(name)`, `resetSession()` | Connection checks and session state                                            |
| `format(sql, params)`, `quote(value)`           | The SQL text `query` would send, a string as SQL literal (for the SQL mode of the server) |
| `close()`                                       | Closes the connection (connections are not closed automatically)                 |

Parameters are `MysqlParam` values: `MysqlParam(42)`, `MysqlParam(42l)`, `MysqlParam(true)` (1), `MysqlParam(2.5)`,
`MysqlParam("text")`, `MysqlParam(someString)`, `mysqlNull()`, `mysqlUnsigned(18446744073709551615ul)` and
`mysqlBlob(bytes)` for binary data. `query` substitutes them on the client, like the `query` method of the Node.js
driver mysql2: placeholders in string literals, quoted identifiers and comments are left alone, strings are escaped like
`mysql_real_escape_string` does (or only have their quotes doubled if the server runs in the `NO_BACKSLASH_ESCAPES` SQL
mode) and binary data is sent as hex literal. `execute` sends them separately from the statement instead, which takes
three round trips, but the statement can be reused with `prepare`. Names, that cannot be parameters, can be quoted with
`mysqlQuoteName`.

A `MysqlResult` either has a result set (`hasResultSet`, `columns`, `rows`), or describes a statement without rows
(`affectedRows`, `insertId`, `warnings`, `info`):

| Member                                                            | Description                                           |
|-------------------------------------------------------------------|-------------------------------------------------------|
| `getRowCount()`, `getColumnCount()`, `getColumnIndex(name)`        | Size of the result set, index of a column (-1 if none) |
| `getString`, `getLong`, `getDouble`, `getBool`, `isNull`, `getValue` | Value of a row (index) and column (index or name)   |
| `toJson()`, `rowToJson(row)`                                      | Rows as JSON array of objects / one row as object     |
| `columns`                                                         | `MysqlColumn`s: `name`, `table`, `schema`, `columnType` (`MYSQL_TYPE_*`), `flags`, `decimals`, `isInteger()`, `isNumeric()`, `isTemporal()`, `isUnsigned()`, `isBinary()` |

All values are kept as text, in the format of the text protocol of MySQL: `"42"`, `"4.99"`, `"2026-12-12 08:05:09"`,
`"-12:30:00"`, or the raw bytes of binary columns. Results of prepared statements are converted to the same text, so
both kinds of results read the same. `MysqlValue` converts with `getLong`, `getUnsignedLong`, `getDouble` and `getBool`.

`toJson` types the values by their columns: integers, decimals and floating point numbers are JSON numbers (integers
beyond 2^53 are strings, since JavaScript numbers cannot hold them exactly), `JSON` columns are embedded, `BIT` columns
of up to 48 bits are numbers, `NULL` is `null`, and everything else (strings, dates and times, binary data) is a
string. These are the conventions of mysql2 with the options `dateStrings`, `decimalNumbers` and `supportBigNumbers`.

## Errors

Every method, that talks to the server, returns a `Result`. On failure, the code of its `Error` is the MySQL error
number (e.g. 1062) or a client error code (`CR_*`, from 2000 on), and its message is a short static description.
`conn.lastError` holds the details until the next call:

```spice
Result<MysqlResult> inserted = conn.query("INSERT INTO products (name) VALUES (?)", params);
if inserted.isErr() {
    if conn.lastError.code == 1062u { /* duplicate */ }
    printf("%s (%s, SQL state %s)\n", conn.lastError.message.getRaw(), conn.lastError.getName(), conn.lastError.sqlState.getRaw());
}
```

`lastError.getName()` (or `getMysqlErrorName(code)`) gives the symbolic name of common error numbers, e.g.
`ER_DUP_ENTRY`, `ER_BAD_NULL_ERROR`, `ER_NO_SUCH_TABLE`, `ER_LOCK_DEADLOCK`, `ER_ACCESS_DENIED_ERROR`. Client errors:
`CR_CONN_HOST_ERROR` (cannot connect), `CR_SERVER_GONE_ERROR` (not connected), `CR_SERVER_LOST` (connection lost or
timeout), `CR_SSL_CONNECTION_ERROR`, `CR_MALFORMED_PACKET`, `CR_PARAMS_NOT_BOUND` (wrong number of parameters),
`CR_AUTH_PLUGIN_CANNOT_LOAD` (unsupported authentication method), `CR_AUTH_PLUGIN_ERR` (authentication needs TLS or the
public key of the server). After a lost connection, `isConnected()` is false; `connect` opens it again.

## Connection pool

```spice
MysqlPool pool = MysqlPool(options, 10l);  // At most 10 open connections
MysqlConnection conn = MysqlConnection();
if pool.acquire(conn).isOk() {             // Waits, if all connections are in use
    Result<MysqlResult> selected = conn.query("SELECT 1");
    pool.release(conn);                     // conn must not be used afterwards
}
pool.close();
```

The pool is thread-safe; share it by reference or pointer, not by copy. `acquire` reuses an idle connection, opens a new
one up to the limit, or waits until one is released. If no connection can be opened, it fails with the details in the
`lastError` of the given connection. Connections, that broke or still have a transaction open, are closed on release
instead of being reused. Idle connections are pinged before they are handed out again, after `pingAfterIdleMillis`
(30 seconds), so connections, that the server closed meanwhile (`wait_timeout`), are replaced. `getOpenCount` and
`getIdleCount` tell the state of the pool.

## Use in Spice Rack

The package covers what the host of [Spice Rack](https://github.com/spicelang/spice-rack) does with mysql2
(`host/database.mjs`, `host/effects.mjs`):

| mysql2                                                 | mysql package                                                   |
|--------------------------------------------------------|-----------------------------------------------------------------|
| `createPool({ connectionLimit, waitForConnections })`  | `MysqlPool(options, limit)`, `acquire` waits                    |
| `charset: 'utf8mb4'`                                   | The default collation (`utf8mb4_general_ci`)                    |
| `allowPublicKeyRetrieval`                              | `options.allowPublicKeyRetrieval`                               |
| `SET time_zone = '+00:00'` on every connection         | `options.addInitCommand(...)`                                   |
| `dateStrings`, `decimalNumbers`, `supportBigNumbers`   | Values are text, `toJson` types them the same way               |
| `enableKeepAlive`                                      | Idle connections are pinged (`pingAfterIdleMillis`)             |
| The default flag `CLIENT_FOUND_ROWS` of mysql2         | `options.foundRows = true`                                      |
| `connection.query({ sql, values })`                    | `conn.query(sql, params)`                                       |
| `affectedRows`, `insertId`, rows                       | `MysqlResult.affectedRows`, `insertId`, `hasResultSet`, `toJson()` |
| `error.code` (`'ER_DUP_ENTRY'`), `error.message`       | `conn.lastError.getName()`, `conn.lastError.message`            |
| `beginTransaction`, `commit`, `rollback`               | `begin`, `commit`, `rollback`                                   |
| `multipleStatements` and `GET_LOCK` for the migrations | `options.multipleStatements`, `queryAll`                        |

A batch of SQL effects (in order, on one connection, inside a transaction if requested, stopping at the first error)
looks like this:

```spice
import "std/data/vector";
import "spice_packages/mysql/mysql";

type SqlEffect struct {
    public String sql
    public Vector<MysqlParam> params
}

type SqlOutcome struct {
    public bool skipped       // Not run, after an earlier error
    public MysqlError error   // code 0 if the statement succeeded
    public MysqlResult result // Rows (toJson) or affectedRows/insertId
}

/**
 * Runs the statements on one connection of the pool and returns one outcome per statement
 */
f<Vector<SqlOutcome>> executeSqlBatch(MysqlPool& pool, const Vector<SqlEffect>& effects, bool transaction) {
    Vector<SqlOutcome> outcomes = Vector<SqlOutcome>();
    MysqlConnection conn = MysqlConnection();
    bool failed = pool.acquire(conn).isErr() || (transaction && conn.begin().isErr());
    for unsigned long i = 0l; i < effects.getSize(); i++ {
        SqlOutcome outcome = SqlOutcome{};
        outcome.error = conn.lastError;
        outcome.skipped = failed;
        if !failed {
            const SqlEffect& effect = effects.get(i);
            Result<MysqlResult> executed = conn.query(effect.sql, effect.params);
            failed = executed.isErr();
            if failed { outcome.error = conn.lastError; } else { outcome.result = executed.unwrap(); }
        }
        outcomes.pushBack(outcome);
    }
    if transaction && conn.isConnected() {
        if failed { const Result<bool> _ = conn.rollback(); } else { const Result<bool> _ = conn.commit(); }
    }
    pool.release(conn);
    return outcomes;
}
```

## Limitations

- TCP only, no Unix sockets or named pipes. The connection timeout of the operating system applies to `connect`;
  `timeoutMillis` limits the reads and writes afterwards.
- Result sets are read completely into memory; there are no server-side cursors.
- `LOAD DATA LOCAL INFILE`, compression and the authentication methods `client_ed25519` (MariaDB) and
  `authentication_ldap_*` are not supported.
- The quoting of string literals is safe for the character sets `utf8mb4`, `utf8mb3`, `latin1`, `ascii` and `binary`,
  not for multi-byte character sets like `gbk` or `sjis`, in which a backslash byte can be part of a character.
- A `MysqlConnection` must only be used by one thread at a time; use a `MysqlPool` to share connections between threads.

## Tests

`spice test mysql-test.spice` runs the unit tests and, if `MYSQL_TEST_HOST` is set, the integration tests against a real
server (see the top of `mysql-test.spice` for the env vars). CI runs them against MySQL 26.10:

```sh
docker run -d --name mysql-test -p 3306:3306 -e MYSQL_ROOT_PASSWORD=root -e MYSQL_DATABASE=spice_test \
  -e MYSQL_USER=spice -e MYSQL_PASSWORD=spice mysql:26.10
MYSQL_TEST_HOST=127.0.0.1 MYSQL_TEST_USER=spice MYSQL_TEST_PASSWORD=spice MYSQL_TEST_DATABASE=spice_test \
  MYSQL_TEST_ROOT_PASSWORD=root spice test -O0 mysql-test.spice
```
