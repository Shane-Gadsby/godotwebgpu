/**************************************************************************/
/*  selector_parser.h                                                     */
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

#include "css_types.h"

// Internal to the css/ files: the selector parser's entry point for a token range, which the stylesheet parser needs for
// nested rules (CSS Nesting 1).
namespace HtmlUI {

// The limit (html_ui/limits/max_selector_complexity) the last css_parse_selector_list_range() call failed on because a selector had more
// parts than it allows, 0 when it parsed or failed for another reason: the message is not the one for a typo.
int32_t css_selector_complexity_failure();

// Parses tokens [p_begin, p_end) of p_tokens as a selector list.
// p_parent == nullptr: a top-level selector list, where '&' means :scope.
// p_parent != nullptr: the selector list is inside a style rule whose own (already resolved) selectors are *p_parent;
// '&' becomes :is(*p_parent), and a selector without '&' is relative to it, as if it began with "& " (or "&" plus its
// leading combinator). Returns false, leaving r_list unspecified, when any selector is invalid.
bool css_parse_selector_list_range(const CssTokenList &p_tokens, int p_begin, int p_end, SelectorList &r_list, const SelectorList *p_parent);

// The selector for a bare '&' under p_parent, i.e. :is(*p_parent): what declarations written directly inside an
// @media (etc.) block nested in a style rule apply to.
void css_make_nesting_selector(const SelectorList &p_parent, SelectorList &r_list);

// A new owner for a SelectorList that a SimpleSelector's `argument` can point to (the parser makes these as it goes): the list is
// r_list, which the caller fills in. Used by the user-agent snapshot (style/ua_snapshot.cpp), which builds selectors without parsing.
Ref<RefCounted> css_new_selector_list_holder(SelectorList *&r_list);

} // namespace HtmlUI
