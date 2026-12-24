/**************************************************************************/
/*  form_pickers.cpp                                                      */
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

// The date and time inputs (date, time, datetime-local, month, week), the colour input and the file input, drawn from parts like
// every other control, with their pickers (a calendar, time columns, a colour area) as boxes of the page in the same top layer
// as the select's picker. Every part has a ::-godot-* pseudo-element (documented in HTML-UI-CSS-Support.md).

#include "form_controls.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/keyboard.h"
#include "core/os/os.h"
#include "core/string/translation_server.h"
#include "scene/gui/file_dialog.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"

namespace HtmlUI {

namespace {

// ---- Calendar arithmetic (proleptic Gregorian) ----

int64_t days_from_civil(int p_y, int p_m, int p_d) {
	const int y = p_y - (p_m <= 2 ? 1 : 0);
	const int64_t era = (y >= 0 ? y : y - 399) / 400;
	const int64_t yoe = y - era * 400;
	const int64_t doy = (153 * (p_m + (p_m > 2 ? -3 : 9)) + 2) / 5 + p_d - 1;
	const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

void civil_from_days(int64_t p_z, int &r_y, int &r_m, int &r_d) {
	p_z += 719468;
	const int64_t era = (p_z >= 0 ? p_z : p_z - 146096) / 146097;
	const int64_t doe = p_z - era * 146097;
	const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	const int64_t y = yoe + era * 400;
	const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	const int64_t mp = (5 * doy + 2) / 153;
	r_d = (int)(doy - (153 * mp + 2) / 5 + 1);
	r_m = (int)(mp < 10 ? mp + 3 : mp - 9);
	r_y = (int)(y + (r_m <= 2 ? 1 : 0));
}

int days_in(int p_y, int p_m) {
	static const int d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	if (p_m == 2 && ((p_y % 4 == 0 && p_y % 100 != 0) || p_y % 400 == 0)) {
		return 29;
	}
	return d[CLAMP(p_m, 1, 12) - 1];
}

// 0 Sunday .. 6 Saturday.
int weekday(int p_y, int p_m, int p_d) {
	return (int)(((days_from_civil(p_y, p_m, p_d) + 4) % 7 + 7) % 7);
}

int iso_weeks_in_year(int p_y) {
	auto p = [](int y) { return (y + y / 4 - y / 100 + y / 400) % 7; };
	return (p(p_y) == 4 || p(p_y - 1) == 3) ? 53 : 52;
}

// The ISO week of a date and the year that week belongs to.
void iso_week(int p_y, int p_m, int p_d, int &r_week, int &r_year) {
	const int wd = (weekday(p_y, p_m, p_d) + 6) % 7 + 1; // Monday 1 .. Sunday 7
	const int doy = (int)(days_from_civil(p_y, p_m, p_d) - days_from_civil(p_y, 1, 1)) + 1;
	int w = (doy - wd + 10) / 7;
	r_year = p_y;
	if (w < 1) {
		r_year = p_y - 1;
		w = iso_weeks_in_year(r_year);
	} else if (w > iso_weeks_in_year(p_y)) {
		w = 1;
		r_year = p_y + 1;
	}
	r_week = w;
}

// The Monday of an ISO week.
void week_start(int p_year, int p_week, int &r_y, int &r_m, int &r_d) {
	const int jan4 = (weekday(p_year, 1, 4) + 6) % 7; // 0 for a Monday
	const int64_t monday1 = days_from_civil(p_year, 1, 4) - jan4;
	civil_from_days(monday1 + 7 * (p_week - 1), r_y, r_m, r_d);
}

const char *MONTH_NAMES[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
const char *MONTH_NAMES_HU[] = { "janu\u00e1r", "febru\u00e1r", "m\u00e1rcius", "\u00e1prilis", "m\u00e1jus", "j\u00fanius", "j\u00falius", "augusztus", "szeptember", "okt\u00f3ber", "november", "december" };
const char *MONTH_NAMES_BG[] = { "\u044f\u043d\u0443\u0430\u0440\u0438", "\u0444\u0435\u0432\u0440\u0443\u0430\u0440\u0438", "\u043c\u0430\u0440\u0442", "\u0430\u043f\u0440\u0438\u043b", "\u043c\u0430\u0439", "\u044e\u043d\u0438", "\u044e\u043b\u0438", "\u0430\u0432\u0433\u0443\u0441\u0442", "\u0441\u0435\u043f\u0442\u0435\u043c\u0432\u0440\u0438", "\u043e\u043a\u0442\u043e\u043c\u0432\u0440\u0438", "\u043d\u043e\u0435\u043c\u0432\u0440\u0438", "\u0434\u0435\u043a\u0435\u043c\u0432\u0440\u0438" };
const char *WEEKDAY_SHORT[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

String two(int p_v) {
	return vformat("%02d", p_v);
}

String four(int p_v) {
	return vformat("%04d", p_v);
}

enum FieldKind {
	F_MONTH,
	F_DAY,
	F_YEAR,
	F_HOUR,
	F_MINUTE,
	F_SECOND,
	F_AMPM,
	F_WEEK,
	F_MONTHNAME,
};

struct FieldSpec {
	FieldKind kind;
	const char *part;
};

// How the fields of a date and time input are set out for a locale. Chrome follows its own (the operating system's) locale, whatever
// `lang` says: on an en-AU machine a date is dd/mm/yyyy and its time has am and pm. The tables are the ones format_date() uses.
String g_datetime_locale_override;

struct DateStyle {
	int order = 0; // 0 month day year, 1 day month year, 2 year month day
	String sep = "/";
	String joiner = ", "; // between the date and the time of datetime-local
	int ampm = 0; // 0 AM and PM, 1 am and pm, 2 a.m. and p.m.
	bool twelve = true; // a 12-hour clock with an AM/PM field; else 24 hours
	bool ampm_first = false; // the AM/PM field comes before the hour (Korean)
	String sep2; // between the second and third field of a date, where it is not `sep` (empty: `sep`)
	String trail; // after the last field of a date input (Hungarian "yyyy. mm. dd.", Bulgarian " \u0433.")
	// A month and a week input: which of the year and the other field comes first, the text before the first, between them and after the last
	// (the week field has the word for week before it, English "Week ", unless `week_lead` is off).
	bool month_year_first = false;
	String month_mid = " ", month_trail;
	bool week_year_first = false;
	String week_mid = ", ", week_trail;
	bool week_lead = true; // the week field has the word for week before it (not in Hungarian)
	int names = 0; // the month names: 0 English, 1 numbers (ja, zh), 2 Korean, 3 Hungarian, 4 Bulgarian
};

// The locale the fields follow, as "en_us".
String datetime_locale() {
	String l = g_datetime_locale_override;
	if (l.is_empty() && OS::get_singleton()) {
		l = OS::get_singleton()->get_environment("GODOT_HTML_UI_LOCALE"); // the harnesses ask for en_US, which the Chrome references are made with
		if (l.is_empty()) {
			l = OS::get_singleton()->get_locale();
		}
	}
	l = l.to_lower().replace("-", "_").get_slicec('.', 0).get_slicec('@', 0);
	if (l.is_empty() || l == "c" || l == "posix") {
		l = "en_us";
	}
	return l;
}

DateStyle date_style() {
	const String l = datetime_locale();
	const String lang = l.get_slicec('_', 0);
	auto in = [&](const char *p_list) {
		return (String(" ") + p_list + " ").contains(" " + lang + " ");
	};
	DateStyle st;
	// Chrome has the one English of the United States and the one of Great Britain, which every other English (en-AU, en-NZ, en-IE...) uses.
	const bool us = l == "en" || l == "en_us" || l == "en_ph";
	const bool mdy = us || lang == "fil";
	st.twelve = us || in("hi ar ko fil");
	if (in("ja zh ko hu lt sv")) {
		st.order = 2;
	} else if (mdy) {
		st.order = 0;
	} else {
		st.order = 1;
	}
	if (in("de ru pl cs sk fi nb no da tr uk bg ro hr sl et lv ko")) {
		st.sep = ".";
	} else if (in("nl sv lt")) {
		st.sep = "-";
	}
	// The joiner of a datetime-local: Chrome's patterns put a space, not ", ", between the date and the time in Japanese, Chinese, French and Swedish.
	if (in("ja zh fr sv")) {
		st.joiner = " ";
	}
	if (lang == "ko") {
		st.sep = ". ";
		st.trail = ".";
		st.joiner = ". ";
		st.ampm_first = true;
		st.month_year_first = true;
		st.month_mid = String::utf8("\uB144 ");
		st.week_year_first = true;
		st.week_trail = String::utf8("\uBC88\uC9F8 \uC8FC");
		st.names = 2;
	} else if (lang == "ja" || lang == "zh") {
		st.sep = "/";
		st.month_year_first = true;
		st.month_mid = String::utf8("\u5E74");
		st.month_trail = String::utf8("\u6708");
		st.week_year_first = true;
		st.week_mid = String::utf8(lang == "ja" ? "\u5E74\u7B2C" : " \u5E74\u7B2C ");
		st.week_trail = String::utf8(lang == "ja" ? "\u9031" : " \u5468");
		st.names = 1;
	} else if (lang == "hu") {
		st.sep = ". ";
		st.trail = ".";
		st.joiner = ". ";
		st.month_year_first = true;
		st.month_mid = ". ";
		st.week_mid = String::utf8(". h\u00E9t, ");
		st.week_lead = false;
		st.names = 3;
	} else if (lang == "bg") {
		st.trail = String::utf8(" \u0433.");
		st.joiner = String::utf8(" \u0433., ");
		st.month_trail = String::utf8(" \u0433.");
		st.week_trail = String::utf8(" \u0433.");
		st.names = 4;
	}
	st.ampm = lang == "en" && !us ? 1 : 0;
	return st;
}

// The name of a month in a month input's field (1 to 12): the locale's, where it is a short list (Chrome's month field shows "2026. december" in
// Hungarian, "12" in Japanese); every other language shows the English one.
String month_name(int p_month) {
	const int i = CLAMP(p_month, 1, 12) - 1;
	switch (date_style().names) {
		case 1:
			return two(i + 1);
		case 2:
			return itos(i + 1) + String::utf8("\uC6D4");
		case 3:
			return String::utf8(MONTH_NAMES_HU[i]);
		case 4:
			return String::utf8(MONTH_NAMES_BG[i]);
		default:
			return MONTH_NAMES[i];
	}
}

// Chrome's English of the United States capitalises the words of the file button ("Choose File"); its other Englishes, and the languages we
// have no words for, have "Choose file".
bool us_english() {
	const String l = datetime_locale();
	return l == "en" || l == "en_us";
}

// The day a calendar's week starts on (0 Sunday .. 6 Saturday), as Chrome has it from ICU for the locale: Sunday in the Americas, Japan, Korea,
// Israel, India, Thailand and a few others, Saturday in most of the Arab world and Iran, Monday elsewhere, which is every region without
// its own entry (en-AU, en-GB, Europe, China).
int first_weekday() {
	const String l = datetime_locale();
	const String lang = l.get_slicec('_', 0);
	String region = l.contains("_") ? l.get_slicec('_', 1).to_upper() : String();
	if (region.is_empty()) {
		static const char *const LIKELY[][2] = { { "en", "US" }, { "ar", "EG" }, { "fa", "IR" }, { "fil", "PH" }, { "he", "IL" }, { "hi", "IN" }, { "id", "ID" }, { "ja", "JP" }, { "ko", "KR" }, { "pt", "BR" }, { "th", "TH" } };
		for (const auto &p : LIKELY) {
			if (lang == p[0]) {
				region = p[1];
			}
		}
	}
	auto in = [&](const char *p_list) {
		return (String(" ") + p_list + " ").contains(" " + region + " ");
	};
	if (in("AF BH DJ DZ EG IQ IR JO KW LY OM QA SD SY")) {
		return 6;
	}
	if (in("AG AS BD BR BS BT BW BZ CA CO DM DO ET GT GU HK HN ID IL IN IS JM JP KE KH KR LA MH MM MO MT MX MZ NI NP PA PE PH PK PR PT PY SA SG SV TH TT TW UM US VE VI WS YE ZA ZW")) {
		return 0;
	}
	return 1;
}

// The words an empty date field and a week field show, as Chrome writes them in the language of the operating system (measured in Chrome 159
// with each language as its UI language; the languages whose date or week pattern has more to it than these words, and the right-to-left
// ones, are left out and show the English words). `week` is the text before the week number ("Week 07, 2026"), empty where the pattern is
// not that one.
struct DatePlaceholders {
	const char *lang;
	const char *day;
	const char *month;
	const char *year;
	const char *week;
};
const DatePlaceholders DATE_PLACEHOLDERS[] = {
	{ "de", "tt", "mm", "jjjj", "Woche " },
	{ "fr", "jj", "mm", "aaaa", "Semaine " },
	{ "es", "dd", "mm", "aaaa", "Semana " },
	{ "it", "gg", "mm", "aaaa", "Settimana " },
	{ "pt", "dd", "mm", "aaaa", "Semana " },
	{ "ca", "dd", "mm", "aaaa", "Setmana " },
	{ "nl", "dd", "mm", "jjjj", "Week " },
	{ "sv", "dd", "mm", "\u00e5\u00e5\u00e5\u00e5", "" },
	{ "da", "dd", "mm", "\u00e5\u00e5\u00e5\u00e5", "Uge " },
	{ "nb", "dd", "mm", "\u00e5\u00e5\u00e5\u00e5", "Uke " },
	{ "no", "dd", "mm", "\u00e5\u00e5\u00e5\u00e5", "Uke " },
	{ "fi", "pp", "kk", "vvvv", "Viikko " },
	{ "pl", "dd", "mm", "rrrr", "Tydzie\u0144 " },
	{ "cs", "dd", "mm", "rrrr", "" },
	{ "sk", "dd", "mm", "rrrr", "" },
	{ "hu", "nn", "hh", "\u00e9\u00e9\u00e9\u00e9", "" },
	{ "ro", "zz", "ll", "aaaa", "S\u0103pt\u0103m\u00e2na " },
	{ "hr", "dd", "mm", "gggg", "" },
	{ "sl", "dd", "mm", "llll", "" },
	{ "et", "pp", "kk", "aaaa", "N\u00e4dal " },
	{ "lv", "dd", "mm", "gggg", "" },
	{ "lt", "dd", "mm", "mmmm", "" },
	{ "tr", "gg", "aa", "yyyy", "" },
	{ "ru", "\u0434\u0434", "\u043c\u043c", "\u0433\u0433\u0433\u0433", "\u041d\u0435\u0434\u0435\u043b\u044f " },
	{ "uk", "\u0434\u0434", "\u043c\u043c", "\u0440\u0440\u0440\u0440", "\u0422\u0438\u0436\u0434\u0435\u043d\u044c " },
	{ "bg", "\u0434\u0434", "\u043c\u043c", "\u0433\u0433\u0433\u0433", "\u0421\u0435\u0434\u043c\u0438\u0446\u0430 " },
	{ "el", "\u03b7\u03b7", "\u03bc\u03bc", "\u03b5\u03b5\u03b5\u03b5", "\u0395\u03b2\u03b4\u03bf\u03bc\u03ac\u03b4\u03b1 " },
	{ "th", "\u0e27\u0e27", "\u0e14\u0e14", "\u0e1b\u0e1b\u0e1b\u0e1b", "\u0e2a\u0e31\u0e1b\u0e14\u0e32\u0e2b\u0e4c\u0e17\u0e35\u0e48 " },
	{ "vi", "dd", "mm", "yyyy", "Tu\u1ea7n " },
	{ "id", "dd", "mm", "tttt", "Minggu " },
	{ "ms", "dd", "mm", "yyyy", "Minggu " },
	{ "fil", "dd", "mm", "yyyy", "Linggo " },
	{ "ja", "\u65e5", "\u6708", " \u5e74 ", "" },
	{ "zh", "\u65e5", "\u6708", " \u5e74 ", "" },
	{ "ko", "\uc77c", "\uc6d4", "\uc5f0\ub3c4", "" },
};

// The text of a date placeholder, kind 0 day, 1 month, 2 year, 3 week (the prefix of a week field): the language's own words, then the
// project's translation of them (the TranslationServer's, with the context "HtmlUI date field" and the English word as the key).
String date_placeholder(int p_kind) {
	static const char *english[] = { "dd", "mm", "yyyy", "Week " };
	const String lang = datetime_locale().get_slicec('_', 0);
	String text = english[p_kind];
	for (const DatePlaceholders &dp : DATE_PLACEHOLDERS) {
		if (lang == dp.lang) {
			const char *own[] = { dp.day, dp.month, dp.year, dp.week };
			if (own[p_kind][0] != '\0') {
				text = String::utf8(own[p_kind]);
			}
			break;
		}
	}
	if (TranslationServer::get_singleton()) {
		text = String(TranslationServer::get_singleton()->translate(StringName(text), SNAME("HtmlUI date field")));
	}
	return text;
}

// The hours of the clock a field or a column has, and the hour of a day a time of it is.
int hour_min() {
	return date_style().twelve ? 1 : 0;
}
int hour_max() {
	return date_style().twelve ? 12 : 23;
}
int hour_to_24(int p_hour, int p_pm) {
	return date_style().twelve ? p_hour % 12 + (p_pm ? 12 : 0) : p_hour;
}
int hour_from_24(int p_hour) {
	return date_style().twelve ? (p_hour % 12 == 0 ? 12 : p_hour % 12) : p_hour;
}

// The words of the AM/PM field.
const char *ampm_word(int p_pm) {
	switch (date_style().ampm) {
		case 1:
			return p_pm ? "pm" : "am";
		case 2:
			return p_pm ? "p.m." : "a.m.";
		default:
			return p_pm ? "PM" : "AM";
	}
}

String input_type_of(const Dom &p_dom, NodeId p_node) {
	const String *t = p_dom.get_attribute(p_node, SNAME("type"));
	return t ? t->strip_edges().to_lower() : String("text");
}

// The editable fields of a type, left to right, and the text between them (separators[i] comes before field i; the last one
// after the last field).
void layout_of(const String &p_type, bool p_seconds, Vector<FieldSpec> &r_fields, Vector<String> &r_seps) {
	r_fields.clear();
	r_seps.clear();
	auto add = [&](FieldKind k, const char *part, const String &sep_before) {
		FieldSpec f;
		f.kind = k;
		f.part = part;
		r_fields.push_back(f);
		r_seps.push_back(sep_before);
	};
	if (p_type == "date" || p_type == "datetime-local") {
		const DateStyle ds = date_style();
		const FieldKind kinds[3][3] = { { F_MONTH, F_DAY, F_YEAR }, { F_DAY, F_MONTH, F_YEAR }, { F_YEAR, F_MONTH, F_DAY } };
		const char *parts[] = { "datetime-edit-month", "datetime-edit-day", "datetime-edit-year" };
		for (int i = 0; i < 3; i++) {
			const FieldKind k = kinds[ds.order][i];
			const int part = k == F_MONTH ? 0 : (k == F_DAY ? 1 : 2);
			add(k, parts[part], i == 0 ? String() : (i == 2 && !ds.sep2.is_empty() ? ds.sep2 : ds.sep));
		}
	}
	if (p_type == "datetime-local" || p_type == "time") {
		if (date_style().twelve && date_style().ampm_first) {
			add(F_AMPM, "datetime-edit-ampm", p_type == "time" ? String() : date_style().joiner);
			add(F_HOUR, "datetime-edit-hour", "");
			add(F_MINUTE, "datetime-edit-minute", ":");
			if (p_seconds) {
				add(F_SECOND, "datetime-edit-second", ":");
			}
			r_seps.push_back("");
			return;
		}
	}
	if (p_type == "datetime-local") {
		add(F_HOUR, "datetime-edit-hour", date_style().joiner);
		add(F_MINUTE, "datetime-edit-minute", ":");
		if (p_seconds) {
			add(F_SECOND, "datetime-edit-second", ":");
		}
		if (date_style().twelve) {
			add(F_AMPM, "datetime-edit-ampm", String::chr(0x202F)); // CLDR's narrow no-break space before AM and PM
		}
	}
	if (p_type == "time") {
		add(F_HOUR, "datetime-edit-hour", "");
		add(F_MINUTE, "datetime-edit-minute", ":");
		if (p_seconds) {
			add(F_SECOND, "datetime-edit-second", ":");
		}
		if (date_style().twelve) {
			add(F_AMPM, "datetime-edit-ampm", String::chr(0x202F));
		}
	}
	String trail;
	if (p_type == "date") {
		trail = date_style().trail;
	}
	if (p_type == "month") {
		const DateStyle ds = date_style();
		if (ds.month_year_first) {
			add(F_YEAR, "datetime-edit-year", "");
			add(F_MONTHNAME, "datetime-edit-month", ds.month_mid);
		} else {
			add(F_MONTHNAME, "datetime-edit-month", "");
			add(F_YEAR, "datetime-edit-year", ds.month_mid);
		}
		trail = ds.month_trail;
	}
	if (p_type == "week") {
		const DateStyle ds = date_style();
		if (ds.week_year_first) {
			add(F_YEAR, "datetime-edit-year", "");
			add(F_WEEK, "datetime-edit-week", ds.week_mid);
		} else {
			add(F_WEEK, "datetime-edit-week", ds.week_lead ? date_placeholder(3) : String());
			add(F_YEAR, "datetime-edit-year", ds.week_mid);
		}
		trail = ds.week_trail;
	}
	r_seps.push_back(trail);
}

// The strings a field's width is the widest of (Blink's DateTimeNumericFieldElement::MaximumWidth: the placeholder and the largest
// value; a symbolic field takes its widest symbol), '|' between them.
String widest_candidates(FieldKind p_k) {
	switch (p_k) {
		case F_MONTH:
			return date_placeholder(1) + "|12";
		case F_DAY:
			return date_placeholder(0) + "|31";
		case F_YEAR:
			return date_placeholder(2) + "|275760";
		case F_HOUR:
			return date_style().twelve ? "--|12" : "--|23";
		case F_MINUTE:
		case F_SECOND:
			return "--|59";
		case F_AMPM:
			return String("--|") + ampm_word(0) + "|" + ampm_word(1);
		case F_WEEK:
			return "--|53";
		case F_MONTHNAME: {
			String r = "mmmm";
			for (int i = 1; i <= 12; i++) {
				r += "|" + month_name(i);
			}
			return r;
		}
	}
	return String();
}

int field_min(FieldKind p_k) {
	if (p_k == F_HOUR) {
		return hour_min();
	}
	return (p_k == F_MINUTE || p_k == F_SECOND || p_k == F_AMPM) ? 0 : 1;
}

int field_max(FieldKind p_k, int p_year, int p_month) {
	switch (p_k) {
		case F_MONTH:
		case F_MONTHNAME:
			return 12;
		case F_DAY:
			return days_in(p_year > 0 ? p_year : 2000, p_month > 0 ? p_month : 1);
		case F_YEAR:
			return 9999;
		case F_HOUR:
			return hour_max();
		case F_MINUTE:
		case F_SECOND:
			return 59;
		case F_AMPM:
			return 1;
		case F_WEEK:
			return iso_weeks_in_year(p_year > 0 ? p_year : 2000);
	}
	return 0;
}

// p_type: a week and a month input show dashes in their year (Chrome: "Week --, ----"), a date input "yyyy".
String field_text(FieldKind p_k, int p_v, const String &p_type = String()) {
	if (p_v < 0) {
		switch (p_k) {
			case F_MONTH:
				return date_placeholder(1);
			case F_DAY:
				return date_placeholder(0);
			case F_YEAR:
				return (p_type == "week" || p_type == "month") ? String("----") : date_placeholder(2);
			case F_HOUR:
				return "--";
			case F_MINUTE:
				return "--";
			case F_SECOND:
				return "--";
			case F_AMPM:
				return "--"; // (Chrome shows "--:-- --" in an empty time field; the room for AM and PM is the field's, not its text's)
			case F_WEEK:
				return "--";
			case F_MONTHNAME: {
				int longest = 0;
				for (int i = 1; i <= 12; i++) {
					longest = MAX(longest, month_name(i).length());
				}
				return String("-").repeat(longest); // as many dashes as the longest month name has letters
			}
		}
	}
	switch (p_k) {
		case F_MONTH:
		case F_DAY:
		case F_WEEK:
		case F_HOUR:
		case F_MINUTE:
		case F_SECOND:
			return two(p_v);
		case F_YEAR:
			return four(p_v);
		case F_AMPM:
			return ampm_word(p_v);
		case F_MONTHNAME:
			return month_name(p_v);
	}
	return String();
}

int field_index(const Vector<FieldSpec> &p_fields, FieldKind p_k) {
	for (int i = 0; i < p_fields.size(); i++) {
		if (p_fields[i].kind == p_k) {
			return i;
		}
	}
	return -1;
}

// A value string from the fields, or "" while one is missing.
String compose(const String &p_type, const Vector<FieldSpec> &p_fields, const Vector<int> &p_vals, bool p_seconds) {
	auto get = [&](FieldKind k) {
		const int i = field_index(p_fields, k);
		return i >= 0 && i < p_vals.size() ? p_vals[i] : -1;
	};
	for (int v : p_vals) {
		if (v < 0) {
			return String();
		}
	}
	const int y = get(F_YEAR);
	String date, time;
	if (p_type == "date" || p_type == "datetime-local") {
		const int m = get(F_MONTH);
		const int d = MIN(get(F_DAY), days_in(y, m));
		date = four(y) + "-" + two(m) + "-" + two(d);
	}
	if (p_type == "time" || p_type == "datetime-local") {
		int h = hour_to_24(get(F_HOUR), get(F_AMPM) > 0);
		time = two(h) + ":" + two(get(F_MINUTE));
		if (p_seconds) {
			time += ":" + two(MAX(0, get(F_SECOND)));
		}
	}
	if (p_type == "date") {
		return date;
	}
	if (p_type == "time") {
		return time;
	}
	if (p_type == "datetime-local") {
		return date + "T" + time;
	}
	if (p_type == "month") {
		return four(y) + "-" + two(get(F_MONTHNAME));
	}
	if (p_type == "week") {
		return four(y) + "-W" + two(get(F_WEEK));
	}
	return String();
}

// The fields of a value string (-1 for a value that is not one).
void decompose(const String &p_type, const Vector<FieldSpec> &p_fields, const String &p_value, Vector<int> &r_vals) {
	r_vals.resize(p_fields.size());
	for (int i = 0; i < r_vals.size(); i++) {
		r_vals.write[i] = -1;
	}
	if (p_value.is_empty()) {
		return;
	}
	auto set = [&](FieldKind k, int v) {
		const int i = field_index(p_fields, k);
		if (i >= 0) {
			r_vals.write[i] = v;
		}
	};
	String date = p_value, time;
	if (p_type == "datetime-local") {
		const int t = p_value.find("T") >= 0 ? p_value.find("T") : p_value.find(" ");
		if (t < 0) {
			return;
		}
		date = p_value.substr(0, t);
		time = p_value.substr(t + 1);
	} else if (p_type == "time") {
		time = p_value;
		date = String();
	}
	if (p_type == "date" || p_type == "datetime-local") {
		if (date.length() != 10) {
			return;
		}
		set(F_YEAR, date.substr(0, 4).to_int());
		set(F_MONTH, date.substr(5, 2).to_int());
		set(F_DAY, date.substr(8, 2).to_int());
	}
	if (p_type == "time" || p_type == "datetime-local") {
		if (time.length() < 5) {
			return;
		}
		const int h = time.substr(0, 2).to_int();
		set(F_HOUR, hour_from_24(h));
		set(F_AMPM, h >= 12 ? 1 : 0);
		set(F_MINUTE, time.substr(3, 2).to_int());
		if (time.length() >= 8) {
			set(F_SECOND, time.substr(6, 2).to_int());
		}
	}
	if (p_type == "month" && p_value.length() == 7) {
		set(F_YEAR, p_value.substr(0, 4).to_int());
		set(F_MONTHNAME, p_value.substr(5, 2).to_int());
	}
	if (p_type == "week" && p_value.length() == 8) {
		set(F_YEAR, p_value.substr(0, 4).to_int());
		set(F_WEEK, p_value.substr(6, 2).to_int());
	}
}

bool with_seconds(const Dom &p_dom, NodeId p_node) {
	const String *step = p_dom.get_attribute(p_node, SNAME("step"));
	if (step && step->strip_edges().is_valid_float() && step->strip_edges().to_float() < 60.0f) {
		return true;
	}
	const String *v = p_dom.get_attribute(p_node, SNAME("value"));
	return v && ((v->find(":") >= 0 && v->substr(v->find(":") + 1).find(":") >= 0));
}

// ---- Colour ----

String hex_of(const Color &p_c) {
	return "#" + p_c.to_html(false);
}

// `<input type=color alpha>` (task 644): the value carries the opacity as #rrggbbaa; `colorspace="display-p3"` writes it as
// color(display-p3 r g b / a), the components being the colour's own channels in that space.
bool color_has_alpha(const Dom &p_dom, NodeId p_node) {
	return p_dom.has_attribute(p_node, SNAME("alpha"));
}

bool color_is_p3(const Dom &p_dom, NodeId p_node) {
	const String *cs = p_dom.get_attribute(p_node, SNAME("colorspace"));
	return cs && cs->strip_edges().to_lower() == "display-p3";
}

String component_text(float p_v) {
	String t = String::num(CLAMP(p_v, 0.0f, 1.0f), 4);
	if (t.contains(".")) {
		t = t.rstrip("0").rstrip(".");
	}
	return t;
}

// The value the colour is written as, for the element's alpha and colorspace attributes.
String color_text(const Dom &p_dom, NodeId p_node, const Color &p_c) {
	const bool alpha = color_has_alpha(p_dom, p_node);
	if (color_is_p3(p_dom, p_node)) {
		String t = "color(display-p3 " + component_text(p_c.r) + " " + component_text(p_c.g) + " " + component_text(p_c.b);
		if (alpha) {
			t += " / " + component_text(p_c.a);
		}
		return t + ")";
	}
	Color c = p_c;
	if (!alpha) {
		c.a = 1.0f;
	}
	return "#" + c.to_html(alpha);
}

bool parse_hex_color(const String &p_value, Color &r_c, bool p_alpha = false) {
	const int len = p_value.length();
	if (!(len == 7 || (p_alpha && len == 9)) || p_value[0] != '#' || !p_value.substr(1).is_valid_hex_number(false)) {
		return false;
	}
	r_c = Color::html(p_value);
	return true;
}

// The element's value as a colour (opaque black when it is none), for its alpha and colorspace attributes.
Color color_of_value(const Dom &p_dom, NodeId p_node, const String &p_value) {
	const bool alpha = color_has_alpha(p_dom, p_node);
	const String v = p_value.strip_edges().to_lower();
	Color c(0, 0, 0, 1);
	if (color_is_p3(p_dom, p_node) && v.begins_with("color(display-p3 ") && v.ends_with(")")) {
		String body = v.substr(17, v.length() - 18);
		float a = 1.0f;
		const int slash = body.find("/");
		if (slash >= 0) {
			a = body.substr(slash + 1).strip_edges().to_float();
			body = body.substr(0, slash);
		}
		const Vector<String> parts = body.strip_edges().split(" ", false);
		if (parts.size() == 3) {
			return Color(CLAMP(parts[0].to_float(), 0.0f, 1.0f), CLAMP(parts[1].to_float(), 0.0f, 1.0f), CLAMP(parts[2].to_float(), 0.0f, 1.0f), alpha ? CLAMP(a, 0.0f, 1.0f) : 1.0f);
		}
		return c;
	}
	if (!parse_hex_color(v, c, alpha)) {
		return Color(0, 0, 0, 1);
	}
	return c;
}

// The paint of a swatch or preview in `style`: a plain colour, or over a chequerboard when the colour can be see-through.
String color_paint_style(const Dom &p_dom, NodeId p_node, const Color &p_c) {
	String css;
	if (color_is_p3(p_dom, p_node)) {
		css = "color(display-p3 " + component_text(p_c.r) + " " + component_text(p_c.g) + " " + component_text(p_c.b) + " / " + component_text(p_c.a) + ")";
	} else {
		css = "#" + p_c.to_html(true);
	}
	if (!color_has_alpha(p_dom, p_node)) {
		return "background-color:" + hex_of(p_c);
	}
	return "background-image:linear-gradient(" + css + "," + css + "),repeating-conic-gradient(#cccccc 0% 25%,#ffffff 0% 50%);background-size:100% 100%,8px 8px;background-color:transparent";
}

const char *PALETTE[] = { "#ff0000", "#ff8800", "#ffee00", "#22bb33", "#0099ff", "#3344dd", "#aa33cc", "#ffffff", "#888888", "#000000" };

String dom_text(const Dom &p_dom, NodeId p_node, const char *p_attr) {
	const String *v = p_dom.get_attribute(p_node, StringName(p_attr));
	return v ? *v : String();
}

} // namespace

bool FormControls::is_us_english() {
	return us_english();
}

void FormControls::set_datetime_locale_override(const String &p_locale) {
	g_datetime_locale_override = p_locale;
}

// ---------------------------------------------------------------------------------------------------------------------
// Parts of the inputs

void FormControls::_sync_datetime(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	const String type = input_type_of(dom, p_node);
	const bool seconds = with_seconds(dom, p_node);
	Vector<FieldSpec> fields;
	Vector<String> seps;
	layout_of(type, seconds, fields, seps);
	// datetime-edit [text, field, text, field, ... text], the indicator, the picker.
	Vector<PartSpec> specs;
	PartSpec edit = { "datetime-edit", -1 };
	specs.push_back(edit);
	for (int i = 0; i < fields.size(); i++) {
		PartSpec t = { "datetime-edit-text", 0 };
		specs.push_back(t);
		PartSpec f = { fields[i].part, 0 };
		specs.push_back(f);
	}
	PartSpec tail = { "datetime-edit-text", 0 };
	specs.push_back(tail);
	PartSpec indicator = { "calendar-picker-indicator", -1 };
	specs.push_back(indicator);
	PartSpec picker = { "picker", -1 };
	specs.push_back(picker);
	LocalVector<NodeId> ids;
	_ensure_parts(p_view, p_node, specs.ptr(), specs.size(), ids);
	State &st = _state(dom, p_node);
	// The fields follow the value when the page changed it.
	const String value = dom_text(dom, p_node, "value");
	if (st.dt_fields.size() != fields.size() || value != st.dt_last_value) {
		decompose(type, fields, value, st.dt_fields);
		st.dt_last_value = value;
		st.dt_active = CLAMP(st.dt_active, 0, MAX(0, fields.size() - 1));
	}
	const bool focused = p_view._alive(p_view.focused) && p_view.focused.id == p_node;
	for (int i = 0; i < fields.size(); i++) {
		const NodeId text = ids[1 + i * 2];
		const NodeId field = ids[2 + i * 2];
		const String t = seps[i].is_empty() ? String::chr(0x200B) : seps[i]; // an empty one still has a line, for the baseline
		// A separator and a field are text of their own.
		const NodeId tt = [&]() {
			for (NodeId c = dom.get(text).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
				if (dom.get(c).type == NODE_TEXT) {
					return c;
				}
			}
			const NodeId n = dom.create_text(String());
			dom.get_mut(n).internal = true;
			dom.append_child(text, n);
			return n;
		}();
		if (dom.get(tt).text != t) {
			dom.set_text(tt, t);
		}
		const String ft = (st.dt_active == i && !st.dt_typed.is_empty() && focused) ? st.dt_typed : field_text(fields[i].kind, st.dt_fields[i], type);
		NodeId fn = INVALID_NODE;
		for (NodeId c = dom.get(field).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).type == NODE_TEXT) {
				fn = c;
			}
		}
		if (fn == INVALID_NODE) {
			fn = dom.create_text(ft);
			dom.get_mut(fn).internal = true;
			dom.append_child(field, fn);
		} else if (dom.get(fn).text != ft) {
			dom.set_text(fn, ft);
		}
		const bool active = focused && st.dt_active == i;
		if (((dom.get(field).state & STATE_FOCUS) != 0) != active) {
			dom.set_state(field, STATE_FOCUS | STATE_FOCUS_VISIBLE, active);
		}
		// What the field must have room for, whatever it shows: layout measures these in the field's font (box_tree.cpp, datetime_edit_slack).
		const String widest = widest_candidates(fields[i].kind);
		const String *have = dom.get_attribute(field, SNAME("data-godot-widest"));
		if (!have || *have != widest) {
			dom.set_attribute(field, SNAME("data-godot-widest"), widest);
		}
		const bool empty = st.dt_fields[i] < 0;
		if (dom.has_attribute(field, SNAME("data-godot-empty")) != empty) {
			if (empty) {
				dom.set_attribute(field, SNAME("data-godot-empty"), String());
			} else {
				dom.remove_attribute(field, SNAME("data-godot-empty"));
			}
		}
	}
	// The area is as wide as the widest values its fields can hold, not the ones shown (Blink sizes a year for six digits and a
	// month name for "September"): layout puts the room the shown ones leave after the last field.
	// The last separator: the text after the last field (Hungarian's "." after the day), mostly nothing.
	{
		const NodeId last = ids[1 + fields.size() * 2];
		const String t = seps.size() > fields.size() && !seps[fields.size()].is_empty() ? seps[fields.size()] : String::chr(0x200B);
		NodeId ln = INVALID_NODE;
		for (NodeId c = dom.get(last).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			ln = dom.get(c).type == NODE_TEXT ? c : ln;
		}
		if (ln == INVALID_NODE) {
			ln = dom.create_text(t);
			dom.get_mut(ln).internal = true;
			dom.append_child(last, ln);
		} else if (dom.get(ln).text != t) {
			dom.set_text(ln, t);
		}
	}
	const bool open = popup_node == p_node;
	const NodeId pk = ids[ids.size() - 1];
	set_picker_open(dom, pk, open);
}

String FormControls::color_value(const Dom &p_dom, NodeId p_node) {
	return color_text(p_dom, p_node, color_of_value(p_dom, p_node, dom_text(p_dom, p_node, "value")));
}

void FormControls::_sync_color(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	static const PartSpec specs[] = { { "color-swatch-wrapper", -1 }, { "color-swatch", 0 }, { "picker", -1 } };
	LocalVector<NodeId> ids;
	_ensure_parts(p_view, p_node, specs, 3, ids);
	const Color c = color_of_value(dom, p_node, dom_text(dom, p_node, "value"));
	_set_part_style(p_view, ids[1], color_paint_style(dom, p_node, c));
	State &st = _state(dom, p_node);
	if (!(popup_node == p_node)) {
		st.col_a = c.a;
		// The picker's hue, saturation and value follow the value while it is closed.
		float h, s, v;
		h = c.get_h();
		s = c.get_s();
		v = c.get_v();
		if (!(s == 0.0f || v == 0.0f)) {
			st.col_h = h;
		}
		st.col_s = s;
		st.col_v = v;
	}
	const bool open = popup_node == p_node;
	set_picker_open(dom, ids[2], open);
}

// What a file input asks for (task 644): "open" (a file or files, the default), "save" (a path to write, it need not exist) or
// "folder" (a folder, as `webkitdirectory` asks). The attribute is `file-mode`; `webkitdirectory` is the browsers' own word for folder.
static String file_mode_of(const Dom &p_dom, NodeId p_node) {
	const String *m = p_dom.get_attribute(p_node, SNAME("file-mode"));
	if (m) {
		const String v = m->strip_edges().to_lower();
		if (v == "save" || v == "folder") {
			return v;
		}
		return "open";
	}
	return p_dom.has_attribute(p_node, SNAME("webkitdirectory")) ? String("folder") : String("open");
}

void FormControls::_sync_file(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	static const PartSpec specs[] = { { "file-selector-button", -1 }, { "file-label", -1 } };
	LocalVector<NodeId> ids;
	_ensure_parts(p_view, p_node, specs, 2, ids);
	auto set_text = [&](NodeId part, const String &t) {
		NodeId tn = INVALID_NODE;
		for (NodeId c = dom.get(part).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).type == NODE_TEXT) {
				tn = c;
			}
		}
		if (tn == INVALID_NODE) {
			tn = dom.create_text(t);
			dom.get_mut(tn).internal = true;
			dom.append_child(part, tn);
		} else if (dom.get(tn).text != t) {
			dom.set_text(tn, t);
		}
	};
	const Vector<String> files = get_files(p_node);
	const bool multiple = dom.has_attribute(p_node, SNAME("multiple"));
	const String mode = file_mode_of(dom, p_node);
	if (mode == "folder") {
		set_text(ids[0], us_english() ? "Choose Folder" : "Choose folder");
	} else if (mode == "save") {
		set_text(ids[0], us_english() ? "Save As" : "Save as");
	} else {
		set_text(ids[0], us_english() ? (multiple ? "Choose Files" : "Choose File") : (multiple ? "Choose files" : "Choose file")); // Chrome 159's words
	}
	String label = mode == "folder" ? "No folder chosen" : "No file chosen";
	if (files.size() == 1) {
		label = files[0].rstrip("/\\").get_file();
	} else if (files.size() > 1) {
		label = itos(files.size()) + " files";
	}
	set_text(ids[1], label);
}

