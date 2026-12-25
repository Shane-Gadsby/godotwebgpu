/**************************************************************************/
/*  test_html_ui_rare_style.h                                             */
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

#include "modules/html_ui/style/computed_style.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/tests/test_html_ui_style.h"

// Tasks 682 and 683: the members few elements set are in records of the ones that are set together (ComputedStyle::grid(), mask() and
// so on), and a style makes a record only when it has one of its members.

namespace TestHtmlUIRareStyle {

using namespace HtmlUI;

// The names of the records p_style holds that are not the initial style's (which has the one of grid-auto-columns and -rows, shared).
static String own_records(const ComputedStyle &p_style) {
	const ComputedStyle &initial = css_initial_style();
	String names;
#define HTML_STYLE_RECORD_NAME(m_type, m_name) \
	if (p_style.m_name##_box.is_valid() && p_style.m_name##_box != initial.m_name##_box) { \
		names += #m_name " "; \
	}
	HTML_STYLE_RECORDS(HTML_STYLE_RECORD_NAME)
#undef HTML_STYLE_RECORD_NAME
	return names.strip_edges();
}

TEST_CASE("[HtmlUI][RareStyle] a style that sets none of them keeps no record, and the shorthands that say none make none") {
	TestHtmlUIStyle::Page p(
			"<ul id=u><li id=l>x<span id=s>y</span></li></ul><div id=a>a</div><div id=b>b</div><div id=c>c</div><div id=d>d</div>",
			"#u{list-style:none}"
			"#a{border:1px solid red;background:#eee;border-image:none}"
			"#b{clip-path:none;-webkit-box-reflect:none;list-style-image:none;mask-border:none}"
			"#c{background:red;border-image-slice:100%;border-image-width:1;border-image-outset:0;border-image-repeat:stretch}"
			"#d{list-style-image:inherit;border-image-source:initial;clip-path:unset}");
	for (const char *id : { "u", "l", "s", "a", "b", "c", "d" }) {
		CHECK_MESSAGE(own_records(p.style(id)) == "", id, " made a record for initial values: ", own_records(p.style(id)));
	}
	// The control: one of them set makes the record, and only for that element.
	TestHtmlUIStyle::Page q("<div id=a>a</div><div id=b>b</div>", "#a{clip-path:circle(40%)}");
	CHECK(own_records(q.style("a")) == "clip");
	CHECK(q.style("a").clip().clip_path.kind == ClipPath::SHAPE);
	CHECK(own_records(q.style("b")) == "");
	CHECK(q.style("b").clip().clip_path.kind == ClipPath::NONE);
	CHECK(q.computed("a", "clip-path") == "circle(40%)");
	CHECK(q.computed("b", "clip-path") == "none");
}

TEST_CASE("[HtmlUI][RareStyle] list-style-image is inherited and the rest of the record is not") {
	TestHtmlUIStyle::Page p(
			"<ul id=u><li id=l><span id=s>y</span></li></ul><div id=o><i id=i>z</i></div>",
			"#u{list-style-image:linear-gradient(red,blue);border-image-source:linear-gradient(red,blue);clip-path:circle(10px)}"
			"#o{border-image-source:linear-gradient(red,blue)}");
	CHECK(p.style("u").inherited_text().list_style_image.image_kind == BackgroundLayer::IMAGE_GRADIENT);
	CHECK(p.style("l").inherited_text().list_style_image.image_kind == BackgroundLayer::IMAGE_GRADIENT);
	CHECK(p.style("s").inherited_text().list_style_image.image_kind == BackgroundLayer::IMAGE_GRADIENT);
	for (const char *id : { "l", "s", "i" }) {
		CHECK_MESSAGE(p.style(id).effects().border_image_source.image_kind == BackgroundLayer::IMAGE_NONE, id);
		CHECK_MESSAGE(p.style(id).clip().clip_path.kind == ClipPath::NONE, id);
	}
	CHECK(own_records(p.style("i")) == "");
	CHECK(p.style("o").effects().border_image_source.image_kind == BackgroundLayer::IMAGE_GRADIENT);
	CHECK(p.computed("l", "list-style-image").begins_with("linear-gradient"));
	CHECK(p.computed("l", "border-image-source") == "none");
}

TEST_CASE("[HtmlUI][RareStyle] copies of a style share the record until one writes, and the diff reads through it") {
	ComputedStyle a;
	CHECK(own_records(a) == "");
	a.effects_mut().border_image_repeat_x = 2;
	ComputedStyle b = a;
	CHECK(b.effects_box == a.effects_box); // shared
	CHECK(css_diff_styles(a, b) == 0);
	b.effects_mut().border_image_repeat_x = 1;
	CHECK(b.effects_box != a.effects_box); // copy on write
	CHECK(a.effects().border_image_repeat_x == 2);
	CHECK(b.effects().border_image_repeat_x == 1);
	CHECK((css_diff_styles(a, b) & STYLE_DIFF_PAINT) != 0);
	ComputedStyle plain;
	CHECK((css_diff_styles(a, plain) & STYLE_DIFF_PAINT) != 0); // a record against none
	ComputedStyle same_values;
	same_values.effects_mut().border_image_repeat_x = 2;
	CHECK(css_diff_styles(a, same_values) == 0); // two records with the same values
	// A write of the initial value into a style without a record makes none.
	ComputedStyle c;
	c.set_rare(&EffectStyle::border_image_repeat_x, (uint8_t)0);
	c.set_rare(&clip_record::clip_path, ClipPath());
	CHECK(own_records(c) == "");
	// list-style-image changes the layout of a list item.
	ComputedStyle d;
	BackgroundLayer g;
	g.image_kind = BackgroundLayer::IMAGE_GRADIENT;
	d.inherited_text_mut().list_style_image = g;
	CHECK((css_diff_styles(plain, d) & STYLE_DIFF_LAYOUT) != 0);
}

// Task 683: an element that sets a member of one record pays for that record alone.
TEST_CASE("[HtmlUI][RareStyle] an element that sets one member has its record and no other") {
	TestHtmlUIStyle::Page p(
			"<div id=g>a</div><div id=t>b</div><div id=s>c</div><div id=f>d</div><div id=m>e</div><div id=o>f</div>",
			"#g{grid-template-columns:1fr 1fr}#t{translate:1px}#s{scroll-margin-top:4px}#f{filter:blur(1px)}#m{counter-reset:x}"
			"#o{grid-template-columns:none;translate:none;scroll-margin-top:0;filter:none;counter-reset:none;text-indent:0;"
			"transform-origin:50% 50%;-godot-outline:none}");
	CHECK(own_records(p.style("g")) == "grid");
	CHECK(own_records(p.style("t")) == "transform3d");
	CHECK(own_records(p.style("s")) == "scroll_anchor");
	CHECK(own_records(p.style("f")) == "effects");
	CHECK(own_records(p.style("m")) == "misc");
	CHECK(own_records(p.style("o")) == "");
}

TEST_CASE("[HtmlUI][RareStyle] the children of a decorated element share the list of lines above them") {
	TestHtmlUIStyle::Page p("<div id=u><p id=a>a</p><p id=b>b</p><p id=c>c</p></div>",
			"#u{text-decoration:underline}#a{margin:1px}#b{margin:2px}#c{margin:3px}");
	REQUIRE(p.style("a").decorations_above.is_valid());
	CHECK(p.style("a").decorations_above->items.size() == 1);
	CHECK(p.style("a").decorations_above == p.style("b").decorations_above);
	CHECK(p.style("b").decorations_above == p.style("c").decorations_above);
	// What it is: the line of the parent, and nothing else, whoever asked first.
	CHECK(p.style("c").decorations_above->items[0].line == p.style("u").text_decoration_line);
	// A parent whose own line changed makes another list.
	p.set_attr("u", "style", "text-decoration:line-through");
	REQUIRE(p.style("a").decorations_above.is_valid());
	CHECK(p.style("a").decorations_above->items[0].line == p.style("u").text_decoration_line);
	CHECK(p.style("a").decorations_above == p.style("b").decorations_above);
}

TEST_CASE("[HtmlUI][RareStyle] background: <colour> expands to initial for the layer longhands") {
	ComputedStyle style;
	StyleContext ctx;
	ctx.style = &style;
	const CssTokenList colour = TestHtmlUIStyle::toks("#123456");
	Vector<LonghandValue> parts;
	REQUIRE(css_expand_shorthand(CSS_PROP_BACKGROUND, colour, ctx, parts));
	int layer_longhands = 0;
	for (const LonghandValue &lv : parts) {
		const bool is_initial = lv.value.size() == 1 && lv.value[0].value == "initial";
		if (lv.prop == CSS_PROP_BACKGROUND_COLOR) {
			CHECK(!is_initial);
			continue;
		}
		layer_longhands++;
		CHECK_MESSAGE(is_initial, itos(lv.prop));
	}
	CHECK(layer_longhands == 8); // image, position x and y, size, repeat, origin, clip, attachment
	// Two layers are still written out: the computed value has an entry for each.
	parts.clear();
	REQUIRE(css_expand_shorthand(CSS_PROP_BACKGROUND, TestHtmlUIStyle::toks("none, red"), ctx, parts));
	for (const LonghandValue &lv : parts) {
		if (lv.prop == CSS_PROP_BACKGROUND_REPEAT) {
			CHECK(lv.value.size() > 1);
		}
	}
}

TEST_CASE("[HtmlUI][RareStyle] a background that is only a colour keeps the initial layers") {
	TestHtmlUIStyle::Page p("<div id=a>a</div><div id=b>b</div><div id=c>c</div>",
			"#a{background:#123456}"
			"#b{background:url(res://x.png) no-repeat, red}"
			"#c{background:linear-gradient(red,blue),linear-gradient(blue,red)}");
	CHECK(p.style("a").background_layers.is_empty());
	CHECK(p.style("a").background_layers_unpainted.is_empty());
	CHECK(p.style("a").background_color.is_equal_approx(Color::html("#123456")));
	CHECK(p.computed("a", "background-image") == "none");
	CHECK(p.computed("a", "background-position-x") == "0%");
	CHECK(p.computed("a", "background-repeat") == "repeat");
	CHECK(p.computed("a", "background-size") == "auto");
	CHECK(p.computed("a", "background-origin") == "padding-box");
	CHECK(p.computed("a", "background-clip") == "border-box");
	CHECK(p.computed("a", "background-attachment") == "scroll");
	CHECK(p.style("b").background_layers.size() == 2);
	CHECK(p.style("b").background_layers[0].repeat_x == 1);
	CHECK(p.computed("b", "background-position-x") == "0%, 0%"); // an entry for each layer, as ever
	CHECK(p.style("c").background_layers.size() == 2);
	CHECK(p.computed("c", "background-position-x") == "0%, 0%");
}

// Task 932: the predicates layout, hit testing and paint ask of every box look for the record before reading it. Each member that
// decides one must still be seen.
TEST_CASE("[HtmlUI][RareStyle] the box predicates see every record member that decides them") {
	struct Row {
		const char *css;
		bool transform, family, hit_special, containing_block, mask, stacking;
	};
	const Row rows[] = {
		{ "", false, false, false, false, false, false },
		{ "transform:rotate(1deg)", true, true, true, true, false, false },
		{ "translate:1px", true, true, true, true, false, false },
		{ "rotate:1deg", true, true, true, true, false, false },
		{ "scale:2", true, true, true, true, false, false },
		{ "perspective:100px", false, true, true, true, false, false },
		{ "transform-style:preserve-3d", false, true, true, true, false, false },
		{ "backface-visibility:hidden", false, false, true, false, false, false },
		{ "position:fixed", false, false, true, false, false, false },
		{ "position:sticky", false, false, true, false, false, false },
		{ "filter:blur(1px)", false, false, false, true, false, false },
		{ "backdrop-filter:blur(1px)", false, false, false, true, false, false },
		{ "will-change:transform", false, false, false, true, false, true },
		{ "will-change:opacity", false, false, false, false, false, true },
		{ "mask-image:linear-gradient(red,blue)", false, false, false, false, true, false },
		// A record there for another of its members decides nothing.
		{ "transform-origin:0 0", false, false, false, false, false, false },
		{ "box-decoration-break:clone", false, false, false, false, false, false },
		{ "mask-repeat:no-repeat", false, false, false, false, false, false },
		{ "counter-reset:a", false, false, false, false, false, false },
	};
	for (const Row &row : rows) {
		TestHtmlUIStyle::Page p("<div id=a>a</div>", String("#a{") + row.css + "}");
		const ComputedStyle &s = p.style("a");
		CHECK_MESSAGE(s.has_transform() == row.transform, row.css);
		CHECK_MESSAGE(s.has_transform_family() == row.family, row.css);
		CHECK_MESSAGE(s.hit_special() == row.hit_special, row.css);
		CHECK_MESSAGE(s.makes_containing_block() == row.containing_block, row.css);
		CHECK_MESSAGE(s.has_mask() == row.mask, row.css);
		CHECK_MESSAGE(s.will_change_stacking() == row.stacking, row.css);
	}
	// preserve-3d is flat for anything drawn as one picture, whichever record says so.
	const char *flattening[] = { "filter:blur(1px)", "backdrop-filter:blur(1px)", "clip-path:circle(40%)", "-webkit-box-reflect:below", "mask-image:linear-gradient(red,blue)", "-godot-material:url(res://m.tres)" };
	TestHtmlUIStyle::Page plain("<div id=a>a</div>", "#a{transform-style:preserve-3d}");
	CHECK(plain.style("a").used_preserve_3d());
	for (const char *css : flattening) {
		TestHtmlUIStyle::Page p("<div id=a>a</div>", String("#a{transform-style:preserve-3d;") + css + "}");
		CHECK_MESSAGE(!p.style("a").used_preserve_3d(), css);
	}
}

} // namespace TestHtmlUIRareStyle
