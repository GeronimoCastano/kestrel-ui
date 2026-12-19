# Kestrel CLI

Kestrel UI is built by the Kestrel compiler. The commands used here are:

```sh
kestrel --version
kestrel check FILE --root .
kestrel build FILE --root . --link kui --link SDL3 ...
kestrel run FILE --root .
kestrel doc kui --out reference
kestrel fmt --check FILE
```

Use `kestrel --help` for the full compiler CLI. The repository wraps the common
engine commands in the `Makefile`; `KESTREL_BIN` chooses the compiler binary.
The `kestrel` language site has the complete language reference at
https://geronimocastano.github.io/kestrel/.
