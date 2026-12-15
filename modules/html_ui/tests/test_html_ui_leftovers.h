/**************************************************************************/
/*  test_html_ui_leftovers.h                                              */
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

#include "core/input/input_event.h"
#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_locale_format.h"
#include "modules/html_ui/view/html_view.h"

// The leftovers of the localisation work (board task 217): text-overflow on form controls, scroll origin and range direction in
// right-to-left, line-break, whole-paragraph translation, title tooltips, alt text of a broken image, currency and relative time.

namespace TestHtmlUILeftovers {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static const Box *box_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const BoxId *b = p_view->get_layout_tree().node_to_box.getptr(e->get_node());
	REQUIRE(b);
	return &p_view->get_layout_tree().boxes[*b];
}

// Text-overflow on form controls: a field that is not being edited gets an ellipsis fragment after its line, as a block does.
TEST_CASE("[HtmlUI][Leftovers] text-overflow: ellipsis on inputs, input buttons and placeholders") {
	HtmlView *view = make_view(
			"<style>input{width:90px;font:16px sans-serif}</style>"
			"<input id='a' value='A long input value that does not fit' style='text-overflow:ellipsis'>"
			"<input id='b' value='A long input value that does not fit'>"
			"<input id='c' value='Fits' style='text-overflow:ellipsis'>"
			"<input id='d' placeholder='A long placeholder that does not fit' style='text-overflow:ellipsis'>"
			"<input id='e' type='submit' value='A long button label that does not fit' style='text-overflow:ellipsis'>"
			"<input id='f' value='A long input value that does not fit' style='text-overflow:ellipsis;direction:rtl'>");
	const Box *a = box_of(view, "a");
	REQUIRE(a->text_fragments.size() == 2);
	CHECK(a->text_fragments[1].rect.position.x + a->text_fragments[1].rect.size.x <= a->content_rect().position.x + a->content_rect().size.x + 0.5f);
	CHECK(a->text_fragments[1].rect.position.x >= a->content_rect().position.x); // after the visible start of the line
	CHECK(box_of(view, "b")->text_fragments.size() == 1); // clip, the default
	CHECK(box_of(view, "c")->text_fragments.size() == 1); // it fits
	CHECK(box_of(view, "d")->text_fragments.size() == 2);
	CHECK(box_of(view, "e")->text_fragments.size() == 2);
	const Box *f = box_of(view, "f");
	REQUIRE(f->text_fragments.size() == 2);
	// Right-to-left: the ellipsis is before the visible text, at the left.
	CHECK(f->text_fragments[1].rect.position.x < f->text_fragments[0].rect.position.x + f->text_fragments[0].rect.size.x - 20.0f);
	CHECK(f->text_fragments[1].rect.position.x + f->text_fragments[1].rect.size.x <= f->content_rect().position.x + f->content_rect().size.x);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers] a select clips unless text-overflow says ellipsis") {
	HtmlView *view = make_view(
			"<style>select{width:80px;font:16px sans-serif}</style>"
			"<select id='a'><option>A long option label that does not fit</option></select>"
			"<select id='b' style='text-overflow:ellipsis'><option>A long option label that does not fit</option></select>");
	auto ellipsised = [&](const String &p_id) {
		Ref<HtmlElement> e = view->get_element_by_id(p_id);
		const LayoutTree &t = view->get_layout_tree();
		for (uint32_t i = 0; i < t.boxes.size(); i++) {
			const Box &bx = t.boxes[i];
			if (bx.type != BOX_TEXT) {
				continue;
			}
			for (NodeId n = bx.node; n != INVALID_NODE; n = view->get_dom().get(n).parent) {
				if (n == e->get_node()) {
					for (int f = 0; f < bx.text_fragments.size(); f++) {
						if (bx.text_fragments[f].ellipsis) {
							return true;
						}
					}
				}
			}
		}
		return false;
	};
	CHECK_FALSE(ellipsised("a"));
	CHECK(ellipsised("b"));
	memdelete(view);
}

