/**************************************************************************/
/*  test_html_ui_tokens_import.h                                          */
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

#include "core/io/file_access.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/design_tokens.h"
#include "modules/html_ui/editor/tokens_import.h"
#include "modules/html_ui/editor/ui_kit_installer.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Design token files into a style sheet, and what design tools' exports need from the engine (task 659).

namespace TestHtmlUITokensImport {

using namespace HtmlUI;

static TokenImportResult import(const String &p_sheet, const String &p_json, const String &p_selector = ":root", bool p_px = true) {
	TokenImportOptions options;
	options.selector = p_selector;
	options.figma_numbers_are_px = p_px;
	Vector<TokenImportSource> sources;
	sources.push_back({ "a.tokens.json", p_json });
	return TokensImport::apply(p_sheet, sources, options);
}

static String value_of(const String &p_sheet, const String &p_name, const String &p_selector = ":root") {
	for (const DesignToken &t : DesignTokens::read(p_sheet)) {
		if (t.name == p_name && t.selector == p_selector) {
			return t.value;
		}
	}
	return "<none>";
}

TEST_CASE("[HtmlUI][EditorTools][TokensImport] the format's types become CSS values, aliases stay var()") {
	const TokenImportResult r = import("", R"j({
		"color": { "$type": "color",
			"brand": { "$value": { "colorSpace": "srgb", "components": [0.0627451, 0.5, 1], "hex": "#107fff" } },
			"scrim": { "$value": { "colorSpace": "srgb", "components": [0, 0, 0], "alpha": 0.5 } },
			"wide": { "$value": { "colorSpace": "display-p3", "components": [1, 0.5, 0] } },
			"ok": { "$value": { "colorSpace": "oklch", "components": [0.7, 0.1, 200], "alpha": 0.8 } },
			"link": { "$value": "{color.brand}" }
		},
		"space": { "$type": "dimension", "md": { "$value": { "value": 16, "unit": "px" } }, "lg": { "$value": { "value": 1.5, "unit": "rem" } } },
		"motion": { "fast": { "$type": "duration", "$value": { "value": 200, "unit": "ms" } }, "ease": { "$type": "cubicBezier", "$value": [0.4, 0, 0.2, 1] } },
		"font": { "body": { "$type": "fontFamily", "$value": ["Inter", "sans-serif"] }, "bold": { "$type": "fontWeight", "$value": "semi-bold" } },
		"shadow": { "card": { "$type": "shadow", "$value": [ { "offsetX": { "value": 0, "unit": "px" }, "offsetY": { "value": 4, "unit": "px" }, "blur": { "value": 10, "unit": "px" }, "spread": { "value": 0, "unit": "px" }, "color": "{color.scrim}" }, { "x": "0", "y": "1", "blur": "2", "color": "#000", "type": "innerShadow" } ] } },
		"border": { "focus": { "$type": "border", "$value": { "color": "{color.brand}", "width": { "value": 2, "unit": "px" }, "style": "solid" } } },
		"fade": { "$type": "gradient", "$value": [ { "color": "#000000", "position": 0 }, { "color": "#ffffff", "position": 1 } ] },
		"text": { "title": { "$type": "typography", "$value": { "fontFamily": "{font.body}", "fontSize": { "value": 24, "unit": "px" }, "fontWeight": 700, "lineHeight": 1.5, "letterSpacing": { "value": -0.5, "unit": "px" } } } }
	})j");
	REQUIRE_MESSAGE(r.error.is_empty(), r.error);
	CHECK(r.skipped.is_empty());
	CHECK(value_of(r.text, "--color-brand") == "#1080ff");
	CHECK(value_of(r.text, "--color-scrim") == "rgba(0, 0, 0, 0.5)");
	CHECK(value_of(r.text, "--color-wide") == "color(display-p3 1 0.5 0)");
	CHECK(value_of(r.text, "--color-ok") == "oklch(0.7 0.1 200 / 0.8)");
	CHECK(value_of(r.text, "--color-link") == "var(--color-brand)");
	CHECK(value_of(r.text, "--space-md") == "16px");
	CHECK(value_of(r.text, "--space-lg") == "1.5rem");
	CHECK(value_of(r.text, "--motion-fast") == "200ms");
	CHECK(value_of(r.text, "--motion-ease") == "cubic-bezier(0.4, 0, 0.2, 1)");
	CHECK(value_of(r.text, "--font-body") == "\"Inter\", sans-serif");
	CHECK(value_of(r.text, "--font-bold") == "600");
	CHECK(value_of(r.text, "--shadow-card") == "0px 4px 10px 0px var(--color-scrim), inset 0 1px 2px 0 #000");
	CHECK(value_of(r.text, "--border-focus") == "2px solid var(--color-brand)");
	CHECK(value_of(r.text, "--fade") == "linear-gradient(#000000 0%, #ffffff 100%)");
	CHECK(value_of(r.text, "--text-title") == "700 24px/1.5 var(--font-body)");
	CHECK(value_of(r.text, "--text-title-letter-spacing") == "-0.5px");

