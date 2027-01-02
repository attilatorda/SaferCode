#include <stdio.h>

#include "bill.h"

#include "sc_memfile.h"
#include "sc_raii.h"
#include "sc_vec.h"

int main(int argc, char **argv) {
    sc_memfile_t    file     = { 0 };
    bill_balances_t balances = { 0 };
    bill_payment_t *payments = NULL;
    bill_error_t    error;
    char            amount[SC_MONEY_TEXT];
    int             status = 1;

    if (argc != 2) {
        fprintf(stderr, "bill FILE    share the costs in a file, and say who pays whom\n");
        return 2;
    }
    SC_SCOPE {
        if (sc_memfile_map(&file, argv[1]) != SC_MEMFILE_OPEN_OK) {
            fprintf(stderr, "bill: cannot read %s\n", argv[1]);
            SC_LEAVE;
        }
        sc_view_t text = sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file));
        if (bill_read(&balances, text, SC_EUR, &error) != 0) {
            fprintf(stderr, "%s:%zu: %s\n", argv[1], error.line, error.what);
            SC_LEAVE;
        }
        if (bill_settle(&balances, &payments) != 0) {
            fprintf(stderr, "bill: not enough memory\n");
            SC_LEAVE;
        }
        for (uint32_t i = 0; i < balances.count; i++)
            printf("%-10s %12s\n", balances.entries[i].key.data, sc_money_text(balances.entries[i].value, amount));
        printf("\n");
        SC_VEC_FOREACH(const bill_payment_t, p, payments)
            printf(SC_VIEW_FMT " pays " SC_VIEW_FMT " %s\n", SC_VIEW_ARG(p->from), SC_VIEW_ARG(p->to),
                   sc_money_text(p->amount, amount));
        status = 0;
    } SC_FINALLY {
        SC_VEC_FREE(payments);
        bill_balances_free(&balances);
        (void)sc_memfile_close(&file);
    }
    return status;
}