// The scroll origin of a right-to-left container is its right edge: scrollLeft is zero there and negative to the left (CSSOM View;
// the numbers are what Chrome 159 reports for the same pages).
TEST_CASE("[HtmlUI][Leftovers] a right-to-left scroll container scrolls from its right edge") {
	HtmlView *view = make_view(
			"<div id='rtl' dir='rtl' style='width:200px;height:60px;overflow:auto'><div style='width:500px;height:20px'>wide</div></div>"
			"<div id='ltr' style='width:200px;height:60px;overflow:auto'><div style='width:500px;height:20px'>wide</div></div>");
	Ref<HtmlElement> rtl = view->get_element_by_id("rtl");
	Ref<HtmlElement> ltr = view->get_element_by_id("ltr");
	CHECK(rtl->get_scroll_size() == Vector2(500, 60));
	CHECK(rtl->get_scroll_position() == Vector2(0, 0)); // at the origin: the start of the content, on the right
	rtl->scroll_to(Vector2(-100, 0));
	CHECK(rtl->get_scroll_position().x == -100);
	rtl->scroll_to(Vector2(-1000, 0));
	CHECK(rtl->get_scroll_position().x == -300); // scrollWidth - clientWidth
	rtl->scroll_to(Vector2(50, 0));
	CHECK(rtl->get_scroll_position().x == 0); // past the origin is not scrollable
	rtl->scroll_by(Vector2(-120, 0));
	CHECK(rtl->get_scroll_position().x == -120);
	// The same page left to right is unchanged.
	ltr->scroll_to(Vector2(-50, 0));
	CHECK(ltr->get_scroll_position().x == 0);
	ltr->scroll_to(Vector2(1000, 0));
	CHECK(ltr->get_scroll_position().x == 300);
	// What is scrolled is what is shown: the content moves right as the offset goes down.
	CHECK(box_of(view, "rtl")->scroll_position().x == -120);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers] the document of a right-to-left page scrolls from its right edge") {
	HtmlView *view = make_view("<html dir='rtl'><body style='margin:0'><div style='width:1000px;height:100px'>wide</div></body></html>");
	view->set_scroll_offset(Vector2(-300, 0));
	CHECK(view->get_scroll_offset() == Vector2(-300, 0));
	view->set_scroll_offset(Vector2(-5000, 0));
	CHECK(view->get_scroll_offset().x == -600); // 1000 - 400
	view->set_scroll_offset(Vector2(100, 0));
	CHECK(view->get_scroll_offset().x == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers] a right-to-left range input has its minimum at the right") {
	HtmlView *view = make_view(
			"<style>input{width:200px;margin:0;display:block}</style>"
			"<input id='r' type='range' min='0' max='100' value='50' dir='rtl'><input id='l' type='range' min='0' max='100' value='50'>");
	Ref<HtmlElement> r = view->get_element_by_id("r"), l = view->get_element_by_id("l");
	auto key = [&](Key p_key) {
		Ref<InputEventKey> k;
		k.instantiate();
		k->set_keycode(p_key);
		k->set_physical_keycode(p_key);
		k->set_pressed(true);
		view->gui_input(k);
	};
	r->focus();
	key(Key::RIGHT);
	CHECK(r->get_value().to_int() == 49); // the thumb moves toward the minimum, which is at the right
	key(Key::LEFT);
	key(Key::LEFT);
	CHECK(r->get_value().to_int() == 51);
	key(Key::UP);
	CHECK(r->get_value().to_int() == 52); // Up still adds
	l->focus();
	key(Key::RIGHT);
	CHECK(l->get_value().to_int() == 51);
	// A press near the left end of the track is a high value when the slider is right to left.
	const Rect2 rr = r->get_bounding_rect();
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(Vector2(rr.position.x + 4, rr.position.y + rr.size.y * 0.5f));
	mb->set_global_position(mb->get_position());
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(true);
	view->gui_input(mb);
	CHECK(r->get_value().to_int() >= 95);
	mb->set_pressed(false);
	view->gui_input(mb);
	memdelete(view);
}

// The expected widths and faces are those of the Linux test fonts (Noto CJK and the other Noto faces CI installs, as
// Chrome's Linux layout tests use); other systems fall back to faces with other metrics.
#ifdef LINUXBSD_ENABLED
// line-break: where the lines of Japanese text start for each value, as Chrome 159 breaks the same strings (lang=ja, one em per
// character, so the offsets do not depend on the font).
static String line_starts(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &t = p_view->get_layout_tree();
	const Dom &dom = p_view->get_dom();
	for (uint32_t i = 0; i < t.boxes.size(); i++) {
		const Box &b = t.boxes[i];
		if (b.type == BOX_TEXT && b.node != INVALID_NODE && dom.get(b.node).parent == e->get_node()) {
			String out;
			for (int f = 0; f < b.text_fragments.size(); f++) {
				out += String(f ? "," : "") + itos(b.text_fragments[f].text_start);
			}
			return out;
		}
	}
	return String();
}

TEST_CASE("[HtmlUI][Leftovers] line-break: strict, loose and anywhere move the break opportunities of Japanese text") {
	const String small_kana = String::utf8("きゃきゅきょっぁぃぅぇぉゃゅょゎァィゥェォッャュョヮヵヶ日本語ラーメンカレーライスサーバー");
	const String iter = String::utf8("日々日々々日ゝ日ゞ日ヽ日ヾ日〻日々日々日ゝゞヽヾ日々日日");
	HtmlView *view = make_view(
			"<style>div{margin:0;font-size:16px;line-height:20px}</style>"
			"<div id='sn' lang='ja' style='width:48px;line-break:normal'>" +
			small_kana + "</div>"
						 "<div id='ss' lang='ja' style='width:48px;line-break:strict'>" +
			small_kana + "</div>"
						 "<div id='sl' lang='ja' style='width:48px;line-break:loose'>" +
			small_kana + "</div>"
						 "<div id='sa' lang='ja' style='width:64px;line-break:anywhere'>" +
			small_kana + "</div>"
						 "<div id='ss64' lang='ja' style='width:64px;line-break:strict'>" +
			small_kana + "</div>"
						 "<div id='in' lang='ja' style='width:64px;line-break:auto'>" +
			iter + "</div>"
				   "<div id='il' lang='ja' style='width:64px;line-break:loose'>" +
			iter + "</div>"
				   "<div id='il96' lang='ja' style='width:96px;line-break:loose'>" +
			iter + "</div>"
				   "<div id='ih' lang='ja' style='width:64px'><span id='span' style='line-break:loose'>" +
			iter + "</span></div>");
	CHECK(line_starts(view, "sn") == "0,3,6,9,12,15,18,21,24,27,30,33,36,39,42"); // small kana may start a line in normal
	CHECK(line_starts(view, "ss") == "0,2,4,28,31,34,36,39,41,43"); // and may not in strict
	CHECK(line_starts(view, "sl") == "0,3,6,9,12,15,18,21,24,27,30,33,36,39,42");
	CHECK(line_starts(view, "sa") == "0,4,8,12,16,20,24,28,32,36,40,44");
	CHECK(line_starts(view, "ss64") == "0,4,28,31,35,39,43");
	CHECK(line_starts(view, "in") == "0,2,5,9,13,17,19,24"); // an iteration mark does not start a line, as in Chrome
	CHECK(line_starts(view, "il") == "0,4,8,12,16,20,24"); // unless loose
	CHECK(line_starts(view, "il96") == "0,6,12,18,24");
	CHECK(line_starts(view, "span") == "0,4,8,12,16,20,24"); // from the span; the div around it does not mind
	memdelete(view);
}
#endif // LINUXBSD_ENABLED

