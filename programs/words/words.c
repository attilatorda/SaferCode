#include "words.h"

#include <stdlib.h>

#include "sc_arena.h"
#include "sc_utf8.h"
#include "sc_vec.h"

/* Nearly all characters after U+00BF are letters. These ranges are not. */
static int is_letter(uint32_t c) {
    static const struct { uint32_t from, to; } others[] = {
        { 0x00D7, 0x00D7 }, { 0x00F7, 0x00F7 }, { 0x2000, 0x2BFF }, { 0x3000, 0x3004 },
        { 0x3008, 0x3020 }, { 0xFF00, 0xFF0F }, { 0xFF1A, 0xFF20 }, { 0xFFFD, 0xFFFD },
        { 0x1F000, 0x1FAFF }
    };
    if (c < 0xC0) return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                         c == 0xAA || c == 0xB5 || c == 0xBA;
    for (size_t i = 0; i < SC_COUNT(others); i++)
        if (c >= others[i].from && c <= others[i].to) return 0;
    return 1;
}

/* ' - and the curved apostrophe belong to a word if there are letters on both sides. */
static int joins(uint32_t c) { return c == '\'' || c == '-' || c == 0x2019; }

static int next_is_letter(sc_view_t rest) {
    uint32_t c;
    return sc_utf8_next(&rest, &c) && is_letter(c);
}

/* Takes the next word off the front of *text. Returns 0 if there is none. */
static int next_word(sc_view_t *text, sc_view_t *word) {
    uint32_t    c;
    const char *start = NULL, *end = NULL;
    for (const char *at = text->data; sc_utf8_next(text, &c); at = text->data) {
        if (is_letter(c)) {
            if (!start) start = at;
            end = text->data;
        } else if (start && !(joins(c) && next_is_letter(*text))) {
            break;
        }
    }
    *word = sc_view_n(start, start ? (size_t)(end - start) : 0);
    return start != NULL;
}

int words_count(word_counts_t *counts, sc_view_t text) {
    sc_view_t word;
    int       rc = 0;
    while (rc == 0 && next_word(&text, &word)) {
        /* The word in lower case is only needed to look it up. It lives on the stack: no
         * malloc, unless the word is very long. The map makes its own copy of new words,
         * in the memory that the map uses. */
        SC_WITH_STACK(256) {
            SC_String *lower = sc_view_lower(word);
            size_t    *count = lower ? word_counts_add(counts, sc_view_of(lower)) : NULL;
            if (count) ++*count;
            else       rc = -1;
        }
    }
    return rc;
}

static int compare(const void *a, const void *b) {
    const word_t *x = a, *y = b;
    if (x->count != y->count) return x->count < y->count ? 1 : -1;
    return sc_view_compare(x->word, y->word);
}

int words_sorted(const word_counts_t *counts, word_t **list) {
    *list = NULL;
    for (uint32_t i = 0; i < counts->count; i++) {
        word_t w = { counts->entries[i].key, counts->entries[i].value };
        if (SC_VEC_PUSH(*list, w) != 0) { SC_VEC_FREE(*list); return -1; }
    }
    if (SC_VEC_LEN(*list) > 1) qsort(*list, SC_VEC_LEN(*list), sizeof **list, compare);
    return 0;
}