// ---------------------------------------------------------------------------------------------------------------------
// Date and time: editing the fields

void FormControls::_set_datetime_value(HtmlView &p_view, NodeId p_node, const String &p_value) {
	Dom &dom = p_view.dom;
	const String before = dom_text(dom, p_node, "value");
	State &st = _state(dom, p_node);
	if (p_value != st.dt_last_value || st.dt_fields.is_empty()) {
		// The fields are made from the value unless the user is part way through typing one (then they are what the value is made of).
		const String type = input_type_of(dom, p_node);
		Vector<FieldSpec> fields;
		Vector<String> seps;
		layout_of(type, with_seconds(dom, p_node), fields, seps);
		if (!p_value.is_empty() || st.dt_fields.size() != fields.size()) {
			decompose(type, fields, p_value, st.dt_fields);
		}
	}
	st.dt_last_value = p_value;
	if (p_value == before) {
		return;
	}
	if (p_value.is_empty()) {
		dom.remove_attribute(p_node, SNAME("value"));
	} else {
		dom.set_attribute(p_node, SNAME("value"), p_value);
	}
	_touch(p_view, p_node);
	p_view._fire("input", p_node, true, false);
	p_view._fire("change", p_node, true, false);
}

bool FormControls::_datetime_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	const String type = input_type_of(dom, p_node);
	const bool seconds = with_seconds(dom, p_node);
	Vector<FieldSpec> fields;
	Vector<String> seps;
	layout_of(type, seconds, fields, seps);
	State &st = _state(dom, p_node);
	if (st.dt_fields.size() != fields.size()) {
		decompose(type, fields, dom_text(dom, p_node, "value"), st.dt_fields);
	}
	const Key kc = p_event->get_keycode();
	if (kc == Key::SPACE || kc == Key::F4 || (kc == Key::DOWN && p_event->is_alt_pressed())) {
		_open_picker(p_view, p_node);
		return true;
	}
	if (st.dt_active >= fields.size()) {
		st.dt_active = fields.size() - 1;
	}
	const int a = st.dt_active;
	const FieldKind kind = fields[a].kind;
	auto year_of = [&]() {
		const int yi = field_index(fields, F_YEAR);
		return yi >= 0 ? st.dt_fields[yi] : -1;
	};
	auto month_of = [&]() {
		int mi = field_index(fields, F_MONTH);
		if (mi < 0) {
			mi = field_index(fields, F_MONTHNAME);
		}
		return mi >= 0 ? st.dt_fields[mi] : -1;
	};
	auto commit = [&](bool p_clear_typed = true) {
		if (p_clear_typed) {
			st.dt_typed = String();
		}
		_set_datetime_value(p_view, p_node, compose(type, fields, st.dt_fields, seconds));
		_sync_datetime(p_view, p_node);
		p_view.queue_update();
	};
	auto set_field = [&](int v) {
		st.dt_fields.write[a] = v;
		// A day past the end of the month falls back.
		const int di = field_index(fields, F_DAY);
		if (di >= 0 && st.dt_fields[di] > 0) {
			st.dt_fields.write[di] = MIN(st.dt_fields[di], days_in(year_of() > 0 ? year_of() : 2000, month_of() > 0 ? month_of() : 1));
		}
		commit();
	};
	switch (kc) {
		case Key::LEFT:
			if (a > 0) {
				st.dt_active--;
				st.dt_typed = String();
				_sync_datetime(p_view, p_node);
			}
			return true;
		case Key::RIGHT:
			if (a < fields.size() - 1) {
				st.dt_active++;
				st.dt_typed = String();
				_sync_datetime(p_view, p_node);
			}
			return true;
		case Key::UP:
		case Key::DOWN: {
			const int dir = kc == Key::UP ? 1 : -1;
			const int mn = field_min(kind), mx = field_max(kind, year_of(), month_of());
			int v = st.dt_fields[a];
			if (v < 0) {
				v = dir > 0 ? mn : mx;
			} else {
				v += dir;
				if (v > mx) {
					v = mn;
				} else if (v < mn) {
					v = mx;
				}
			}
			set_field(v);
			return true;
		}
		case Key::BACKSPACE:
		case Key::KEY_DELETE:
			st.dt_fields.write[a] = -1;
			commit();
			return true;
		case Key::ENTER:
		case Key::KP_ENTER:
			return false; // Implicit submission.
		case Key::TAB:
			return false;
		default:
			break;
	}
	const char32_t u = p_event->get_unicode();
	if (p_event->is_ctrl_pressed() || p_event->is_meta_pressed() || p_event->is_alt_pressed()) {
		return false;
	}
	if (kind == F_AMPM) {
		if (u == 'a' || u == 'A') {
			set_field(0);
		} else if (u == 'p' || u == 'P') {
			set_field(1);
		}
		return u != 0;
	}
	if (u >= '0' && u <= '9') {
		st.dt_typed += String::chr(u);
		const int v = st.dt_typed.to_int();
		const int mx = field_max(kind, year_of(), month_of());
		const int digits = kind == F_YEAR ? 4 : 2;
		bool done = st.dt_typed.length() >= digits;
		if (kind != F_YEAR && v * 10 > mx) {
			done = true; // No second digit could still fit.
		}
		if (kind != F_YEAR && v > mx) {
			st.dt_typed = String::chr(u); // Start again with this digit.
			if ((int)(u - '0') > mx) {
				return true;
			}
			done = (int)(u - '0') * 10 > mx;
		}
		const int value = st.dt_typed.to_int();
		if (value < field_min(kind) && kind != F_YEAR) {
			// "0" so far: a second digit makes the number; a field that cannot end here waits for it.
			if (done) {
				st.dt_typed = String();
			}
			_sync_datetime(p_view, p_node);
			return true;
		}
		if (kind == F_YEAR) {
			st.dt_fields.write[a] = MAX(1, value);
			if (done) {
				commit();
				if (a < fields.size() - 1) {
					st.dt_active++;
				}
			}
			_sync_datetime(p_view, p_node);
			return true;
		}
		st.dt_fields.write[a] = value;
		const int di = field_index(fields, F_DAY);
		if (di >= 0 && st.dt_fields[di] > 0) {
			st.dt_fields.write[di] = MIN(st.dt_fields[di], days_in(year_of() > 0 ? year_of() : 2000, month_of() > 0 ? month_of() : 1));
		}
		if (done) {
			commit();
			if (a < fields.size() - 1) {
				st.dt_active++;
			}
		} else {
			commit(false);
		}
		_sync_datetime(p_view, p_node);
		return true;
	}
	return u != 0 && u >= 32; // Letters do nothing but are not passed on.
}