TEST_CASE("[HtmlUI][Leftovers] line-break: anywhere counts in the min-content width") {
	HtmlView *view = make_view("<div id='a' style='display:inline-block;width:min-content;font:16px sans-serif;line-break:anywhere'>unbreakableword</div><div id='b' style='display:inline-block;width:min-content;font:16px sans-serif'>unbreakableword</div>");
	CHECK(box_of(view, "a")->border_rect.size.x < box_of(view, "b")->border_rect.size.x * 0.3f);
	CHECK(view->get_element_by_id("a")->get_computed_style("line-break") == "anywhere");
	memdelete(view);
}

// Currency and relative time: the expectations are what Intl.NumberFormat and Intl.RelativeTimeFormat write (ICU 78, the data of
// Chrome 159) for the same values.
TEST_CASE("[HtmlUI][Leftovers] currency amounts are written the way Intl does") {
	CHECK(LocaleFormat::format_currency(1234.5, "USD", "symbol", "en_US") == String::utf8("$1,234.50"));
	CHECK(LocaleFormat::format_currency(1234.5, "USD", "code", "en_US") == String::utf8("USD"
																						"\xC2\xA0"
																						"1,234.50"));
	CHECK(LocaleFormat::format_currency(1234.5, "USD", "name", "en_US") == String::utf8("1,234.50 US dollars"));
	CHECK(LocaleFormat::format_currency(-1234.5, "GBP", "accounting", "en_US") == String::utf8("(£1,234.50)"));
	CHECK(LocaleFormat::format_currency(1234.5, "JPY", "symbol", "en_US") == String::utf8("¥1,235"));
	CHECK(LocaleFormat::format_currency(1.5, "KWD", "symbol", "en_US") == String::utf8("KWD"
																					   "\xC2\xA0"
																					   "1.500"));
	CHECK(LocaleFormat::format_currency(1234.5, "USD", "symbol", "en_GB") == String::utf8("US$1,234.50"));
	CHECK(LocaleFormat::format_currency(99.99, "CAD", "symbol", "en_CA") == String::utf8("$99.99"));
	CHECK(LocaleFormat::format_currency(99.99, "CAD", "symbol", "en_US") == String::utf8("CA$99.99"));
	CHECK(LocaleFormat::format_currency(99.99, "CAD", "narrow", "en_US") == String::utf8("$99.99"));
	CHECK(LocaleFormat::format_currency(1234.5, "EUR", "symbol", "de_DE") == String::utf8("1.234,50"
																						  "\xC2\xA0"
																						  "€"));
	CHECK(LocaleFormat::format_currency(-5, "CHF", "symbol", "de_DE") == String::utf8("-5,00"
																					  "\xC2\xA0"
																					  "CHF"));
	CHECK(LocaleFormat::format_currency(1234.5, "EUR", "symbol", "fr_FR") == String::utf8("1"
																						  "\xE2\x80\xAF"
																						  "234,50"
																						  "\xC2\xA0"
																						  "€"));
	CHECK(LocaleFormat::format_currency(1234.5, "USD", "symbol", "fr_FR") == String::utf8("1"
																						  "\xE2\x80\xAF"
																						  "234,50"
																						  "\xC2\xA0"
																						  "$US"));
	CHECK(LocaleFormat::format_currency(1234.5, "EUR", "symbol", "es_ES") == String::utf8("1234,50"
																						  "\xC2\xA0"
																						  "€"));
	CHECK(LocaleFormat::format_currency(12345.5, "EUR", "symbol", "es_ES") == String::utf8("12.345,50"
																						   "\xC2\xA0"
																						   "€"));
	CHECK(LocaleFormat::format_currency(1234.5, "BRL", "symbol", "pt_BR") == String::utf8("R$"
																						  "\xC2\xA0"
																						  "1.234,50"));
	CHECK(LocaleFormat::format_currency(1234.5, "EUR", "symbol", "nl_NL") == String::utf8("€"
																						  "\xC2\xA0"
																						  "1.234,50"));
	CHECK(LocaleFormat::format_currency(1234.5, "JPY", "symbol", "ja_JP") == String::utf8("￥1,235"));
	CHECK(LocaleFormat::format_currency(1234.5, "RUB", "symbol", "ru_RU") == String::utf8("1"
																						  "\xC2\xA0"
																						  "234,50"
																						  "\xC2\xA0"
																						  "₽"));
	CHECK(LocaleFormat::format_currency(-1234.5, "SEK", "symbol", "sv_SE") == String::utf8(""
																						   "\xE2\x88\x92"
																						   "1"
																						   "\xC2\xA0"
																						   "234,50"
																						   "\xC2\xA0"
																						   "kr"));
	CHECK(LocaleFormat::format_currency(1234567.891, "INR", "symbol", "hi_IN") == String::utf8("₹12,34,567.89"));
	CHECK(LocaleFormat::format_currency(1234.5, "CNY", "symbol", "zh_CN") == String::utf8("¥1,234.50"));
	CHECK(LocaleFormat::format_currency(1234.5, "KRW", "symbol", "ko_KR") == String::utf8("₩1,235"));
	CHECK(LocaleFormat::format_currency(1234.5, "TRY", "symbol", "tr_TR") == String::utf8("₺1.234,50"));
	// The same through the static helper a script calls, and as a binding expression.
	CHECK(HtmlView::format_currency(1234.5, "EUR", "symbol", "de_DE") == String::utf8("1.234,50\xC2\xA0\xE2\x82\xAC"));
	CHECK(HtmlView::format_currency(5, "XYZ", "symbol", "en") == String("XYZ") + String::chr(0xA0) + "5.00"); // no data for it: the code
}

