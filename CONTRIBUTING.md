# Contributing to Kestrel UI

## Building from source

Install the platform packages from the
[build reference](docs/site/reference/build.md), then:

```sh
make engine
make test
make test.kui
make counter
```

`KESTREL_BIN` points at the Kestrel compiler. The default is
`../kestrel/target/release/kestrel`.

The docs site uses Python 3.12 and MkDocs Material:

```sh
python3 -m venv .venv
. .venv/bin/activate
pip install -r requirements-docs.txt
mkdocs serve
```

## Tests and documentation

Engine regression tests live in `engine/tests/` and framework tests in
`tests/kui/`. Run `make test.sanitize` for the CPU sanitizer suite.

Public API comments supply the [reference](docs/site/reference/kui/index.md)
and editor documentation. The [comment format](kui/STYLE.md) describes the
sections that `make docs.coverage` checks. Run `make docs.check` to validate
the site and `make docs.examples` to build its examples and check the clips.

## Where new code goes

Search the [reference](docs/site/reference/kui/index.md) for the operation before you
add a name, and extend what is there. Use Kestrel's own methods for text, lists and
maps.

| You are adding | Put it in |
|---|---|
| A layout or drawing primitive | `kui/ui.kes` |
| A ready-made control | `kui/widgets.kes`, with a `theme` parameter |
| Something an app calls on `ui` | `kui/app.kes` |
| Database access | `kui/db.kes` |
| Any other call into the C engine | `kui/session.kes`, through `kui_kestrel.h` |

`tools/purity_audit.py` lists the modules that may call the engine. The rest of the
framework is plain Kestrel. After a change to a public comment or signature, run
`make docs.reference`. A new module also needs a line in `mkdocs.yml`.

Names of functions, methods, fields and parameters are in camelCase, as `tabBarHeight` is. `tests/tools/test_names.py` checks it.
A name that is one word without a capital goes on the list in `tests/tools/single_words.txt`.

## Reporting bugs

Include a minimal reproducer, the platform, the output of `kestrel --version`
and the expected and actual behavior. For security reports, see
[SECURITY.md](SECURITY.md).

## License

By contributing you agree that your contribution is licensed under the MIT
License in [LICENSE](LICENSE).