// ---------------------------------------------------------------------------------------------------------------------
// The pickers

void FormControls::_open_picker(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if ((dom.get(p_node).state & STATE_DISABLED) || dom.has_attribute(p_node, SNAME("disabled")) || dom.has_attribute(p_node, SNAME("readonly"))) {
		return;
	}
	if (popup_node != INVALID_NODE) {
		close_popup(p_view);
	}
	const Kind kind = kind_of(dom, p_node);
	State &st = _state(dom, p_node);
	popup_node = p_node;
	popup_generation = dom.get(p_node).generation;
	popup_highlight = INVALID_NODE;
	p_view._ui_sound(ComputedStyle::SOUND_OPEN, p_node);
	if (kind == KIND_DATETIME) {
		const String type = input_type_of(dom, p_node);
		Vector<FieldSpec> fields;
		Vector<String> seps;
		layout_of(type, with_seconds(dom, p_node), fields, seps);
		decompose(type, fields, dom_text(dom, p_node, "value"), st.dt_fields);
		auto get = [&](FieldKind k, int def) {
			const int i = field_index(fields, k);
			return i >= 0 && st.dt_fields[i] >= 0 ? st.dt_fields[i] : def;
		};
		const OS::DateTime now = OS::get_singleton()->get_datetime();
		st.pk_year = get(F_YEAR, now.year);
		if (type == "week") {
			int w = get(F_WEEK, -1);
			int wy = st.pk_year;
			if (w < 0) {
				iso_week(now.year, now.month, now.day, w, wy);
			}
			week_start(wy, w, st.pk_year, st.pk_month, st.pk_day);
		} else if (type == "month") {
			st.pk_month = get(F_MONTHNAME, now.month);
			st.pk_day = 1;
		} else {
			st.pk_month = get(F_MONTH, now.month);
			st.pk_day = MIN(get(F_DAY, now.day), days_in(st.pk_year, st.pk_month));
		}
		const int h = get(F_HOUR, 12);
		st.pk_hour = h;
		st.pk_minute = get(F_MINUTE, 0);
		st.pk_column = 0;
		st.pk_months = false;
		st.pk_hour = h;
	}
	dom.set_state(p_node, STATE_OPEN, true);
	const NodeId picker = _find_part(dom, p_node, HTML_FORM_PART("picker"));
	if (picker != INVALID_NODE) {
		set_picker_open(dom, picker, true);
	}
	_rebuild_picker(p_view, p_node);
	popup_scroll_pending = true;
	p_view.queue_update();
}

