# picture: the size of a picture

```console
$ picture sample/sun.png sample/sun.gif sample/sun.jpg sample/sun.webp sample/small.bmp
sample/sun.png: PNG, 64 x 48
sample/sun.gif: GIF, 64 x 48
sample/sun.jpg: JPEG, 64 x 48
sample/sun.webp: WebP, 64 x 48
sample/small.bmp: BMP, 16 x 12
$ picture sample/sun.png README.md
sample/sun.png: PNG, 64 x 48
README.md: not a picture that I know
```

## How it works

Binary files are a common source of security problems in C: a wrong length in the file, and the
program reads memory that it should not. Here is the code for GIF:

```c
if (!starts_with(r, "GIF87a", 6) && !starts_with(&again, "GIF89a", 6)) return 0;
p->width  = sc_reader_u16(r);
p->height = sc_reader_u16(r);
return 1;
```

It does not check whether there are enough bytes, and it does not have to. A reader never goes
past the end. From there on it returns 0, and `sc_reader_ok()` says so. That is asked once, for
all five formats.

| Feature | What it does here |
|---|---|
| [binary reader](../../docs/wiki/Files.md) | See above. `sc_reader_sub()` gives a part of a JPEG its own, smaller limits. |
| [optional](../../docs/wiki/Containers.md) | The result is a size, or nothing. |
| [mapped file](../../docs/wiki/Files.md) | Only the beginning of a picture is loaded, however large it is. |

## The tests

[`test.c`](test.c) cuts off each sample after every byte, and makes 20000 damaged ones. Each is
copied into a block of exactly its size. So the address sanitizer would find it if a single byte
too much was read.
