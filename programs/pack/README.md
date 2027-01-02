# pack: make a file smaller

```console
$ pack sample/weather.csv weather.huf
sample/weather.csv: 4478 bytes, weather.huf: 2061 bytes
$ pack -d weather.huf again.csv
weather.huf: 2061 bytes, again.csv: 4478 bytes
```

## How it works

[`pack.c`](pack.c) uses Huffman codes. A byte normally has 8 bits. Here, frequent bytes get short
codes and rare ones get long codes. To find the codes, a tree is built from the rarest bytes up.

| Feature | What it does here |
|---|---|
| [pool](../../docs/wiki/Containers.md) | The nodes of the tree. They all have the same size, and go away at once. Nobody has to walk the tree to free it. |
| [binary reader](../../docs/wiki/Files.md) | Packed data may be damaged, or made by somebody who wants to do harm. Reading never goes past the end. |
| [string builder](../../docs/wiki/Strings.md) | Collects the bytes, and numbers that are the same on every computer. |
| [vector](../../docs/wiki/Containers.md) | The nodes that are not joined yet. |

Before it unpacks, it checks whether the size can be true. Otherwise, a file of 20 bytes could ask
for gigabytes of memory.

## The tests

[`test.c`](test.c) packs and unpacks random data, and data that needs the longest codes. Then it
changes every single bit of a packed file: the result must be an error, or the right data.