void FormControls::_rebuild_picker(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	const NodeId picker = _find_part(dom, p_node, HTML_FORM_PART("picker"));
	if (picker == INVALID_NODE) {
		return;
	}
	State &st = _state(dom, p_node);
	// The picker's content is made again each time it changes: a handful of elements.
	LocalVector<NodeId> doomed;
	for (NodeId c = dom.get(picker).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		doomed.push_back(c);
	}
	for (NodeId c : doomed) {
		p_view.notify_subtree_removed(c);
		dom.destroy_subtree(c);
	}
	auto make = [&](NodeId parent, const char *name, const String &text = String(), const String &action = String()) {
		const NodeId n = dom.create_internal(parent, StringName(String("-godot-pe-") + name));
		if (!text.is_empty()) {
			const NodeId t = dom.create_text(text);
			dom.get_mut(t).internal = true;
			dom.append_child(n, t);
		}
		if (!action.is_empty()) {
			dom.set_attribute(n, SNAME("data-godot-action"), action);
		}
		return n;
	};
	const Kind kind = kind_of(dom, p_node);
	if (kind == KIND_COLOR) {
		Color hue;
		hue.set_hsv(st.col_h, 1.0f, 1.0f);
		const NodeId area = make(picker, "color-area", String(), "area");
		dom.set_attribute(area, SNAME("style"), "background-color:" + hex_of(hue));
		const NodeId handle = make(area, "color-area-handle");
		dom.set_attribute(handle, SNAME("style"), vformat("left:%s%%;top:%s%%", String::num(st.col_s * 100.0f, 2), String::num((1.0f - st.col_v) * 100.0f, 2)));
		const NodeId hue_bar = make(picker, "color-hue", String(), "hue");
		const NodeId hue_handle = make(hue_bar, "color-hue-handle");
		dom.set_attribute(hue_handle, SNAME("style"), vformat("left:%s%%", String::num(st.col_h * 100.0f, 2)));
		Color cur;
		cur.set_hsv(st.col_h, st.col_s, st.col_v);
		const bool alpha = color_has_alpha(dom, p_node);
		cur.a = alpha ? st.col_a : 1.0f;
		if (alpha) {
			// From see-through to the colour, over the chequerboard.
			const String opaque = "#" + cur.to_html(false);
			const NodeId alpha_bar = make(picker, "color-alpha", String(), "alpha");
			dom.set_attribute(alpha_bar, SNAME("style"), "background-image:linear-gradient(to right," + opaque + "00," + opaque + "),repeating-conic-gradient(#cccccc 0% 25%,#ffffff 0% 50%);background-size:100% 100%,8px 8px");
			const NodeId alpha_handle = make(alpha_bar, "color-alpha-handle");
			dom.set_attribute(alpha_handle, SNAME("style"), vformat("left:%s%%", String::num(st.col_a * 100.0f, 2)));
		}
		const NodeId row = make(picker, "color-row");
		const NodeId preview = make(row, "color-preview");
		dom.set_attribute(preview, SNAME("style"), color_paint_style(dom, p_node, cur));
		make(row, "color-hex", color_text(dom, p_node, cur));
		const NodeId palette = make(picker, "color-palette");
		for (const char *c : PALETTE) {
			const NodeId sw = make(palette, "color-palette-swatch", String(), String("color:") + c);
			dom.set_attribute(sw, SNAME("style"), String("background-color:") + c);
		}
		return;
	}
	const String type = input_type_of(dom, p_node);
	const bool has_date = type == "date" || type == "datetime-local" || type == "week";
	const bool has_time = type == "time" || type == "datetime-local";
	Vector<FieldSpec> fields;
	Vector<String> seps;
	layout_of(type, with_seconds(dom, p_node), fields, seps);
	auto field_value = [&](FieldKind k) {
		const int i = field_index(fields, k);
		return i >= 0 && i < st.dt_fields.size() ? st.dt_fields[i] : -1;
	};
	if (type == "month" || (has_date && st.pk_months)) {
		// The year's twelve months: a month input's own picker, and what the date picker's month drop-down opens.
		const bool pick_for_date = type != "month";
		const NodeId header = make(picker, "calendar-header");
		make(header, "calendar-title", itos(st.pk_year));
		make(header, "calendar-prev", String(), "year-prev");
		make(header, "calendar-next", String(), "year-next");
		const NodeId grid = make(picker, "calendar-month-grid");
		for (int m = 1; m <= 12; m++) {
			const NodeId cell = make(grid, "calendar-month", String(MONTH_NAMES[m - 1]).substr(0, 3), (pick_for_date ? "pick-month:" : "month:") + itos(m));
			const bool selected = pick_for_date ? m == st.pk_month : (field_value(F_MONTHNAME) == m && field_value(F_YEAR) == st.pk_year);
			dom.set_state(cell, STATE_SELECTED, selected);
			dom.set_state(cell, STATE_FOCUS | STATE_FOCUS_VISIBLE, m == st.pk_month);
		}
	}
	if (has_date && !st.pk_months) {
		// Chrome's calendar: the month and year as a drop-down at the left, the arrows that step a month up and down at the right.
		const NodeId header = make(picker, "calendar-header");
		const NodeId title = make(header, "calendar-title", String(MONTH_NAMES[st.pk_month - 1]).substr(0, 3) + " " + itos(st.pk_year), "months"); // Chrome shortens the month when the longest ("September 275760") would not fit
		make(title, "calendar-disclosure");
		make(header, "calendar-prev", String(), "prev");
		make(header, "calendar-next", String(), "next");
		const NodeId days = make(picker, "calendar-weekdays");
		for (int i = 0; i < 7; i++) {
			make(days, "calendar-weekday", WEEKDAY_SHORT[(first_weekday() + i) % 7]);
		}
		const NodeId grid = make(picker, "calendar-grid");
		const int first_wd = (weekday(st.pk_year, st.pk_month, 1) - first_weekday() + 7) % 7;
		const int64_t start = days_from_civil(st.pk_year, st.pk_month, 1) - first_wd;
		const OS::DateTime now = OS::get_singleton()->get_datetime();
		const int64_t today = days_from_civil(now.year, now.month, now.day);
		const int64_t cursor = days_from_civil(st.pk_year, st.pk_month, st.pk_day);
		// The selected date, or for a week input the days of the selected week.
		int64_t sel_from = -1, sel_to = -2;
		if (type == "week") {
			const int w = field_value(F_WEEK), y = field_value(F_YEAR);
			if (w > 0 && y > 0) {
				int sy, sm, sd;
				week_start(y, w, sy, sm, sd);
				sel_from = days_from_civil(sy, sm, sd);
				sel_to = sel_from + 6;
			}
		} else if (field_value(F_DAY) > 0 && field_value(F_MONTH) > 0 && field_value(F_YEAR) > 0) {
			sel_from = sel_to = days_from_civil(field_value(F_YEAR), field_value(F_MONTH), field_value(F_DAY));
		}
		const String min_v = dom_text(dom, p_node, "min").substr(0, 10), max_v = dom_text(dom, p_node, "max").substr(0, 10);
		for (int i = 0; i < 42; i++) {
			int y, m, d;
			civil_from_days(start + i, y, m, d);
			const String iso = four(y) + "-" + two(m) + "-" + two(d);
			const NodeId cell = make(grid, "calendar-day", itos(d), "day:" + iso);
			if (m != st.pk_month) {
				dom.set_attribute(cell, SNAME("data-godot-outside"), String());
			}
			if (start + i == today) {
				dom.set_attribute(cell, SNAME("data-godot-today"), String());
			}
			if (type != "datetime-local" && ((!min_v.is_empty() && iso < min_v) || (!max_v.is_empty() && iso > max_v))) {
				dom.set_attribute(cell, SNAME("disabled"), String());
				dom.set_state(cell, STATE_DISABLED, true);
			}
			dom.set_state(cell, STATE_SELECTED, start + i >= sel_from && start + i <= sel_to);
			dom.set_state(cell, STATE_FOCUS | STATE_FOCUS_VISIBLE, start + i == cursor);
		}
	}
	if (has_time) {
		const NodeId cols = make(picker, "time-columns");
		const int h = field_value(F_HOUR) >= hour_min() ? field_value(F_HOUR) : st.pk_hour;
		const int mi = field_value(F_MINUTE) >= 0 ? field_value(F_MINUTE) : st.pk_minute;
		const int ap = field_value(F_AMPM) >= 0 ? field_value(F_AMPM) : 0;
		const NodeId hc = make(cols, "time-column");
		for (int v = hour_min(); v <= hour_max(); v++) {
			const NodeId cell = make(hc, "time-cell", two(v), "hour:" + itos(v));
			dom.set_state(cell, STATE_SELECTED, field_value(F_HOUR) == v);
			if (v == h) {
				dom.set_attribute(cell, SNAME("data-godot-current"), String());
				if (st.pk_column == 0) {
					dom.set_state(cell, STATE_FOCUS | STATE_FOCUS_VISIBLE, true);
				}
			}
		}
		const NodeId mc = make(cols, "time-column");
		for (int v = 0; v < 60; v++) {
			const NodeId cell = make(mc, "time-cell", two(v), "minute:" + itos(v));
			dom.set_state(cell, STATE_SELECTED, field_value(F_MINUTE) == v);
			if (v == mi) {
				dom.set_attribute(cell, SNAME("data-godot-current"), String());
				if (st.pk_column == 1) {
					dom.set_state(cell, STATE_FOCUS | STATE_FOCUS_VISIBLE, true);
				}
			}
		}
		const NodeId ac = date_style().twelve ? make(cols, "time-column") : INVALID_NODE;
		for (int v = 0; ac != INVALID_NODE && v < 2; v++) {
			const NodeId cell = make(ac, "time-cell", ampm_word(v), "ampm:" + itos(v));
			dom.set_state(cell, STATE_SELECTED, field_value(F_AMPM) == v);
			if (v == ap) {
				dom.set_attribute(cell, SNAME("data-godot-current"), String());
				if (st.pk_column == 2) {
					dom.set_state(cell, STATE_FOCUS | STATE_FOCUS_VISIBLE, true);
				}
			}
		}
	}
	if (!dom.has_attribute(p_node, SNAME("required")) || type == "month") {
		const NodeId footer = make(picker, "calendar-footer");
		make(footer, "calendar-clear", "Clear", "clear");
		make(footer, "calendar-today", type == "time" ? "Now" : "Today", "today");
	}
	popup_scroll_pending = true;
}

