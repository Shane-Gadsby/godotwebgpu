/**************************************************************************/
/*  test_html_ui_design_tokens.h                                          */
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

#ifdef TOOLS_ENABLED

#include "tests/test_macros.h"

#include "modules/html_ui/editor/design_tokens.h"

// The token editor's reading and writing of a design-token sheet (task 649).

namespace TestHtmlUIDesignTokens {

using namespace HtmlUI;

static const char *SHEET = "/* Tokens. */\n"
						   ":root {\n"
						   "\t--ink: #eaf0ff;\n"
						   "\t--panel: rgba(20, 26, 48, 0.92);\n"
						   "\t--radius: 0.5rem;\n"
						   "\t--gap : 12px !important;\n"
						   "\t--font-body: \"Inter\", sans-serif;\n"
						   "\t--shadow: 0 2px 8px #0008;\n"
						   "\t--text: var(--ink);\n"
						   "\t--speed: 200ms;\n"
						   "\tcolor: var(--ink);\n"
						   "}\n"
						   "\n"
						   "[data-theme=\"light\"] {\n"
						   "\t--ink: #112;\n"
						   "}\n"
						   "\n"
						   ".card {\n"
						   "\t--pad: 8px;\n"
						   "}\n"
						   "\n"
						   "@media (max-width: 600px) {\n"
						   "\t:root { --radius: 0; }\n"
						   "}\n";

static const DesignToken *find(const Vector<DesignToken> &p_tokens, const String &p_selector, const String &p_name) {
	for (const DesignToken &t : p_tokens) {
		if (t.selector == p_selector && t.name == p_name) {
			return &t;
		}
	}
	return nullptr;
}

TEST_CASE("[HtmlUI][EditorTools][Tokens] the custom properties of :root and the theme variants are listed, a component's own are not") {
	const Vector<DesignToken> tokens = DesignTokens::read(SHEET);
	CHECK(tokens.size() == 9); // Eight in :root, one in the light theme. Not --pad (.card), not --radius in the media query.
	CHECK(find(tokens, ":root", "--pad") == nullptr);
	REQUIRE(find(tokens, ":root", "--ink") != nullptr);
	CHECK(find(tokens, ":root", "--ink")->value == "#eaf0ff");
	REQUIRE(find(tokens, "[data-theme=\"light\"]", "--ink") != nullptr);
	CHECK(find(tokens, "[data-theme=\"light\"]", "--ink")->value == "#112");
	// Not a token: a declaration that is not a custom property.
	for (const DesignToken &t : tokens) {
		CHECK(t.name.begins_with("--"));
	}
}

TEST_CASE("[HtmlUI][EditorTools][Tokens] a token is a colour, a size, a font or other by its value, and an alias by what it names") {
	const Vector<DesignToken> tokens = DesignTokens::read(SHEET);
	CHECK(find(tokens, ":root", "--ink")->kind == DesignToken::COLOUR);
	CHECK(find(tokens, ":root", "--panel")->kind == DesignToken::COLOUR);
	CHECK(find(tokens, ":root", "--radius")->kind == DesignToken::SIZE);
	CHECK(find(tokens, ":root", "--gap")->kind == DesignToken::SIZE);
	CHECK(find(tokens, ":root", "--gap")->important);
	CHECK(find(tokens, ":root", "--gap")->value == "12px");
	CHECK(find(tokens, ":root", "--speed")->kind == DesignToken::SIZE);
	CHECK(find(tokens, ":root", "--font-body")->kind == DesignToken::FONT);
	CHECK(find(tokens, ":root", "--shadow")->kind == DesignToken::OTHER);
	const DesignToken *alias = find(tokens, ":root", "--text");
	REQUIRE(alias != nullptr);
	CHECK(alias->alias);
	CHECK(alias->kind == DesignToken::COLOUR);
	CHECK(DesignTokens::kind_of("--x", "tomato") == DesignToken::COLOUR);
	CHECK(DesignTokens::kind_of("--x", "calc(1px + 2px)") == DesignToken::OTHER);
	CHECK(DesignTokens::kind_of("--line-height", "1.5") == DesignToken::SIZE);
}

TEST_CASE("[HtmlUI][EditorTools][Tokens] numbers read with their unit and are written as a person writes them") {
	double n = 0;
	String unit;
	REQUIRE(DesignTokens::parse_number("12px", n, unit));
	CHECK(n == 12);
	CHECK(unit == "px");
	REQUIRE(DesignTokens::parse_number("-0.5rem", n, unit));
	CHECK(n == -0.5);
	CHECK(unit == "rem");
	REQUIRE(DesignTokens::parse_number("1.5", n, unit));
	CHECK(unit == "");
	CHECK_FALSE(DesignTokens::parse_number("12 px", n, unit));
	CHECK_FALSE(DesignTokens::parse_number("auto", n, unit));
	CHECK_FALSE(DesignTokens::parse_number("1foo", n, unit));
	CHECK(DesignTokens::format_number(12.0) == "12");
	CHECK(DesignTokens::format_number(1.5) == "1.5");
	CHECK(DesignTokens::format_number(0.25) == "0.25");
	CHECK(DesignTokens::format_number(-0.0) == "0");
}

TEST_CASE("[HtmlUI][EditorTools][Tokens] setting a token changes its value and nothing else in the file") {
	const String text = SHEET;
	String error;
	Vector<SourceEdit> edits = DesignTokens::set_value(text, ":root", "--ink", "#ff8800", &error);
	REQUIRE(error.is_empty());
	String after = SourceText::apply_edits(text, edits);
	CHECK(after == text.replace("--ink: #eaf0ff;", "--ink: #ff8800;"));

	// The variant's own declaration, not :root's.
	edits = DesignTokens::set_value(text, "[data-theme=\"light\"]", "--ink", "#223", &error);
	REQUIRE(error.is_empty());
	after = SourceText::apply_edits(text, edits);
	CHECK(after == text.replace("--ink: #112;", "--ink: #223;"));

	// !important and the odd spacing of `--gap :` stay.
	edits = DesignTokens::set_value(text, ":root", "--gap", "16px", &error);
	REQUIRE(error.is_empty());
	after = SourceText::apply_edits(text, edits);
	CHECK(after.contains("--gap : 16px !important;"));
	CHECK(after.replace("--gap : 16px !important;", "--gap : 12px !important;") == text);

	// Writing what is there is no change; a token that is not there is an error and no edit.
	edits = DesignTokens::set_value(text, ":root", "--radius", "0.5rem", &error);
	CHECK(SourceText::apply_edits(text, edits) == text);
	edits = DesignTokens::set_value(text, ":root", "--nope", "1", &error);
	CHECK(edits.is_empty());
	CHECK_FALSE(error.is_empty());
}

} // namespace TestHtmlUIDesignTokens

#endif // TOOLS_ENABLED
