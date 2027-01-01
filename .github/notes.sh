#!/usr/bin/env bash
# notes.sh <version> [previous version] < CHANGELOG.md
# Prints the changelog from <version> down to, but not including, the previous
# one. The heading of <version> itself is left out: it is the release title.
awk -v v="$1" -v previous="$2" '
    /^## \[/ {
        if (index($0, "[" v "]")) { on = 1; next }
        if (on && (previous == "" || index($0, "[" previous "]"))) exit
    }
    on'
