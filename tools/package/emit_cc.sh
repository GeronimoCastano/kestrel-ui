#!/bin/bash
# KESTREL_CC for writing C only. For this machine's own target Kestrel links a program as well as
# writing its C. The packaging scripts link against other libraries, so this skips that link and
# passes everything else to clang.
if [[ " $* " == *" -lkui "* ]]; then
    while [[ $1 != -o ]]; do shift; done
    exec touch "$2"
fi
exec clang "$@"
