# Proofs

A test tries some inputs. A proof covers all of them. The most important parts of SaferCode
are proved with [CBMC](https://github.com/diffblue/cbmc), a *model checker* for C. It
translates a function and a claim about it into one large formula, and a solver searches for
an input that breaks the claim. If there is none, the claim holds for every input. If there
is one, the tool prints it.

The [long explanation](https://github.com/attilatorda/SaferCode/blob/main/proofs/README.md)
starts from zero, goes through one proof step by step, and describes all 63 proofs: what each
one claims, how it works, and what it does not cover.

## What is proved

| Part | For example |
|---|---|
| Sizes and indexes | no calculation of a size overflows without being noticed |
| `ALLOC`, `FREE`, `REALLOC` | a second `FREE` is always found while the block can still be read |
| Arenas and pools | no two pieces overlap, whatever was allocated before |
| Vectors, strings, builders | if memory runs out, they are as they were before |
| UTF-8 | accepts exactly what the Unicode standard allows |
| Text | every number that fits into 64 bits is read correctly, and no other one |
| The hash map | removing a key never hides another one |
| Shared objects | the destructor runs once, when the last owner goes |
| Queues between threads | no item is read before it is complete |
| Binary data | a wrong length in the data never leads out of it |
| Money | splitting an amount never loses a cent, and all ways of rounding are right |

Each proof also shows that the code it looks at does not read or write outside of its memory,
does not use memory after freeing it, does not leak, and that its loops end.

## What that means, and what it does not

- The proofs found a real bug that no test had found: `FREE` missed a second `FREE` at about 1
  of 65,536 addresses.
- To check the proofs, 150 bugs are put into copies of the headers, one at a time. Each one is
  found.
- CI repeats all of this after each change.
- It does not mean "no bugs". Files, the log and the sentinel, for example, only have tests.
  Some proofs have limits, such as texts up to 6 bytes. And a proof shows what it claims, not
  what somebody had in mind. The
  [list of limits](https://github.com/attilatorda/SaferCode/blob/main/proofs/README.md#what-is-not-proved)
  is part of the explanation.

## Run them yourself

On 64-bit Linux, or in WSL on Windows:

```sh
sh proofs/get_tools.sh ~/proof-tools
python3 proofs/run_proofs.py --tools ~/proof-tools
python3 proofs/run_proofs.py --tools ~/proof-tools --bugs
```

The first line downloads the tools into a folder and installs nothing.

See also [Checking your code](Checker#checkers-for-the-library-itself) for the static checkers
that CI runs over SaferCode.
