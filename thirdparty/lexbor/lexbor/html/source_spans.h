/*
 * Godot: hook between the tree builder and a client that wants source
 * positions. The client points lxb_dom_document_t.user at one of these before
 * feeding the tokenizer and updates it for every token (see
 * modules/html_ui/dom/html_parser.cpp). Without it the tree builder records
 * nothing (positions stay NULL).
 */

#ifndef LEXBOR_HTML_SOURCE_SPANS_H
#define LEXBOR_HTML_SOURCE_SPANS_H

#include "lexbor/core/base.h"

typedef struct {
    /* Source range of the text being inserted right now. */
    const lxb_char_t *text_begin;
    const lxb_char_t *text_end;
}
lxb_html_source_spans_t;

#endif /* LEXBOR_HTML_SOURCE_SPANS_H */
