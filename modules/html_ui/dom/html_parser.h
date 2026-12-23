/**************************************************************************/
/*  html_parser.h                                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "html_dom.h"

#include "core/error/error_list.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

// HTML parsing into the Dom, by lexbor's tree builder (WHATWG HTML parsing: implied <html>/<head>/<body>, misnested
// formatting elements, table foster parenting, raw text elements).
//
// Source spans are code point offsets into the String that was parsed (see SourceSpan), kept beside the nodes and read through
// Dom::get_span() and the others beside it. For an element, the start tag span is the start tag `<div class="a">`, and the span
// runs from there through its end tag (or, without one, to the end of its last descendant); an attribute's span is `name="value"`
// and its value span the value between its quotes; a text node's span is its source text (character references not decoded); a
// comment's the whole `<!-- ... -->`. Nodes the parser implied (<html>, <head>, <body>, <tbody>, the clones of the adoption agency)
// have invalid spans.
//
// `<template>` contents become ordinary children of the template element, which has no layout box.

namespace HtmlUI {

// Replaces the whole contents of r_dom with the parsed document. r_errors, when given, receives the parser's own error
// reports as "line:col: message".
Error html_parse_document(const String &p_source, Dom &r_dom, Vector<String> *r_errors = nullptr);

// Parses p_source as the inner HTML of p_context_element (an element of r_dom whose tag selects the parsing rules, e.g.
// a <table> or <select>). The new nodes are created in r_dom, detached, and listed in r_new_children in order; spans are
// relative to p_source.
Error html_parse_fragment(const String &p_source, Dom &r_dom, NodeId p_context_element, Vector<NodeId> &r_new_children);

} // namespace HtmlUI