TEST_CASE("[HtmlUI][Leftovers] relative times are written the way Intl does") {
	CHECK(LocaleFormat::format_relative_time(-3, "day", "long", "always", "en_US") == String::utf8("3 days ago"));
	CHECK(LocaleFormat::format_relative_time(2, "hour", "long", "always", "en_US") == String::utf8("in 2 hours"));
	CHECK(LocaleFormat::format_relative_time(1, "day", "long", "always", "en_US") == String::utf8("in 1 day"));
	CHECK(LocaleFormat::format_relative_time(-1, "day", "long", "auto", "en_US") == String::utf8("yesterday"));
	CHECK(LocaleFormat::format_relative_time(1, "day", "long", "auto", "en_US") == String::utf8("tomorrow"));
	CHECK(LocaleFormat::format_relative_time(0, "year", "long", "auto", "en_US") == String::utf8("this year"));
	CHECK(LocaleFormat::format_relative_time(1, "week", "long", "auto", "en_US") == String::utf8("next week"));
	CHECK(LocaleFormat::format_relative_time(-5, "month", "short", "always", "en_US") == String::utf8("5 mo. ago"));
	CHECK(LocaleFormat::format_relative_time(3, "hour", "narrow", "always", "en_US") == String::utf8("in 3h"));
	CHECK(LocaleFormat::format_relative_time(1.5, "second", "long", "always", "en_US") == String::utf8("in 1.5 seconds"));
	CHECK(LocaleFormat::format_relative_time(3, "day", "long", "always", "de_DE") == String::utf8("in 3 Tagen"));
	CHECK(LocaleFormat::format_relative_time(2, "day", "long", "auto", "de_DE") == String::utf8("übermorgen"));
	CHECK(LocaleFormat::format_relative_time(5, "hour", "long", "always", "fr_FR") == String::utf8("dans 5 heures"));
	CHECK(LocaleFormat::format_relative_time(1, "year", "long", "auto", "fr_FR") == String::utf8("l’année prochaine"));
	CHECK(LocaleFormat::format_relative_time(2, "month", "long", "always", "es_ES") == String::utf8("dentro de 2 meses"));
	CHECK(LocaleFormat::format_relative_time(3, "day", "long", "always", "ja_JP") == String::utf8("3 日後"));
	CHECK(LocaleFormat::format_relative_time(-1, "day", "long", "auto", "ja_JP") == String::utf8("昨日"));
	CHECK(LocaleFormat::format_relative_time(-2, "week", "long", "always", "zh_CN") == String::utf8("2周前"));
	CHECK(LocaleFormat::format_relative_time(1, "year", "long", "auto", "ko_KR") == String::utf8("내년"));
	CHECK(LocaleFormat::format_relative_time(-2, "day", "long", "always", "ru_RU") == String::utf8("2 дня назад"));
	CHECK(LocaleFormat::format_relative_time(-5, "day", "long", "always", "ru_RU") == String::utf8("5 дней назад"));
	CHECK(LocaleFormat::format_relative_time(-21, "day", "long", "always", "ru_RU") == String::utf8("21 день назад"));
	CHECK(LocaleFormat::format_relative_time(1, "day", "long", "auto", "ru_RU") == String::utf8("завтра"));
	CHECK(LocaleFormat::format_relative_time(1, "hour", "long", "always", "pt_BR") == String::utf8("em 1 hora"));
	CHECK(LocaleFormat::format_relative_time(-2, "day", "long", "auto", "it_IT") == String::utf8("l’altro ieri"));
	CHECK(LocaleFormat::format_relative_time(-3, "day", "long", "always", "pl_PL") == String::utf8("3 dni temu"));
	CHECK(LocaleFormat::format_relative_time(5, "day", "long", "always", "pl_PL") == String::utf8("za 5 dni"));
	CHECK(HtmlView::format_relative_time(-3, "days", "long", "always", "en") == "3 days ago"); // plural spellings of the unit
	CHECK(HtmlView::format_relative_time(3, "bogus", "long", "always", "en") == ""); // not a unit
	CHECK(HtmlView::format_relative_time(-0.0, "day", "long", "always", "en") == "0 days ago"); // -0 is the past, as in Intl
}

TEST_CASE("[HtmlUI][Leftovers] a minus sign and the grouping of four digits follow the locale") {
	CHECK(LocaleFormat::format_number(-1234.5, 1, "de") == "-1.234,5"); // CLDR's hyphen-minus
	CHECK(LocaleFormat::format_number(-1234.5, 1, "sv") == String::chr(0x2212) + String("1") + String::chr(0xA0) + "234,5");
	CHECK(LocaleFormat::format_number(1234.5, 1, "es") == "1234,5"); // Spanish does not group four digits
	CHECK(LocaleFormat::format_number(12345.5, 1, "es") == "12.345,5");
	CHECK(LocaleFormat::format_number(1234.5, 1, "es_MX") == "1,234.5");
	CHECK(LocaleFormat::format_number(2.5, 2, "en") == "2.50"); // a fixed number of decimals pads
	CHECK(LocaleFormat::format_number(1234.5, 0, "en") == "1,235"); // and rounds half away from zero
}

TEST_CASE("[HtmlUI][Leftovers] a binding expression can call the currency and relative time helpers") {
	Dictionary model;
	model["price"] = 1234.5;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_model(model);
	view->load_html_string("<span id='a' bind:text=\"format_currency(price, 'USD', 'symbol', 'en')\"></span><span id='b' bind:text=\"format_relative_time(-2, 'hour', 'long', 'always', 'en')\"></span>");
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_text_content() == "$1,234.50");
	CHECK(view->get_element_by_id("b")->get_text_content() == "2 hours ago");
	memdelete(view);
}

// Whole-paragraph translation of mixed inline content.
struct ParagraphCatalogue {
	Ref<Translation> fr, ja;
	String locale_before;

