/**************************************************************************/
/*  css_style_sheet.cpp                                                   */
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

#include "css_style_sheet.h"

#include "../style/style_engine.h"

#include "core/object/class_db.h"
#include "core/templates/safe_refcount.h"

static SafeNumeric<uint64_t> sheet_revision_counter;

CssStyleSheet::~CssStyleSheet() {
	HtmlUI::StyleEngine::forget_sheet_expansions(&data);
}

static SafeNumeric<uint64_t> sheet_parse_counter;

uint64_t CssStyleSheet::get_parse_count_for_test() {
	return sheet_parse_counter.get();
}

void CssStyleSheet::_parse() const {
	sheet_parse_counter.increment();
	// The rules of a parsed sheet that is parsed again stay for one generation: the views that use it compare them with the new ones.
	Ref<HtmlUI::CssPreviousSheet> previous;
	if (data_valid && keep_previous) {
		previous.instantiate();
		*previous->data = data; // (the vectors are shared, not copied)
		previous->data->previous.unref();
	}
	data = HtmlUI::CssStyleSheetData();
	data.previous = previous;
	data.revision = sheet_revision_counter.increment();
	data.source = source;
	HtmlUI::css_parse_stylesheet(source, data, has_limits ? &limits : nullptr);
	data.source_path = get_path();
	data_valid = true;
}

void CssStyleSheet::set_limits(const HtmlUI::Limits &p_limits) {
	has_limits = true;
	limits = p_limits;
	data_valid = false;
}

void CssStyleSheet::set_source(const String &p_source) {
	if (source == p_source && data_valid) {
		return;
	}
	source = p_source;
	_parse();
	emit_changed();
}

const HtmlUI::CssStyleSheetData &CssStyleSheet::get_data() const {
	if (!data_valid) {
		_parse();
	}
	if (data.source_path != get_path()) {
		data.source_path = get_path();
	}
	return data;
}

PackedStringArray CssStyleSheet::get_errors() const {
	PackedStringArray errors;
	for (const String &e : get_data().errors) {
		errors.push_back(e);
	}
	return errors;
}

void CssStyleSheet::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "source"), &CssStyleSheet::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &CssStyleSheet::get_source);
	ClassDB::bind_method(D_METHOD("get_errors"), &CssStyleSheet::get_errors);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source", PROPERTY_HINT_MULTILINE_TEXT), "set_source", "get_source");
}
