# Persistence

## SQL in a new app

Open the app's file with `std.sql`, the database module of Kestrel's standard library:

```kestrel
import std.sql
import kui.db.{databaseAddress}

let db := sql.connect(databaseAddress("notes")?)?
db.migrate(["CREATE TABLE notes (id INTEGER PRIMARY KEY, body TEXT NOT NULL)"])?
db.execute("INSERT INTO notes (body) VALUES (?)", [SqlValue.Text(body)])?
for (row in db.query("SELECT body FROM notes ORDER BY id")?) {
    print(row.text("body")?)
}
```

`databaseAddress` finds the app's data folder on every platform, creates the file so that only
its owner can read it, and gives an in-memory database in headless tests. Each problem is an
`Error`, and a server can use the same calls with PostgreSQL. This needs a Kestrel compiler
after 0.11.

An app that uses the functions below can move one screen at a time. Both open the same file
and count migrations the same way.

## The functions of kui.db

`kui.db` wraps SQLite. `openDatabaseOrNone(name, overrideEnv)` opens the
app's data file and returns an opaque `Database`; `noneDatabase()` is a valid
empty handle. Always check `validDatabase(db)` after open.

- `execDatabase(db, sql, values)` runs DDL or a write that returns no rows. The
  optional `values` fill the `?` parameters; see [Bound values](#bound-values).
- `getIntDatabase`, `putIntDatabase`, `getTextDatabase`, `putTextDatabase` read
  and write scalar values.
- `queryDatabase(db, sql)` returns a row count. `queryIntDatabase(row, col)` and
  `queryTextDatabase(row, col)` read the result.
- Call `closeDatabase(database)` when the app exits. Do not keep node handles or
  borrowed strings across frames.

The app owns its database path. `KUI_*_DB=:memory:` in tests gives a fresh
in-memory store. Never store passwords, access tokens or personal messages in a
fixture or a docs example. The public apps' demos use fixture data in their own database files.

## Bound values

Pass user text as a value, not inside the SQL string. Each `?` in the statement
takes the next value from the list:

```kestrel
let db := sql.openDatabaseOrNone("notes", "KUI_NOTES_DB")
if !sql.execDatabase(db, "INSERT INTO notes(title, body) VALUES (?, ?)", [sql.SqlValue.Text(title), sql.SqlValue.Text(body)]) {
    print(sql.databaseError(db))
}
```

The cases of `SqlValue` bind as follows:

- `Text` binds UTF-8 text. An empty string stays text, not NULL. Text that holds
  a zero byte fails.
- `Null` binds NULL.
- `Integer` binds an integer from -9007199254740991 to 9007199254740991. The
  engine passes numbers as doubles, so a larger value fails instead of rounding.
- `Real` binds a double. NaN fails, because SQLite would store it as NULL.

With values, `sql` holds exactly one statement. A wrong number of values, or a
second statement, fails and runs nothing. `queryDatabase` takes the same list. A
call consumes its values whether it succeeds or fails.

## Migrations

Keep the schema as an ordered list of steps. Step `i` takes the file from version
`i` to version `i + 1`. SQLite stores the version in `PRAGMA user_version`:

```kestrel
let steps := [
    "CREATE TABLE notes(id INTEGER PRIMARY KEY, title TEXT NOT NULL, body TEXT NOT NULL)",
    "ALTER TABLE notes ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0",
]
match sql.migrateDatabase(db, steps) {
    version => print(f"schema version {version}"),
    RuntimeError.Io(message) => print(message),
    _ => print("migration failed"),
}
```

`migrateDatabase` runs each missing step in its own transaction, together with
its version change. A failing step rolls back in full, and the steps before it
stay applied. Follow these rules:

- Add new steps to the end of the list. Never edit or reorder a step that has
  shipped.
- A newer app can write a file whose version is higher than the list. The call
  returns an `Error` and leaves that file unchanged.
- The rollback after a failure clears `databaseError`. Read the message from the
  `Error` instead.

## Secrets

`kui.secrets` stores tokens and passwords in the system's store. `write(name, value)` saves a value,
`read(name)` returns it, or `None` when there is none, and `remove(name)` deletes it. Each app keeps its own values, keyed by the `id` in
`app.json`. A development build keys them by its program file name.

- macOS and iOS: the Keychain, as generic passwords.
- Windows: DPAPI. The encrypted bytes sit in a file in the app's data folder.
- Linux: the Secret Service through libsecret. Without a running service, every call returns an error.
- Android: the Android Keystore seals each value, and the sealed bytes go to private preferences.

A store that is missing or refuses returns an error. No platform falls back to a plain file. Headless runs
(`KUI_HEADLESS` set to anything but `0`) keep values in memory only, so tests never reach the real store.

On macOS, each rebuild with a new signature asks for Keychain access again. A stable signing identity keeps
the grant across rebuilds. Never put a real secret in a fixture, an example or demo data.