	ParagraphCatalogue() {
		TranslationServer *ts = TranslationServer::get_singleton();
		locale_before = ts->get_locale();
		fr.instantiate();
		fr->set_locale("fr");
		fr->add_message("Read the [1]terms[/1] and [2]conditions[/2].", String::utf8("Lisez les [1]conditions[/1] et les [2]termes[/2]."));
		fr->add_message("Hello [1]big [2]wide[/2][/1] world", String::utf8("Bonjour le [1]grand [2]vaste[/2][/1] monde"));
		fr->add_message("A [1]brand[/1] and [2]more[/2]", String::utf8("Un [2]plus[/2] et [1]marque[/1]"));
		fr->add_message("Drop [1]this[/1] please", String::utf8("Merci"));
		fr->add_message("Closing [1]brackets[/1] [[ok]]", String::utf8("Fermer [1]crochets[/1] [[bon]]"));
		fr->add_message("Welcome back.", "Bon retour.");
		fr->add_message("Search", "Rechercher");
		fr->add_message("KEY_PARA", String::utf8("Cl\xC3\xA9 [1]lien[/1] fin"));
		fr->add_message("Broken [1]nesting[/1]", "Cass\xC3\xA9 [1]emboit\xC3\xA9");
		fr->add_message("Open [1]door[/1]", "Ouvrir", "verb");
		ja.instantiate();
		ja->set_locale("ja");
		ja->add_message("Click [1]here[/1] to continue.", String::utf8("\xE7\xB6\x9A\xE3\x81\x91\xE3\x82\x8B\xE3\x81\xAB\xE3\x81\xAF[1]\xE3\x81\x93\xE3\x81\xA1\xE3\x82\x89[/1]\xE3\x82\x92\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF"));
		ts->add_translation(fr);
		ts->add_translation(ja);
	}
	~ParagraphCatalogue() {
		TranslationServer *ts = TranslationServer::get_singleton();
		ts->remove_translation(fr);
		ts->remove_translation(ja);
		ts->set_locale(locale_before);
	}
};

static String shown_text(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &t = p_view->get_layout_tree();
	const Dom &dom = p_view->get_dom();
	String out;
	for (NodeId n = dom.next_in_tree_order(e->get_node(), e->get_node()); n != INVALID_NODE; n = dom.next_in_tree_order(n, e->get_node())) {
		if (dom.get(n).type == NODE_TEXT) {
			const BoxId *box = t.node_to_box.getptr(n);
			if (box) {
				out += t.boxes[*box].text;
			}
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][Leftovers] the message of a paragraph of mixed content has its inline elements as markers") {
	HtmlView *view = make_view(
			"<p id='a'>Read the <a href='#'>terms</a> and <b>conditions</b>.</p>"
			"<p id='b'>Hello <b>big <i>wide</i></b> world</p>"
			"<p id='c'>A <span translate='no'>brand</span> and <img src='none.png'> more <br> text</p>"
			"<p id='d'>Closing <b>brackets</b> [ok]</p>"
			"<p id='e'>Only text here</p>"
			"<p id='f'><b>12</b> 34 </p>"
			"<div id='g'>Block <div>inside</div> <b>x</b></div>"
			"<pre id='h'>a <b>b</b></pre>");
	const Dom &dom = view->get_dom();
	auto message = [&](const String &p_id) { return ViewLocalization::paragraph_message_of(dom, view->get_element_by_id(p_id)->get_node()); };
	CHECK(message("a") == "Read the [1]terms[/1] and [2]conditions[/2].");
	CHECK(message("b") == "Hello [1]big [2]wide[/2][/1] world");
	CHECK(message("c") == "A [1/] and [2/] more [3/] text"); // opaque: translate="no", an image, a line break
	CHECK(message("d") == "Closing [1]brackets[/1] [[ok]]");
	CHECK(message("e") == ""); // no inline element: translated per text node, as before
	CHECK(message("f") == ""); // nothing to translate in it
	CHECK(message("g") == ""); // a block inside: its own paragraphs are separate
	CHECK(message("h") == ""); // preformatted
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers] a paragraph is translated as one message and cut back into its text nodes") {
	ParagraphCatalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view(
			"<p id='a'>Read the <a id='a1' href='#'>terms</a> and <b id='a2'>conditions</b>.</p>"
			"<p id='b'>Hello <b id='b1'>big <i id='b2'>wide</i></b> world</p>"
			"<p id='c'>A <b id='c1'>brand</b> and <i id='c2'>more</i></p>"
			"<p id='d'>Drop <b id='d1'>this</b> please</p>"
			"<p id='e'>Closing <b id='e1'>brackets</b> [ok]</p>"
			"<p id='f'>Welcome back.</p>"
			"<p id='g'>Not <b id='g1'>in the catalogue</b> at all</p>"
			"<p id='h' data-tr='KEY_PARA'>Source <a id='h1' href='#'>link</a> text</p>"
			"<p id='i'>Broken <b id='i1'>nesting</b></p>");
	// The elements keep their words: the translator moved them between the markers.
	CHECK(shown_text(view, "a1") == "conditions");
	CHECK(shown_text(view, "a2") == "termes");
	CHECK(shown_text(view, "a").strip_edges() == "Lisez les conditions et les termes.");
	CHECK(shown_text(view, "b") == "Bonjour le grand vaste monde");
	CHECK(shown_text(view, "b2") == "vaste"); // nested
	CHECK(shown_text(view, "c").strip_edges() == "Un marque et plus"); // text goes after the element it follows in the translation: the elements stay in order
	CHECK(shown_text(view, "d").strip_edges() == "Merci"); // the translation leaves the element out
	CHECK(shown_text(view, "d1") == "");
	CHECK(shown_text(view, "e") == "Fermer crochets [bon]"); // [[ and ]] are literal brackets
	CHECK(shown_text(view, "f") == "Bon retour."); // a paragraph of plain text: per text node, as before
	CHECK(shown_text(view, "g") == "Not in the catalogue at all"); // no translation of the whole, none of the parts
	CHECK(shown_text(view, "h").strip_edges() == String::utf8("Cl\xC3\xA9 lien fin")); // data-tr names the message
	CHECK(shown_text(view, "i") == "Broken nesting"); // a translation that does not nest its markers is not used
	// The source stays in the DOM.
	CHECK(view->get_element_by_id("a")->get_text_content() == "Read the terms and conditions.");
	memdelete(view);
}

