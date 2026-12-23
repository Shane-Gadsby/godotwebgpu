/**************************************************************************/
/*  html_locale_format.h                                                  */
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

#include "core/string/ustring.h"

namespace HtmlUI {

// Numbers, dates and times written the way a locale writes them: the separators and the order of the parts, in the digits of
// the language (the TextServer's). Not Intl: one pattern per style, and the currency and relative time data cover the common
// languages (the rest write as English does with their own digits and separators). Month and day names go through the
// translation catalogue (message context "month" and "weekday"), so a project translates them like any text.
// p_locale "" is the project's locale (TranslationServer::get_locale()).
namespace LocaleFormat {

String format_number(double p_value, int p_decimals = -1, const String &p_locale = String()); // -1: as many as the value has, up to 6
// The locales the number table has a row for (a test writes the same numbers in every one of them).
int number_locale_count();
const char *number_locale_key(int p_index);
String format_percent(double p_fraction, int p_decimals = 0, const String &p_locale = String()); // 0.256 -> "26%"
// An amount of money (Intl.NumberFormat with style: "currency"). p_currency is an ISO 4217 code. p_style: "symbol" ($1,234.50; the
// local symbol where the locale's own currency is meant), "narrow" ($ for every dollar), "code" (USD 1,234.50), "name" (1,234.50 US
// dollars, English names) or "accounting" (negative amounts in parentheses where the locale does that).
String format_currency(double p_value, const String &p_currency, const String &p_style = "symbol", const String &p_locale = String());
// A distance in time (Intl.RelativeTimeFormat): "in 3 days", "2 hours ago". p_unit is second, minute, hour, day, week, month, quarter
// or year (plural spellings too); p_style "long", "short" or "narrow"; p_numeric "always" or "auto" (yesterday, next year, now ...).
String format_relative_time(double p_value, const String &p_unit, const String &p_style = "long", const String &p_numeric = "always", const String &p_locale = String());
// p_style: "short" (numbers), "medium" (12 Dec 2026), "long" (12 December 2026), "iso" (2026-12-12), "time" (15:04), "datetime".
String format_date(double p_unix_time, const String &p_style = "medium", const String &p_locale = String(), bool p_local_time = true);

} // namespace LocaleFormat

} // namespace HtmlUI