bool FormControls::_picker_move(HtmlView &p_view, NodeId p_node, int p_dx, int p_dy) {
	Dom &dom = p_view.dom;
	State &st = _state(dom, p_node);
	const Kind kind = kind_of(dom, p_node);
	if (kind == KIND_COLOR) {
		st.col_s = CLAMP(st.col_s + p_dx * 0.03f, 0.0f, 1.0f);
		st.col_v = CLAMP(st.col_v - p_dy * 0.03f, 0.0f, 1.0f);
		_color_commit(p_view, p_node, false);
		return true;
	}
	const String type = input_type_of(dom, p_node);
	if (type == "time") {
		// Up and down change the number in the column the keys are in; left and right change column.
		if (p_dx != 0) {
			st.pk_column = CLAMP(st.pk_column + p_dx, 0, date_style().twelve ? 2 : 1);
			_rebuild_picker(p_view, p_node);
			return true;
		}
		Vector<FieldSpec> fields;
		Vector<String> seps;
		layout_of(type, with_seconds(dom, p_node), fields, seps);
		int h = st.pk_hour, mi = st.pk_minute;
		int ap = 0;
		const int ai = field_index(fields, F_AMPM);
		if (ai >= 0 && st.dt_fields.size() > ai && st.dt_fields[ai] >= 0) {
			ap = st.dt_fields[ai];
		}
		if (st.pk_column == 0) {
			h = hour_min() + (h - hour_min() + p_dy + hour_max() - hour_min() + 1) % (hour_max() - hour_min() + 1);
		} else if (st.pk_column == 1) {
			mi = (mi + p_dy + 60) % 60;
		} else {
			ap = 1 - ap;
		}
		st.pk_hour = h;
		st.pk_minute = mi;
		const String v = two(hour_to_24(h, ap)) + ":" + two(mi);
		_set_datetime_value(p_view, p_node, v);
		_sync_datetime(p_view, p_node);
		_rebuild_picker(p_view, p_node);
		return true;
	}
	if (type == "month") {
		int m = st.pk_month + p_dx + p_dy * 3, y = st.pk_year;
		while (m < 1) {
			m += 12;
			y--;
		}
		while (m > 12) {
			m -= 12;
			y++;
		}
		st.pk_month = m;
		st.pk_year = y;
		_rebuild_picker(p_view, p_node);
		return true;
	}
	int64_t d = days_from_civil(st.pk_year, st.pk_month, st.pk_day) + p_dx + 7 * p_dy;
	civil_from_days(d, st.pk_year, st.pk_month, st.pk_day);
	_rebuild_picker(p_view, p_node);
	return true;
}

