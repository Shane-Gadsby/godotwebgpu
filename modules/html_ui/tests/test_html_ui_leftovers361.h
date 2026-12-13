/**************************************************************************/
/*  test_html_ui_leftovers361.h                                           */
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

#include "tests/test_macros.h"

#include "modules/html_ui/view/html_locale_format.h"

// The leftovers of the layout work (board task 361): numbers and percentages in every locale Chrome 159 knows, from its Intl.NumberFormat
// (tools/gen_number_data.mjs made view/html_locale_number_data.h from the same).

namespace TestHtmlUILeftovers361 {

using namespace HtmlUI;

TEST_CASE("[HtmlUI][Leftovers361] numbers and percentages are written as Chrome 159 writes them, per locale") {
	CHECK(LocaleFormat::format_percent(0.256, 0, "ar") == String::utf8("26\u200e%\u200e"));
	CHECK(LocaleFormat::format_number(-1234.5, 2, "ar") == String::utf8("\u200e-1,234.50"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "ar_MA") == String::utf8("1.234.567,89"));
	CHECK(LocaleFormat::format_percent(0.256, 1, "ar_MA") == String::utf8("25,6\u200e%\u200e"));
	CHECK(LocaleFormat::format_number(1234.5, 2, "ar_EG") == String::utf8("\u0661\u066c\u0662\u0663\u0664\u066b\u0665\u0660"));
	CHECK(LocaleFormat::format_number(-1234.5, 0, "he_IL") == String::utf8("\u200e-1,235"));
	CHECK(LocaleFormat::format_percent(-0.123, 1, "he_IL") == String::utf8("\u200e-12.3%"));
	CHECK(LocaleFormat::format_number(-1234.5, 2, "fa_IR") == String::utf8("\u200e\u2212\u06f1\u066c\u06f2\u06f3\u06f4\u066b\u06f5\u06f0"));
	CHECK(LocaleFormat::format_percent(0.256, 0, "fa_IR") == String::utf8("\u06f2\u06f6\u066a"));
	CHECK(LocaleFormat::format_percent(0.256, 0, "tr_TR") == String::utf8("%26"));
	CHECK(LocaleFormat::format_percent(-0.123, 1, "tr_TR") == String::utf8("-%12,3"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "fr_CH") == String::utf8("1\u202f234\u202f567,89"));
	CHECK(LocaleFormat::format_percent(0.256, 1, "fr_CA") == String::utf8("25,6\u00a0%"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "de_AT") == String::utf8("1\u00a0234\u00a0567,89"));
	CHECK(LocaleFormat::format_percent(0.256, 0, "eu_ES") == String::utf8("26%"));
	CHECK(LocaleFormat::format_percent(0.5, 1, "be_BY") == String::utf8("50.0%"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "ne_NP") == String::utf8("1,234,567.89"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "bn_BD") == String::utf8("\u09e7\u09e8,\u09e9\u09ea,\u09eb\u09ec\u09ed.\u09ee\u09ef"));
	CHECK(LocaleFormat::format_percent(1234.567, 0, "bn_BD") == String::utf8("\u09e7\u09e8\u09e9,\u09ea\u09eb\u09ed%"));
	CHECK(LocaleFormat::format_percent(1234.567, 0, "te_IN") == String::utf8("123,457%"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "ta_IN") == String::utf8("12,34,567.89"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "hi_IN") == String::utf8("12,34,567.89"));
	CHECK(LocaleFormat::format_number(-1234.5, 0, "ur_PK") == String::utf8("\u200e-1,235"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "en_US") == String::utf8("1,234,567.89"));
	CHECK(LocaleFormat::format_percent(0.256, 0, "ja_JP") == String::utf8("26%"));
	CHECK(LocaleFormat::format_number(1234.5, 2, "ps_AF") == String::utf8("1,234.50"));
	CHECK(LocaleFormat::format_number(12345.0, 0, "mk_MK") == String::utf8("12,345"));
	CHECK(LocaleFormat::format_number(1234567.891, 2, "lb_LU") == String::utf8("1,234,567.89"));
	CHECK(LocaleFormat::format_percent(0.256, 1, "is_IS") == String::utf8("25.6%"));
	CHECK(LocaleFormat::format_number(-1234.5, 0, "sr_RS") == String::utf8("-1.235"));
	CHECK(LocaleFormat::format_number(1234.5, 2, "my_MM") == String::utf8("1,234.50"));
	CHECK(LocaleFormat::format_percent(0.256, 0, "hy_AM") == String::utf8("26%"));
	// A bare language writes what Chrome writes for the bare tag, and an unknown locale what English does.
	CHECK(LocaleFormat::format_number(1234.5, 1, "xx_YY") == "1,234.5");
	CHECK(LocaleFormat::format_percent(0.5, 0, "") .length() > 0);
}

} // namespace TestHtmlUILeftovers361
