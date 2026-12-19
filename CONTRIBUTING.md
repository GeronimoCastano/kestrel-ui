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

## Reporting bugs

Include a minimal reproducer, the platform, the output of `kestrel --version`
and the expected and actual behavior. For security reports, see
[SECURITY.md](SECURITY.md).

## License

By contributing you agree that your contribution is licensed under the MIT
License in [LICENSE](LICENSE).