bool FormControls::_picker_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	State &st = _state(dom, p_node);
	const Kind kind = kind_of(dom, p_node);
	const String type = kind == KIND_DATETIME ? input_type_of(dom, p_node) : String();
	const Key kc = p_event->get_keycode();
	const bool shift = p_event->is_shift_pressed();
	switch (kc) {
		case Key::ESCAPE:
			close_popup(p_view);
			return true;
		case Key::TAB:
			close_popup(p_view);
			return false;
		case Key::ENTER:
		case Key::KP_ENTER:
		case Key::SPACE: {
			if (kind == KIND_COLOR) {
				close_popup(p_view);
				return true;
			}
			if (type == "time") {
				close_popup(p_view);
				return true;
			}
			// Take the day the cursor is on.
			if (type == "month") {
				_set_datetime_value(p_view, p_node, four(st.pk_year) + "-" + two(st.pk_month));
			} else if (type == "week") {
				int w, y;
				iso_week(st.pk_year, st.pk_month, st.pk_day, w, y);
				_set_datetime_value(p_view, p_node, four(y) + "-W" + two(w));
			} else if (type == "datetime-local") {
				Vector<FieldSpec> fields;
				Vector<String> seps;
				layout_of(type, with_seconds(dom, p_node), fields, seps);
				const int hi = field_index(fields, F_HOUR), mi = field_index(fields, F_MINUTE), ai = field_index(fields, F_AMPM);
				const int h = hi >= 0 && st.dt_fields.size() > hi && st.dt_fields[hi] >= hour_min() ? st.dt_fields[hi] : 12;
				const int mm = mi >= 0 && st.dt_fields.size() > mi && st.dt_fields[mi] >= 0 ? st.dt_fields[mi] : 0;
				const int ap = ai >= 0 && st.dt_fields.size() > ai && st.dt_fields[ai] >= 0 ? st.dt_fields[ai] : 0;
				_set_datetime_value(p_view, p_node, four(st.pk_year) + "-" + two(st.pk_month) + "-" + two(st.pk_day) + "T" + two(hour_to_24(h, ap)) + ":" + two(mm));
			} else {
				_set_datetime_value(p_view, p_node, four(st.pk_year) + "-" + two(st.pk_month) + "-" + two(st.pk_day));
			}
			_sync_datetime(p_view, p_node);
			close_popup(p_view);
			return true;
		}
		case Key::LEFT:
		case Key::RIGHT:
			if (kind == KIND_DATETIME && type == "datetime-local" && shift) {
				st.pk_minute = (st.pk_minute + (kc == Key::RIGHT ? 1 : -1) + 60) % 60;
				break;
			}
			_picker_move(p_view, p_node, kc == Key::LEFT ? -1 : 1, 0);
			return true;
		case Key::UP:
		case Key::DOWN:
			if (kind == KIND_DATETIME && type == "datetime-local" && shift) {
				st.pk_hour = hour_min() + (st.pk_hour - hour_min() + (kc == Key::DOWN ? 1 : -1) + hour_max() - hour_min() + 1) % (hour_max() - hour_min() + 1);
				break;
			}
			_picker_move(p_view, p_node, 0, kc == Key::UP ? -1 : 1);
			return true;
		case Key::PAGEUP:
		case Key::PAGEDOWN:
			if (kind == KIND_COLOR) {
				st.col_h = Math::fposmod(st.col_h + (kc == Key::PAGEUP ? 0.02f : -0.02f), 1.0f);
				_picker_move(p_view, p_node, 0, 0);
				return true;
			}
			if (type != "time") {
				const int delta = (kc == Key::PAGEUP ? -1 : 1) * (shift || type == "month" ? 12 : 1);
				int m = st.pk_month + delta, y = st.pk_year;
				while (m < 1) {
					m += 12;
					y--;
				}
				while (m > 12) {
					m -= 12;
					y++;
				}
				st.pk_month = m;
				st.pk_year = y;
				st.pk_day = MIN(st.pk_day, days_in(y, m));
				_rebuild_picker(p_view, p_node);
			}
			return true;
		case Key::HOME:
		case Key::END:
			if (kind == KIND_COLOR) {
				// Home makes the colour more see-through and End less (an element with `alpha`).
				if (color_has_alpha(dom, p_node)) {
					st.col_a = CLAMP(st.col_a + (kc == Key::END ? 0.05f : -0.05f), 0.0f, 1.0f);
					_color_commit(p_view, p_node, false);
				}
				return true;
			}
			if (kind == KIND_DATETIME && type != "time" && type != "month") {
				st.pk_day = kc == Key::HOME ? 1 : days_in(st.pk_year, st.pk_month);
				_rebuild_picker(p_view, p_node);
			}
			return true;
		default:
			return true; // The picker swallows the rest while it is open.
	}
	// Shift in a datetime-local picker: the time moved.
	_rebuild_picker(p_view, p_node);
	return true;
}

