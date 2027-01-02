#ifndef WORDS_H
#define WORDS_H

/* words.h: how often each word is in a text. */

#include "sc_map.h"
#include "sc_view.h"

SC_STRMAP_DEFINE(word_counts, size_t);

/* Adds the words of a UTF-8 text. "The" and "the" are the same word; "don't" and
 * "well-known" are one word each. 0, or -1 if memory runs out. */
int words_count(word_counts_t *counts, sc_view_t text);

typedef struct { sc_view_t word; size_t count; } word_t;

/* All words, the most frequent ones first, and in alphabetical order if they are equally
 * frequent. *list is a new vector that points into the map. 0, or -1. */
int words_sorted(const word_counts_t *counts, word_t **list);

#endif
