#ifndef MARKDOWN_H
#define MARKDOWN_H

/* markdown.h: turns a text with simple marks into HTML.
 *
 *   # Heading          up to ######
 *   - item             also * item, and 1. item for a list with numbers
 *   > quote
 *   ---                a line
 *   ``` code ```       on lines of their own
 *   **bold**, *italic*, `code`, [text](https://example.org), \* for a star
 */

#include "sc_string_builder.h"
#include "sc_view.h"

/* Adds the HTML to *sb. Problems show up when the string builder is finished. The text may
 * come from strangers: HTML in it is shown as text, and links can only lead to web pages,
 * to e-mail addresses and to places on the same site. */
void markdown_to_html(sc_string_builder_t *sb, sc_view_t text);

#endif
