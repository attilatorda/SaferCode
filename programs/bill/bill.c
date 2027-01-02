#include "bill.h"

#include "sc_arena.h"
#include "sc_raii.h"
#include "sc_vec.h"

typedef struct {
    sc_view_t  payer;
    sc_money_t amount;
    sc_view_t *names;              /* a vector. Empty: everybody */
} entry_t;

/* Takes the next word off the front of a line. */
static sc_view_t word(sc_view_t *line) {
    sc_view_t w = sc_view_trim_start(*line);
    size_t    n = 0;
    while (n < w.length && w.data[n] != ' ' && w.data[n] != '\t') n++;
    *line = sc_view_from(w, n);
    return sc_view_slice(w, 0, n);
}

/* Returns NULL, or what is wrong. */
static const char *read_entry(entry_t *e, sc_view_t line, sc_currency_t currency) {
    sc_view_t left = SC_VIEW(""), name;
    size_t    colon = sc_view_find(line, SC_VIEW(":"));
    (void)sc_view_split(&line, SC_VIEW(":"), &left);
    e->names  = NULL;
    e->payer  = word(&left);
    e->amount = sc_money_parse(word(&left), currency);
    if (!sc_money_ok(e->amount) || sc_money_to_minor(e->amount) <= 0)
        return "a name and an amount are expected, such as: Ana 12.50";
    while (colon != SC_VIEW_NOT_FOUND && sc_view_split(&line, SC_VIEW(","), &name)) {
        name = sc_view_trim(name);
        if (name.length == 0) return "a name is missing";
        if (SC_VEC_PUSH(e->names, name) != 0) return "not enough memory";
    }
    return NULL;
}

/* Everybody starts with nothing. */
static int add_person(bill_balances_t *balances, sc_view_t name, sc_currency_t currency) {
    if (bill_balances_has(balances, name)) return 0;
    return bill_balances_put(balances, name, sc_money_minor(0, currency));
}

static const char *share(bill_balances_t *balances, const entry_t *e) {
    size_t      count = SC_VEC_LEN(e->names) ? SC_VEC_LEN(e->names) : balances->count;
    sc_money_t *parts = NEW_ARRAY(sc_money_t, count), *balance;
    if (!parts) return "not enough memory";
    /* 10.00 for three people is 3.34 + 3.33 + 3.33. No cent gets lost. */
    (void)sc_money_split(e->amount, parts, count);
    balance  = bill_balances_get(balances, e->payer);
    *balance = sc_money_add(*balance, e->amount);
    for (size_t i = 0; i < count; i++) {
        balance  = SC_VEC_LEN(e->names) ? bill_balances_get(balances, e->names[i])
                                        : &balances->entries[i].value;
        *balance = sc_money_sub(*balance, parts[i]);
        /* An amount that is too large becomes invalid, and stays it. */
        if (!sc_money_ok(*balance)) return "these amounts are too large";
    }
    FREE(parts);
    return NULL;
}

int bill_read(bill_balances_t *balances, sc_view_t text, sc_currency_t currency, bill_error_t *error) {
    *error = (bill_error_t){ NULL, 0 };
    /* Twice, because "everybody" includes those who only come later. The lists of names are
     * needed for a moment only: on the stack, or on the heap if they are long. */
    for (int adding = 0; adding < 2 && !error->what; adding++) {
        sc_view_t rest = text, line;
        error->line = 0;
        while (!error->what && sc_view_line(&rest, &line)) {
            line = sc_view_trim(line);
            error->line++;
            if (line.length == 0 || sc_view_starts_with(line, SC_VIEW("#"))) continue;
            SC_WITH_STACK(1024) {
                entry_t e;
                error->what = read_entry(&e, line, currency);
                if (error->what) break;
                if (adding) { error->what = share(balances, &e); break; }
                int failed = add_person(balances, e.payer, currency);
                SC_VEC_FOREACH(const sc_view_t, name, e.names) failed |= add_person(balances, *name, currency);
                if (failed) error->what = "not enough memory";
            }
        }
    }
    return error->what ? -1 : 0;
}

int bill_settle(const bill_balances_t *balances, bill_payment_t **payments) {
    size_t      count = balances->count, most = 0, least = 0;
    sc_money_t *open  = NEW_ARRAY(sc_money_t, count);
    *payments = NULL;
    if (!open) return -1;
    for (size_t i = 0; i < count; i++) open[i] = balances->entries[i].value;

    /* Whoever has to pay most pays to the one who gets most. One of them is done then. */
    while (count > 0) {
        for (size_t i = 0; i < count; i++) {
            if (sc_money_cmp(open[i], open[most]) > 0)  most  = i;
            if (sc_money_cmp(open[i], open[least]) < 0) least = i;
        }
        sc_money_t debt = sc_money_neg(open[least]);
        if (sc_money_to_minor(debt) <= 0 || sc_money_to_minor(open[most]) <= 0) break;
        bill_payment_t p = { balances->entries[least].key, balances->entries[most].key,
                             sc_money_cmp(debt, open[most]) < 0 ? debt : open[most] };
        if (SC_VEC_PUSH(*payments, p) != 0) {
            SC_VEC_FREE(*payments);
            FREE(open);
            return -1;
        }
        open[least] = sc_money_add(open[least], p.amount);
        open[most]  = sc_money_sub(open[most], p.amount);
    }
    FREE(open);
    return 0;
}
