# Persistence

`kui.db` wraps SQLite. `openDatabaseOrNone(name, overrideEnv)` opens the
app's data file and returns an opaque `Database`; `noneDatabase()` is a valid
empty handle. Always check `validDatabase(db)` after open.

- `execDatabase(db, sql)` runs DDL or a write that returns no rows.
- `getIntDatabase`, `putIntDatabase`, `getTextDatabase`, `putTextDatabase` read
  and write scalar values.
- `queryDatabase(db, sql)` returns a row count. `queryIntDatabase(row, col)` and
  `queryTextDatabase(row, col)` read the result.
- Call `closeDatabase(database)` when the app exits. Do not keep node handles or
  borrowed strings across frames.

The app owns its database path. `KUI_*_DB=:memory:` in tests gives a fresh
in-memory store. Never store passwords, access tokens or personal messages in a
fixture or a docs example. The public apps' demos use fixture data in their own database files.
