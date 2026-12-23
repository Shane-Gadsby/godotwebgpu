/**************************************************************************/
/*  html_locale_format.cpp                                                */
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

#include "html_locale_format.h"

#include "../layout/text_stats.h"

#include "core/os/time.h"
#include "core/string/translation_server.h"
#include "servers/text/text_server.h"

#include <cmath>

namespace HtmlUI {
namespace LocaleFormat {

namespace {

String _locale_of(const String &p_locale) {
	text_work().locale_resolves++;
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

// Chrome 159 writes Arabic with Western digits and separators ("ar", ar-AE, the Maghreb) and with Arabic-Indic ones in the Mashreq (ar-SA, ar-EG ...).
bool _arabic_digits(const String &p_locale_key) {
	return _in(p_locale_key, "ar_sa ar_eg ar_iq ar_jo ar_kw ar_lb ar_om ar_qa ar_bh ar_ye ar_sy ar_sd ar_ps ar_il");
}

struct Separators {
	String group = ",";
	String decimal = ".";
	bool indian = false; // 12,34,567
	bool min_group_2 = false; // 1234 is not grouped, 12,345 is (CLDR minimumGroupingDigits 2)
	String percent_gap; // between the number and the sign
};

Separators _separators(const String &p_locale) {
	const String lang = _language_of(p_locale);
	const String l = _locale_of(p_locale);
	Separators s;
	if (l == "de_ch" || l == "de_li") {
		s.group = "'"; // ICU 78 writes the apostrophe (the right quotation mark in earlier data)
		return s;
	}
	if (l == "es_mx" || l == "es_us" || l == "es_419") {
		return s; // as English writes numbers
	}
	if (_in(lang, "es it pl hu bg sl et lv be") || l == "pt_pt") {
		s.min_group_2 = true;
	}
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
	} else if (_in(lang, "fa ur ps") || (lang == "ar" && _arabic_digits(l))) {
		s.group = String::chr(0x66C);
		s.decimal = String::chr(0x66B);
	} else if (lang == "hi" || lang == "bn" || l == "en_in") {
		s.indian = true;
	}
	return s;
}

} // namespace

static String _format_number_with(double p_value, int p_decimals, const String &p_locale, const Separators &sep);

// How Intl writes a plain number and a percentage in each locale (tools/gen_number_data.mjs, from Chrome).
#include "html_locale_number_data.h"

namespace {

const NumberLocaleData *_number_locale_scan(const String &p_locale) {
	const String full = _locale_of(p_locale);
	const String lang = _language_of(p_locale);
	const NumberLocaleData *by_language = nullptr, *english = nullptr;
	for (const NumberLocaleData &d : number_locale_data) {
		text_work().locale_row_scans++;
		if (full == d.key) {
			return &d;
		}
		if (lang == d.key) {
			by_language = &d;
		}
		if (!english && String(d.key) == "en") {
			english = &d;
		}
	}
	return by_language ? by_language : english;
}

// The row of a locale, as the last few asked for were found: a HUD writes numbers in one locale (the project's, or a few), many times a frame,
// and the answer is the same until the locale is. The locale is looked up by what it is asked for as (the project's own is read each time:
// it is a String already, and a locale switch is seen at once).
const NumberLocaleData *_number_locale_data(const String &p_locale) {
	struct Known {
		String asked;
		const NumberLocaleData *row = nullptr;
		bool used = false;
	};
	static thread_local Known known[4];
	static thread_local int next = 0;
	const String asked = p_locale.is_empty() && TranslationServer::get_singleton() ? TranslationServer::get_singleton()->get_locale() : p_locale;
	for (const Known &k : known) {
		if (k.used && k.asked == asked) {
			return k.row;
		}
	}
	const NumberLocaleData *row = _number_locale_scan(asked);
	known[next] = { asked, row, true };
	next = (next + 1) % 4;
	return row;
}

// The digits of an absolute value written as Latin digits with a "." for the decimal point: p_decimals fraction digits, or as many as the value has
// (up to 6) for -1.
String _plain_digits(double p_abs, int p_decimals) {
	String digits;
	if (p_decimals >= 0 && p_decimals <= 9 && p_abs < 1e15) {
		// A fixed number of decimals, rounded half away from zero and padded with zeros (Intl's minimumFractionDigits).
		const int64_t scale = (int64_t)Math::pow(10.0, (double)p_decimals);
		const int64_t scaled = (int64_t)Math::round(p_abs * (double)scale);
		digits = itos(scaled / scale);
		if (p_decimals > 0) {
			String frac = itos(scaled % scale);
			while (frac.length() < p_decimals) {
				frac = "0" + frac;
			}
			digits += "." + frac;
		}
	} else {
		digits = String::num(p_abs, p_decimals >= 0 ? p_decimals : 6);
		if (p_decimals < 0 && digits.find_char('.') >= 0) {
			digits = digits.rstrip("0").rstrip(".");
		}
	}
	return digits;
}

// A number in a locale's digits, separators and grouping, without its sign.
String _localised_digits(const String &p_digits, const NumberLocaleData &p_data, bool p_percent = false) {
	String whole = p_digits, frac;
	const int dot = p_digits.find_char('.');
	if (dot >= 0) {
		whole = p_digits.substr(0, dot);
		frac = p_digits.substr(dot + 1);
	}
	const String group = String::utf8(p_data.group);
	String out;
	const int n = whole.length();
	const bool grouped = p_data.min_group == 0 ? n >= 4 : (p_data.min_group == 1 ? n >= 5 : false);
	for (int i = 0; i < n; i++) {
		out += String::chr(p_data.zero + (whole[i] - '0'));
		const int left = n - 1 - i; // digits still to come
		if (grouped && left > 0) {
			const int second = p_percent ? p_data.percent_second : p_data.second;
			const bool boundary = second ? (left == 3 || (left > 3 && (left - 3) % second == 0)) : left % 3 == 0;
			if (boundary) {
				out += group;
			}
		}
	}
	if (!frac.is_empty()) {
		out += String::utf8(p_data.decimal);
		for (int i = 0; i < frac.length(); i++) {
			out += String::chr(p_data.zero + (frac[i] - '0'));
		}
	}
	return out;
}

// A number being written: the characters of it, with no String made until it is done (task 710: a number was about 30 allocations).
struct NumberOut {
	char32_t chars[160];
	int length = 0;
	void put(char32_t p_c) {
		if (length < 160) {
			chars[length++] = p_c;
		}
	}
	// The characters of a table entry, which is UTF-8; a "#" in it is where the number goes when p_number is given.
	void put_utf8(const char *p_text, const NumberOut *p_number = nullptr) {
		for (const uint8_t *c = (const uint8_t *)p_text; *c;) {
			char32_t cp = *c;
			int more = 0;
			if (cp >= 0xF0) {
				cp &= 0x07;
				more = 3;
			} else if (cp >= 0xE0) {
				cp &= 0x0F;
				more = 2;
			} else if (cp >= 0xC0) {
				cp &= 0x1F;
				more = 1;
			}
			c++;
			for (; more > 0 && *c; more--, c++) {
				cp = (cp << 6) | (*c & 0x3F);
			}
			if (cp == '#' && p_number) {
				for (int i = 0; i < p_number->length; i++) {
					put(p_number->chars[i]);
				}
			} else {
				put(cp);
			}
		}
	}
	String to_string() const { return String::utf32(Span<char32_t>(chars, length)); }
};

// The digits of an absolute value as ASCII (a "." for the decimal point), for a fixed number of decimals that the integers can hold: no String
// is made. The same digits _plain_digits() gives. -1 when that is not so (the caller takes the general way).
int _plain_digits_ascii(double p_abs, int p_decimals, char *r_out) {
	if (p_decimals < 0 || p_decimals > 9 || !(p_abs < 1e15)) {
		return -1;
	}
	const int64_t scale = (int64_t)Math::pow(10.0, (double)p_decimals);
	const double scaled_value = Math::round(p_abs * (double)scale);
	if (!(scaled_value < 9.0e18)) {
		return -1;
	}
	const int64_t scaled = (int64_t)scaled_value;
	int64_t whole = scaled / scale;
	int64_t frac = scaled % scale;
	char reversed[24];
	int r = 0;
	do {
		reversed[r++] = (char)('0' + whole % 10);
		whole /= 10;
	} while (whole > 0);
	int n = 0;
	while (r > 0) {
		r_out[n++] = reversed[--r];
	}
	if (p_decimals > 0) {
		r_out[n++] = '.';
		for (int i = p_decimals - 1; i >= 0; i--) {
			r_out[n + i] = (char)('0' + frac % 10);
			frac /= 10;
		}
		n += p_decimals;
	}
	return n;
}

// _localised_digits() on ASCII digits, into a buffer.
void _localise_ascii(const char *p_digits, int p_length, const NumberLocaleData &p_data, bool p_percent, NumberOut &r_out) {
	int dot = p_length;
	for (int i = 0; i < p_length; i++) {
		if (p_digits[i] == '.') {
			dot = i;
			break;
		}
	}
	NumberOut group;
	group.put_utf8(p_data.group);
	const int n = dot;
	const bool grouped = p_data.min_group == 0 ? n >= 4 : (p_data.min_group == 1 ? n >= 5 : false);
	for (int i = 0; i < n; i++) {
		r_out.put(p_data.zero + (p_digits[i] - '0'));
		const int left = n - 1 - i; // digits still to come
		if (grouped && left > 0) {
			const int second = p_percent ? p_data.percent_second : p_data.second;
			const bool boundary = second ? (left == 3 || (left > 3 && (left - 3) % second == 0)) : left % 3 == 0;
			if (boundary) {
				for (int g = 0; g < group.length; g++) {
					r_out.put(group.chars[g]);
				}
			}
		}
	}
	if (dot + 1 < p_length) {
		r_out.put_utf8(p_data.decimal);
		for (int i = dot + 1; i < p_length; i++) {
			r_out.put(p_data.zero + (p_digits[i] - '0'));
		}
	}
}

} // namespace

String format_number(double p_value, int p_decimals, const String &p_locale) {
	if (Math::is_nan(p_value)) {
		return "NaN";
	}
	const NumberLocaleData *d = _number_locale_data(p_locale);
	ERR_FAIL_NULL_V(d, String());
	if (Math::is_inf(p_value)) {
		return String::utf8(d->negative).replace("#", String::chr(0x221E)).replace("-", p_value < 0 ? "-" : "");
	}
	const bool negative = p_value < 0.0 || (p_value == 0.0 && std::signbit(p_value));
	char ascii[48];
	const int length = _plain_digits_ascii(Math::abs(p_value), p_decimals, ascii);
	if (length >= 0) {
		NumberOut number;
		_localise_ascii(ascii, length, *d, false, number);
		if (!negative) {
			return number.to_string();
		}
		NumberOut out;
		out.put_utf8(d->negative, &number);
		return out.to_string();
	}
	const String number = _localised_digits(_plain_digits(Math::abs(p_value), p_decimals), *d);
	return negative ? String::utf8(d->negative).replace("#", number) : number;
}

static String _format_number_with(double p_value, int p_decimals, const String &p_locale, const Separators &sep) {
	String lang = _language_of(p_locale);
	if (Math::is_nan(p_value)) {
		return "NaN";
	}
	if (Math::is_inf(p_value)) {
		return p_value < 0 ? String::chr(0x2212) + String::chr(0x221E) : String::chr(0x221E);
	}
	const bool negative = p_value < 0.0;
	String digits;
	if (p_decimals >= 0 && p_decimals <= 9 && Math::abs(p_value) < 1e15) {
		// A fixed number of decimals, rounded half away from zero and padded with zeros (Intl's minimumFractionDigits).
		const int64_t scale = (int64_t)Math::pow(10.0, (double)p_decimals);
		const int64_t scaled = (int64_t)Math::round(Math::abs(p_value) * (double)scale);
		digits = itos(scaled / scale);
		if (p_decimals > 0) {
			String frac = itos(scaled % scale);
			while (frac.length() < p_decimals) {
				frac = "0" + frac;
			}
			digits += "." + frac;
		}
	} else {
		digits = String::num(Math::abs(p_value), p_decimals >= 0 ? p_decimals : 6);
		if (p_decimals < 0 && digits.find_char('.') >= 0) {
			digits = digits.rstrip("0").rstrip(".");
		}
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
			if (boundary && !(sep.min_group_2 && n < 5)) {
				grouped += sep.group;
			}
		}
	}
	String out = grouped;
	if (!frac.is_empty()) {
		out += sep.decimal + frac;
	}
	// The language's own digits (Arabic-Indic, Persian ...) where it has them.
	if (TS.is_valid() && !lang.is_empty() && (lang != "ar" || _arabic_digits(_locale_of(p_locale)))) {
		String native = TS->format_number(out.replace(sep.group, "\x01").replace(sep.decimal, "\x02"), lang);
		out = native.replace("\x01", sep.group).replace("\x02", sep.decimal);
	}
	if (negative) {
		out = String::chr(_in(lang, "sv nb no nn fi hr sl et lt") ? 0x2212 : '-') + out; // CLDR: the Unicode minus sign in a few languages, else the hyphen
	}
	return out;
}

int number_locale_count() {
	return (int)(sizeof(number_locale_data) / sizeof(number_locale_data[0]));
}

const char *number_locale_key(int p_index) {
	ERR_FAIL_INDEX_V(p_index, number_locale_count(), "");
	return number_locale_data[p_index].key;
}

String format_percent(double p_fraction, int p_decimals, const String &p_locale) {
	if (Math::is_nan(p_fraction)) {
		return "NaN%";
	}
	const NumberLocaleData *d = _number_locale_data(p_locale);
	ERR_FAIL_NULL_V(d, String());
	const bool negative = p_fraction < 0.0 || (p_fraction == 0.0 && std::signbit(p_fraction));
	const double value = Math::abs(p_fraction) * 100.0;
	char ascii[48];
	const int length = Math::is_inf(value) ? -1 : _plain_digits_ascii(value, p_decimals, ascii);
	if (length >= 0) {
		NumberOut number;
		_localise_ascii(ascii, length, *d, true, number);
		NumberOut out;
		out.put_utf8(negative ? d->negative_percent : d->percent, &number);
		return out.to_string();
	}
	const String number = Math::is_inf(value) ? String::chr(0x221E) : _localised_digits(_plain_digits(value, p_decimals), *d, true);
	return String::utf8(negative ? d->negative_percent : d->percent).replace("#", number);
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
	const bool twelve = (lang == "en" && l != "en_gb" && l != "en_ie") || _in(lang, "hi ar ko");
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
	if (TS.is_valid() && !lang.is_empty() && p_style != "iso" && (lang != "ar" || _arabic_digits(_locale_of(p_locale)))) {
		out = TS->format_number(out, lang); // digits in the language's own
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Currency

namespace {

struct Currency {
	const char *code;
	const char *symbol; // as English writes it
	const char *narrow;
	int digits;
	const char *name_one;
	const char *name_other;
};

// The common ones. A code that is not here is written as its code, with two decimals.
const Currency currencies[] = {
	{ "USD", "$", "$", 2, "US dollar", "US dollars" },
	{ "EUR", "\xE2\x82\xAC", "\xE2\x82\xAC", 2, "euro", "euros" },
	{ "GBP", "\xC2\xA3", "\xC2\xA3", 2, "British pound", "British pounds" },
	{ "JPY", "\xC2\xA5", "\xC2\xA5", 0, "Japanese yen", "Japanese yen" },
	{ "CNY", "CN\xC2\xA5", "\xC2\xA5", 2, "Chinese yuan", "Chinese yuan" },
	{ "KRW", "\xE2\x82\xA9", "\xE2\x82\xA9", 0, "South Korean won", "South Korean won" },
	{ "INR", "\xE2\x82\xB9", "\xE2\x82\xB9", 2, "Indian rupee", "Indian rupees" },
	{ "RUB", "RUB", "\xE2\x82\xBD", 2, "Russian ruble", "Russian rubles" },
	{ "BRL", "R$", "R$", 2, "Brazilian real", "Brazilian reals" },
	{ "CAD", "CA$", "$", 2, "Canadian dollar", "Canadian dollars" },
	{ "AUD", "A$", "$", 2, "Australian dollar", "Australian dollars" },
	{ "NZD", "NZ$", "$", 2, "New Zealand dollar", "New Zealand dollars" },
	{ "MXN", "MX$", "$", 2, "Mexican peso", "Mexican pesos" },
	{ "HKD", "HK$", "$", 2, "Hong Kong dollar", "Hong Kong dollars" },
	{ "TWD", "NT$", "$", 2, "New Taiwan dollar", "New Taiwan dollars" },
	{ "SGD", "SGD", "$", 2, "Singapore dollar", "Singapore dollars" },
	{ "CHF", "CHF", "CHF", 2, "Swiss franc", "Swiss francs" },
	{ "SEK", "SEK", "kr", 2, "Swedish krona", "Swedish kronor" },
	{ "NOK", "NOK", "kr", 2, "Norwegian krone", "Norwegian kroner" },
	{ "DKK", "DKK", "kr", 2, "Danish krone", "Danish kroner" },
	{ "PLN", "PLN", "z\xC5\x82", 2, "Polish zloty", "Polish zlotys" },
	{ "CZK", "CZK", "K\xC4\x8D", 2, "Czech koruna", "Czech korunas" },
	{ "HUF", "HUF", "Ft", 0, "Hungarian forint", "Hungarian forints" },
	{ "TRY", "TRY", "\xE2\x82\xBA", 2, "Turkish lira", "Turkish Lira" },
	{ "UAH", "UAH", "\xE2\x82\xB4", 2, "Ukrainian hryvnia", "Ukrainian hryvnias" },
	{ "ILS", "\xE2\x82\xAA", "\xE2\x82\xAA", 2, "Israeli new shekel", "Israeli new shekels" },
	{ "THB", "THB", "\xE0\xB8\xBF", 2, "Thai baht", "Thai baht" },
	{ "IDR", "IDR", "Rp", 0, "Indonesian rupiah", "Indonesian rupiahs" },
	{ "VND", "\xE2\x82\xAB", "\xE2\x82\xAB", 0, "Vietnamese dong", "Vietnamese dong" },
	{ "PHP", "\xE2\x82\xB1", "\xE2\x82\xB1", 2, "Philippine peso", "Philippine pesos" },
	{ "SAR", "SAR", "SAR", 2, "Saudi riyal", "Saudi riyals" },
	{ "AED", "AED", "AED", 2, "United Arab Emirates dirham", "UAE dirhams" },
	{ "ZAR", "ZAR", "R", 2, "South African rand", "South African rand" },
	{ "EGP", "EGP", "E\xC2\xA3", 2, "Egyptian pound", "Egyptian pounds" },
	{ "NGN", "NGN", "\xE2\x82\xA6", 2, "Nigerian naira", "Nigerian nairas" },
	{ "ARS", "ARS", "$", 2, "Argentine peso", "Argentine pesos" },
	{ "CLP", "CLP", "$", 0, "Chilean peso", "Chilean pesos" },
	{ "COP", "COP", "$", 0, "Colombian peso", "Colombian pesos" },
	{ "KWD", "KWD", "KWD", 3, "Kuwaiti dinar", "Kuwaiti dinars" },
	{ "BHD", "BHD", "BHD", 3, "Bahraini dinar", "Bahraini dinars" },
	{ nullptr, nullptr, nullptr, 0, nullptr, nullptr }
};

// How Intl writes a currency in each locale (tools/gen_currency_data.mjs, from Chrome): patterns, symbols and names.
#include "html_locale_currency_data.h"

const CurLocaleData *_cur_locale_data(const String &p_locale) {
	const String full = _locale_of(p_locale);
	const String lang = _language_of(p_locale);
	const CurLocaleData *by_language = nullptr;
	for (const CurLocaleData &d : cur_locale_data) {
		if (full == d.key) {
			return &d;
		}
		if (lang == d.key) {
			by_language = &d;
		}
	}
	return by_language;
}

const CurNameExtra *_cur_name_extra(const String &p_locale) {
	const String full = _locale_of(p_locale);
	const String lang = _language_of(p_locale);
	const CurNameExtra *by_language = nullptr;
	for (const CurNameExtra &d : cur_name_extra) {
		if (full == d.key) {
			return &d;
		}
		if (lang == d.key) {
			by_language = &d;
		}
	}
	return by_language;
}

const CurNameData *_cur_name_data(const String &p_locale) {
	const String full = _locale_of(p_locale);
	const String lang = _language_of(p_locale);
	const CurNameData *by_language = nullptr;
	for (const CurNameData &d : cur_name_data) {
		if (full == d.key) {
			return &d;
		}
		if (lang == d.key) {
			by_language = &d;
		}
	}
	return by_language;
}

int _cur_index(const String &p_code) {
	for (int i = 0; i < cur_data_count; i++) {
		if (p_code == cur_data_codes[i]) {
			return i;
		}
	}
	return -1;
}

// CLDR's plural form of an amount written with p_digits fraction digits (Intl keeps the zeros): 0 one, 1 few, 2 many, 3 other, 4 two, 5 zero
// (the last two only Arabic and Hebrew have). i is the integer part and p_whole whether the fraction is all zeros.
int _currency_plural(const String &p_locale, int64_t p_i, bool p_whole, int p_digits) {
	const String lang = _language_of(p_locale);
	const bool no_fraction = p_digits == 0;
	const bool n_is_one = p_whole && p_i == 1;
	const int64_t m10 = p_i % 10, m100 = p_i % 100;
	if (lang == "he") {
		// one: i = 1 and v = 0, or i = 0 and v != 0; two: i = 2 and v = 0.
		if ((p_i == 1 && no_fraction) || (p_i == 0 && !no_fraction)) {
			return 0;
		}
		return p_i == 2 && no_fraction ? 4 : 3;
	}
	if (lang == "ar") {
		if (!p_whole) {
			return 3;
		}
		if (p_i == 0) {
			return 5;
		}
		if (p_i == 1) {
			return 0;
		}
		if (p_i == 2) {
			return 4;
		}
		return m100 >= 3 && m100 <= 10 ? 1 : (m100 >= 11 ? 2 : 3);
	}
	if (lang == "da") {
		// one: n = 1, or t != 0 and i = 0 or 1.
		return n_is_one || (!p_whole && p_i <= 1) ? 0 : 3;
	}
	if (lang == "ru" || lang == "uk") {
		if (!no_fraction) {
			return 3;
		}
		if (m10 == 1 && m100 != 11) {
			return 0;
		}
		return m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14) ? 1 : 2;
	}
	if (lang == "pl") {
		if (!no_fraction) {
			return 3;
		}
		if (p_i == 1) {
			return 0;
		}
		return m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14) ? 1 : 2;
	}
	if (lang == "cs") {
		if (!no_fraction) {
			return 2;
		}
		return p_i == 1 ? 0 : (p_i >= 2 && p_i <= 4 ? 1 : 3);
	}
	if (_in(lang, "ja zh ko id vi th")) {
		return 3;
	}
	if (lang == "fr") {
		return p_i <= 1 ? 0 : 3;
	}
	if (lang == "pt") {
		if (_locale_of(p_locale) == "pt_pt") {
			return p_i == 1 && no_fraction ? 0 : 3;
		}
		return p_i <= 1 ? 0 : 3;
	}
	if (_in(lang, "es tr hu el nb")) {
		return n_is_one ? 0 : 3;
	}
	if (lang == "hi") {
		return p_i == 0 || n_is_one ? 0 : 3;
	}
	return p_i == 1 && no_fraction ? 0 : 3; // en de nl sv it fi
}

bool _is_symbol_or_space(char32_t p_c) {
	return p_c == '$' || p_c == '+' || p_c == '<' || p_c == '=' || p_c == '>' || p_c == '^' || p_c == '`' || p_c == '|' || p_c == '~' || (p_c >= 0xA2 && p_c <= 0xA6) || p_c == 0xA8 || p_c == 0xA9 || p_c == 0xAC || p_c == 0xAE || p_c == 0xAF || p_c == 0xB0 || p_c == 0xB1 || p_c == 0xB4 || p_c == 0xB8 || p_c == 0xD7 || p_c == 0xF7 || (p_c >= 0x20A0 && p_c <= 0x20CF) || (p_c >= 0x2190 && p_c <= 0x23FF) || p_c == 0xE3F || (p_c >= 0xFFE0 && p_c <= 0xFFE6) || p_c == 0xFF04 || p_c == 0xFE69 || p_c == ' ' || p_c == 0xA0 || p_c == 0x202F;
}

bool _needs_currency_gap(char32_t p_c) {
	return !_is_symbol_or_space(p_c);
}

// The amount as the locale's data writes it; an empty string when the data has nothing for this locale or currency.
String _format_currency_data(double p_value, int p_currency, int p_digits, bool p_negative, const String &p_style, const String &p_locale) {
	const CurLocaleData *ld = _cur_locale_data(p_locale);
	if (!ld || p_currency < 0) {
		return String();
	}
	int style = 0;
	if (p_style == "narrow") {
		style = 1;
	} else if (p_style == "code") {
		style = 2;
	} else if (p_style == "name") {
		style = 3;
	} else if (p_style == "accounting") {
		style = 4;
	}
	String label;
	if (style == 2) {
		label = cur_data_codes[p_currency];
	} else if (style == 3) {
		const CurNameData *nd = _cur_name_data(p_locale);
		if (!nd) {
			return String();
		}
		const int64_t scale = (int64_t)Math::pow(10.0, (double)p_digits);
		const int64_t scaled = (int64_t)Math::round(Math::abs(p_value) * (double)scale);
		const int form = _currency_plural(p_locale, scaled / scale, scaled % scale == 0, p_digits);
		const char *name = nullptr;
		if (form >= 4) {
			const CurNameExtra *extra = _cur_name_extra(p_locale);
			name = extra ? extra->forms[p_currency][form - 4] : nullptr;
		} else {
			name = nd->forms[p_currency][form];
		}
		if (!name) {
			name = nd->forms[p_currency][3];
		}
		label = name ? String::utf8(name) : String(cur_data_codes[p_currency]);
	} else {
		label = String::utf8(ld->sym[p_currency][style == 1 ? 1 : 0]);
	}
	// (Turkish lira in tr: a negative accounting amount is written like a standard one.)
	const int tpl_style = style == 4 && p_negative && (ld->plain_accounting >> p_currency & 1ull) ? 0 : style;
	const char *tpl = p_negative ? ld->neg[tpl_style] : ld->pos[tpl_style];
	String out = String::utf8(tpl);
	if (style != 3 && !label.is_empty()) {
		// CLDR's currencySpacing: a symbol that is not a symbol character (a code, "kr") gets a no-break space between it and a number.
		if (out.contains("{s}{n}") && _needs_currency_gap(label[label.length() - 1])) {
			out = out.replace("{s}{n}", "{s}" + String::chr(0xA0) + "{n}");
		}
		if (out.contains("{n}{s}") && _needs_currency_gap(label[0])) {
			out = out.replace("{n}{s}", "{n}" + String::chr(0xA0) + "{s}");
		}
	}
	// {n} first: a currency name or symbol may hold a brace.
	Separators sep = _separators(p_locale);
	sep.group = String::utf8(ld->group);
	sep.decimal = String::utf8(ld->decimal);
	sep.min_group_2 = ld->min_group_2;
	sep.indian = style == 4 ? ld->indian_accounting : ld->indian;
	// A name pattern that writes the symbol too (Turkish): for the currencies whose name amount has one, with the gap CLDR puts between a letter
	// symbol and the number.
	String symbol_label;
	const bool writes_symbol = style == 3 && out.contains("{y}") && (ld->name_symbols >> p_currency & 1ull);
	if (out.contains("{y}")) {
		if (writes_symbol) {
			symbol_label = String::utf8(ld->sym[p_currency][0]);
			if (!symbol_label.is_empty() && _needs_currency_gap(symbol_label[symbol_label.length() - 1])) {
				out = out.replace("{y}{n}", "{y}" + String::chr(0xA0) + "{n}");
			}
		} else {
			out = out.replace("{y}", String());
		}
	}
	String number = _format_number_with(Math::abs(p_value), p_digits, p_locale, sep);
	// ICU 78 mangles Turkish amounts of exactly 0 and 1 in a letter-symbol currency's name ("RUB 0,0 Rus rublesi0"): the last digit of the number
	// moves behind the name.
	String tail;
	if (writes_symbol && !p_negative && _locale_of(p_locale) == "tr_tr" && !symbol_label.is_empty() && _needs_currency_gap(symbol_label[symbol_label.length() - 1]) && !number.is_empty()) {
		if (Math::abs(p_value) == 0.0 || Math::abs(p_value) == 1.0) {
			tail = number.substr(number.length() - 1);
			number = number.substr(0, number.length() - 1);
		}
	}
	out = out.replace("{n}", number);
	out = out.replace("{s}", label + tail);
	if (writes_symbol) {
		out = out.replace("{y}", symbol_label);
	}
	return out;
}

const Currency *_currency(const String &p_code) {
	for (const Currency *c = currencies; c->code; c++) {
		if (p_code == c->code) {
			return c;
		}
	}
	return nullptr;
}

// The currency a locale means when it writes "$" or "¥" without saying which: its region's, else its language's.
String _home_currency(const String &p_locale) {
	const String l = _locale_of(p_locale);
	const int us = l.find_char('_');
	const String region = us < 0 ? String() : l.substr(us + 1).to_upper();
	static const char *by_region[][2] = { { "US", "USD" }, { "CA", "CAD" }, { "GB", "GBP" }, { "AU", "AUD" }, { "NZ", "NZD" }, { "JP", "JPY" }, { "CN", "CNY" }, { "KR", "KRW" }, { "IN", "INR" }, { "RU", "RUB" },
		{ "BR", "BRL" }, { "MX", "MXN" }, { "CH", "CHF" }, { "SE", "SEK" }, { "NO", "NOK" }, { "DK", "DKK" }, { "PL", "PLN" }, { "CZ", "CZK" }, { "HU", "HUF" }, { "TR", "TRY" }, { "TH", "THB" }, { "ID", "IDR" },
		{ "VN", "VND" }, { "IL", "ILS" }, { "SA", "SAR" }, { "AE", "AED" }, { "ZA", "ZAR" }, { "SG", "SGD" }, { "HK", "HKD" }, { "TW", "TWD" }, { "PH", "PHP" }, { "UA", "UAH" }, { "EG", "EGP" }, { "AR", "ARS" },
		{ "CL", "CLP" }, { "CO", "COP" }, { "NG", "NGN" }, { "DE", "EUR" }, { "FR", "EUR" }, { "ES", "EUR" }, { "IT", "EUR" }, { "NL", "EUR" }, { "AT", "EUR" }, { "BE", "EUR" }, { "PT", "EUR" }, { "FI", "EUR" },
		{ "IE", "EUR" }, { "GR", "EUR" }, { nullptr, nullptr } };
	for (int i = 0; by_region[i][0]; i++) {
		if (region == by_region[i][0]) {
			return by_region[i][1];
		}
	}
	static const char *by_language[][2] = { { "en", "USD" }, { "de", "EUR" }, { "fr", "EUR" }, { "es", "EUR" }, { "it", "EUR" }, { "pt", "BRL" }, { "nl", "EUR" }, { "ru", "RUB" }, { "ja", "JPY" }, { "zh", "CNY" },
		{ "ko", "KRW" }, { "hi", "INR" }, { "sv", "SEK" }, { "nb", "NOK" }, { "no", "NOK" }, { "da", "DKK" }, { "pl", "PLN" }, { "cs", "CZK" }, { "hu", "HUF" }, { "tr", "TRY" }, { "th", "THB" }, { "id", "IDR" },
		{ "vi", "VND" }, { "he", "ILS" }, { "ar", "SAR" }, { "uk", "UAH" }, { "fi", "EUR" }, { "el", "EUR" }, { nullptr, nullptr } };
	const String lang = _language_of(p_locale);
	for (int i = 0; by_language[i][0]; i++) {
		if (lang == by_language[i][0]) {
			return by_language[i][1];
		}
	}
	return "USD";
}

// The symbol a locale writes for a currency: the narrow one for the locale's own currency, the English one elsewhere with the
// regional differences of "$" and "¥" and, in the languages that mostly write codes, the code.
String _symbol(const Currency &p_cur, const String &p_locale, bool p_narrow) {
	const String code = p_cur.code;
	const String l = _locale_of(p_locale);
	const String lang = _language_of(p_locale);
	const bool home = _home_currency(p_locale) == code;
	if (p_narrow || home) {
		if (code == "JPY" && lang == "ja") {
			return String::chr(0xFFE5); // the fullwidth yen sign Japanese text uses
		}
		if (code == "CAD" && lang == "nl") {
			return "C$";
		}
		return String::utf8(p_cur.narrow);
	}
	const bool us_english = lang == "en" && (l == "en" || l == "en_us" || l == "en_ph");
	if (code == "USD") {
		if (us_english || _in(lang, "de ru ja tr hi")) {
			return "$";
		}
		if (lang == "fr") {
			return "$US";
		}
		if (_in(lang, "it pl")) {
			return "USD";
		}
		return "US$";
	}
	if (code == "JPY") {
		if (us_english || _in(lang, "de ru tr")) {
			return String::chr(0xA5);
		}
		if (_in(lang, "fr es it pl sv")) {
			return "JPY";
		}
		return String::utf8("JP\xC2\xA5");
	}
	if (lang == "fr") {
		if (code == "GBP") {
			return String::utf8("\xC2\xA3GB");
		}
		if (code == "CAD" || code == "AUD" || code == "MXN" || code == "NZD" || code == "SGD") {
			return "$" + code.substr(0, 2);
		}
		if (code == "BRL" || code == "KRW" || code == "INR" || code == "ILS" || code == "VND") {
			return String::utf8(p_cur.symbol);
		}
		return code == "EUR" ? String::utf8(p_cur.symbol) : code;
	}
	if (_in(lang, "es it pl sv") && code != "EUR" && !(code == "GBP" && lang == "it")) {
		return code; // these languages write the code for most currencies
	}
	if (code == "AUD" && _in(lang, "de pt nl zh ko tr")) {
		return "AU$";
	}
	if (code == "CNY" && lang == "zh") {
		return String::chr(0xA5);
	}
	return String::utf8(p_cur.symbol);
}

enum CurrencyPlacement {
	PLACE_PREFIX, // $1,234.50
	PLACE_PREFIX_GAP, // R$ 1.234,50
	PLACE_SUFFIX_GAP, // 1.234,50 €
};

CurrencyPlacement _placement(const String &p_locale) {
	const String l = _locale_of(p_locale);
	const String lang = _language_of(p_locale);
	if (l == "de_ch" || l == "de_li" || lang == "nl" || lang == "id" || l == "pt_br" || l == "pt") {
		return PLACE_PREFIX_GAP;
	}
	if (l == "es_mx" || l == "es_us" || l == "es_419" || l == "es_ar" || l == "es_co" || l == "es_cl") {
		return PLACE_PREFIX;
	}
	if (_in(lang, "de fr es it pt ru pl cs sk sv nb no da fi hu uk bg lt lv et el ro hr sl ca be kk he vi ar")) {
		return PLACE_SUFFIX_GAP;
	}
	return PLACE_PREFIX;
}

bool _ends_with_letter(const String &p_s) {
	if (p_s.is_empty()) {
		return false;
	}
	const char32_t c = p_s[p_s.length() - 1];
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0x100 && c < 0x2000) || (c >= 0x0E00 && c < 0x0E80);
}

} // namespace

