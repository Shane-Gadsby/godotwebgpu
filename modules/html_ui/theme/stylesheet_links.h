/**************************************************************************/
/*  stylesheet_links.h                                                    */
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

#include "core/math/color.h"
#include "core/object/object.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "scene/resources/font.h"
#include "scene/resources/theme.h"

// A property that follows a style sheet variable instead of holding a value of its own: a font size, a margin, a corner radius,
// any int or float, a colour, a font.
//
// STORED. A link is the entry `property path -> expression` of the object's metadata `_stylesheet_links` (a Dictionary, saved with
// the scene or resource and hidden from the inspector's Metadata section). The expression is `var(--name)`, or
// `font-face("Family")` for a font picked from an @font-face rule. The property keeps the value it last had in the file as always, so a
// project built without this module, or with the style sheet gone, loads that value and the link is only inert metadata. A
// Control's colour, constant and font size overrides use 262's `theme_override_links` too (Control::set_theme_override_link), which
// is what the inspector and scripts of that task read; set_link() keeps both in step.
//
// FOLLOWED. The variable is looked up in the themes in scope, nearest first (the node's own theme, its ancestors', the Window's,
// the project theme: the same rule as Control's override links) by the Theme's stylesheet_variable_texts, so a link follows the style sheet
// edited in the editor and the one a running game reloads. Where no theme has it, the editor asks the project's variable index (set
// by Fallback), so a sheet that is not a Theme's is followed in the editor only. Where a variable cannot be found the property keeps
// its value. Every theme asked is watched: its `changed` re-applies every link, once per frame.
//
// FITTING. fit_tokens() decides whether a value suits a property. The kinds follow what the field is: `px` suffix a length, no suffix a
// unitless number, `%` a percentage, `°` or radians an angle, `s` and `ms` a duration, Color a colour, Font a list of families.

namespace HtmlUI {

enum LinkKind {
	LINK_NONE,
	LINK_LENGTH, // A px field: a length (px, pt, em, rem, calc() of them) or 0.
	LINK_LENGTH_OR_NUMBER, // A Theme constant or font size: a length, or a unitless number as the Theme mapping reads it.
	LINK_NUMBER, // No suffix: a unitless number (a ratio, a count).
	LINK_PERCENT, // `%` field: a percentage, as its number.
	LINK_ANGLE_DEGREES, // deg, grad, rad, turn, as degrees.
	LINK_ANGLE_RADIANS, // ... as radians (a field that shows radians as degrees).
	LINK_TIME_SECONDS, // s, ms, as seconds.
	LINK_TIME_MILLISECONDS, // ... as milliseconds.
	LINK_COLOR,
	LINK_FONT,
};

struct LinkFit {
	double number = 0.0; // In the kind's unit.
	Color color;
	Vector<String> families;
	// The value was converted with a documented rule: em and rem are 16 px (no font to ask), pt is 96/72 px, grad, turn.
	bool converted = false;
	String why; // Why it does not fit, when it does not.
};

struct LinkTarget {
	String expression; // `var(--name)` or `font-face("Family")`.
	String variable; // `--name` for a var(), "" otherwise.
	String font_face; // The family of a font-face(), "" otherwise.
	bool valid() const { return !variable.is_empty() || !font_face.is_empty(); }
};

// One entry of a link picker: a variable (or @font-face family) that fits.
struct LinkCandidate {
	String expression; // What set_link() takes.
	String name; // "--radius" or the family.
	String label; // name, with the rule's selector when the file declares it in several.
	String file;
	int line = 1;
	int column = 1;
	String selector;
	String value_text; // As written in the file.
	String detail; // What the field gets: "16 px", "#3366ff", "Inter, sans-serif".
	bool is_face = false; // An @font-face rule, not a variable.
	bool converted = false;
	LinkFit fit;
};

class StylesheetLinks {
public:
	// Where the value of a link came from.
	enum Source {
		SOURCE_NONE,
		SOURCE_THEME, // A Theme in scope: followed in the editor and in a running game.
		SOURCE_EDITOR, // The editor's variable index only: a running game keeps the saved value.
	};
	struct Variable {
		String text; // The value as CSS text with its units, var() substituted: what is fitted.
		Source source = SOURCE_NONE;
		Ref<Theme> theme;
	};
	// What the editor tells: variables and @font-face rules of sheets that are no Theme's.
	struct Fallback {
		bool (*find_variable)(const String &p_name, String &r_text) = nullptr;
		void (*get_font_faces)(Vector<StylesheetFontFace> &r_faces) = nullptr;
	};

