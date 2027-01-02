#ifndef BILL_H
#define BILL_H

/* bill.h: who owes whom after a holiday.
 *
 *   # who paid, how much, what for, and for whom
 *   Ana 60.00 dinner: Ana, Ben, Cleo
 *   Ben 24.90 taxi
 *
 * Without names after a colon, it was for everybody in the file. Somebody who is there
 * twice pays two shares.
 */

#include "sc_map.h"
#include "sc_money.h"
#include "sc_view.h"

/* What each person gets back. Less than nothing: what the person has to pay. */
SC_STRMAP_DEFINE(bill_balances, sc_money_t);

typedef struct { const char *what; size_t line; } bill_error_t;

/* 0, or -1 and sets *error. The balances have to be freed in both cases. */
int bill_read(bill_balances_t *balances, sc_view_t text, sc_currency_t currency, bill_error_t *error);

typedef struct { sc_view_t from, to; sc_money_t amount; } bill_payment_t;

/* The payments after which nobody owes anything: fewer than there are people. *payments is
 * a new vector that points to the names in the map. 0, or -1 if memory runs out. */
int bill_settle(const bill_balances_t *balances, bill_payment_t **payments);

#endif
