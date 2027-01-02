#ifndef JSON_H
#define JSON_H

/* json.h: reads, writes and searches JSON (RFC 8259). */

#include "sc_map.h"
#include "sc_string_builder.h"
#include "sc_view.h"

typedef struct json_value json_value_t;
SC_STRMAP_DEFINE(json_object, json_value_t *);      /* keeps the order of the names */

typedef enum {
    JSON_NULL, JSON_FALSE, JSON_TRUE, JSON_NUMBER, JSON_TEXT, JSON_LIST, JSON_OBJECT
} json_type_t;

struct json_value {
    json_type_t type;
    union {
        sc_view_t     number;    /* as it was written: no digit gets lost */
        sc_view_t     text;      /* UTF-8, without quotes and escapes */
        json_value_t *list;      /* a vector */
        json_object_t object;
    } as;
};

typedef struct {
    const char *what;            /* NULL if everything went well */
    size_t      line, column;    /* from 1; the column counts characters */
} json_error_t;

/* The value is allocated in the current scope, and its numbers point into `text`. Open an
 * arena scope around it. Returns 0, or -1 and sets *error. */
int json_parse(json_value_t *value, sc_view_t text, json_error_t *error);

/* Adds the value to the text. Each level is indented by `indent` spaces; with 0 everything
 * is on one line. Problems show up when the string builder is finished. */
void json_write(sc_string_builder_t *sb, const json_value_t *value, int indent);

/* "people.0.name" is the name of the first person. NULL if there is no such value. */
const json_value_t *json_find(const json_value_t *value, sc_view_t path);

#endif