// The text of the boxes below an element in the order the layout has them (where a translated paragraph may have swapped its elements).
static void collect_box_text(const LayoutTree &p_tree, BoxId p_box, String &r_out) {
	const Box &b = p_tree.boxes[p_box];
	if (b.type == BOX_TEXT) {
		r_out += b.text;
	}
	for (BoxId c = b.first_child; c != INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
		collect_box_text(p_tree, c, r_out);
	}
}

static String shown_in_layout_order(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &t = p_view->get_layout_tree();
	const BoxId *box = t.node_to_box.getptr(e->get_node());
	REQUIRE(box);
	String out;
	collect_box_text(t, *box, out);
	return out;
}

TEST_CASE("[HtmlUI][Leftovers] a translation that swaps two elements shows them swapped, with the words between them") {
	ParagraphCatalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view(
			"<p id='c'>A <b id='c1'>brand</b> and <i id='c2'>more</i></p>"
			"<p id='a'>Read the <a id='a1' href='#'>terms</a> and <b id='a2'>conditions</b>.</p>"
			"<p id='b'>Hello <b id='b1'>big <i id='b2'>wide</i></b> world</p>");
	// "A [1]brand[/1] and [2]more[/2]" is "Un [2]plus[/2] et [1]marque[/1]": the second element comes first.
	CHECK(shown_in_layout_order(view, "c").strip_edges() == "Un plus et marque");
	CHECK(shown_in_layout_order(view, "c1") == "marque");
	CHECK(shown_in_layout_order(view, "c2") == "plus");
	const LayoutTree &t = view->get_layout_tree();
	CHECK(t.boxes[*t.node_to_box.getptr(view->get_element_by_id("c2")->get_node())].parent == t.boxes[*t.node_to_box.getptr(view->get_element_by_id("c1")->get_node())].parent);
	const Rect2 r1 = view->get_element_by_id("c1")->get_bounding_rect(), r2 = view->get_element_by_id("c2")->get_bounding_rect();
	CHECK(r2.position.x < r1.position.x); // on screen, "plus" stands left of "marque"
	// A translation that keeps the order lays it out as the source does.
	CHECK(shown_in_layout_order(view, "a").strip_edges() == "Lisez les conditions et les termes."); // these two also swap
	CHECK(shown_in_layout_order(view, "b") == "Bonjour le grand vaste monde"); // nested elements in order: nothing moves
	const Rect2 b1 = view->get_element_by_id("b1")->get_bounding_rect(), b2 = view->get_element_by_id("b2")->get_bounding_rect();
	CHECK(b2.position.x > b1.position.x);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers] a translated paragraph can move words around an element, in another language") {
	ParagraphCatalogue cat;
	TranslationServer::get_singleton()->set_locale("ja");
	HtmlView *view = make_view("<p id='a'>Click <a id='l' href='#'>here</a> to continue.</p>");
	CHECK(shown_text(view, "a") == String::utf8("\xE7\xB6\x9A\xE3\x81\x91\xE3\x82\x8B\xE3\x81\xAB\xE3\x81\xAF\xE3\x81\x93\xE3\x81\xA1\xE3\x82\x89\xE3\x82\x92\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF"));
	CHECK(shown_text(view, "l") == String::utf8("\xE3\x81\x93\xE3\x81\xA1\xE3\x82\x89")); // the link holds the words the translator put in it
	TranslationServer::get_singleton()->set_locale("en");
	memdelete(view);
	view = make_view("<p id='a'>Click <a id='l' href='#'>here</a> to continue.</p>");
	CHECK(shown_text(view, "a") == "Click here to continue.");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers][SceneTree] a locale switch translates a paragraph again, and a change of its text is seen") {
	ParagraphCatalogue cat;
	TranslationServer::get_singleton()->set_locale("en");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 400));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string("<p id='a'>Read the <a id='a1' href='#'>terms</a> and <b id='a2'>conditions</b>.</p>");
	view->update_now();
	CHECK(shown_text(view, "a") == "Read the terms and conditions.");
	TranslationServer::get_singleton()->set_locale("fr");
	SceneTree::get_singleton()->notification(MainLoop::NOTIFICATION_TRANSLATION_CHANGED); // the main loop does this
	view->update_now();
	CHECK(shown_text(view, "a").strip_edges() == "Lisez les conditions et les termes.");
	// Text of another node of the paragraph changes: the message is looked up again, and no longer matches.
	view->get_element_by_id("a2")->set_text_content("rules");
	view->update_now();
	CHECK(shown_text(view, "a") == "Read the terms and rules.");
	TranslationServer::get_singleton()->set_locale("en");
	SceneTree::get_singleton()->notification(MainLoop::NOTIFICATION_TRANSLATION_CHANGED);
	memdelete(view);
}

// The text boxes below a box.
static String shown_text_of_box(HtmlView *p_view, const Box *p_box) {
	const LayoutTree &t = p_view->get_layout_tree();
	String out;
	for (uint32_t i = 0; i < t.boxes.size(); i++) {
		if (t.boxes[i].type == BOX_TEXT) {
			for (BoxId a = t.boxes[i].parent; a != INVALID_BOX; a = t.boxes[a].parent) {
				if (&t.boxes[a] == p_box) {
					out += t.boxes[i].text;
					break;
				}
			}
		}
	}
	return out;
}

