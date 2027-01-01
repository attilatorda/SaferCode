#!/usr/bin/env bash
# Repeat the important lines of a failed build or test run as annotations, so
# they are visible without opening the log.
pattern='error|warning|undefined reference|\[FAIL\]|\*\*\*|runtime error|Sanitizer|SUMMARY|^ *#[0-9]+ |\.c:[0-9]+:'
cat "$@" 2>/dev/null | tr -d '\r' | grep -E "$pattern" | grep -vE '^\[[0-9]+/' | head -n 120 |
    split -l 30 - annotation_
for part in annotation_*; do
    [ -s "$part" ] || continue
    printf '::error::'
    cut -c1-400 "$part" | sed 's/%/%25/g' | sed ':a;N;$!ba;s/\n/%0A/g'
done
