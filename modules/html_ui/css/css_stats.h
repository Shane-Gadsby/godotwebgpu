/**************************************************************************/
/*  css_stats.h                                                           */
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

#include "core/typedefs.h"

#include <atomic>

// Counters for the work a style write from script does (task 690): tests read them before and after a run of writes and assert the
// counts, never the time. They are relaxed atomics, a few nanoseconds each and bumped once per call, not per token.

namespace HtmlUI {

struct CssWorkCounters {
	std::atomic<uint64_t> tokenize_runs{ 0 }; // the CSS tokenizer ran over a text (a style value, a style attribute, a sheet)
	std::atomic<uint64_t> tokens_made{ 0 }; // tokens the tokenizer appended
	std::atomic<uint64_t> number_parses{ 0 }; // numbers the tokenizer read out of text
	std::atomic<uint64_t> validity_checks{ 0 }; // a value checked by applying it to a scratch style (css_declaration_is_valid())
	std::atomic<uint64_t> value_texts{ 0 }; // a script's number, colour or pair made into CSS text (html_css_value_text())
	std::atomic<uint64_t> declaration_texts{ 0 }; // a whole list of declarations written out as the text of a style attribute
	std::atomic<uint64_t> style_attribute_sets{ 0 }; // the `style` attribute stored through Dom::set_attribute() (a string copy and a log entry)
};

extern CssWorkCounters g_css_work;

struct CssWorkSnapshot {
	uint64_t tokenize_runs = 0;
	uint64_t tokens_made = 0;
	uint64_t number_parses = 0;
	uint64_t validity_checks = 0;
	uint64_t value_texts = 0;
	uint64_t declaration_texts = 0;
	uint64_t style_attribute_sets = 0;
};

inline CssWorkSnapshot css_work_snapshot() {
	CssWorkSnapshot s;
	s.tokenize_runs = g_css_work.tokenize_runs.load(std::memory_order_relaxed);
	s.tokens_made = g_css_work.tokens_made.load(std::memory_order_relaxed);
	s.number_parses = g_css_work.number_parses.load(std::memory_order_relaxed);
	s.validity_checks = g_css_work.validity_checks.load(std::memory_order_relaxed);
	s.value_texts = g_css_work.value_texts.load(std::memory_order_relaxed);
	s.declaration_texts = g_css_work.declaration_texts.load(std::memory_order_relaxed);
	s.style_attribute_sets = g_css_work.style_attribute_sets.load(std::memory_order_relaxed);
	return s;
}

inline void css_work_add(std::atomic<uint64_t> &r_counter, uint64_t p_count = 1) {
	r_counter.fetch_add(p_count, std::memory_order_relaxed);
}

} // namespace HtmlUI