// The tooltip of a title attribute.
static const Box *tooltip_box(HtmlView *p_view) {
	const LayoutTree &t = p_view->get_layout_tree();
	const Dom &dom = p_view->get_dom();
	for (uint32_t i = 0; i < t.boxes.size(); i++) {
		if (t.boxes[i].node != INVALID_NODE && t.boxes[i].pseudo == PSEUDO_ELEMENT_NONE && dom.get(t.boxes[i].node).tag == StringName("-godot-pe-tooltip")) {
			return &t.boxes[i];
		}
	}
	return nullptr;
}

static void move_pointer(HtmlView *p_view, const Vector2 &p_position) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_position);
	mm->set_global_position(p_position);
	p_view->gui_input(mm);
}

TEST_CASE("[HtmlUI][Leftovers] a title attribute shows a tooltip after the pointer rests on its element") {
	HtmlView *view = make_view(
			"<style>button{display:block;margin:100px 0 0 100px;width:80px;height:30px}</style>"
			"<button id='a' title='Saves it'>Save</button>"
			"<div id='b' title='Outer'><span id='c'>inner text</span><i id='d' title=''>cancelled</i></div>"
			"<button id='e'>no title</button>");
	view->set_manual_clock(true);
	const Rect2 a = view->get_element_by_id("a")->get_bounding_rect();
	move_pointer(view, a.get_center());
	view->update_now();
	CHECK(tooltip_box(view) == nullptr); // not yet
	view->process_frame_for_test(0.3);
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	view->process_frame_for_test(0.3); // past the default delay of half a second
	view->update_now();
	const Box *tip = tooltip_box(view);
	REQUIRE(tip != nullptr);
	CHECK(view->get_element_by_id("a")->get_text_content() == "Save"); // the tooltip is not part of the element's content
	CHECK(shown_text_of_box(view, tip) == "Saves it");
	// It is beside the element it describes (above, as it fits), inside the view, and its tail points at it.
	CHECK(tip->border_rect.get_center().y < a.position.y);
	CHECK(Rect2(Vector2(), view->get_size()).encloses(tip->border_rect));
	// Leaving the element takes it away; an element with no title, or an empty one, shows nothing.
	move_pointer(view, view->get_element_by_id("e")->get_bounding_rect().get_center());
	view->process_frame_for_test(0.1);
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	view->process_frame_for_test(2.0);
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	// A child of an element with a title shows the title; an empty title on the child cancels it.
	move_pointer(view, view->get_element_by_id("c")->get_bounding_rect().get_center());
	view->process_frame_for_test(0.6);
	view->update_now();
	CHECK(tooltip_box(view) != nullptr);
	move_pointer(view, view->get_element_by_id("d")->get_bounding_rect().get_center());
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	view->process_frame_for_test(1.0);
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	// A press dismisses it, and it stays away until the pointer goes to another element.
	move_pointer(view, a.get_center());
	view->process_frame_for_test(0.6);
	view->update_now();
	REQUIRE(tooltip_box(view) != nullptr);
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(a.get_center());
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(true);
	view->gui_input(mb);
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	view->process_frame_for_test(2.0);
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers] the tooltip delay and the switch are the view's, and the title is translated") {
	ParagraphCatalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view("<style>button{display:block;margin:60px 0 0 60px;width:80px;height:30px}</style><button id='a' title='Search'>x</button>");
	view->set_manual_clock(true);
	view->set_tooltip_delay(0.1);
	move_pointer(view, view->get_element_by_id("a")->get_bounding_rect().get_center());
	view->process_frame_for_test(0.2);
	view->update_now();
	const Box *tip = tooltip_box(view);
	REQUIRE(tip != nullptr);
	CHECK(shown_text_of_box(view, tip) == "Rechercher");
	view->set_title_tooltips(false);
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	move_pointer(view, Vector2(5, 5));
	move_pointer(view, view->get_element_by_id("a")->get_bounding_rect().get_center());
	view->process_frame_for_test(1.0);
	view->update_now();
	CHECK(tooltip_box(view) == nullptr);
	memdelete(view);
}

// A broken image shows its alt text, as Chrome does.
TEST_CASE("[HtmlUI][Leftovers] a broken image shows the broken image icon and its alt text") {
	ParagraphCatalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view(
			"<style>img{margin:0}</style>"
			"<p>one <img id='a' src='missing_a.png' alt='Search'> after</p>"
			"<p>two <img id='b' src='missing_b.png' alt=''> after</p>"
			"<p>three <img id='c' src='missing_c.png'> after</p>"
			"<p><img id='d' src='missing_d.png' alt='Block alt' style='display:block;width:60px;height:20px'></p>"
			"<p>five <img id='e' src='missing_e.png' alt='Sized' width='100' height='50'> after</p>");
	const Box *a = box_of(view, "a");
	CHECK(a->type == BOX_INLINE); // not a replaced box: the icon and the text sit in the line
	REQUIRE(a->first_child != INVALID_BOX);
	const LayoutTree &t = view->get_layout_tree();
	const Box &icon = t.boxes[a->first_child];
	CHECK(icon.type == BOX_REPLACED);
	CHECK(icon.border_rect.size == Vector2(16, 16));
	REQUIRE(icon.next_sibling != INVALID_BOX);
	CHECK(t.boxes[icon.next_sibling].text == "Rechercher"); // the alt text is translated
	CHECK(a->border_rect.size.x > 16 + 40);
	// An empty alt shows nothing, no alt shows the icon.
	CHECK(box_of(view, "b")->border_rect.size == Vector2(0, 0));
	CHECK(box_of(view, "c")->border_rect.size == Vector2(16, 16));
	CHECK(box_of(view, "c")->type == BOX_REPLACED);
	// An <img> that is not inline has the box its style gives it, which clips; an inline one ignores width and height.
	const Box *d = box_of(view, "d");
	CHECK(d->border_rect.size == Vector2(60, 20));
	CHECK(d->style->overflow_x != OVERFLOW_VISIBLE);
	CHECK(box_of(view, "e")->type == BOX_INLINE);
	CHECK(box_of(view, "e")->border_rect.size.y < 30);
	memdelete(view);
}

