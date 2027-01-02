# todo: a to-do list in a text file

```console
$ todo add "Buy milk"
  1 [ ] Buy milk
$ todo add Call Ada
  1 [ ] Buy milk
  2 [ ] Call Ada
$ todo done 2
  1 [ ] Buy milk
  2 [x] Call Ada
$ todo remove 1
  1 [x] Call Ada
$ cat todo.txt
[x] Call Ada
```

The list is an ordinary text file. You can also change it with an editor.

## How it works

Every change reads the file, changes the list, and writes the file again. Two things can go
wrong with that, and both take one line to prevent:

- **The computer is switched off while the file is written.** `sc_file_save()` writes a new file
  and then puts it in place of the old one. So there is always a complete list on the disk.
- **Two programs change the list at the same time.** One of the changes would be lost.
  `sc_file_lock()` lets one of them wait.

| Feature | What it does here |
|---|---|
| [files](../../docs/wiki/Files.md) | The lock, and saving without a risk. |
| [vector](../../docs/wiki/Containers.md), [strings](../../docs/wiki/Strings.md) | The list and its texts. |
| [`SC_WITH_HEAP`](../../docs/wiki/Context-Aware-Allocation.md) | The list stays valid, even if the caller adds to it inside of an arena or stack scope. |
| [`SC_SCOPE`](../../docs/wiki/Automatic-Cleanup.md) | `main()` frees the list and the lock in one place, after every kind of error. |

## The tests

[`test.c`](test.c) checks changes, files that were edited by hand, and lists that outlive a scope.
It also lets each memory allocation fail once. After that, the file must be completely new or
completely unchanged.
