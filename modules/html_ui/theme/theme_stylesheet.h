/**************************************************************************/
/*  theme_stylesheet.h                                                    */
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

#include "../css/css_types.h"
#include "../style/stylesheet_variables.h"

#include "core/templates/hash_set.h"
#include "scene/resources/theme.h"

// A Theme taking its items from a style sheet (Theme.stylesheet). The mapping, in one place:
//
//   - A type selector names a theme type (`Button`, `panelcontainer`: case does not matter, a type is known when the default
//     theme has it or it is a Control class). A class beside it makes a type variation: `Button.danger` is the type variation
//     "danger" of Button. Rules that name no theme type (`.card`, `h1`, `*`) are for HtmlView alone and are left alone.
//   - The pseudo-classes are the states of the item names the default theme uses: `:hover` (hover, hovered), `:active` and
//     `:checked` (pressed), `:disabled`, `:focus`, `:-godot-selected` and `:checked` (selected), `:read-only` (read_only,
//     uneditable), `:dir(rtl)` (mirrored).
//   - What a rule declares is read from the computed style of a stand-in element of that type in that state, made by the same
//     style engine HtmlView uses, so the cascade, specificity, @media, @layer, var() and every unit work as on a page.
//   - Boxes: background, border, border-radius (50% and over is a pill), padding and box-shadow make a StyleBoxFlat; a border-image a
//     nine-patch StyleBoxTexture; a linear or radial gradient or a url() background on a box with no border, radius or shadow a
//     StyleBoxTexture stretched over it. An inset or a second shadow, and a gradient or url() on a box with a border, radius or shadow,
//     make a StyleBoxCss (style_box_css.h). What no StyleBox can show (percentage padding, a radius under 50%, conic and repeating
//     gradients) is a warning with the rule's line, never a silent drop.
//   - Text: -webkit-text-stroke is outline_size and font_outline_color (the rule with no state), caret-color is caret_color (a rule
//     that names :focus first), Type::selection { background-color, color } is selection_color and font_selected_color.
//   - Any single item is reached with `Type[item="name"]`, whatever its kind: colours from `color`, fonts from `font-family`,
//     sizes from `font-size`, styleboxes from the box properties.
//   - Constants, icons, sounds (and any item at all) are set by custom properties: `--Type-name` anywhere, or `--name` inside a
//     rule for the type.
//
// The pure part (no node, no file but the resources a url() names) so it runs on any thread; the Theme calls resolve() through
// Theme::stylesheet_resolver.

namespace HtmlUI {

// What an item name says about when it applies. The state bits are the stand-in element's: hover, pressed (:active and :checked),
// disabled, focus, selected (:-godot-selected and :checked), read-only (no contenteditable) and mirrored (dir=rtl).
enum ThemeItemState : uint32_t {
	THEME_STATE_HOVER = 1 << 0,
	THEME_STATE_PRESSED = 1 << 1,
	THEME_STATE_DISABLED = 1 << 2,
	THEME_STATE_FOCUS = 1 << 3,
	THEME_STATE_SELECTED = 1 << 4,
	THEME_STATE_READONLY = 1 << 5,
	THEME_STATE_MIRRORED = 1 << 6,
};

struct ThemeItemInfo {
	Theme::DataType data_type = Theme::DATA_TYPE_COLOR;
	String name;
	uint32_t states = 0;
	// Reached by `Type:state`; the others are reached with `Type[item="name"]` (or a custom property).
	bool primary = false;
	// The words of the name that are not states ("title_button" in title_button_hover): what makes it not primary.
	String part;
};

class ThemeStylesheet {
public:
	static bool merge_overrides_without_parse; // (tests) false: the sheet's text and the runtime variables' rules are parsed whole again at every change of a variable (before task 688)
	static void install();
	static void uninstall();

	// Theme::stylesheet_resolver: the sheet is a CssStyleSheet.
	static void resolve(const Ref<Resource> &p_sheet, Theme::StylesheetResult &r_result);
	// The variant names the rules of a sheet answer to: its [data-theme="x"] selectors and its prefers-color-scheme and
	// prefers-contrast media queries (dark, light, high-contrast, low-contrast). What a theme's sheet reports as its variants, for a
	// page's sheets too.
	static void collect_variants(const CssStyleSheetData &p_data, HashSet<String> &r_names);
	// What the last resolve of every sheet that is still loaded found wrong with it ("path:line: message", the file and line of the
	// declaration: an @imported file's own), for the editor's problem list.
	static void collect_warnings(HashSet<String> &r_warnings);
	// How the last resolve of a sheet went (task 326): a change of a runtime variable evaluates only the targets (theme types and
	// variations) whose rules use it and reuses the rest.
	struct ResolveStats {
		bool known = false;
		int evaluated = 0; // targets made from the rules
		int reused = 0; // targets whose items of the last resolve stood
	};
	static ResolveStats get_last_resolve_stats(const Ref<Resource> &p_sheet);
	// p_path is where relative url()s resolve from and what warnings are prefixed with.
	static void resolve_data(const CssStyleSheetData &p_data, const String &p_path, Theme::StylesheetResult &r_result);
	static void resolve_text(const String &p_css, const String &p_path, Theme::StylesheetResult &r_result);

	// The theme types a style sheet can name (the default theme's and the Control classes), and the items the default theme
	// gives one, each with the states its name means.
	static bool is_known_type(const String &p_type);
	static String canonical_type(const String &p_type); // "" when it is not a theme type; matches case insensitively.
	static Vector<ThemeItemInfo> get_items(const String &p_type);
	// The kind of item the default theme has under that name, false when it has none.
	static bool get_item_kind(const String &p_type, const String &p_item, Theme::DataType &r_kind);
	static ThemeItemInfo describe_item(Theme::DataType p_data_type, const String &p_name);
	// The name of the type variation `Type.klass` makes: the class, or Type_class when the class is used with more than one type.
	static String variation_name(const String &p_class, const String &p_type, bool p_ambiguous);

	// A custom property value as the Theme's variable map holds it: Color, float (a number or a length, px) or the CSS text.
	static Variant tokens_to_variant(const CssTokenList &p_tokens);
	// One length or number, or a calc() of them, in px: px, pt, em and rem (1em = 1rem = 16 px, there is no font to ask), unitless
	// numbers as they are. The rule every linked value follows.
	static bool length_to_px(const CssTokenList &p_tokens, float &r_px);

private:
	static void _resolve(const Ref<Resource> &p_sheet, Theme::StylesheetResult &r_result);
};

} // namespace HtmlUI