// hidden=until-found (task 312): content-visibility: hidden, so the box stays and its contents are skipped; a fragment link to
// something inside shows it, after a beforematch event.
struct BeforeMatchLog : public Object {
	Vector<String> log;
	HtmlView *view = nullptr;
	String owner;
	void on(const Ref<HtmlEvent> &p_event) {
		Ref<HtmlElement> own = view->get_element_by_id(owner);
		log.push_back(owner + "<-" + p_event->get_target()->get_id() + (own->has_attribute("hidden") ? " (still hidden)" : " (shown)") + (p_event->get_bubbles() ? " bubbles" : " no bubble") + (p_event->get_cancelable() ? " cancelable" : ""));
	}
};

TEST_CASE("[HtmlUI][Leftovers] hidden=until-found keeps its box and skips its contents, hidden and the rest are display: none") {
	HtmlView *view = make_view(
			"<style>body{margin:0} div{width:200px;padding:5px;border:2px solid #333;font:16px sans-serif}</style>"
			"<div id='a' hidden='until-found'>Some text<p>a paragraph</p><button id='btn'>b</button></div>"
			"<div id='b' hidden='UNTIL-FOUND' style='height:50px'>sized</div>"
			"<div id='c' hidden='hidden'>none</div><div id='d' hidden>none</div><div id='e' hidden='until-foundx'>none</div>"
			"<div id='f'>shown</div>");
	CHECK(view->get_computed_style(view->get_element_by_id("a"), "display") == "block");
	CHECK(view->get_computed_style(view->get_element_by_id("a"), "content-visibility") == "hidden");
	CHECK(view->get_computed_style(view->get_element_by_id("b"), "content-visibility") == "hidden");
	CHECK(view->get_computed_style(view->get_element_by_id("c"), "display") == "none");
	CHECK(view->get_computed_style(view->get_element_by_id("d"), "display") == "none");
	CHECK(view->get_computed_style(view->get_element_by_id("e"), "display") == "none");
	CHECK(view->get_computed_style(view->get_element_by_id("f"), "content-visibility") == "visible");
	// Padding and border and nothing of the content in the height (as Chrome); the width is the block's own.
	const Rect2 a = view->get_element_by_id("a")->get_bounding_rect();
	CHECK(a.size.x == doctest::Approx(214.0f));
	CHECK(a.size.y == doctest::Approx(14.0f));
	CHECK(view->get_element_by_id("b")->get_bounding_rect().size.y == doctest::Approx(64.0f)); // its own height still applies
	// Nothing inside can be hit or focused; the box itself can.
	const LayoutTree &t = view->get_layout_tree();
	const BoxId hit = t.hit_test(Vector2(100, 7));
	REQUIRE(hit != INVALID_BOX);
	CHECK(String(view->get_dom().get(t.boxes[hit].node).id) == "a");
	view->get_element_by_id("btn")->focus();
	CHECK(view->get_focused_element().is_null());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers] a link to a fragment inside hidden=until-found reveals it, nearest ancestor first, after beforematch") {
	HtmlView *view = make_view(
			"<style>body{margin:0} div{padding:5px;font:16px sans-serif}</style>"
			"<a id='lk' href='#deep'>go</a><a id='lk2' href='#top'>top</a><div id='top'>top</div>"
			"<div id='outer' hidden='until-found'>outer<div id='inner' hidden='until-found'>inner <span id='deep'>deep</span></div></div>"
			"<div id='other' hidden='until-found'>other <span id='elsewhere'>x</span></div>",
			Size2(400, 600));
	BeforeMatchLog inner_log, outer_log;
	inner_log.view = outer_log.view = view;
	inner_log.owner = "inner";
	outer_log.owner = "outer";
	view->get_element_by_id("inner")->add_event_listener("beforematch", callable_mp(&inner_log, &BeforeMatchLog::on));
	view->get_element_by_id("outer")->add_event_listener("beforematch", callable_mp(&outer_log, &BeforeMatchLog::on));
	const float before = view->get_element_by_id("outer")->get_bounding_rect().size.y;
	CHECK(before == doctest::Approx(10.0f)); // the padding only
	// A link to something that is not hidden reveals nothing.
	view->get_element_by_id("lk2")->click();
	CHECK(view->get_element_by_id("outer")->has_attribute("hidden"));
	CHECK(inner_log.log.size() == 0);
	view->get_element_by_id("lk")->click();
	// inner's own event first, then it bubbles to outer, then outer's own: each with the attribute still on, bubbling, not cancelable.
	REQUIRE(inner_log.log.size() == 1);
	CHECK(inner_log.log[0] == "inner<-inner (still hidden) bubbles");
	REQUIRE(outer_log.log.size() == 2);
	CHECK(outer_log.log[0] == "outer<-inner (still hidden) bubbles");
	CHECK(outer_log.log[1] == "outer<-outer (still hidden) bubbles");
	CHECK_FALSE(view->get_element_by_id("outer")->has_attribute("hidden"));
	CHECK_FALSE(view->get_element_by_id("inner")->has_attribute("hidden"));
	view->update_now();
	CHECK(view->get_element_by_id("outer")->get_bounding_rect().size.y > before + 20.0f); // its contents are laid out and shown
	CHECK(view->get_computed_style(view->get_element_by_id("outer"), "content-visibility") == "visible");
	// Unrelated hidden content stays hidden.
	CHECK(view->get_element_by_id("other")->has_attribute("hidden"));
	memdelete(view);
}

} // namespace TestHtmlUILeftovers