String format_currency(double p_value, const String &p_currency, const String &p_style, const String &p_locale) {
	const String code = p_currency.strip_edges().to_upper();
	const Currency *cur = _currency(code);
	const int digits = cur ? cur->digits : 2;
	const bool negative = p_value < 0.0 && Math::round(Math::abs(p_value) * Math::pow(10.0, (double)digits)) > 0.0;
	if (cur) {
		const String style_lc = p_style.to_lower();
		const String from_data = _format_currency_data(p_value, _cur_index(code), digits, negative, style_lc, p_locale);
		if (!from_data.is_empty()) {
			return from_data;
		}
	}
	String number = format_number(Math::abs(p_value), digits, p_locale);
	String label;
	const String style = p_style.to_lower();
	if (style == "code") {
		label = code;
	} else if (style == "name") {
		const bool one = digits == 0 && Math::is_equal_approx(Math::abs(p_value), 1.0);
		label = cur ? String(one ? cur->name_one : cur->name_other) : code;
	} else if (cur) {
		label = _symbol(*cur, p_locale, style == "narrow");
	} else {
		label = code;
	}
	// The sign: the locale's own minus sign, from how it writes -1.
	String minus = format_number(-1.0, 0, p_locale);
	minus = minus.substr(0, minus.length() - 1);
	if (minus.is_empty()) {
		minus = "-";
	}
	const bool accounting = style == "accounting" && negative && _in(_language_of(p_locale), "en ja zh ko hi th");
	String out;
	if (style == "name") {
		out = number + " " + label; // "1,234.50 US dollars"
		return negative ? minus + out : out;
	}
	switch (_placement(p_locale)) {
		case PLACE_PREFIX:
			out = label + (_ends_with_letter(label) ? String::chr(0xA0) : String()) + number;
			break;
		case PLACE_PREFIX_GAP:
			out = label + String::chr(0xA0) + number;
			break;
		case PLACE_SUFFIX_GAP:
			out = number + String::chr(0xA0) + label;
			break;
	}
	if (accounting) {
		return "(" + out + ")";
	}
	if (negative) {
		if (_placement(p_locale) == PLACE_PREFIX_GAP && _language_of(p_locale) == "nl") {
			return label + String::chr(0xA0) + minus + number; // € -1.234,50
		}
		return minus + out;
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Relative time

namespace {

enum RelUnit { REL_SECOND,
	REL_MINUTE,
	REL_HOUR,
	REL_DAY,
	REL_WEEK,
	REL_MONTH,
	REL_QUARTER,
	REL_YEAR,
	REL_UNITS };

struct RelData {
	const char *key; // "en", "en:short", "de" ...
	const char *future[REL_UNITS][4]; // per unit, per plural form (one, few, many, other): "in {0} days"
	const char *past[REL_UNITS][4];
	const char *named[REL_UNITS][5]; // numeric "auto": the word for -2, -1, 0, 1 and 2, where the language has one
};

#include "html_locale_relative_time_data.h"

const RelData *_find_rel_data(const String &p_key) {
	for (const RelData &d : rel_data) {
		if (p_key == d.key) {
			return &d;
		}
	}
	return nullptr;
}

// The data of a language in a style; a style it has no data for is its long names, a language not covered is English.
const RelData *_rel_data(const String &p_lang, const String &p_style) {
	const RelData *r = nullptr;
	if (p_style != "long" && (r = _find_rel_data(p_lang + ":" + p_style))) {
		return r;
	}
	if ((r = _find_rel_data(p_lang))) {
		return r;
	}
	if (p_style != "long" && (r = _find_rel_data("en:" + p_style))) {
		return r;
	}
	return &rel_data[0];
}

// CLDR's plural form of a (non-negative) number, as the index of RelData's forms: 0 one, 1 few, 2 many, 3 other.
int _rel_plural(const String &p_lang, double p_abs) {
	const bool integer = Math::is_equal_approx(p_abs, Math::round(p_abs));
	const int64_t n = (int64_t)Math::round(p_abs);
	const int64_t m10 = n % 10, m100 = n % 100;
	if (p_lang == "ru" || p_lang == "uk") {
		if (!integer) {
			return 3;
		}
		if (m10 == 1 && m100 != 11) {
			return 0;
		}
		return m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14) ? 1 : 2;
	}
	if (p_lang == "pl") {
		if (!integer) {
			return 3;
		}
		if (n == 1) {
			return 0;
		}
		return m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14) ? 1 : 2;
	}
	if (p_lang == "cs") {
		if (!integer) {
			return 2;
		}
		return n == 1 ? 0 : (n >= 2 && n <= 4 ? 1 : 3);
	}
	if (_in(p_lang, "ja zh ko id vi th")) {
		return 3;
	}
	if (p_lang == "fr" || p_lang == "pt") {
		return p_abs < 2.0 ? 0 : 3;
	}
	if (p_lang == "hi") {
		return p_abs <= 1.0 ? 0 : 3;
	}
	return integer && n == 1 ? 0 : 3;
}

int _rel_unit(const String &p_unit) {
	String u = p_unit.strip_edges().to_lower();
	if (u.length() > 1 && u.ends_with("s")) {
		u = u.substr(0, u.length() - 1);
	}
	static const char *names[] = { "second", "minute", "hour", "day", "week", "month", "quarter", "year" };
	for (int i = 0; i < REL_UNITS; i++) {
		if (u == names[i]) {
			return i;
		}
	}
	return -1;
}

} // namespace

