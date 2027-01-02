#ifndef MAIL_H
#define MAIL_H

/* mail.h: takes an e-mail apart (RFC 5322 and MIME). */

#include "sc_optional.h"
#include "sc_view.h"

typedef struct { sc_view_t name, value; } mail_header_t;       /* on one line, decoded */
typedef struct { sc_view_t name, address; } mail_person_t;

typedef struct {
    sc_view_t type;             /* "text/plain", in lower case */
    sc_view_t file_name;        /* empty unless it is an attachment */
    sc_view_t content;          /* decoded; text is UTF-8 */
} mail_part_t;

typedef struct {                /* all pointers are vectors: see SC_VEC_LEN */
    mail_header_t *headers;
    mail_person_t *from, *to, *cc;
    mail_part_t   *parts;
    sc_view_t      subject, date;
} mail_t;

enum { MAIL_OK = 0, MAIL_NO_MEMORY = -1, MAIL_NOT_A_MAIL = -2 };

/* Everything in *mail is allocated in the current scope, and some of it points into
 * `text`. Open an arena scope around it, and destroy the arena when you are done. */
int mail_parse(mail_t *mail, sc_view_t text);

SC_OPTIONAL_DEFINE_AS(mail_text, sc_view_t);

/* The first header with this name, in any case. */
SC_OPTIONAL(mail_text) mail_header(const mail_t *mail, sc_view_t name);

#endif
