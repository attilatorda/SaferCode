# bill: who owes whom after a holiday

```console
$ cat sample/holiday.txt
# who paid, how much, what for, and for whom (everybody, if there are no names)
Ana  240.00 three nights in a hostel
Ben   64.50 dinner: Ana, Ben, Cleo
Cleo  10.00 taxi: Ana, Cleo, Dan
Dan   18.20 ice cream and coffee
Ana   35.00 museum: Ana, Dan
$ bill sample/holiday.txt
Ana          168.11 EUR
Ben          -21.55 EUR
Cleo         -79.38 EUR
Dan          -67.18 EUR

Cleo pays Ana 79.38 EUR
Dan pays Ana 67.18 EUR
Ben pays Ana 21.55 EUR
```

There are no names after the hostel and the ice cream, so these were for everybody.

## How it works

[`bill.c`](bill.c) shares each amount and keeps a balance for each person. Then the one who has to
pay most pays to the one who gets most, until nobody owes anything.

10.00 for three people is 3.33 each, and one cent is left. `sc_money_split()` gives it to
somebody, so the parts always add up to the whole.

| Feature | What it does here |
|---|---|
| [money](../../docs/wiki/Money-And-Units.md) | Whole cents, no rounding errors. An amount that is too large becomes invalid instead of wrong, and one check at the end is enough. |
| [hash map](../../docs/wiki/Containers.md) | The balance of each person. |
| [stack scope](../../docs/wiki/Context-Aware-Allocation.md) | The lists of names are only needed while a line is read. They cause no `malloc`. |
| [string views](../../docs/wiki/Strings.md) | Names and amounts are parts of the text. |

## The tests

[`test.c`](test.c) also makes 300 random holidays. For each, the balances must add up to zero,
and after the payments nobody may owe a cent.
