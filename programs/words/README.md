# words: the most frequent words of a text

```console
$ words sample/alice.txt 8
119 words, 81 different ones
     7  the
     5  her
     5  of
     4  and
     3  a
     3  in
     3  or
     3  she
```

## How it works

[`words.c`](words.c) is one loop: take the next word, write it in lower case, add 1 to its number.

```c
SC_WITH_STACK(256) {
    SC_String *lower = sc_view_lower(word);
    size_t    *count = lower ? word_counts_add(counts, sc_view_of(lower)) : NULL;
    ...
}
```

`sc_view_lower()` makes a new string, and it is needed for a moment only. Inside of this scope
it lives on the stack, so a book with 100000 words causes no `malloc` for them. The function
itself does not know about that. If a word is longer than the 256 bytes, it goes to the heap.

| Feature | What it does here |
|---|---|
| [stack scope](../../docs/wiki/Context-Aware-Allocation.md) | See above. |
| [hash map](../../docs/wiki/Containers.md) | `word_counts_add()` returns a pointer to the number. For a new word it is 0. |
| [UTF-8](../../docs/wiki/Strings.md) | "é" belongs to a word, but "”" and "…" do not. |
| [vector](../../docs/wiki/Containers.md) | The sorted list. It is an ordinary array, so `qsort()` works. |
| [mapped file](../../docs/wiki/Files.md) | The text is never copied into memory. |

## The tests

[`test.c`](test.c) has words with apostrophes and hyphens, accents, emoji, broken UTF-8 and very
long words.

## What it does not do

Only the letters A to Z are changed to lower case. "É" and "é" are different.
