#!/bin/sh
# Prints the compiler that a kestrel command starts.
#
# Homebrew installs kestrel as a script that sets LIBRARY_PATH to the installed Kestrel UI and then
# starts the real compiler, so a library path set by the caller has no effect. This prints that
# compiler. Any other command comes back as it was given.
set -eu
command=${1:-}
if [ -f "$command" ] && [ "$(head -c 2 "$command")" = "#!" ]; then
    program=$(sed -n 's/^.*[[:space:]]LIBRARY_PATH="[^"]*".* exec "\([^"]*\)".*$/\1/p' "$command" | head -n 1)
    if [ -n "$program" ] && [ -x "$program" ]; then
        command=$program
    fi
fi
printf '%s\n' "$command"