	// And the engine takes every one of them: nothing of the written sheet is dropped where it is used.
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>" + r.text + "#a { color: var(--color-wide); background: var(--fade); box-shadow: var(--shadow-card); border: var(--border-focus); font: var(--text-title); width: var(--space-lg); }</style><div id=\"a\">x</div>", "res://t.html");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(a->get_computed_style("width") == "24px");
	CHECK(a->get_computed_style("font-size") == "24px");
	CHECK(a->get_computed_style("font-weight") == "700");
	CHECK(a->get_computed_style("border-top-width") == "2px");
	CHECK(a->get_computed_style("box-shadow") != "none");
	CHECK(a->get_computed_style("background-image") != "none");
	a.unref();
	memdelete(view);
}

TEST_CASE("[HtmlUI][EditorTools][TokensImport] a Figma export: numbers are pixels where they are lengths, the code syntax names the property") {
	const char *json = R"j({
		"spacing": { "md": { "$type": "number", "$value": 16, "$extensions": { "com.figma.scopes": ["GAP"] } } },
		"layer": { "opacity": { "$type": "number", "$value": 0.4, "$extensions": { "com.figma.scopes": ["ALL_SCOPES"] } } },
		"type": { "line-height-body": { "$type": "number", "$value": 24, "$extensions": { "com.figma.variableId": "1" } }, "line-height-tight": { "$type": "number", "$value": 1.2, "$extensions": { "com.figma.variableId": "2" } } },
		"accent": { "$type": "color", "$value": { "colorSpace": "srgb", "components": [1, 0, 0] }, "$extensions": { "com.figma.codeSyntax": { "WEB": "var(--Brand-Default)"
}
}
}
,
		"family" : { "font" : { "$type" : "string", "$value" : "Inter" } },
				   "flag" : { "$type" : "boolean", "$value" : true },
							"$extensions" : { "com.figma.modeName" : "Dark" }
})j";
	const TokenImportResult r = import("", json);
	REQUIRE_MESSAGE(r.error.is_empty(), r.error);
	CHECK(value_of(r.text, "--spacing-md") == "16px");
	CHECK(value_of(r.text, "--layer-opacity") == "0.4");
	CHECK(value_of(r.text, "--type-line-height-body") == "24px");
	CHECK(value_of(r.text, "--type-line-height-tight") == "1.2");
	CHECK(value_of(r.text, "--Brand-Default") == "#ff0000");
	CHECK(value_of(r.text, "--family-font") == "\"Inter\"");
	CHECK(r.skipped.size() == 1); // The boolean.
	CHECK(value_of(import("", json, ":root", false).text, "--spacing-md") == "16");
	// A plain W3C number is a number, whatever the option says.
	CHECK(value_of(import("", R"j({ "spacing": { "$type": "number", "$value": 16 } })j").text, "--spacing") == "16");

	Vector<TokenImportSource> sources;
	sources.push_back({ "Mode 1.tokens.json", json });
	CHECK(TokensImport::suggest_selector(sources) == "[data-theme=\"dark\"]");
}

