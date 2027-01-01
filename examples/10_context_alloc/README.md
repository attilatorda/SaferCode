# Example: Context-aware ALLOC

## Build

```sh
cc -I../../include -o example main.c -lpthread
./example
```

## What this shows

`greet()` is written once, with `ALLOC` instead of `malloc`. Its caller decides
where the memory comes from:

| Caller | Memory | Cleaned up by |
|---|---|---|
| no scope | heap | `FREE` |
| `SC_WITH_ARENA(&arena) { ... }` | that arena | resetting or destroying the arena |
| `SC_WITH_STACK(512) { ... }` | the stack, then the heap if it is full | the closing brace |

It also shows how a function returns something from inside its own scope:
`ALLOC_OUTER` allocates in the scope of the caller.
