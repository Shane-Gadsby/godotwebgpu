/**************************************************************************/
/*  html_binding.h                                                        */
/*  html_locale_format.cpp                                                 */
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


#include "html_locale_format.h"

#include "core/os/time.h"
#include "core/string/translation_server.h"
#include "servers/text/text_server.h"

namespace HtmlUI {
namespace LocaleFormat {

namespace {

String _locale_of(const String &p_locale) {
	String l = p_locale.is_empty() && TranslationServer::get_singleton() ? TranslationServer::get_singleton()->get_locale() : p_locale;
	const int dot = l.find_char('.');
	if (dot >= 0) {
		l = l.substr(0, dot);
	}
	return l.to_lower().replace("-", "_");
}

String _language_of(const String &p_locale) {
	const String l = _locale_of(p_locale);
	const int us = l.find_char('_');
	return us < 0 ? l : l.substr(0, us);
}

bool _in(const String &p_lang, const char *p_list) {
	return (String(" ") + p_list + " ").find(" " + p_lang + " ") >= 0;
}

struct Separators {
	String group = ",";
	String decimal = ".";
	bool indian = false; // 12,34,567
	String percent_gap; // between the number and the sign
};

Separators _separators(const String &p_locale) {
	const String lang = _language_of(p_locale);
	const String l = _locale_of(p_locale);
	Separators s;
	if (_in(lang, "de es it pt nl id tr da el vi ro hr sl")) {
		s.group = ".";
		s.decimal = ",";
		if (_in(lang, "de da el")) {
			s.percent_gap = String::chr(0xA0);
		}
		if (lang == "pt" && l == "pt_pt") {
			s.group = String::chr(0xA0);
		}
	} else if (lang == "fr") {
		s.group = String::chr(0x202F);
		s.decimal = ",";
		s.percent_gap = String::chr(0x202F);
	} else if (_in(lang, "ru uk pl cs sk sv nb no fi bg hu lt lv et be kk")) {
		s.group = String::chr(0xA0);
		s.decimal = ",";
		if (_in(lang, "ru uk cs sk sv nb no fi bg")) {
			s.percent_gap = String::chr(0xA0);
		}
	} else if (_in(lang, "ar fa ur ps")) {
		s.group = String::chr(0x66C);
		s.decimal = String::chr(0x66B);
	} else if (lang == "hi" || lang == "bn" || l == "en_in") {
		s.indian = true;
	}
	return s;
}

} // namespace

String format_number(double p_value, int p_decimals, const String &p_locale) {
	const Separators sep = _separators(p_locale);
	String lang = _language_of(p_locale);
	if (Math::is_nan(p_value)) {
		return "NaN";
	}
	if (Math::is_inf(p_value)) {
		return p_value < 0 ? String::chr(0x2212) + String::chr(0x221E) : String::chr(0x221E);
	}
	const bool negative = p_value < 0.0;
	String digits = p_decimals >= 0 ? String::num(Math::abs(p_value), p_decimals) : String::num(Math::abs(p_value), 6);
	if (p_decimals < 0 && digits.find_char('.') >= 0) {
		digits = digits.rstrip("0").rstrip(".");
	}
	String whole = digits, frac;
	const int dot = digits.find_char('.');
	if (dot >= 0) {
		whole = digits.substr(0, dot);
		frac = digits.substr(dot + 1);
	}
	String grouped;
	const int n = whole.length();
	for (int i = 0; i < n; i++) {
		grouped += String::chr(whole[i]);
		const int left = n - 1 - i; // digits still to come
		if (left > 0) {
			const bool boundary = sep.indian ? (left == 3 || (left > 3 && (left - 3) % 2 == 0)) : left % 3 == 0;
			if (boundary) {
				grouped += sep.group;
			}
		}
	}
	String out = grouped;
	if (!frac.is_empty()) {
		out += sep.decimal + frac;
	}
	// The language's own digits (Arabic-Indic, Persian ...) where it has them.
	if (TS.is_valid() && !lang.is_empty()) {
		String native = TS->format_number(out.replace(sep.group, "\x01").replace(sep.decimal, "\x02"), lang);
		out = native.replace("\x01", sep.group).replace("\x02", sep.decimal);
	}
	if (negative) {
		out = String::chr(0x2212) + out; // the Unicode minus sign, as CLDR writes it for every locale but a few
		if (_in(lang, "en ja zh ko th he hi")) {
			out = "-" + out.substr(1);
		}
	}
	return out;
}

String format_percent(double p_fraction, int p_decimals, const String &p_locale) {
	const Separators sep = _separators(p_locale);
	String sign = "%";
	const String lang = _language_of(p_locale);
	if (TS.is_valid() && !lang.is_empty()) {
		sign = TS->percent_sign(lang);
		if (sign.is_empty()) {
			sign = "%";
		}
	}
	return format_number(p_fraction * 100.0, p_decimals, p_locale) + sep.percent_gap + sign;
}

namespace {

String _pad2(int p_v) {
	return p_v < 10 ? "0" + itos(p_v) : itos(p_v);
}

String _translated(const String &p_english, const char *p_context) {
	if (!TranslationServer::get_singleton()) {
		return p_english;
	}
	return String(TranslationServer::get_singleton()->translate(StringName(p_english), StringName(p_context)));
}

} // namespace

String format_date(double p_unix_time, const String &p_style, const String &p_locale, bool p_local_time) {
	static const char *months[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
	static const char *months_short[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	int64_t t = (int64_t)Math::floor(p_unix_time);
	if (p_local_time) {
		const Dictionary tz = Time::get_singleton()->get_time_zone_from_system();
		t += (int64_t)(int)tz["bias"] * 60;
	}
	const Dictionary dt = Time::get_singleton()->get_datetime_dict_from_unix_time(t);
	const int year = dt["year"], month = dt["month"], day = dt["day"], hour = dt["hour"], minute = dt["minute"];
	const String l = _locale_of(p_locale);
	const String lang = _language_of(p_locale);
	const bool ymd = _in(lang, "ja zh ko hu lt sv");
	const bool mdy = l == "en" || l == "en_us" || l == "en_ph" || lang == "fil";
	const bool twelve = (lang == "en" && l != "en_gb" && l != "en_ie") || _in(lang, "hi ar ko") ;
	const bool no_pad = _in(lang, "de es fi cs nb no da") || mdy;
	String sep_short = "/";
	if (_in(lang, "de ru pl cs sk fi nb no da tr uk bg ro hr sl et lv")) {
		sep_short = ".";
	} else if (lang == "nl") {
		sep_short = "-";
	} else if (lang == "sv") {
		sep_short = "-";
	}
	const String d = no_pad && !ymd ? itos(day) : _pad2(day);
	const String m = no_pad && !ymd ? itos(month) : _pad2(month);
	auto numeric = [&]() {
		if (ymd) {
			return itos(year) + sep_short + m + sep_short + d;
		}
		if (mdy) {
			return m + sep_short + d + sep_short + itos(year);
		}
		return d + sep_short + m + sep_short + itos(year);
	};
	auto named = [&](bool p_long) {
		const String name = _translated(p_long ? months[month - 1] : months_short[month - 1], "month");
		if (ymd) {
			return itos(year) + " " + name + " " + itos(day);
		}
		if (mdy) {
			return name + " " + itos(day) + ", " + itos(year);
		}
		return itos(day) + " " + name + " " + itos(year);
	};
	auto time = [&]() {
		if (twelve) {
			const int h12 = hour % 12 == 0 ? 12 : hour % 12;
			return itos(h12) + ":" + _pad2(minute) + " " + _translated(hour < 12 ? "AM" : "PM", "time");
		}
		return _pad2(hour) + ":" + _pad2(minute);
	};
	String out;
	if (p_style == "iso") {
		out = itos(year) + "-" + _pad2(month) + "-" + _pad2(day);
	} else if (p_style == "short") {
		out = numeric();
	} else if (p_style == "long") {
		out = named(true);
	} else if (p_style == "time") {
		out = time();
	} else if (p_style == "datetime") {
		out = named(false) + ", " + time();
	} else {
		out = named(false);
	}
	if (TS.is_valid() && !lang.is_empty() && p_style != "iso") {
		out = TS->format_number(out, lang); // digits in the language's own
	}
	return out;
}

} // namespace LocaleFormat
} // namespace HtmlUI
