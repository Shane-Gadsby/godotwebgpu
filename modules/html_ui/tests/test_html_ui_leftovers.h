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
	CHECK(box_of(view, "rtl")->scroll_offset.x == -120);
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
	const String small = String::utf8("きゃきゅきょっぁぃぅぇぉゃゅょゎァィゥェォッャュョヮヵヶ日本語ラーメンカレーライスサーバー");
	const String iter = String::utf8("日々日々々日ゝ日ゞ日ヽ日ヾ日〻日々日々日ゝゞヽヾ日々日日");
	HtmlView *view = make_view(
			"<style>div{margin:0;font-size:16px;line-height:20px}</style>"
			"<div id='sn' lang='ja' style='width:48px;line-break:normal'>" +
			small + "</div>"
					"<div id='ss' lang='ja' style='width:48px;line-break:strict'>" +
			small + "</div>"
					"<div id='sl' lang='ja' style='width:48px;line-break:loose'>" +
			small + "</div>"
					"<div id='sa' lang='ja' style='width:64px;line-break:anywhere'>" +
			small + "</div>"
					"<div id='ss64' lang='ja' style='width:64px;line-break:strict'>" +
			small + "</div>"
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

} // namespace TestHtmlUILeftovers