String format_relative_time(double p_value, const String &p_unit, const String &p_style, const String &p_numeric, const String &p_locale) {
	const int unit = _rel_unit(p_unit);
	if (unit < 0 || Math::is_nan(p_value) || Math::is_inf(p_value)) {
		return String();
	}
	const String lang = _language_of(p_locale);
	String style = p_style.to_lower();
	if (style != "short" && style != "narrow") {
		style = "long";
	}
	const RelData *d = _rel_data(lang, style);
	const bool past = p_value < 0.0 || (p_value == 0.0 && std::signbit(p_value)); // -0 is "ago", as in Intl
	const double mag = Math::round(Math::abs(p_value) * 1000.0) / 1000.0; // Intl writes up to three decimals
	if (p_numeric.to_lower() == "auto" && (mag == 0.0 || mag == 1.0 || mag == 2.0)) {
		const int slot = mag == 0.0 ? 2 : (int)mag * (past ? -1 : 1) + 2;
		if (d->named[unit][slot]) {
			return String::utf8(d->named[unit][slot]);
		}
	}
	const int form = _rel_plural(String(d->key).get_slicec(':', 0), mag);
	const char *const *forms = (past ? d->past : d->future)[unit];
	const char *pattern = forms[form] ? forms[form] : forms[3];
	if (!pattern) {
		return String();
	}
	return String::utf8(pattern).replace("{0}", format_number(mag, -1, p_locale));
}

} // namespace LocaleFormat
} // namespace HtmlUI
