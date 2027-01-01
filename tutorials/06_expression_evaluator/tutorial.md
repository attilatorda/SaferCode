# Tutorial: Expression Evaluator

Turn `(2 + 3) * 4` into a tree, evaluate the tree, and throw it away in one step.

**Uses:** `sc_alloc.h`, `sc_arena.h`, `sc_view.h`

## 1. The tree

```c
typedef struct node {
    char         op;             /* '#' for a number, else + - * / */
    double       number;
    struct node *left, *right;
} node_t;
```

With `malloc`, a tree like this needs a recursive `free_tree()`, and every error
in the middle of parsing has to free the half-finished part. That is where
parsers usually leak.

## 2. The parser does not care about memory

There is one function for each level of precedence. `parse_sum` calls
`parse_product`, which calls `parse_factor`, and that calls `parse_sum` again for
brackets. All of them create nodes with

```c
node_t *n = NEW(node_t);
```

`NEW` uses the memory that the *caller* has chosen, and no function in the parser
frees anything.

## 3. The caller chooses

```c
SC_WITH_STACK(2048) {
    node_t *tree = parse_sum(&p);
    if (tree) *result = evaluate(tree, &p.error);
}
```

The nodes go into a 2 KB buffer on the stack, so a short expression never calls
`malloc`. A long one continues on the heap. Either way everything is gone after
the closing brace, whether parsing worked or not.

If you wanted to keep the tree, you would write `SC_WITH_ARENA(&arena)` here, and
the parser would stay as it is.

## 4. Limit the recursion

The text comes from a user. `((((((((...` with a million brackets would overflow
the stack, which no allocator can prevent. The parser counts its depth and
reports an error.

## Try it

- Add `%` and `^`. Which level does each belong to?
- Report the position of an error. `p.rest` already knows it.

The complete program is in [`solution.c`](solution.c).