bool FormControls::_color_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	const Key kc = p_event->get_keycode();
	if (kc == Key::SPACE || kc == Key::F4 || (kc == Key::DOWN && p_event->is_alt_pressed())) {
		_open_picker(p_view, p_node);
		return true;
	}
	return false;
}

// A press on the field, the indicator or something in the open picker.
bool FormControls::_picker_press(HtmlView &p_view, NodeId p_node, NodeId p_hit, const Vector2 &p_pos) {
	Dom &dom = p_view.dom;
	State &st = _state(dom, p_node);
	const Kind kind = kind_of(dom, p_node);
	// Find the part (and its action) that was hit.
	NodeId part = INVALID_NODE;
	String action;
	for (NodeId n = p_hit; n != INVALID_NODE && n != p_node; n = dom.get(n).parent) {
		if (!dom.get(n).internal) {
			continue;
		}
		if (action.is_empty() && dom.has_attribute(n, SNAME("data-godot-action"))) {
			action = dom_text(dom, n, "data-godot-action");
			part = n;
		}
	}
	if (popup_node == p_node && !action.is_empty()) {
		const String type = kind == KIND_DATETIME ? input_type_of(dom, p_node) : String();
		if (kind == KIND_COLOR) {
			if (action == "area" || action == "hue" || action == "alpha") {
				color_drag_node = p_node;
				color_drag_part = action == "hue" ? 1 : (action == "alpha" ? 2 : 0);
				_color_pointer(p_view, p_node, color_drag_part, p_pos);
			} else if (action.begins_with("color:")) {
				const Color c = Color::html(action.substr(6));
				st.col_h = c.get_h();
				st.col_s = c.get_s();
				st.col_v = c.get_v();
				_color_commit(p_view, p_node, true);
			}
			return true;
		}
		if (action == "months") {
			st.pk_months = true;
			_rebuild_picker(p_view, p_node);
			return true;
		}
		if (action.begins_with("pick-month:")) {
			st.pk_month = action.substr(11).to_int();
			st.pk_day = MIN(st.pk_day, days_in(st.pk_year, st.pk_month));
			st.pk_months = false;
			_rebuild_picker(p_view, p_node);
			return true;
		}
		if (action == "prev" || action == "next" || action == "year-prev" || action == "year-next") {
			const int step = action.ends_with("prev") ? -1 : 1;
			if (action.begins_with("year")) {
				st.pk_year += step;
			} else {
				st.pk_month += step;
				if (st.pk_month < 1) {
					st.pk_month = 12;
					st.pk_year--;
				} else if (st.pk_month > 12) {
					st.pk_month = 1;
					st.pk_year++;
				}
			}
			st.pk_day = MIN(st.pk_day, days_in(st.pk_year, st.pk_month));
			_rebuild_picker(p_view, p_node);
			return true;
		}
		if (action == "clear") {
			_set_datetime_value(p_view, p_node, String());
			_sync_datetime(p_view, p_node);
			close_popup(p_view);
			return true;
		}
		if (action == "today") {
			const OS::DateTime now = OS::get_singleton()->get_datetime();
			const String d = four(now.year) + "-" + two(now.month) + "-" + two(now.day);
			const String t = two(now.hour) + ":" + two(now.minute);
			String v = d;
			if (type == "time") {
				v = t;
			} else if (type == "month") {
				v = d.substr(0, 7);
			} else if (type == "week") {
				int w, y;
				iso_week(now.year, now.month, now.day, w, y);
				v = four(y) + "-W" + two(w);
			} else if (type == "datetime-local") {
				v = d + "T" + t;
			}
			_set_datetime_value(p_view, p_node, v);
			_sync_datetime(p_view, p_node);
			close_popup(p_view);
			return true;
		}
		Vector<FieldSpec> fields;
		Vector<String> seps;
		layout_of(type, with_seconds(dom, p_node), fields, seps);
		if (action.begins_with("day:")) {
			const String iso = action.substr(4);
			if (dom.has_attribute(part, SNAME("disabled"))) {
				return true;
			}
			String v = iso;
			if (type == "week") {
				int w, y;
				iso_week(iso.substr(0, 4).to_int(), iso.substr(5, 2).to_int(), iso.substr(8, 2).to_int(), w, y);
				v = four(y) + "-W" + two(w);
			} else if (type == "datetime-local") {
				const int hi = field_index(fields, F_HOUR), mi = field_index(fields, F_MINUTE), ai = field_index(fields, F_AMPM);
				const int h = hi >= 0 && st.dt_fields.size() > hi && st.dt_fields[hi] >= hour_min() ? st.dt_fields[hi] : 12;
				const int mm = mi >= 0 && st.dt_fields.size() > mi && st.dt_fields[mi] >= 0 ? st.dt_fields[mi] : 0;
				const int ap = ai >= 0 && st.dt_fields.size() > ai && st.dt_fields[ai] >= 0 ? st.dt_fields[ai] : 0;
				v = iso + "T" + two(hour_to_24(h, ap)) + ":" + two(mm);
			}
			st.pk_year = iso.substr(0, 4).to_int();
			st.pk_month = iso.substr(5, 2).to_int();
			st.pk_day = iso.substr(8, 2).to_int();
			_set_datetime_value(p_view, p_node, v);
			_sync_datetime(p_view, p_node);
			if (type == "datetime-local") {
				_rebuild_picker(p_view, p_node); // The time is still to be chosen.
			} else {
				close_popup(p_view);
			}
			return true;
		}
		if (action.begins_with("month:")) {
			_set_datetime_value(p_view, p_node, four(st.pk_year) + "-" + two(action.substr(6).to_int()));
			_sync_datetime(p_view, p_node);
			close_popup(p_view);
			return true;
		}
		if (action.begins_with("hour:") || action.begins_with("minute:") || action.begins_with("ampm:")) {
			const int colon = action.find(":");
			const String what = action.substr(0, colon);
			const int val = action.substr(colon + 1).to_int();
			int h = st.pk_hour, mm = st.pk_minute, ap = 0;
			const int hi = field_index(fields, F_HOUR), mi = field_index(fields, F_MINUTE), ai = field_index(fields, F_AMPM);
			if (hi >= 0 && st.dt_fields.size() > hi && st.dt_fields[hi] > 0) {
				h = st.dt_fields[hi];
			}
			if (mi >= 0 && st.dt_fields.size() > mi && st.dt_fields[mi] >= 0) {
				mm = st.dt_fields[mi];
			}
			if (ai >= 0 && st.dt_fields.size() > ai && st.dt_fields[ai] >= 0) {
				ap = st.dt_fields[ai];
			}
			if (what == "hour") {
				h = val;
				st.pk_column = 0;
			} else if (what == "minute") {
				mm = val;
				st.pk_column = 1;
			} else {
				ap = val;
				st.pk_column = 2;
			}
			st.pk_hour = h;
			st.pk_minute = mm;
			const String t = two(hour_to_24(h, ap)) + ":" + two(mm);
			String v = t;
			if (type == "datetime-local") {
				const String cur = dom_text(dom, p_node, "value");
				const String date = cur.length() >= 10 ? cur.substr(0, 10) : four(st.pk_year) + "-" + two(st.pk_month) + "-" + two(st.pk_day);
				v = date + "T" + t;
			}
			_set_datetime_value(p_view, p_node, v);
			_sync_datetime(p_view, p_node);
			_rebuild_picker(p_view, p_node);
			return true;
		}
		return true;
	}
	// On the field itself: a field is made the active one, the indicator opens the picker.
	if (kind == KIND_DATETIME) {
		Vector<FieldSpec> fields;
		Vector<String> seps;
		layout_of(input_type_of(dom, p_node), with_seconds(dom, p_node), fields, seps);
		for (NodeId n = p_hit; n != INVALID_NODE && n != p_node; n = dom.get(n).parent) {
			if (!dom.get(n).internal) {
				continue;
			}
			const String tag = dom.get(n).tag;
			if (tag == "-godot-pe-calendar-picker-indicator") {
				if (popup_node == p_node) {
					close_popup(p_view);
				} else {
					_open_picker(p_view, p_node);
				}
				return true;
			}
			for (int i = 0; i < fields.size(); i++) {
				if (tag == String("-godot-pe-") + fields[i].part) {
					st.dt_active = i;
					st.dt_typed = String();
					_sync_datetime(p_view, p_node);
					return true;
				}
			}
		}
		return false;
	}
	if (kind == KIND_COLOR) {
		if (popup_node == p_node) {
			close_popup(p_view);
		} else {
			_open_picker(p_view, p_node);
		}
		return true;
	}
	if (kind == KIND_FILE) {
		_open_file_dialog(p_view, p_node);
		return true;
	}
	return false;
}

// The colour the picker's channels make, written to the value (with input, and change when p_change), and the picker drawn again.
void FormControls::_color_commit(HtmlView &p_view, NodeId p_node, bool p_change) {
	Dom &dom = p_view.dom;
	State &st = _state(dom, p_node);
	Color c;
	c.set_hsv(st.col_h, st.col_s, st.col_v);
	c.a = color_has_alpha(dom, p_node) ? st.col_a : 1.0f;
	const String text = color_text(dom, p_node, c);
	const bool changed = dom_text(dom, p_node, "value") != text;
	if (changed) {
		dom.set_attribute(p_node, SNAME("value"), text);
		_touch(p_view, p_node);
	}
	if (changed || p_change) {
		p_view._fire("input", p_node, true, false);
	}
	if (p_change) {
		p_view._fire("change", p_node, true, false);
	}
	_rebuild_picker(p_view, p_node);
}

void FormControls::_color_pointer(HtmlView &p_view, NodeId p_node, int p_part, const Vector2 &p_pos) {
	Dom &dom = p_view.dom;
	State &st = _state(dom, p_node);
	const NodeId part = _find_part(dom, p_node, p_part == 1 ? HTML_FORM_PART("color-hue") : (p_part == 2 ? HTML_FORM_PART("color-alpha") : HTML_FORM_PART("color-area")));
	if (part == INVALID_NODE) {
		return;
	}
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(part);
	if (!it) {
		return;
	}
	const Rect2 r = p_view.layout_tree.boxes[it->value].border_rect;
	if (r.size.x <= 0.0f || r.size.y <= 0.0f) {
		return;
	}
	// The pointer is in view space; the box in layout space under a fixed ancestor, which does not scroll.
	const float x = CLAMP((p_pos.x - r.position.x) / r.size.x, 0.0f, 1.0f);
	const float y = CLAMP((p_pos.y - r.position.y) / r.size.y, 0.0f, 1.0f);
	if (p_part == 1) {
		st.col_h = x;
	} else if (p_part == 2) {
		st.col_a = x;
	} else {
		st.col_s = x;
		st.col_v = 1.0f - y;
	}
	_color_commit(p_view, p_node, false);
}

// ---------------------------------------------------------------------------------------------------------------------
// File

Vector<String> FormControls::get_files(NodeId p_node) const {
	const State *st = states.getptr(p_node);
	return st ? st->files : Vector<String>();
}

