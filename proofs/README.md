# Proofs

The most important parts of SaferCode are not only tested, but proved: a program has checked
them for **every** possible input. This page explains what that means, how it works, what came
out of it, and each of the 63 proofs. You need to be able to read C. You do not need to know
anything about proofs.

1. [The short version](#the-short-version)
2. [A test and a proof](#a-test-and-a-proof)
3. [How a computer can check every input](#how-a-computer-can-check-every-input)
4. [One proof, step by step](#one-proof-step-by-step)
5. [The words used in the proofs](#the-words-used-in-the-proofs)
6. [How to prove things that have no limit](#how-to-prove-things-that-have-no-limit)
7. [How we know that the proofs are any good](#how-we-know-that-the-proofs-are-any-good)
8. [What happened while writing them](#what-happened-while-writing-them)
9. [What you have to trust](#what-you-have-to-trust)
10. [What is not proved](#what-is-not-proved)
11. [All proofs in detail](#all-proofs-in-detail)
12. [How to review the proofs](#how-to-review-the-proofs)
13. [Running them, and adding one](#running-them-and-adding-one)

## The short version

- There are 63 proofs in 14 files. They cover sizes and indexes, `ALLOC` and `FREE`, arenas,
  pools, vectors, strings, text, UTF-8, numbers in text, the hash map, reference counting, the
  queues between threads, binary data and money.
- A proof found a real bug that all tests had missed: a second `FREE` of the same block went
  unnoticed at about 1 of 65,536 addresses. It is fixed. [More](#what-happened-while-writing-them)
- To check the proofs themselves, 150 bugs are put into copies of the headers, one at a time.
  The proofs find all of them.
- CI runs everything again after each change.
- It does not mean that SaferCode has no bugs. Some parts are not proved, some proofs have
  limits, and a proof only shows what it claims. Both are listed below.

## A test and a proof

This function adds two sizes, and refuses if the result does not fit. Every allocation in the
library depends on it:

```c
static inline int sc_size_add(size_t a, size_t b, size_t *out) {
    if (b > SIZE_MAX - a) return -1;
    *out = a + b;
    return 0;
}
```

A **test** picks some inputs: 1 + 2, 0 + 0, the largest number + 1. If they are right, we hope
that the others are right as well.

Why not try all of them? There are 2^64 values for `a` and as many for `b`. A computer that tries
a billion pairs per second needs about 10^22 years.

A **proof** says something about all of them at once. You know this from school: to show that the
sum of two even numbers is even, nobody tries all even numbers. We say "let the numbers be 2m and
2n", calculate 2m + 2n = 2(m + n), and are done. The letters m and n stand for every number.

The proofs here do the same with C code. Instead of `a = 1`, the proof says "let `a` be any
number", and the tool calculates with that.

| | Test | Proof |
|---|---|---|
| Inputs | the ones somebody thought of | all that the proof allows |
| Passed means | no problem with these inputs | there is no input with a problem |
| Failed means | here is a bad input | here is a bad input, too |
| Needs | the expected result of each example | a rule that holds for all inputs |
| Good at | whole programs, files, networks, speed | small pieces with many cases |

They do not replace each other. SaferCode has both.

## How a computer can check every input

The tool is [CBMC](https://github.com/diffblue/cbmc), a *model checker* for C. It does not run
the program. It translates the program into one large formula, in three steps.

**1. The code becomes equations.** Each variable becomes a name for an unknown number, and each
assignment an equation. From the function above, it gets roughly this:

```
too_large = (b > SIZE_MAX - a)
result    = too_large ? -1 : 0
out       = too_large ? old_out : a + b
```

`a`, `b` and `old_out` have no values. They are unknowns, as x in school.

**2. The claim is turned around.** We claim: the result is -1 exactly if a + b does not fit. The
tool now asks the opposite question: *are there numbers a and b for which this is wrong?* So it
adds one more line to the equations: "and the claim is false".

**3. A solver searches for a solution.** Each number consists of 64 bits, and each bit is true or
false. Adding, comparing and choosing can be written with AND, OR and NOT, just as a processor
does it with transistors. What is left is one huge puzzle with true-or-false unknowns.
Programs for such puzzles are called *SAT solvers* (from "satisfiable": can it be satisfied?).
They do not try all possibilities. They draw conclusions, as you do in a Sudoku: "if this bit is
true, those two must be false, which is a contradiction, so it is false". One conclusion like
this rules out an enormous number of combinations at once.

There are two possible answers:

- **There is a solution.** Then these numbers break the claim. It is a *counterexample*: a bug,
  or a wrong claim. The tool prints the numbers, so you can try them.
- **There is no solution.** Then no input can break the claim. It is proved, for all 2^128 pairs.

For `sc_size_add` this takes less than a second. More difficult code can take a minute, and some
questions take longer than anybody wants to wait. Multiplying and dividing unknown numbers are the
worst. Most of the work in writing these proofs is to ask questions that the solver can answer.

## One proof, step by step

This is the complete proof of `sc_size_add`, from [numbers.c](numbers.c):

```c
/* sc_size_add() gives a + b, or -1 if that is too large. All numbers.
 *
 * bug: sc_platform.h: b > SIZE_MAX - a => b >= SIZE_MAX - a
 * bug: sc_platform.h: if (b > SIZE_MAX - a) return -1; => if (a + b < b && a != 1) return -1;
 */
PROOF(size_add) {
    size_t a = ANY(size_t), b = ANY(size_t), before = ANY(size_t), out = before;
    uint128_t sum = (uint128_t)a + b;
    int rc = sc_size_add(a, b, &out);
    PROVE(rc == (sum > SIZE_MAX ? -1 : 0));
    PROVE(out == (rc == 0 ? sum : before));
    END_OF_PROOF;
}
```

Line by line:

- `ANY(size_t)` is any number. The proof has to work for all of them.
- `sum` is the right answer. It is calculated with 128 bits, where it always fits. A proof needs
  a second way to say what is right, and it should be simpler than the code that is proved.
- Then the real function from the header is called. It is not a copy or a translation.
- The first `PROVE` says when the function has to refuse: exactly if the sum is larger than
  `SIZE_MAX`. "Exactly if" has two sides. It must refuse what does not fit, and it must *not*
  refuse what fits.
- The second `PROVE` says what has to be in `out`: the sum, or the old value if it refused.
- `END_OF_PROOF` is explained [below](#how-we-know-that-the-proofs-are-any-good).

The tool answers, shortened:

```
[sc_size_add.pointer_dereference.5] line 156 dereference failure: pointer outside object bounds in *out: SUCCESS
[proof_size_add.assertion.1] line 14 rc == (sum > SIZE_MAX ? -1 : 0): SUCCESS
[proof_size_add.assertion.2] line 15 out == (rc == 0 ? sum : before): SUCCESS
[proof_size_add.assertion.3] line 16 END OF PROOF: FAILURE
```

The first line is a check that nobody asked for: the tool also proves that `*out` is a valid
pointer. The last line has to fail, and nothing else may;
[see below](#how-we-know-that-the-proofs-are-any-good).

### And if there is a bug?

The second `bug:` line above is a mistake that many programmers have made. It checks for the
overflow after adding, and somebody added an exception for 1. With this version, the tool prints:

```
  a=1
  b=18446744073709551615
  sum=18446744073709551616
  rc=0

Violated property:
  rc == (sum > SIZE_MAX ? -1 : 0)
```

That is the counterexample: 1 plus the largest number does not fit, but the function returned 0.
(This is shortened, too. The tool shows each step and each bit.)
A test with random numbers would practically never find this pair. The solver did not guess it. It
followed from the equations.

## The words used in the proofs

They are defined in [proof.h](proof.h).

| | Meaning |
|---|---|
| `PROOF(name)` | The beginning of a proof. It is a function without arguments. |
| `ANY(type)` | A value about which nothing is known. |
| `any_block(max, &size)` | Memory with any size up to `max` and any content. |
| `ASSUME(condition)` | From here on, only look at cases in which this is true. Each `ASSUME` makes the proof weaker, so look at them carefully when you review. |
| `PROVE(condition)` | This has to be true in all cases that are left. |
| `may_abort = ...` | The function is allowed to stop the program if this is true, for example if an index is too large. If it stops in any other case, the proof fails. |
| `panics` | How many times the code has called `SC_PANIC`. |
| `END_OF_PROOF` | Has to be reachable. See [below](#how-we-know-that-the-proofs-are-any-good). |

The comment before a proof has the claim in words, and these lines:

| | Meaning |
|---|---|
| `bug: header: old => new` | A mistake that the proof has to find. |
| `unwind: 9` | Loops may run up to 8 times. The tool also proves that this is enough. |
| `uses: ...` | Functions that are replaced by something simpler. |
| `loops: ...` | Loops for which there is a rule instead of a number. |
| `solver: ...` | The solver that is fastest here: minisat (the default), cadical or bitwuzla. |

### What is always checked

In every proof, and without being mentioned in it, CBMC shows for all lines that are reached:

- nothing is read or written outside of its memory, or after it was freed
- no pointer is `NULL` or invalid when it is used, and no pointer calculation leaves its object
- no signed number overflows, nothing is divided by 0, and nothing is shifted too far
- no memory leaks: at the end of the proof, everything has been freed
- all loops end

`malloc` may fail in every proof, each time it is called. So every proof also covers all the cases
in which memory runs out.

One thing is not reported directly: reading memory that was never set. For CBMC, such memory has
any content. So the claims have to hold whatever is in it, but it is not a failure by itself.

## How to prove things that have no limit

`sc_size_add` has no loop and no memory. Most functions are more difficult: a vector can have any
length, and a program can use it a million times. These are the methods, from simple to difficult.

### Any state

How can a proof cover a million calls of `SC_VEC_PUSH`, one after the other? It does not need to.
Look at one call, but start with *any* vector: any capacity, any length up to the capacity, any
content. If one call takes every valid vector to a valid vector, then so do two calls, and a
million.

This is the same idea as with dominoes: show that the first one falls, and that each one knocks
over the next one. Then all of them fall, and you did not have to look at each one. It is called
*induction*.

What "valid" means has to be written down. For a vector, it is "the length is not larger than the
capacity, and there is memory for the capacity". Such a rule that always holds is called an
*invariant*. In the files it is usually in a function such as `any_vector`, `any_table` or `rule`.

### Any position

"All other elements stay the same" is a claim about many elements. Instead of a loop over all of
them, the proof picks one position without saying which, remembers the value there, and looks at it
again afterwards:

```c
any_index = ANY(size_t);
if (any_index < length) element = v[any_index];
/* ... SC_VEC_PUSH ... */
PROVE(any_index >= length || v[any_index] == element);
```

Nothing is known about `any_index`, so the result holds for every position.

### Stand-ins

If every proof about vectors went through the whole of `ALLOC`, each of them would have to prove
`ALLOC` again. Instead:

1. [alloc.c](alloc.c) proves what `ALLOC`, `REALLOC` and `FREE` promise.
2. [contracts.h](contracts.h) has simple functions that do exactly what was promised, and no more.
   `model_alloc`, for example, returns `NULL` or a new block. Nobody knows which.
3. In the other proofs, the tool replaces the real functions by these. That is the line
   `uses: contract-of-alloc`.

Such a promise is called a *contract*. It splits one proof that is too large into several that are
not. The stand-in must not promise more than what was proved. That is something to look at in a
review. It may promise less: then the proof only becomes more difficult.

The list of all stand-ins is at the top of [run_proofs.py](run_proofs.py).

### Loops

There are two ways. If a loop cannot run often, CBMC writes its body several times in a row, which
is called *unwinding*. `unwind: 9` means 8 times. It then also proves that the loop never needs a
ninth time. If that is wrong, the proof fails, so a limit that is too small cannot hide anything.

For loops without a limit, the proof needs a rule that is true before and after each round, again
an invariant. This is the one for `sc_view_trim_start`, which skips white space at the beginning:

```c
/* LOOP sc_view_trim_start
 * invariant: n <= v.length
 *   && (any_index >= n || v.data[any_index] == ' ' || (v.data[any_index] >= 9 && v.data[any_index] <= 13))
 * assigns: n
 * decreases: v.length - n
 */
```

In words: `n` never goes past the end, and everything before `n` is white space. The tool then
proves three things. The rule holds before the first round. If it holds before *any* round, it
holds after it. And `decreases`, here the number of characters that are left, gets smaller each
time and is never negative, so the loop ends. Together this is true for a text of any length.

These rules are in the proof files and not in the headers. The headers stay plain C.

### Other threads

CBMC looks at one thread at a time. For the code that several threads use, the proof replaces the
other threads by *everything that they could do*.

For the queue with a lock (`sc_queue_t`), the other threads can only change something while this
thread does not have the lock. So whenever the thread gets the lock, the proof puts the queue into
any valid state. And whenever the thread gives it back, the proof shows that the queue is valid
again. Each thread can then rely on the others.

For the queue without a lock (`sc_ringbuf_t`), the other thread can be at any point at any moment.
The proof says what the other side is allowed to do: the writer only changes one counter, the
reader only the other one, both only grow, and the distance is never negative and never larger than
the capacity. Each time the code reads the counter of the other side, it gets any value that fits
this rule. Then the proof shows that this side keeps the rule, too, and that it never touches an
item that belongs to the other side. Each side is proved with the promise of the other one.

### Any function

The hash map has to work with every hash function, also with a bad one. The proof uses a function
about which the tool knows one thing only: the same key gives the same result. This is called an
*uninterpreted function*. The check value in front of each block of `ALLOC` is treated in the same
way, so the proofs do not depend on how it is calculated.

## How we know that the proofs are any good

A proof can be worthless although the tool says SUCCESS. There are three typical reasons, and a
safeguard for each one.

**1. Nothing was checked.** If the assumptions contradict each other, for example
`ASSUME(n < 5)` and later `ASSUME(n > 7)`, no case is left. Everything is true for all elements of
an empty set, so every claim "holds". That is why each proof ends with `END_OF_PROOF`. It is a
claim that is always wrong. If at least one case gets there, it fails, and that is what we want to
see. If it "holds", the end cannot be reached, and [run_proofs.py](run_proofs.py) reports that the
proof is broken.

**2. The claim is too weak.** `PROVE(rc == 0 || rc == -1)` is true and says almost nothing. Nobody
notices from the outside. That is why each proof has `bug:` lines. `run_proofs.py --bugs` copies
the headers, puts one of these bugs into the copy, and runs the proof. It has to fail. If it does
not, the claim does not cover what the bug breaks. All 150 bugs are found at the moment, and the
output says which claim found each of them:

```
ok      1 s  view_trim: sc_view.h: c >= '\t' && c <= '\r' => c >= '\t' && c < '\r'
                found by: t.length == 0 || !white(t.data[0])
```

**3. The tool made something up.** In C, one can call a function that was never declared, and the
tool then lets it return anything. `run_proofs.py` refuses to run such a proof. It also refuses a
`bug:` line whose text is not in the header exactly once, so the bugs cannot get out of date
without anybody noticing.

## What happened while writing them

This part is here because it shows what proofs are good for, and where they go wrong.

### The bug in FREE

Each block of `ALLOC` has 16 bytes in front of it: who it belongs to, its size, and a check value
of 16 bits. The check value is calculated from the address, the owner and the size. `FREE` compares
it, and stops the program if it is wrong. After freeing, `FREE` set the field with the size and the
check to 0, so that a second `FREE` would find a wrong check value.

The proof `alloc_double_free` claimed that a second `FREE` is *always* found. The answer was a
counterexample: a block for which the right check value of size 0 *is* 0. Then the cleared field
looks like a valid block of size 0. The check has 16 bits, so that is the case for about 1 of
65,536 addresses.

With the real library, 5 of 300,000 blocks that were freed twice went unnoticed. This only
happened if the memory was still readable after the first `FREE`, as it is in an arena. The tests
did not find it, because they freed a few blocks twice, and not hundreds of thousands.

The fix has no cost: `FREE` now inverts the 16 bits of the check instead of clearing them. An
inverted check is always wrong. The proof holds now, for all addresses and sizes, and for every way
to calculate the check. There is also a [test](../tests/test_sc_alloc.c) for it that frees 200,000
blocks twice.

### Claims that were wrong

Sometimes the tool finds a counterexample, and the library is right. Then the claim was wrong, and
one learns something about one's own code.

- **Splitting money with weights.** The first claim was "no part is a whole coin away from its
  exact share". That is wrong. Coins that are left over go to the first parts, and such a part can
  get exactly one coin too much. That is what the header promises, too. The second claim was wrong
  for negative amounts, where "too much" means "more negative". The claim that holds is: each part
  is its exact share rounded down, or one coin more.
- **The direction of rounding.** The function inside of `sc_money_ratio` wants 0 or 1 for
  "negative". The first proof passed any number, and rounding went wrong. All callers pass 0 or 1,
  and the proof `money_ratio` now shows that.

### Claims that were too weak

When all planted bugs ran together for the first time, several of them were not found. The library
was right each time, but the proof did not say enough:

- `money_split` did not say that the larger parts come first.
- `arena_grows` did not notice an arena that refuses memory for no reason.
- `utf8_cut` only said for valid text that the cut is as long as possible.
- `view_trim` used the library's own idea of white space, so a mistake in it was invisible.

Without the planted bugs, all four would have looked fine.

But planted bugs only find what somebody thought of. Two more weak places were only found by
reading the proofs again for this page. `arena_grows` promised that pieces do not overlap, but it
compared the same position in both pieces, so an overlap that is shifted by a few bytes would have
gone unnoticed. And in `pool_any_order`, the mark of the second object was the same value that was
written into the other one. Both proofs are stronger now, and the library was right. This is why
[a review](#how-to-review-the-proofs) by a person is still worth something.

### A stand-in that was too weak

When the claim of `utf8_cut` became stronger, the tool found a counterexample. But the real library
was right in 19 million texts. The reason was the stand-in for the function that reads one
character. For broken text it only said "1 to 3 bytes", and gave two different answers for the same
text. Now `utf8_decode` proves the exact number, which is the one that the Unicode standard
recommends, and the stand-in returns it.

### A method that did not work

CBMC's tools have another method for loops, called k-induction. It said that everything was fine.
But it also said so for a loop that reads one byte too many, a bug that we had planted. So none of
the proofs uses it. Since then, each proof has to find planted bugs.

### A bug in the tool

CBMC 6.11 copied an array of structures wrongly in one case: after `memcpy`, the last element was
unchanged. This made correct code look wrong, which is annoying but not dangerous. `plain()` in
[contracts.h](contracts.h) avoids it. The opposite, a tool that finds wrong code correct, would be
worse; the planted bugs are also a protection against that.

## What you have to trust

A proof moves the trust to other places. It does not make it unnecessary. These are the places:

- **The claims.** The tool proves what is written there, not what was meant. This is the part that
  a person has to check, and the reason for this page.
- **The stand-ins and the assumptions**, for the same reason.
- **The tools.** Companies and universities have used CBMC and the solvers for many years, but
  they are programs and have bugs. Three different solvers are used here.
- **The compiler.** What is proved is the C code. The compiler still has to translate it
  correctly. The tests run the result of the compilers.
- **The system.** That `malloc`, the locks and the processor do what they promise.
- **Arguments on paper.** A few steps are made by people and not by the tool. They are in the
  comments of the files. The most important ones: "one step from any state" means "any number of
  steps", and the reasoning about two threads that is described [above](#other-threads).

## What is not proved

**Other builds.** The proofs look at the code for 64-bit Linux, in a build without the sentinel and
without the options for debugging. On 32-bit systems, on Windows, and with the sentinel there are
only tests.

**These headers**, which only have tests: files (`sc_file.h`, `sc_memfile.h`), the log, threads and
locks themselves (`sc_thread.h`), objects, components, interfaces, messages and signals, the
sentinel and the memory map, the reference tracker, `sc_optional.h`, automatic cleanup and units. Most of
them consist of calls to the system, or of macros where the compiler does the checking.

**Parts of the headers that do have proofs.** For example: reading and writing floating-point
numbers, `sc_sb_append_printf`, the text form of money, and converting a whole broken text with
`sc_utf8_repair`. What is not in the list below is not proved.

**Limits.** "Any length" has a meaning here: blocks up to 2^53 bytes, which is 9 petabytes and
the largest that CBMC can handle in this setting. Some proofs have smaller limits, because larger
ones would take hours. A mistake that only shows beyond the limit would not be found. Experience
says that this is rare, because most mistakes already show in small cases, but it is not a proof.

| Proof | Limit |
|---|---|
| `view_compare`, `view_replace` | texts up to 3 bytes |
| `utf8_valid`, `utf8_cut` | texts up to 6 and 7 bytes |
| `utf16_round_trip` | two characters |
| `view_to_u64` | 21 characters |
| `reader_copy` | 16 bytes |
| `vec_insert`, `vec_remove`, `vec_append_itself` | vectors with room for up to 6 elements |
| the map | tables with 8 slots (the smallest real one has 16); 3 entries in `map_grow_entries` |
| `arena_resize` | buffers up to 96 bytes |
| `arena_grows` | three pieces, each up to 1000 bytes |
| `pool_any_order` | 2 objects and 4 steps |
| `pool_free` | 40 objects |
| `pool_fixed` | buffers up to 200 bytes, objects up to 48 bytes |
| `index_wrapped` | lengths up to 2^63 - 1, more than any memory |
| `arena_bump` | alignments up to 4096 |
| `money_split` | 1 to 4 parts, but every amount |
| `money_split_by` | 100 coins, 3 parts, weights up to 7 |
| `queue_push`, `queue_pop` | capacities up to 1000 |
| `ring_push`, `ring_pop` | capacities up to 2^20 |
| strings and builders | up to 1,000,000 bytes, and added data of any length |
| other vectors | up to 10^9 elements |

Containers are proved for one type of element: `int` in vectors, `uint32_t` in queues, and a map
from `uint32_t` to `int`.

**Whole programs.** That a program uses SaferCode correctly is not proved. Nor is anything about
speed, or about files after a power cut.

## All proofs in detail

Each entry has the claim, why it matters, how it is shown, and the planted bugs in words. "Any"
always means: for every possible value, all at once.

### Sizes and indexes: [numbers.c](numbers.c)

Everything else depends on these. A size that is calculated wrongly is the most common reason for
writing outside of a block.

#### `size_add`

**Claim:** `sc_size_add` gives a + b, or -1 if the sum does not fit. Then the output is unchanged.
For all pairs of numbers.

**Why it matters:** `malloc(a + b)` with an overflow gives a block that is far too small.

**How:** The sum with 128 bits is the right answer. Explained [above](#one-proof-step-by-step).

**Planted bugs:** refuses a sum that just fits; an exception for one single number.

#### `size_mul`

**Claim:** `sc_size_mul` gives a * b, or -1 if the product does not fit. For all pairs.

**Why it matters:** `count * size` is in every array.

**How:** Comparing with the product in 128 bits is too difficult for the solvers. So the proof uses
a fact from mathematics: for b > 0, a * b fits exactly if a <= SIZE_MAX / b.

**Planted bugs:** refuses the largest product that fits; compares with a wrong number.

#### `grow_capacity`

**Claim:** If a container needs more room, the new capacity is at least what it needs, and larger
than before. If it does not need more, the capacity stays. The calculation ends. For all numbers.

**Why it matters:** All containers grow with this function. Doubling a very large number gives 0 at
some point, and then a careless loop never ends.

**How:** The capacity is doubled in a loop. That can happen at most 64 times with 64-bit numbers,
so the loop is unwound 65 times, and the tool proves that this is enough.

**Planted bugs:** gives too little near the largest number; does not check for it at all.

#### `index`

**Claim:** `SC_INDEX(i, length)` returns `i` if it is smaller than the length. Otherwise the program
stops. For all numbers.

**How:** `may_abort = index >= length` allows the stop exactly then. After the call the proof also
claims `index < length`: nobody gets there with a wrong index.

**Planted bug:** accepts an index that is equal to the length.

#### `index_wrapped`

**Claim:** `SC_INDEX_WRAPPED` gives the mathematical remainder, so that -1 is the last element. It
stops if the length is 0. For all indexes, and lengths up to 2^63 - 1.

**Why it matters:** In C, `-1 % 5` is -1 and not 4.

**How:** The proof calculates the remainder without the sign, corrects it for negative indexes, and
compares.

**Planted bugs:** gives `length` instead of 0; stops for length 1, too.

### ALLOC and FREE: [alloc.c](alloc.c)

Here the promise is proved that most other proofs rely on. The check value in front of each block
is replaced by any function of the address, the owner and the size.

#### `alloc_free`

**Claim:** `ALLOC` gives `NULL`, or a block of which every byte can be used, which starts at a
multiple of 16 and knows its size and owner. `CALLOC` gives zeros. Writing to the block does not
damage what is in front of it. `FREE` gives back everything. Nothing panics. For any size.

**How:** The proof writes to any one byte of the block. "Gives back everything" is the check for
leaks, which would fail otherwise.

**Planted bugs:** reserves 8 bytes instead of 16 in front of the block; does not give the memory
back.

#### `alloc_realloc`

**Claim:** `REALLOC` keeps the content up to the smaller size. If it fails, the old block is still
valid and has its content. Size 0 frees the block. For any two sizes.

**Why it matters:** The second part is where many programs are wrong: `p = realloc(p, n)` loses the
old block on failure. That is only safe to handle if the library keeps its part of the promise.

**How:** The proof remembers any one byte and looks for it in the new block.

**Planted bugs:** frees the old block although it failed; writes down the old size.

#### `alloc_double_free`

**Claim:** A second `FREE` of the same block always panics, and the allocator is not called a
second time. `REALLOC` of a freed block panics as well. For any size, as long as nothing has
overwritten the 16 bytes in front of the block.

**Why it matters:** This is the proof that found [the bug](#the-bug-in-free).

**How:** With an allocator whose memory stays readable after `FREE`, like an arena. For memory from
the heap, C does not define what reading it after `free` does, so there can be no such promise. In
practice it is usually found there, too.

**Planted bugs:** the original bug; does not change the check at all.

#### `alloc_scopes`

**Claim:** Inside of `SC_WITH_ALLOCATOR`, `ALLOC` uses that allocator, and `ALLOC_OUTER` the one
around it. After the block everything is as before, also if it is left with `break`. For two
allocators, one inside of the other, and `SC_WITH_HEAP` in between.

**Why it matters:** This is the main idea of SaferCode: where memory comes from depends on the place
in the program.

**How:** The proof goes through both ways, with and without `break`, and asks at each place which
allocator is in use.

**Planted bugs:** does not restore the old allocator; loses the outer one.

### Arenas: [arena.c](arena.c)

An arena hands out pieces of a large block, one after the other.

#### `arena_bump`

**Claim:** A new piece lies behind everything that is in use, inside of the buffer, and is aligned
as requested. Less than one alignment is wasted. If it does not fit, nothing changes, and it really
did not fit. For a buffer of any size at any address, filled up to any point, for any size and all
alignments up to 4096.

**Why it matters:** It follows that two pieces never overlap. All other functions of the arena use
this one.

**How:** Starts with [any state](#any-state) of an arena.

**Planted bugs:** a check that overflows for very large sizes; forgets the bytes that were skipped
for the alignment; aligns the position in the buffer instead of the address.

#### `arena_resize`

**Claim:** The content stays, up to the smaller size. The result lies inside of the used part, is
aligned, and does not overlap any other piece. If it fails, the old piece is unchanged. For
buffers up to 96 bytes at any fill level, and any sizes.

**Why it matters:** The newest piece can grow in place. All others have to move. Mixing them up
would overwrite the next piece.

**How:** Besides the piece itself, the proof picks any other one that does not overlap it, puts a
value into it, and looks for it afterwards.

**Planted bugs:** checks the new size against the wrong limit; takes every piece for the newest
one; takes a piece that grows by one byte for one that shrinks.

#### `arena_grows`

**Claim:** If the block is full, the arena gets another one. All bytes of all pieces can be used, and
no two pieces overlap. A piece is refused only if its size is 0 or the system has no memory. After
`sc_arena_reset` the memory is used again. `sc_arena_destroy` gives everything back, and calling it
twice does no harm. For two pieces, a reset and a third piece, each with up to 1000 bytes.

**How:** The proof writes to any byte of the first piece, then to any byte of the second one, and
looks at the first again. It notes when the system had no memory. This is the only excuse for
refusing.

**Planted bugs:** says that a block is larger than it is; does not make the new block large enough
for the piece; moves on by only half of the size, so that pieces overlap.

### Pools: [pool.c](pool.c)

A pool hands out objects of one size and takes them back in any order.

#### `pool_any_order`

**Claim:** In whatever order objects are allocated and freed, each one is aligned, no two overlap,
and their content stays. The pool knows how many there are. At the end all memory is given back. For
all orders of 4 steps, with up to 2 objects at a time.

**How:** Each step allocates or frees one of two objects; which one is open. That covers all orders
at once. The first and the last byte of each object say whose it is, and must never change, whatever
is written to the other one.

**Planted bugs:** loses the list of free objects; gives the same object twice; uses 16 bytes for
objects that need more.

#### `pool_free`

**Claim:** `sc_pool_free` accepts an address only if an object starts there that is in use.
Otherwise, also after a second free, it panics and changes nothing. For any address in the memory
of the pool, and any combination of up to 40 objects in use.

**Why it matters:** A wrong free in the middle of an object would put this address on the list of
free objects, and damage something much later.

**How:** One bit per object says if it is in use. The proof lets these bits be anything, and then
looks at any other bit, which must not change.

**Planted bugs:** accepts addresses inside of an object; uses the wrong group of 32 bits; accepts
the address behind the last object.

#### `pool_fixed`

**Claim:** A pool in your own buffer stays inside of it. The list of used objects is in front of the
objects, the objects are aligned, and the last one ends before the buffer does. For buffers up to
200 bytes at any address, and objects up to 48 bytes.

**Planted bugs:** allows 16 bytes too many; does not check if the beginning fits.

### Vectors: [vec.c](vec.c)

Each proof starts with any vector, or with `NULL`, which is an empty one. Memory comes from the
stand-in for `ALLOC`, and the new capacity from the one for `grow_capacity`.

#### `vec_push`

**Claim:** The new value is the last element, and all others stay. If memory runs out, the result is
-1, and the vector is as before. The length is never larger than the capacity. For any vector up to
10^9 elements.

**Planted bugs:** believes that there is room when there is none; does not set the length of a new
vector.

#### `vec_insert`

**Claim:** The value is at the index, and the elements from there on move up by one. If memory runs
out, nothing changes. A wrong index stops the program. Inserting at the end is allowed.

**Planted bugs:** moves one element too many, which writes behind the block; allows an index that is
one too large.

#### `vec_remove`

**Claim:** `SC_VEC_REMOVE` closes the gap and keeps the order. `SC_VEC_REMOVE_SWAP` puts the last
element into the gap. All other elements stay. A wrong index stops the program.

**How:** For any other element, the proof calculates where it has to be now.

**Planted bugs:** reads one element too many; does not move the last element if it is next to the
gap.

#### `vec_append_itself`

**Claim:** `SC_VEC_APPEND` adds all elements of an array, also if the array is a part of the same
vector.

**Why it matters:** The vector may have to move to get more room. Then the array that is being
copied moves as well, and the old pointer is invalid. Many libraries do not handle this.

**How:** The stand-in for `REALLOC` always moves the block, so an old pointer is always found.

**Planted bugs:** uses the old pointer; counts only one new element.

#### `vec_at_pop`

**Claim:** `SC_VEC_AT` gives the element at the index, and stops the program if there is none.
`SC_VEC_POP` gives the last element and removes it, and stops the program if the vector is empty.

**Planted bugs:** returns the element behind the last one; treats a vector with one element as
empty.

#### `vec_resize`

**Claim:** The vector gets the new length. New elements are zero, the others stay. If memory runs
out, nothing changes. For any new length, also one that does not fit into memory.

**Planted bugs:** does not set new elements to zero; believes that there is room for one more.

### Strings and builders: [string.c](string.c)

#### `string_append`

**Claim:** The new bytes are behind the old ones, and the old ones stay. This also holds if the new
bytes are a part of the string itself, which may move. If memory runs out, or the string would be
longer than 2^32 - 1 bytes, it stays as it was.

**Planted bugs:** does not check the limit of 2^32 - 1; uses the old pointer after moving.

#### `builder_append`

**Claim:** The same for `sc_string_builder_t`, in any state: without a buffer, full, or after an
error. An error is remembered, and after it nothing more is written.

**Why it matters:** That is what allows you to check for errors once at the end.

**Planted bugs:** uses the old pointer after moving; compares the new bytes with the whole capacity
instead of the free part; reports success although the limit is reached.

#### `builder_finish`

**Claim:** `sc_sb_finish` gives a string with exactly the text, or `NULL` if there was an error. The
builder is empty afterwards and can be used again. No memory is lost in either case.

**Planted bugs:** uses the capacity as the length; loses the buffer after an error.

#### `binary_round_trip`

**Claim:** What the builder writes as binary numbers with 1, 2, 4 and 8 bytes, the reader reads
again. For all values.

**Planted bug:** shifts by 7 instead of 8 bits.

### Reading binary data: [reader.c](reader.c)

`sc_reader_t` reads data from outside, which can be cut off or wrong.

#### `reader_take`

**Claim:** `sc_reader_take` gives the next n bytes, and all of them are inside of the data. If there
are not enough, or if something failed before, it gives `NULL`, and the position does not change.
For any data, any position, any n.

**Why it matters:** All other functions of the reader use this one. A length that comes from a file
cannot lead out of the data.

**Planted bugs:** goes on after a failure; allows one byte too many; does not count what was read.

#### `reader_copy`

**Claim:** `sc_reader_copy` copies exactly n bytes, or sets all n bytes to zero if there are not
enough. Nothing behind them changes. Up to 16 bytes.

**Planted bugs:** sets only half of them to zero; copies one byte too many.

#### `reader_sub`

**Claim:** `sc_reader_sub` gives a second reader for the next n bytes. It cannot leave its part, and
the first reader goes on behind it. If there are not enough bytes, both have failed.

**Planted bugs:** does not pass on the failure; gives the second reader everything that is left.

#### `reader_uint`

**Claim:** A number of 1 to 8 bytes is read as little-endian. Every other width is a failure, with
the result 0.

**How:** The proof compares any one byte of the result with the byte in the data.

**Planted bugs:** allows 9 bytes; calculates with 32 bits.

### UTF-8: [utf8.c](utf8.c)

The definition of UTF-8 in the Unicode standard is written down a second time in the proof, in
another way than in the header. The header uses limits for the second byte, and the proof calculates
the number and compares it with the smallest one that is allowed.

#### `utf8_round_trip`

**Claim:** Every character that is written is valid UTF-8, and reading gives it back. Everything
that is not a character becomes U+FFFD. For all 2^32 numbers.

**Planted bugs:** wrong limit between 2 and 3 bytes; accepts one of the numbers that are reserved
for UTF-16; refuses the last valid characters.

#### `utf8_decode`

**Claim:** Reading accepts exactly what the standard allows. Broken text gives U+FFFD, and the
number of bytes that are skipped is the one that the standard recommends. That is never 0, and
never a byte that could be the start of the next character. Nothing behind the end is read. For all
bytes, and texts of any length.

**Why it matters:** Mistakes here have been security holes in many programs. If two programs
disagree about what is valid, a dangerous character can slip past the first one.

**How:** For the length of a broken part, the proof asks how many bytes could be the beginning of a
character: it fills the missing bits with zeros and with ones, and looks if there is a character in
between.

**Planted bugs:** accepts characters that are encoded with more bytes than needed, in two places;
accepts the numbers reserved for UTF-16; reads behind the end; always skips only one byte.

#### `utf8_valid_any_length`

**Claim:** `sc_utf8_valid` ends and does not read outside of the text. For any length.

**How:** With a [rule for the loop](#loops).

**Planted bug:** passes the whole length for the rest of the text.

#### `utf8_valid`

**Claim:** `sc_utf8_valid` says yes exactly if the text consists of valid characters, and
`sc_utf8_count` counts them. For texts up to 6 bytes.

**Planted bugs:** moves on by too few bytes; does not look at the last byte.

#### `utf8_cut`

**Claim:** `sc_utf8_cut` cuts at the last border between two characters that is within the limit.
So the result is as long as possible and never has half a character. This also holds for broken
text. Valid text stays valid. For texts up to 7 bytes and any limit.

**Why it matters:** A name that is cut for a database column must not end in the middle of a
character.

**How:** The proof goes through the text from the beginning and remembers the last border. The
header looks backwards from the limit, which is much faster. Both must agree.

**Planted bugs:** looks back only 2 bytes instead of 3; loses a character that just fits; reads
behind the text if the limit is the length.

#### `utf16_round_trip`

**Claim:** Text survives the way to UTF-16 and back, and the memory is exactly as large as needed.
For all texts of two characters.

**Why it matters:** Windows wants UTF-16. Characters above U+FFFF need two units there.

**Planted bugs:** counts one unit for such a character; puts the two units together wrongly.

### Text: [view.c](view.c)

`sc_view_t` is a pointer and a length. Nothing is copied, and there is no null terminator.

#### `view_slice`

**Claim:** A slice is always a part of the text, whatever start and length are passed, and it is the
right part. For any text and all numbers.

**Planted bugs:** does not check the start; checks with an addition that can overflow.

#### `view_number_any_length`

**Claim:** `sc_view_to_u64` ends, does not read outside of the text, and sets the result only on
success. For texts of any length.

**Planted bug:** reads one character too many.

#### `view_to_u64`

**Claim:** A text is accepted exactly if it consists of digits and the number fits into 64 bits.
The result is its value. For texts up to 21 characters. The largest number has 20.

**How:** The proof calculates the value of each beginning of the text with 128 bits, and the rule of
the loop says that the code has the same value after each character.

**Planted bugs:** forgets the last digit when it checks for the overflow; accepts the character after
`9`.

#### `view_to_i64`

**Claim:** All numbers from -2^63 to 2^63 - 1 are read correctly, and no others are accepted. A sign
alone is not a number. For any text.

**Why it matters:** The smallest number is the classic mistake, because +2^63 does not fit.

**How:** With a stand-in for `sc_view_to_u64`, which gives any number or a failure.

**Planted bugs:** accepts 2^63 without a sign; looks at the wrong character; calculates -n, which
overflows for the smallest number.

#### `view_find`

**Claim:** `sc_view_find` gives the first place, `sc_view_rfind` the last one, and "not found" only
if there is none. For texts of any length.

**How:** This is the most indirect of the proofs. "Found" is simple: any one byte of the search text
has to be at that place. For "first", the proof picks any place and supposes that the search text
is there. Then the search must not go past it, and that is the rule of the loop. `memchr` and
`memcmp` are replaced by their definitions.

**Planted bugs:** does not look at the last possible place, in each of the two functions; skips
every second place.

#### `view_trim`

**Claim:** Only white space is removed, and all of it at the beginning and at the end. White space
is what `isspace` says for plain C. For texts of any length.

**Planted bugs:** reads behind the end; leaves the last character if everything is white space;
does not know carriage return.

#### `view_split`

**Claim:** The part, the separator and the rest lie next to each other, so nothing is lost. The rest
gets shorter with each call, so a loop over all parts ends. After the last part, the next call says
that there is nothing left. For any text and any separator, also an empty one.

**Planted bugs:** skips one byte instead of the whole separator; does not mark the end.

#### `view_compare`

**Claim:** The order is a real order: 0 means equal; swapping the texts changes the sign; and if
a <= b and b <= c, then a <= c. For all texts up to 3 bytes.

**Why it matters:** `qsort` with a comparison that contradicts itself may do anything.

**Planted bugs:** never says "smaller" if one text is the beginning of the other; compares more
bytes than the shorter text has.

#### `view_replace`

**Claim:** The result is the text with each place replaced, and exactly as much memory is requested
as is used. For texts up to 3 bytes, and search texts and replacements up to 2 bytes.

**Why it matters:** The function counts first, then requests memory, then writes. If the two rounds
disagree, it writes outside of the block.

**How:** The proof builds the expected result byte by byte in the simplest possible way.

**Planted bugs:** calculates the size for one place only; writes the next part over the last one.

### The hash map: [map.c](map.c)

The entries of the map are in an array. A table of slots says at which number each entry is. An
entry should be in the slot that its hash gives, its *home*. If that is taken, it goes to the next
free one. To find it, the map starts at its home and goes on until it finds the entry or an empty
slot.

This works as long as one rule holds: **each entry is in exactly one slot, and no slot on the way
from its home to there is empty.** All proofs of the map are about this rule. They start with any
table of 8 slots for which it is true, with any hashes.

#### `map_get`

**Claim:** If the rule holds, a key that is in the map is found with its value, and a key that is
not in the map is not found. For any hash function.

**Planted bugs:** skips every second slot; uses a wrong size of the table.

#### `map_link`

**Claim:** Adding an entry keeps the rule, for the new entry and for all others. For any table of 8
slots with room for one more.

**Planted bug:** moves on by 3 slots instead of 1.

#### `map_grow_table`

**Claim:** If the table gets too full, a larger one is built, and the rule holds there. If memory
runs out, the map is as before. From 4 to 8 slots, with any hashes.

**Planted bugs:** puts two entries into the same slot; loses the old table if memory runs out;
forgets to write down the new size.

#### `map_grow_entries`

**Claim:** If the array of entries is full, it gets twice as large, and all entries stay. If memory
runs out, the map is as before. For an array with 3 entries.

**Planted bugs:** writes down the new capacity although it failed; grows too late.

#### `map_unlink`

**Claim:** After any entry was taken out of the table, the rule holds for all others.

**Why it matters:** This is the most difficult part. Removing leaves an empty slot, and entries
behind it might not be found any more. Many maps leave a mark "was deleted" there, which makes them
slower over time. This one moves later entries up, but only those that may move. One wrong
comparison, and sometimes a key disappears.

**Planted bugs:** does not move an entry that has to be moved; moves every entry; forgets that the
last entry has a new number.

#### `map_remove`

**Claim:** Removing a key removes this entry and no other one, and says if it was there. For any key
and any hash function.

**How:** With a stand-in for the function of the proof before.

**Planted bugs:** does not move the last entry into the gap in the array; does not count down.

### Objects with several owners: [rc.c](rc.c)

`sc_rc.h` counts the owners of an object. The last one destroys it. Weak references do not count as
owners, and notice that the object is gone.

#### `rc_retain`

**Claim:** A new object is zero and has one owner. `sc_rc_retain` adds one. At 2^31 - 1 owners it
panics instead of overflowing. For any size and any number of owners.

**Planted bugs:** no limit; does not count.

#### `rc_release`

**Claim:** The destructor runs once, when the last owner goes, and never before. The memory is given
back exactly when there are no weak references either. For any number of both.

**Planted bugs:** destroys too early; gives the memory back too early; passes a wrong address to the
destructor.

#### `rc_weak`

**Claim:** A weak reference gives the object while there is an owner, and `NULL` afterwards. It can
be released at any time.

**Planted bugs:** brings a destroyed object back to life; does not count the weak reference.

These proofs look at one thread. That threads can count at the same time follows from the atomic
operations of the processor, and is covered by tests.

### The queue without a lock: [ringbuf.c](ringbuf.c)

`sc_ringbuf_t` is for one thread that writes and one that reads. Neither ever waits, which is what
an audio callback needs. Such code is famous for mistakes that show once a month. How the other
thread is replaced is explained [above](#other-threads).

#### `ring_push`

**Claim:** The writer never touches an item that the reader could be reading. The item is complete
before the reader can see it. The rule is kept: 0 <= written - read <= capacity. "Full" is only
reported if the queue was full at that moment. For capacities up to 2^20, any state, also if the
counters have wrapped around, and whatever the reader does meanwhile.

**How:** The moment of "giving away" is the store to the counter `written`. In the proof, this store
first checks that the item is complete.

**Planted bugs:** does not check if the queue is full; allows one item too many; counts two items.

#### `ring_pop`

**Claim:** The reader only reads items that are complete, gets each of them once and in the right
order, and reports "empty" only if the queue was empty. For the same cases.

**Planted bugs:** does not check if the queue is empty; reads the wrong item; does not move on.

What the tool does not show is that the processor makes changes visible in the right order. The code
uses *release* for giving an item away and *acquire* for looking at the counter, and the C standard
promises that this is enough. ThreadSanitizer checks it in the tests.

### The queue with a lock: [queue.c](queue.c)

`sc_queue_t` is for any number of threads.

#### `queue_push`

**Claim:** The item is added behind the last one, and no other item changes. A reader is woken up.
The function waits only while the queue is full and open. A closed queue takes nothing more. "Try"
never waits. The lock is always given back. For capacities up to 1000, any state, and whatever
other threads do while the lock is free.

**How:** After waiting, the queue is in any state again, as it is when a thread gets the lock for the
first time. So a second wait shows nothing new, and the proof stops after the first one.

**Planted bugs:** calculates the place of the item wrongly at the end of the buffer; takes items
although it is closed; wakes up the wrong side.

#### `queue_pop`

**Claim:** The first item is taken, and the others keep their order. A writer is woken up. It waits
only while the queue is empty and open. What is left in a closed queue can still be taken.

**Planted bugs:** does not start at the beginning again after the end of the buffer; loses what is
left in a closed queue; does not wake up a writer.

That a waiting thread really wakes up some day depends on the system and on the other threads. It is
not proved.

### Money: [money.c](money.c)

Amounts are whole numbers of the smallest unit, such as cents. Nothing may be lost or rounded
without being asked.

#### `money_division`

**Claim:** Every percentage and exchange rate is amount * a / b. The product has up to 128 bits. The
division is exact: quotient * divisor + rest is the product, and the rest is smaller than the
divisor. Each of the six ways of rounding gives the right result. If the result does not fit, there
is none. For all numbers.

**Why it matters:** This is the calculation behind every price with tax. Doing it with `double` is
wrong for large amounts.

**How:** The code divides as on paper, one binary digit after the other, in 64 rounds. The rule of
the loop says: after i rounds, the quotient is right for the first i digits. To follow this, the
proof has variables of its own that are updated in each round. This is called *ghost code*, because
it is not in the program. It is added by a macro that replaces the word `for` while the header is
read.

**Planted bugs:** ignores an overflow in the middle; rounds half up instead of to the even number;
does not notice that rounding up overflows; divides although the result cannot fit.

#### `money_product`

**Claim:** The 128-bit product that is divided is the right one, and the calculation stops early
only if the result cannot fit. For all numbers.

**How:** Comparing with the compiler's own 128-bit product is too difficult for the solver, because
both multiply in different ways. The proof splits both numbers into two halves and adds the four
products, as on paper.

**Planted bugs:** loses a carry in two different places; stops too early.

#### `money_add`

**Claim:** Adding, subtracting and changing the sign is exact. The result is invalid if it does not
fit, if the currencies differ, or if one of the amounts is invalid. For all amounts and currencies.

**Planted bugs:** refuses a sum that just fits; a wrong limit when subtracting; changes the sign of
an amount without an opposite; ignores that the number of decimals differs.

#### `money_ratio`

**Claim:** `sc_money_ratio` passes the right sizes, the right sign and the way of rounding to the
division. The result gets its sign back, or is invalid if it does not fit. For all amounts and
ratios, also negative ones.

**Planted bugs:** forgets the sign of the divisor; accepts 2^63 as a positive amount; calculates -n,
which overflows for the smallest number.

#### `money_split`

**Claim:** The parts add up to exactly the whole amount. No two parts differ by more than one coin,
and the larger ones come first. For every amount, also negative ones, in 1 to 4 equal parts.

**Why it matters:** 10.00 in 3 parts is 3.34, 3.33 and 3.33, and not three times 3.33.

**Planted bugs:** gives the coins that are left with the wrong sign; does not start with the first
part.

#### `money_split_by`

**Claim:** The same with weights. The parts add up, and each one is its exact share rounded down, or
one coin more. A part without a weight gets nothing. If all weights are 0, the parts are invalid.
Without a list of weights, all parts are equal. For amounts up to 100 coins, positive or negative,
and 3 weights up to 7.

**Planted bugs:** gives a coin to a part without a weight; counts too much if there is no list of
weights; does not count what was given away.

## How to review the proofs

You do not have to understand the solver. The tool has checked the logic. What it cannot check is if
the claims are the right ones. Suggestions, in this order:

1. **Read the claims** in the list above. For each one, ask: is this what the function should do? Is
   something missing? Compare with the comment in the header.
2. **Look at each `ASSUME`.** It takes cases away. Is every limit mentioned in the claim? Could a real
   program be in a case that was taken away?
3. **Look at the stand-ins** in [contracts.h](contracts.h) and the `model_` functions in the other
   files. Do they promise more than was proved?
4. **Think of a bug** that would be bad, and that is not in the `bug:` lines. Add a line with it and
   run the proof. If the proof does not find it, something is missing. This is the most useful thing
   that you can do, and it needs no knowledge about proofs.
5. **Read [What is not proved](#what-is-not-proved).** Is something missing that matters to you?

For step 4, for example: add this line to the comment of `size_add` in [numbers.c](numbers.c)

```
 * bug: sc_platform.h: *out = a + b; => *out = a - b;
```

and run `python3 proofs/run_proofs.py --bugs size_add`.

Questions that are worth asking anybody who says "it is verified": What exactly is the claim? Under
which assumptions? Has anybody checked that the proof can fail?

## Running them, and adding one

The tools are available for 64-bit Linux (also in WSL on Windows). They are not installed, only
downloaded into a folder:

```sh
sh proofs/get_tools.sh ~/proof-tools
python3 proofs/run_proofs.py --tools ~/proof-tools              # all proofs, 5 to 10 minutes
python3 proofs/run_proofs.py --tools ~/proof-tools --bugs       # all planted bugs, a few minutes
python3 proofs/run_proofs.py --tools ~/proof-tools money        # one file
python3 proofs/run_proofs.py --tools ~/proof-tools utf8_cut     # one proof
python3 proofs/run_proofs.py --list                             # all claims
```

One of them needs 1 GB of memory, and the others far less. `-j 2` runs only two at a time. The times
vary: the same proof can take twice as long the next time.

If a proof fails, it prints the claim that is wrong. To see the counterexample with all values, run
`cbmc` with the same options and `--trace`.

To add a proof, write it into the file that fits, with the claim in words, at least one `bug:` line,
and an entry in the list above. `run_proofs.py` refuses proofs without one of these. Start with a
proof that should fail: if the tool does not notice, something is wrong with the proof.

When you change a header, run the proofs for it. If you change a line that is also in a `bug:` line,
the script says that it cannot find the text any more. Then update the `bug:` line.

To learn more: the [manual of CBMC](https://diffblue.github.io/cbmc/), and
[Bitwuzla](https://bitwuzla.github.io), the solver that does the difficult calculations here.