	static const char *META_NAME; // "_stylesheet_links"

	static void install();
	static void uninstall();
	static void set_fallback(const Fallback &p_fallback);
	// The editor's index changed: every link is read again (deferred, once per frame).
	static void notify_variables_changed();

	// ---- What fits ----
	// The kind of value a property takes, LINK_NONE when it takes none of them (an enum, a flag set, a layer mask, a size in metres).
	static LinkKind kind_for_property(Variant::Type p_type, PropertyHint p_hint, const String &p_hint_string, const String &p_name);
	static const char *kind_name(LinkKind p_kind);
	static bool fit_tokens(LinkKind p_kind, const CssTokenList &p_tokens, LinkFit &r_fit, const String &p_variable_name = String());
	static bool fit_text(LinkKind p_kind, const String &p_text, LinkFit &r_fit, const String &p_variable_name = String());
	// The families of a font-family value, empty when it is not one.
	static Vector<String> parse_families(const CssTokenList &p_tokens, const String &p_variable_name = String());
	// A font for families: the first with an @font-face url that loads, else a SystemFont naming them all.
	static Ref<Font> make_font(const Vector<String> &p_families, const Vector<StylesheetFontFace> &p_faces);
	static bool fonts_equivalent(const Ref<Font> &p_a, const Ref<Font> &p_b);

	// Every variable (and, for fonts, @font-face family) of the index that fits a kind, files in path order. The index is resolved.
	static Vector<LinkCandidate> list_candidates(const StylesheetVariableIndex &p_index, LinkKind p_kind);
	static String describe_fit(LinkKind p_kind, const LinkFit &p_fit);

	// ---- Expressions ----
	static LinkTarget parse_expression(const String &p_expression);
	static String var_expression(const String &p_variable) { return "var(" + p_variable + ")"; }
	static String font_face_expression(const String &p_family);

	// ---- Links ----
	// Every link of the object, `property path -> expression` (the Control's own override links included).
	static Dictionary get_links(const Object *p_object);
	static String get_link(const Object *p_object, const String &p_property);
	// The expression linked to p_property of p_target when it is not p_target that holds the link but p_owner, which reaches it through a
	// path (`material_override:albedo_color` on a MeshInstance3D): what a sub-resource's own inspector row asks. Empty when there is none.
	// r_key is the owner's own name for the property (the path), which set_link() on the owner takes to change it.
	static String get_link_through(const Object *p_owner, const Object *p_target, const String &p_property, String *r_key = nullptr);
	static bool has_link(const Object *p_object, const String &p_property) { return !get_link(p_object, p_property).is_empty(); }
	// Links the property (p_expression "" removes the link and keeps the property's value) and applies it now. False for an
	// expression that is neither var(--name) nor font-face("Family").
	static bool set_link(Object *p_object, const String &p_property, const String &p_expression);
	// Reads every link of the object again; true when a property changed.
	// p_only_variable: only the links to that variable are read again (a value that moved says which; the property list of the object
	// is not asked for the others, task 688). Empty: every link.
	static bool apply_links(Object *p_object, const String &p_only_variable = String());
	static void apply_all(const String &p_only_variable = String());
	static uint64_t get_links_read_for_test(); // the links apply_links() has read so far, in the process (tests count what a value that moved reads)
	static bool read_only_moved_variable; // (tests) false: a value that moved reads every link of every object again (before task 688)

	// What var(--name) is to the object: the nearest Theme in scope, then the fallback.
	static bool find_variable(const Object *p_object, const String &p_name, Variable &r_variable);
	// The @font-face rules of the themes in scope and the fallback.
	static void get_font_faces(const Object *p_object, Vector<StylesheetFontFace> &r_faces);
	// The value a link gives a property now, without setting it. False when the variable is missing or does not fit.
	static bool resolve_value(const Object *p_object, const PropertyInfo &p_info, const String &p_expression, Variant &r_value, Source *r_source = nullptr, String *r_why = nullptr);

private:
	static void _meta_changed(Object *p_object, const StringName &p_name);
	static void _apply_deferred(uint64_t p_id);
	static void _apply_all_deferred();
	static void _theme_changed();
	static void _watch_theme(const Ref<Theme> &p_theme);
	static void _watch_style_variables();
};

} // namespace HtmlUI
