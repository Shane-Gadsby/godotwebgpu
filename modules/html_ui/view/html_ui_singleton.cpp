/**************************************************************************/
/*  html_ui_singleton.cpp                                                 */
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

#include "html_ui_singleton.h"

#include "html_input_glyphs.h"
#include "html_view.h"

#include "core/object/class_db.h"

namespace HtmlUIBind {

static_assert((int)HtmlUI::INPUT_DEVICE_TOUCH == (int)HtmlInputDevice::DEVICE_TOUCH);
static_assert((int)HtmlUI::GAMEPAD_FAMILY_SWITCH == (int)HtmlInputDevice::FAMILY_SWITCH);

static void _input_device_changed() {
	if (HtmlUI::get_singleton()) {
		HtmlUI::get_singleton()->emit_signal(SNAME("input_device_changed"), (int)HtmlInputDevice::get_device(), (int)HtmlInputDevice::get_family());
	}
}

HtmlUI::HtmlUI() {
	singleton = this;
	HtmlInputDevice::set_changed_callback(&_input_device_changed);
}

HtmlUI::~HtmlUI() {
	HtmlInputDevice::set_changed_callback(nullptr);
	singleton = nullptr;
}

void HtmlUI::set_fallback_fonts(const TypedArray<Font> &p_fonts, const String &p_language) {
	HtmlView::set_fallback_fonts(p_fonts, p_language);
}

void HtmlUI::clear_fallback_fonts() {
	HtmlView::clear_fallback_fonts();
}

void HtmlUI::set_emoji_font(const Ref<Font> &p_font) {
	HtmlView::set_emoji_font(p_font);
}

void HtmlUI::set_system_fonts_enabled(bool p_enabled) {
	HtmlView::set_system_fonts_enabled(p_enabled);
}

bool HtmlUI::is_system_fonts_enabled() const {
	return HtmlView::is_system_fonts_enabled();
}

void HtmlUI::set_hyphenation_dictionary(const String &p_language, const String &p_patterns) {
	HtmlView::set_hyphenation_dictionary(p_language, p_patterns);
}

void HtmlUI::clear_hyphenation_dictionaries() {
	HtmlView::clear_hyphenation_dictionaries();
}

String HtmlUI::format_number(double p_value, int p_decimals, const String &p_locale) const {
	return HtmlView::format_number(p_value, p_decimals, p_locale);
}

String HtmlUI::format_percent(double p_fraction, int p_decimals, const String &p_locale) const {
	return HtmlView::format_percent(p_fraction, p_decimals, p_locale);
}

String HtmlUI::format_date(double p_unix_time, const String &p_style, const String &p_locale) const {
	return HtmlView::format_date(p_unix_time, p_style, p_locale);
}

String HtmlUI::format_currency(double p_value, const String &p_currency, const String &p_style, const String &p_locale) const {
	return HtmlView::format_currency(p_value, p_currency, p_style, p_locale);
}

String HtmlUI::format_relative_time(double p_value, const String &p_unit, const String &p_style, const String &p_numeric, const String &p_locale) const {
	return HtmlView::format_relative_time(p_value, p_unit, p_style, p_numeric, p_locale);
}

void HtmlUI::ensure_input_actions() {
	HtmlView::ensure_input_actions();
}

HtmlUI::InputDevice HtmlUI::get_input_device() const {
	return (InputDevice)HtmlInputDevice::get_device();
}

HtmlUI::GamepadFamily HtmlUI::get_gamepad_family() const {
	return (GamepadFamily)HtmlInputDevice::get_family();
}

void HtmlUI::set_input_device(InputDevice p_device, GamepadFamily p_family) {
	ERR_FAIL_INDEX((int)p_device, INPUT_DEVICE_TOUCH + 1);
	ERR_FAIL_INDEX((int)p_family, GAMEPAD_FAMILY_SWITCH + 1);
	HtmlInputDevice::set_device((HtmlInputDevice::Device)p_device, (HtmlInputDevice::Family)p_family);
}

void HtmlUI::set_input_device_locked(bool p_locked) {
	HtmlInputDevice::set_locked(p_locked);
}

bool HtmlUI::is_input_device_locked() const {
	return HtmlInputDevice::is_locked();
}

void HtmlUI::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_fallback_fonts", "fonts", "language"), &HtmlUI::set_fallback_fonts, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("clear_fallback_fonts"), &HtmlUI::clear_fallback_fonts);
	ClassDB::bind_method(D_METHOD("set_emoji_font", "font"), &HtmlUI::set_emoji_font);
	ClassDB::bind_method(D_METHOD("set_system_fonts_enabled", "enabled"), &HtmlUI::set_system_fonts_enabled);
	ClassDB::bind_method(D_METHOD("is_system_fonts_enabled"), &HtmlUI::is_system_fonts_enabled);
	ClassDB::bind_method(D_METHOD("set_hyphenation_dictionary", "language", "patterns"), &HtmlUI::set_hyphenation_dictionary);
	ClassDB::bind_method(D_METHOD("clear_hyphenation_dictionaries"), &HtmlUI::clear_hyphenation_dictionaries);
	ClassDB::bind_method(D_METHOD("format_number", "value", "decimals", "locale"), &HtmlUI::format_number, DEFVAL(-1), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("format_percent", "fraction", "decimals", "locale"), &HtmlUI::format_percent, DEFVAL(0), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("format_date", "unix_time", "style", "locale"), &HtmlUI::format_date, DEFVAL("medium"), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("format_currency", "value", "currency", "style", "locale"), &HtmlUI::format_currency, DEFVAL("symbol"), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("format_relative_time", "value", "unit", "style", "numeric", "locale"), &HtmlUI::format_relative_time, DEFVAL("long"), DEFVAL("always"), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("ensure_input_actions"), &HtmlUI::ensure_input_actions);
	ClassDB::bind_method(D_METHOD("get_input_device"), &HtmlUI::get_input_device);
	ClassDB::bind_method(D_METHOD("get_gamepad_family"), &HtmlUI::get_gamepad_family);
	ClassDB::bind_method(D_METHOD("set_input_device", "device", "gamepad_family"), &HtmlUI::set_input_device, DEFVAL(GAMEPAD_FAMILY_GENERIC));
	ClassDB::bind_method(D_METHOD("set_input_device_locked", "locked"), &HtmlUI::set_input_device_locked);
	ClassDB::bind_method(D_METHOD("is_input_device_locked"), &HtmlUI::is_input_device_locked);

	ADD_SIGNAL(MethodInfo("input_device_changed", PropertyInfo(Variant::INT, "device", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "HtmlUI.InputDevice"), PropertyInfo(Variant::INT, "gamepad_family", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "HtmlUI.GamepadFamily")));

	BIND_ENUM_CONSTANT(INPUT_DEVICE_KEYBOARD);
	BIND_ENUM_CONSTANT(INPUT_DEVICE_GAMEPAD);
	BIND_ENUM_CONSTANT(INPUT_DEVICE_TOUCH);
	BIND_ENUM_CONSTANT(GAMEPAD_FAMILY_GENERIC);
	BIND_ENUM_CONSTANT(GAMEPAD_FAMILY_XBOX);
	BIND_ENUM_CONSTANT(GAMEPAD_FAMILY_PLAYSTATION);
	BIND_ENUM_CONSTANT(GAMEPAD_FAMILY_SWITCH);
}

} // namespace HtmlUIBind
