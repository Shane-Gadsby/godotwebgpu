/**************************************************************************/
/*  html_text_effect.cpp                                                  */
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

#include "html_text_effect.h"

#include "core/object/class_db.h"

void HtmlGlyphFx::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_index"), &HtmlGlyphFx::get_index);
	ClassDB::bind_method(D_METHOD("get_count"), &HtmlGlyphFx::get_count);
	ClassDB::bind_method(D_METHOD("get_word_index"), &HtmlGlyphFx::get_word_index);
	ClassDB::bind_method(D_METHOD("get_word_count"), &HtmlGlyphFx::get_word_count);
	ClassDB::bind_method(D_METHOD("get_elapsed"), &HtmlGlyphFx::get_elapsed_msec);
	ClassDB::bind_method(D_METHOD("get_age"), &HtmlGlyphFx::get_age_msec);
	ClassDB::bind_method(D_METHOD("is_reduced_motion"), &HtmlGlyphFx::is_reduced_motion);
	ClassDB::bind_method(D_METHOD("get_args"), &HtmlGlyphFx::get_args);
	ClassDB::bind_method(D_METHOD("set_offset", "offset"), &HtmlGlyphFx::set_offset);
	ClassDB::bind_method(D_METHOD("get_offset"), &HtmlGlyphFx::get_offset);
	ClassDB::bind_method(D_METHOD("set_rotation", "rotation"), &HtmlGlyphFx::set_rotation);
	ClassDB::bind_method(D_METHOD("get_rotation"), &HtmlGlyphFx::get_rotation);
	ClassDB::bind_method(D_METHOD("set_scale", "scale"), &HtmlGlyphFx::set_scale);
	ClassDB::bind_method(D_METHOD("get_scale"), &HtmlGlyphFx::get_scale);
	ClassDB::bind_method(D_METHOD("set_color", "color"), &HtmlGlyphFx::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &HtmlGlyphFx::get_color);
	ClassDB::bind_method(D_METHOD("set_visible", "visible"), &HtmlGlyphFx::set_visible);
	ClassDB::bind_method(D_METHOD("is_visible"), &HtmlGlyphFx::is_visible);
	ClassDB::bind_method(D_METHOD("set_replace_color", "replace"), &HtmlGlyphFx::set_replace_color);
	ClassDB::bind_method(D_METHOD("is_replace_color"), &HtmlGlyphFx::is_replace_color);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "index"), "", "get_index");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "count"), "", "get_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "word_index"), "", "get_word_index");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "word_count"), "", "get_word_count");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "elapsed"), "", "get_elapsed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "age"), "", "get_age");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "reduced_motion"), "", "is_reduced_motion");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "args"), "", "get_args");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "offset"), "set_offset", "get_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rotation"), "set_rotation", "get_rotation");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "scale"), "set_scale", "get_scale");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "visible"), "set_visible", "is_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "replace_color"), "set_replace_color", "is_replace_color");
}

void HtmlTextEffect::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_motion", "motion"), &HtmlTextEffect::set_motion);
	ClassDB::bind_method(D_METHOD("is_motion"), &HtmlTextEffect::is_motion);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "motion"), "set_motion", "is_motion");
	GDVIRTUAL_BIND(_process_glyph, "fx");
}

bool HtmlTextEffect::process_glyph(const Ref<HtmlGlyphFx> &p_fx) {
	bool ret = true;
	GDVIRTUAL_CALL(_process_glyph, p_fx, ret);
	return ret;
}
