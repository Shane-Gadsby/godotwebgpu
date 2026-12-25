/**************************************************************************/
/*  html_ui_singleton.h                                                   */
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

#include "core/object/object.h"
#include "core/variant/typed_array.h"
#include "scene/resources/font.h"

// The `HtmlUI` engine singleton: what is process-wide (the formatters, fallback and system fonts, hyphenation, the input device).
// The class is inside a namespace of its own so that its name does not hide the HtmlUI namespace.
namespace HtmlUIBind {

class HtmlUI : public Object {
	GDCLASS(HtmlUI, Object);

	static inline HtmlUI *singleton = nullptr;

protected:
	static void _bind_methods();

public:
	enum InputDevice {
		INPUT_DEVICE_KEYBOARD, // keyboard and mouse
		INPUT_DEVICE_GAMEPAD,
		INPUT_DEVICE_TOUCH,
	};
	enum GamepadFamily {
		GAMEPAD_FAMILY_GENERIC,
		GAMEPAD_FAMILY_XBOX,
		GAMEPAD_FAMILY_PLAYSTATION,
		GAMEPAD_FAMILY_SWITCH,
	};

	static HtmlUI *get_singleton() { return singleton; }

	void set_fallback_fonts(const TypedArray<Font> &p_fonts, const String &p_language = String());
	void clear_fallback_fonts();
	void set_emoji_font(const Ref<Font> &p_font);
	void set_system_fonts_enabled(bool p_enabled);
	bool is_system_fonts_enabled() const;
	void set_hyphenation_dictionary(const String &p_language, const String &p_patterns);
	void clear_hyphenation_dictionaries();
	String format_number(double p_value, int p_decimals, const String &p_locale) const;
	String format_percent(double p_fraction, int p_decimals, const String &p_locale) const;
	String format_date(double p_unix_time, const String &p_style, const String &p_locale) const;
	String format_currency(double p_value, const String &p_currency, const String &p_style, const String &p_locale) const;
	String format_relative_time(double p_value, const String &p_unit, const String &p_style, const String &p_numeric, const String &p_locale) const;
	void ensure_input_actions();
	InputDevice get_input_device() const;
	GamepadFamily get_gamepad_family() const;
	void set_input_device(InputDevice p_device, GamepadFamily p_family);
	void set_input_device_locked(bool p_locked);
	bool is_input_device_locked() const;

	HtmlUI();
	~HtmlUI();
};

} // namespace HtmlUIBind

VARIANT_ENUM_CAST(HtmlUIBind::HtmlUI::InputDevice);
VARIANT_ENUM_CAST(HtmlUIBind::HtmlUI::GamepadFamily);