// Whether a sandboxed page may be given p_path: inside one of its allowed roots, either as written (res://, user://) or as the file
// system names it (what a file dialog answers with), with no ".." in it.
bool FormControls::_sandbox_path_ok(HtmlView &p_view, const String &p_path) {
	if (p_view.gate.allows_path(p_path)) {
		return true;
	}
	String p = p_path.replace("\\", "/");
	if (p.is_empty() || p.contains("://") || !(p.begins_with("/") || (p.length() > 1 && p[1] == ':'))) {
		return false;
	}
	p = p.simplify_path();
	for (const String &part : p.split("/")) {
		if (part == "..") {
			return false;
		}
	}
	for (const String &root : p_view.limits.allowed_roots) {
		if (ResourceGate::path_in_root(p, ProjectSettings::get_singleton()->globalize_path(root))) {
			return true;
		}
	}
	return false;
}

// Where a dialog of a sandboxed page opens: the first of its allowed roots, as a file system folder. Empty for any other page.
String FormControls::_sandbox_start_dir(HtmlView &p_view) {
	if (!p_view.limits.sandbox || p_view.limits.allowed_roots.is_empty()) {
		return String();
	}
	return ProjectSettings::get_singleton()->globalize_path(p_view.limits.allowed_roots[0]);
}

void FormControls::set_files(HtmlView &p_view, NodeId p_node, const Vector<String> &p_paths, bool p_fire) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node)) {
		return;
	}
	Vector<String> paths = p_paths;
	if (p_view.limits.sandbox) {
		// A sandboxed page gets no path outside the folders the game allows, whoever names it: the dialog, a drop or the page's own call.
		paths.clear();
		for (const String &path : p_paths) {
			if (_sandbox_path_ok(p_view, path)) {
				paths.push_back(path);
			} else {
				p_view.sandbox_blocked("file-input:" + path, vformat("a file input may not take '%s': it is outside the folders this page may read (html_ui/security/allowed_roots).", path));
			}
		}
		if (paths.is_empty() && !p_paths.is_empty()) {
			return;
		}
	}
	State &st = _state(dom, p_node);
	st.files = paths;
	_sync_file(p_view, p_node);
	_touch(p_view, p_node);
	// Forces the validity and labels to follow.
	dom.mark_dirty(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
	if (p_fire) {
		p_view._fire("input", p_node, true, false);
		p_view._fire("change", p_node, true, false);
	}
}

bool FormControls::drop_files(HtmlView &p_view, NodeId p_node, const Vector<String> &p_paths) {
	Dom &dom = p_view.dom;
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		if (kind_of(dom, n) != KIND_FILE) {
			continue;
		}
		if (dom.has_attribute(n, SNAME("disabled")) || (dom.get(n).state & STATE_DISABLED)) {
			return false;
		}
		if (!dom.has_attribute(n, SNAME("multiple")) && p_paths.size() != 1) {
			return false;
		}
		set_files(p_view, n, p_paths, true);
		p_view.queue_update();
		return true;
	}
	return false;
}

void FormControls::files_chosen(ObjectID p_view, NodeId p_node, uint32_t p_generation, const Vector<String> &p_paths) {
	HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(p_view));
	if (!view || !view->dom.is_alive(p_node, p_generation) || p_paths.is_empty()) {
		return;
	}
	set_files(*view, p_node, p_paths, true);
	view->queue_update();
}

namespace {
// The Godot-side glue of the native file dialog: its callback needs an Object.
class FileDialogGlue : public Object {
	GDCLASS(FileDialogGlue, Object);
	FormControls *owner = nullptr;
	ObjectID view;
	NodeId node = INVALID_NODE;
	uint32_t generation = 0;

	void _done(bool p_ok, const Vector<String> &p_paths, int p_filter) {
		if (p_ok && owner) {
			owner->files_chosen(view, node, generation, p_paths);
		}
		callable_mp(this, &FileDialogGlue::_free).call_deferred();
	}
	void _free() { memdelete(this); }

protected:
	static void _bind_methods() {}

public:
	void setup(FormControls *p_owner, ObjectID p_view, NodeId p_node, uint32_t p_generation) {
		owner = p_owner;
		view = p_view;
		node = p_node;
		generation = p_generation;
	}
	Callable callback() { return callable_mp(this, &FileDialogGlue::_done); }
};
} // namespace

#ifdef WEB_ENABLED
extern "C" {
// library_godot_html_ui.js: the browser's file chooser; the files come back as paths in the engine's file system, one per line.
extern void godot_js_html_ui_pick_files(const char *p_accept, int p_multiple, void *p_ref, void (*p_callback)(void *p_ref, const char *p_paths));
}

namespace {
struct WebPick {
	FormControls *owner = nullptr;
	ObjectID view;
	NodeId node = INVALID_NODE;
	uint32_t generation = 0;
};

void web_pick_done(void *p_ref, const char *p_paths) {
	WebPick *pick = static_cast<WebPick *>(p_ref);
	Vector<String> paths;
	for (const String &line : String::utf8(p_paths).split("\n", false)) {
		paths.push_back(line);
	}
	pick->owner->files_chosen(pick->view, pick->node, pick->generation, paths);
	memdelete(pick);
}
} // namespace
#endif

namespace {
// The scene's own FileDialog, for a platform that has no native one: its answer goes to the same place.
class SceneFileDialogGlue : public Object {
	GDCLASS(SceneFileDialogGlue, Object);
	FormControls *owner = nullptr;
	ObjectID view;
	NodeId node = INVALID_NODE;
	uint32_t generation = 0;
	FileDialog *dialog = nullptr;

	void _files(const Vector<String> &p_paths) {
		if (owner) {
			owner->files_chosen(view, node, generation, p_paths);
		}
		_done();
	}
	void _file(const String &p_path) {
		Vector<String> paths;
		paths.push_back(p_path);
		_files(paths);
	}
	void _done() { callable_mp(this, &SceneFileDialogGlue::_free).call_deferred(); }
	void _free() {
		if (dialog) {
			dialog->queue_free();
		}
		memdelete(this);
	}

protected:
	static void _bind_methods() {}

public:
	void setup(FormControls *p_owner, ObjectID p_view, NodeId p_node, uint32_t p_generation, FileDialog *p_dialog) {
		owner = p_owner;
		view = p_view;
		node = p_node;
		generation = p_generation;
		dialog = p_dialog;
		dialog->connect("file_selected", callable_mp(this, &SceneFileDialogGlue::_file));
		dialog->connect("dir_selected", callable_mp(this, &SceneFileDialogGlue::_file)); // a folder dialog's answer
		dialog->connect("files_selected", callable_mp(this, &SceneFileDialogGlue::_files));
		dialog->connect("canceled", callable_mp(this, &SceneFileDialogGlue::_done));
	}
};
} // namespace

void FormControls::_open_file_dialog(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if ((dom.get(p_node).state & STATE_DISABLED) || dom.has_attribute(p_node, SNAME("disabled"))) {
		return;
	}
	const String mode = file_mode_of(dom, p_node);
	const bool multiple = mode == "open" && dom.has_attribute(p_node, SNAME("multiple"));
	const String accept = dom_text(dom, p_node, "accept");
	// A page that has its own chooser takes the request, and answers with HtmlElement.set_files().
	if (p_view.has_connections(SNAME("file_dialog_requested"))) {
		{
			HtmlConsole::Scope scope(p_view.get_instance_id(), nullptr, HtmlConsole::Scope::SIGNAL, &SNAME("file_dialog_requested"), p_node);
			p_view.emit_signal(SNAME("file_dialog_requested"), p_view.get_element_handle(p_node, dom.get(p_node).generation), multiple, accept);
		}
		return;
	}
#ifdef WEB_ENABLED
	if (mode != "open") {
		return; // A browser has no save or folder chooser for a page to open: only the page's own file_dialog_requested handler can answer.
	}
	{
		// The browser's own chooser; its `accept` is the attribute as it is.
		WebPick *pick = memnew(WebPick);
		pick->owner = this;
		pick->view = p_view.get_instance_id();
		pick->node = p_node;
		pick->generation = dom.get(p_node).generation;
		godot_js_html_ui_pick_files(accept.utf8().get_data(), multiple ? 1 : 0, pick, web_pick_done);
		return;
	}
#else
	// `accept`: a list of extensions (".png") and MIME types (image/*) becomes filters.
	Vector<String> filters;
	String exts;
	if (!accept.is_empty()) {
		for (const String &a : accept.split(",", false)) {
			const String t = a.strip_edges().to_lower();
			if (t.begins_with(".")) {
				exts += (exts.is_empty() ? "" : ",") + String("*") + t;
			} else if (t == "image/*") {
				exts += (exts.is_empty() ? "" : ",") + String("*.png,*.jpg,*.jpeg,*.gif,*.webp,*.bmp,*.svg");
			} else if (t == "audio/*") {
				exts += (exts.is_empty() ? "" : ",") + String("*.wav,*.ogg,*.mp3");
			} else if (t == "video/*") {
				exts += (exts.is_empty() ? "" : ",") + String("*.webm,*.mp4,*.ogv");
			}
		}
		if (!exts.is_empty()) {
			filters.push_back(exts + ";Accepted files");
		}
	}
	const String title = mode == "folder" ? "Choose a folder" : (mode == "save" ? "Save as" : (multiple ? "Choose files" : "Choose a file"));
	const String start_dir = _sandbox_start_dir(p_view);
	DisplayServer *ds = DisplayServer::get_singleton();
	if (ds && ds->has_feature(DisplayServerEnums::FEATURE_NATIVE_DIALOG_FILE)) {
		FileDialogGlue *glue = memnew(FileDialogGlue);
		glue->setup(this, p_view.get_instance_id(), p_node, dom.get(p_node).generation);
		const DisplayServerEnums::FileDialogMode native_mode = mode == "folder" ? DisplayServerEnums::FILE_DIALOG_MODE_OPEN_DIR : (mode == "save" ? DisplayServerEnums::FILE_DIALOG_MODE_SAVE_FILE : (multiple ? DisplayServerEnums::FILE_DIALOG_MODE_OPEN_FILES : DisplayServerEnums::FILE_DIALOG_MODE_OPEN_FILE));
		const Error err = ds->file_dialog_show(title, start_dir, String(), false, native_mode, filters, glue->callback());
		if (err != OK) {
			memdelete(glue);
		}
		return;
	}
	// No native dialog (no display server, a headless or embedded window): the engine's FileDialog, in the view's window.
	Window *window = p_view.is_inside_tree() ? p_view.get_window() : nullptr;
	if (!window) {
		return;
	}
	FileDialog *dialog = memnew(FileDialog);
	dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	dialog->set_file_mode(mode == "folder" ? FileDialog::FILE_MODE_OPEN_DIR : (mode == "save" ? FileDialog::FILE_MODE_SAVE_FILE : (multiple ? FileDialog::FILE_MODE_OPEN_FILES : FileDialog::FILE_MODE_OPEN_FILE)));
	dialog->set_use_native_dialog(false);
	dialog->set_title(title);
	if (!start_dir.is_empty()) {
		dialog->set_current_dir(start_dir);
	}
	if (!exts.is_empty()) {
		dialog->add_filter(exts, "Accepted files");
	}
	SceneFileDialogGlue *glue = memnew(SceneFileDialogGlue);
	glue->setup(this, p_view.get_instance_id(), p_node, dom.get(p_node).generation, dialog);
	window->add_child(dialog);
	dialog->popup_file_dialog();
#endif
}

} // namespace HtmlUI
