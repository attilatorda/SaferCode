/*
 * Tutorial solution: an expression evaluator.
 *
 * The text becomes a tree, and the tree becomes a number. Each node is a
 * separate allocation, but nothing is ever freed one by one.
 */
#include <stdio.h>

#include "sc_arena.h"
#include "sc_view.h"

typedef struct node {
    char         op;             /* '#' for a number, else + - * / */
    double       number;
    struct node *left, *right;
} node_t;

typedef struct {
    sc_view_t   rest;            /* what has not been read yet */
    int         depth;
    const char *error;           /* the first error, or NULL */
} parser_t;

/* Recursion is limited so that "((((((..." cannot overflow the stack. */
enum { MAX_DEPTH = 100 };

static node_t *fail(parser_t *p, const char *why) {
    if (!p->error) p->error = why;
    return NULL;
}

static node_t *new_node(parser_t *p, char op, double number, node_t *left, node_t *right) {
    node_t *n = NEW(node_t);     /* from whatever scope the caller has opened */
    if (!n) return fail(p, "out of memory");
    n->op     = op;
    n->number = number;
    n->left   = left;
    n->right  = right;
    return n;
}

/* The next character that is not a space, or 0 at the end. */
static char peek(parser_t *p) {
    p->rest = sc_view_trim_start(p->rest);
    return p->rest.length > 0 ? p->rest.data[0] : '\0';
}
static void skip(parser_t *p) { p->rest = sc_view_from(p->rest, 1); }

static node_t *parse_sum(parser_t *p);

/* number | ( sum ) | - factor */
static node_t *parse_factor(parser_t *p) {
    node_t *n = NULL;
    char c = peek(p);
    if (++p->depth > MAX_DEPTH) return fail(p, "nested too deeply");
    if (c == '(') {
        skip(p);
        n = parse_sum(p);
        if (!n) return NULL;
        if (peek(p) != ')') return fail(p, "missing )");
        skip(p);
    } else if (c == '-') {
        skip(p);
        node_t *zero = new_node(p, '#', 0, NULL, NULL), *value = parse_factor(p);
        if (!zero || !value) return NULL;
        n = new_node(p, '-', 0, zero, value);
    } else {
        size_t len = 0;
        double number;
        while (len < p->rest.length &&
               ((p->rest.data[len] >= '0' && p->rest.data[len] <= '9') || p->rest.data[len] == '.'))
            len++;
        if (sc_view_to_f64(sc_view_slice(p->rest, 0, len), &number) != 0)
            return fail(p, "expected a number");
        p->rest = sc_view_from(p->rest, len);
        n = new_node(p, '#', number, NULL, NULL);
    }
    p->depth--;
    return n;
}

/* factor { (* | /) factor } */
static node_t *parse_product(parser_t *p) {
    node_t *left = parse_factor(p);
    for (char c; left && ((c = peek(p)) == '*' || c == '/'); ) {
        skip(p);
        node_t *right = parse_factor(p);
        left = right ? new_node(p, c, 0, left, right) : NULL;
    }
    return left;
}

/* product { (+ | -) product } */
static node_t *parse_sum(parser_t *p) {
    node_t *left = parse_product(p);
    for (char c; left && ((c = peek(p)) == '+' || c == '-'); ) {
        skip(p);
        node_t *right = parse_product(p);
        left = right ? new_node(p, c, 0, left, right) : NULL;
    }
    return left;
}

static double evaluate(const node_t *n, const char **error) {
    if (n->op == '#') return n->number;
    double a = evaluate(n->left, error), b = evaluate(n->right, error);
    switch (n->op) {
    case '+': return a + b;
    case '-': return a - b;
    case '*': return a * b;
    default:
        if (b < 0 || b > 0) return a / b;
        *error = "division by zero";
        return 0;
    }
}

/* Returns NULL and sets *result, or returns what is wrong. */
static const char *calculate(const char *text, double *result) {
    parser_t p = { sc_view(text), 0, NULL };
    /* Small expressions never leave the stack; big ones continue on the heap. */
    SC_WITH_STACK(2048) {
        node_t *tree = parse_sum(&p);
        if (tree && peek(&p) != '\0') tree = fail(&p, "unexpected character");
        if (tree) *result = evaluate(tree, &p.error);
    }
    return p.error;
}

int main(void) {
    static const char *const samples[] = {
        "10+25-7+3", "2 + 3 * 4", "(2 + 3) * 4", "-(1.5 - 4) / 2", "8 / 4 / 2",
        "2 +", "(1 + 2", "1 / (3 - 3)", "1 2", ""
    };
    for (size_t i = 0; i < sizeof samples / sizeof samples[0]; i++) {
        double result = 0;
        const char *error = calculate(samples[i], &result);
        if (error) printf("%-16s error: %s\n", samples[i], error);
        else       printf("%-16s = %g\n", samples[i], result);
    }
    return 0;
}