TEST_CASE("[HtmlUI][EditorTools][TokensImport] the UI kit's tokens.css: its names are set in place, the rest of the file stays") {
	Vector<uint8_t> data;
	REQUIRE(UiKitInstaller::get_file("tokens.css", data));
	const String kit = String::utf8((const char *)data.ptr(), data.size());
	const char *json = R"j({ "color": { "$type": "color", "accent": { "$value": "#ff8800" }, "hot": { "$value": "{color.accent}" } }, "radius": { "$type": "dimension", "$value": { "value": 4, "unit": "px" } } })j";
	const TokenImportResult r = import(kit, json);
	REQUIRE_MESSAGE(r.error.is_empty(), r.error);
	CHECK(value_of(r.text, "--ui-accent") == "#ff8800");
	CHECK(value_of(r.text, "--color-accent") == "var(--ui-accent)"); // What the CSS copied from Figma names.
	CHECK(value_of(r.text, "--color-hot") == "var(--color-accent)");
	CHECK(value_of(r.text, "--ui-radius") == "4px");
	CHECK(value_of(r.text, "--radius") == "var(--ui-radius)");
	CHECK(r.changed.size() == 2);
	CHECK(r.text.contains("/* behind a full screen (main menu) */"));
	CHECK(r.text.contains("\t--ui-accent: #ff8800;\n"));

	// The same import again changes nothing.
	const TokenImportResult again = import(r.text, json);
	CHECK(again.text == r.text);
	CHECK(again.added.is_empty());
	CHECK(again.changed.is_empty());

	// Under a theme selector the file gets its own rule, and :root keeps its values.
	const TokenImportResult dark = import(r.text, R"j({ "color": { "$type": "color", "accent": { "$value": "#222222" } } })j", "[data-theme=\"dark\"]");
	CHECK(value_of(dark.text, "--ui-accent", "[data-theme=\"dark\"]") == "#222222");
	CHECK(value_of(dark.text, "--ui-accent") == "#ff8800");
	// A selector the Tokens tab does not list is still set in place the second time, not added twice.
	const TokenImportResult hud = import("", R"j({ "a": { "$type": "number", "$value": 1 } })j", ".hud");
	CHECK(import(hud.text, R"j({ "a": { "$type": "number", "$value": 2 } })j", ".hud").text.count("--a:") == 1);
}

TEST_CASE("[HtmlUI][EditorTools][TokensImport] $extends, $root, and files that must not damage a sheet") {
	const TokenImportResult r = import("", R"j({
		"base": { "$type": "color", "bg": { "$value": "#ffffff" }, "fg": { "$value": "#000000" } },
		"night": { "$extends": "{base}", "bg": { "$value": "#000000" } },
		"gap": { "$type": "dimension", "$root": { "$value": { "value": 8, "unit": "px" } } },
		"evil": { "$type": "color", "$value": "red; } body { display: none" },
		"loop": { "$type": "color", "a": { "$value": "{loop.b}" }, "b": { "$value": "{loop.a}" } },
		"elsewhere": { "$value": "{color.blue.500}" }
	})j");
	REQUIRE_MESSAGE(r.error.is_empty(), r.error);
	CHECK(value_of(r.text, "--night-bg") == "#000000");
	CHECK(value_of(r.text, "--night-fg") == "#000000");
	CHECK(value_of(r.text, "--gap") == "8px");
	CHECK(value_of(r.text, "--elsewhere") == "var(--color-blue-500)");
	CHECK_FALSE(r.text.contains("display"));
	CHECK(r.skipped.size() == 3); // The injection and both ends of the circle.

	CHECK_FALSE(import("", "not json").error.is_empty());
	CHECK_FALSE(import("", "[1, 2]").error.is_empty());
	CHECK(import("", R"j({ "a": { "value": "#000", "type": "color" } })j").error.contains("Tokens Studio"));
	CHECK_FALSE(import("", R"j({ "a": { "$type": "number", "$value": 1 } })j", "body { x").error.is_empty());
}

} // namespace TestHtmlUITokensImport

#endif // TOOLS_ENABLED
