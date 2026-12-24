/**************************************************************************/
/*  scene_to_html_look.h                                                  */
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
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/vector.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/texture.h"

class Control;

// What a converted scene looks like (task 663, phase 2): the page's style sheet, made from the items the engine itself reads for each
// Control (its own overrides, the themes of its parents, the project's theme, Godot's default theme), so a converted page draws what the
// scene draws before anyone edits it.
//
// A "look" is the set of rules one node needs (`.Button`, `.Button:hover`, `.Button:disabled`, ...), complete: every rule says every
// property of the box and the text, so nothing of the browser's own button, field or bar shows through. Looks that come out the same
// are one class: the look most plain nodes of a type have is `.Button`, the others are `.Button.<Name>` (a type variation's name, or
// `<node id>_style` for a node with overrides).
//
// A StyleBoxFlat becomes CSS (background, border, radius, padding, shadow) where CSS draws it the same; any other StyleBox (a texture,
// a line, a flat with a skew or an expand margin) is saved beside the page and named by `-godot-stylebox`. Fonts are `@font-face` rules
// for files saved beside the page; icons the page draws (a check box's mark, a slider's grabber) are saved as PNG.
class HtmlSceneLooks {
public:
	struct Rule {
		String suffix; // Appended to the class: "", ":hover", " > .fill", "::before"...
		Vector<String> decls;
	};
	typedef Vector<Rule> Look;

	// What went wrong or is approximate, one line each; the converter attaches the node.
	Vector<String> problems;
	// Every file written beside the page.
	Vector<String> files;

	void setup(const String &p_folder, const String &p_stem);

	// ---- Reading the theme the way the engine does ----

	static int font_size_of(Control *p_control, const String &p_name = "font_size", const String &p_type = String());
	static Ref<Font> font_of(Control *p_control, const String &p_name = "font", const String &p_type = String());

	// ---- Declarations ----

	static String num(double p_value);
	static String px(double p_value);
	static String color(const Color &p_color);

	// The box of a StyleBox: background, border, radius, padding, shadow. `p_into_pseudo` keeps the content margins out (a pseudo-element
	// that only paints). False when the StyleBox has no look at all (null).
	void box_decls(const Ref<StyleBox> &p_box, Vector<String> &r_decls, bool p_padding = true);
	// `focus`: a ring drawn over the state's box.
	void focus_decls(const Ref<StyleBox> &p_box, Vector<String> &r_decls);
	// font-family, font-size, line-height; the font's file is saved on first use.
	static double baseline_gap(const Ref<Font> &p_font, int p_size);
	void font_decls(const Ref<Font> &p_font, int p_size, Vector<String> &r_decls, double p_extra_line = 0);
	// The picture of an icon as a file beside the page: `url("...")`, "" when the icon has none.
	String icon_url(const Ref<Texture2D> &p_icon, const String &p_hint);
	// A resource (a StyleBox) as a file beside the page, or its own file.
	String resource_url(const Ref<Resource> &p_res, const String &p_hint, const String &p_extension);

	// ---- The looks of the kinds of node ----

	Look label_look(Control *p_control);
	Look button_look(Control *p_control, bool p_flat);
	Look check_look(Control *p_control, bool p_radio);
	Look line_edit_look(Control *p_control);
	Look text_edit_look(Control *p_control);
	Look panel_look(Control *p_control, bool p_container);
	Look progress_look(Control *p_control);
	Look slider_look(Control *p_control, bool p_vertical);
	Look separator_look(Control *p_control, bool p_vertical);
	Look spin_look(Control *p_control);
	Look tabs_look(Control *p_control, bool p_container);
	Look tree_look(Control *p_control);
	Look item_list_look(Control *p_control);
	Look option_look(Control *p_control);
	Look menu_look(Control *p_control);
	Look scroll_look(Control *p_control, bool p_vertical);
	Look color_button_look(Control *p_control);
	Look rich_text_look(Control *p_control);
	Look link_look(Control *p_control);
	Look foldable_look(Control *p_control);
	Look split_look(Control *p_control, bool p_vertical);

	// ---- Classes ----

	// Registers a look; the returned token goes into the element's class attribute and `finish_html` turns it into the class name.
	// `p_plain`: the node has no type variation and no overrides, so its look is the one `.Type` should be.
	String add(const String &p_class, const String &p_preferred, bool p_plain, const Look &p_look);
	String finish_html(const String &p_html) const;
	// @font-face rules and the looks as a style sheet.
	String sheet(const String &p_scene) const;
	bool has_looks() const { return !entries.is_empty(); }

private:
	struct Entry {
		String klass;
		String preferred;
		Look look;
		String text;
		int plain_uses = 0;
		int uses = 0;
	};
	struct Face {
		String family;
		String src;
	};
	String folder;
	String stem;
	String assets_name;
	Vector<Entry> entries;
	HashMap<String, int> by_key;
	Vector<Face> faces;
	HashMap<uint64_t, String> font_family_of;
	HashMap<uint64_t, String> resource_url_of;
	HashSet<String> asset_names;

	mutable Vector<String> names; // The name each entry got, by `finish_html`.
	void resolve_names() const;

	String assets_dir() const;
	String unique_asset(const String &p_hint, const String &p_extension);
	String face_for(const Ref<Font> &p_font);
	static bool is_slant(const Transform2D &p_transform);
	void variation_decls(const Ref<Font> &p_font, int p_size, Vector<String> &r_decls, bool p_weight, bool p_style);
	bool flat_is_css(const StyleBoxFlat *p_flat) const;
	static String look_text(const Look &p_look);
	static String rule_text(const String &p_selector, const Vector<String> &p_decls);
};
