#include "testing.h"

#include "bill.c"

#include "sc_string_builder.h"

/* The payments, such as "Ben>Ana 2.50 EUR, ", or what is wrong. */
static void check(const char *text, const char *expected) {
    bill_balances_t     balances = { 0 };
    bill_payment_t     *payments = NULL;
    bill_error_t        error;
    sc_string_builder_t sb;
    char                amount[SC_MONEY_TEXT];
    sc_sb_init(&sb, 0);
    if (bill_read(&balances, sc_view(text), SC_EUR, &error) != 0) {
        sc_sb_append_printf(&sb, "%zu: %s", error.line, error.what);
    } else {
        CHECK_INT(bill_settle(&balances, &payments), 0);
        SC_VEC_FOREACH(const bill_payment_t, p, payments)
            sc_sb_append_printf(&sb, SC_VIEW_FMT ">" SC_VIEW_FMT " %s, ", SC_VIEW_ARG(p->from),
                                SC_VIEW_ARG(p->to), sc_money_text(p->amount, amount));
    }
    SC_String *s = sc_sb_finish(&sb);
    CHECK_TEXT(sc_view_of(s), expected);
    sc_string_free(s);
    SC_VEC_FREE(payments);
    bill_balances_free(&balances);
}

static void test_sharing(void) {
    check("", "");
    check("# nothing\n\n", "");
    check("Ana 10 for myself", "");
    check("Ana 5.00 coffee: Ben", "Ben>Ana 5.00 EUR, ");
    check("Ana 5.00 coffee: Ana, Ben\n", "Ben>Ana 2.50 EUR, ");
    check("Ana 10.00 tea: Ana, Ben\r\nBen 10.00 tea: Ana, Ben\r\n", "");
    /* Cleo comes later, but belongs to everybody */
    check("Ana 9 taxi\nAna 0.01: Ben\nAna 0.01: Cleo", "Ben>Ana 3.01 EUR, Cleo>Ana 3.01 EUR, ");
    /* two shares */
    check("Ana 9 cake: Ana, Ben, Ben", "Ben>Ana 6.00 EUR, ");
}

static void test_cents(void) {
    check("Ana 10.00 pizza: Ana, Ben, Cleo", "Ben>Ana 3.33 EUR, Cleo>Ana 3.33 EUR, ");
    check("Ana 0.01 mint: Ben, Cleo", "Ben>Ana 0.01 EUR, ");
}

static void test_mistakes(void) {
    check("Ana", "1: a name and an amount are expected, such as: Ana 12.50");
    check("\nAna ten: Ben", "2: a name and an amount are expected, such as: Ana 12.50");
    check("Ana -5: Ben", "1: a name and an amount are expected, such as: Ana 12.50");
    check("Ana 1.005: Ben", "1: a name and an amount are expected, such as: Ana 12.50");
    check("Ana 5: Ben,,Cleo", "1: a name is missing");
    check("Ana 5:", "1: a name is missing");
    check("Ana 90000000000000000: Ben\nAna 90000000000000000: Ben", "2: these amounts are too large");
}

/* For any costs: nothing gets lost, and after the payments nobody owes anything. */
static void test_random_costs(void) {
    static const char *const names[] = { "Ana", "Ben", "Cleo", "Dan", "Eva", "Finn" };
    for (int round = 0; round < 300; round++) {
        SC_WITH_STACK(8192) {
            bill_balances_t     balances;
            bill_payment_t     *payments = NULL;
            bill_error_t        error;
            sc_string_builder_t sb;
            bill_balances_init(&balances);
            sc_sb_init(&sb, 0);
            for (uint32_t i = test_random(8) + 1; i > 0; i--) {
                sc_sb_append_printf(&sb, "%s %u.%02u x", names[test_random(6)],
                                    (unsigned)test_random(200), (unsigned)test_random(99) + 1);
                for (uint32_t n = test_random(5), first = 1; n > 0; n--, first = 0)
                    sc_sb_append_printf(&sb, "%s%s", first ? ": " : ", ", names[test_random(6)]);
                sc_sb_append_char(&sb, '\n');
            }
            CHECK_INT(bill_read(&balances, sc_view_of(sc_sb_finish(&sb)), SC_EUR, &error), 0);
            CHECK_INT(bill_settle(&balances, &payments), 0);

            sc_money_t sum = sc_money_minor(0, SC_EUR);
            for (uint32_t i = 0; i < balances.count; i++) sum = sc_money_add(sum, balances.entries[i].value);
            CHECK_INT(sc_money_to_minor(sum), 0);
            CHECK(SC_VEC_LEN(payments) < balances.count);
            SC_VEC_FOREACH(const bill_payment_t, p, payments) {
                sc_money_t *from = bill_balances_get(&balances, p->from), *to = bill_balances_get(&balances, p->to);
                CHECK(sc_money_to_minor(p->amount) > 0);
                *from = sc_money_add(*from, p->amount);
                *to   = sc_money_sub(*to, p->amount);
            }
            for (uint32_t i = 0; i < balances.count; i++)
                CHECK_INT(sc_money_to_minor(balances.entries[i].value), 0);
        }
    }
}

static int read_and_settle(void) {
    bill_balances_t balances = { 0 };
    bill_payment_t *payments = NULL;
    bill_error_t    error;
    int rc = bill_read(&balances, SC_VIEW("Ana 60 dinner: Ana, Ben, Cleo, Dan, Eva, Finn, Ana, Ben, Cleo, Dan, "
                                          "Eva, Finn, Ana, Ben, Cleo, Dan, Eva, Finn\nBen 25 taxi"),
                       SC_EUR, &error);
    if (rc != 0) CHECK_TEXT(sc_view(error.what), "not enough memory");
    if (rc == 0) rc = bill_settle(&balances, &payments);
    if (rc == 0) CHECK_INT(SC_VEC_LEN(payments), 5);
    SC_VEC_FREE(payments);
    bill_balances_free(&balances);
    return rc;
}

int main(void) {
    RUN(test_sharing);
    RUN(test_cents);
    RUN(test_mistakes);
    RUN(test_random_costs);
    RUN_OUT_OF_MEMORY(read_and_settle);
    return TEST_RESULT();
}
