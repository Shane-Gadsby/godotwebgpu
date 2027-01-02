/**************************************************************************/
/*  lang_dialect.cpp                                                      */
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

#include "lang_dialect.h"

#include "../style/css_values.h"
#include "../style/style_engine.h"
#include "lang_catalog.h"

#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"

namespace HtmlUI {

static const char *animation_words(uint8_t p_anim) {
	switch (p_anim) {
		case CSS_ANIM_NONE:
			return "none";
		case CSS_ANIM_DISCRETE:
			return "discrete (switches halfway)";
		case CSS_ANIM_LENGTH:
			return "length";
		case CSS_ANIM_NUMBER:
		case CSS_ANIM_INTEGER:
			return "number";
		case CSS_ANIM_COLOR:
			return "colour";
		case CSS_ANIM_SHADOW:
			return "shadow";
		case CSS_ANIM_TRANSFORM:
			return "transform";
		case CSS_ANIM_SHADER_PARAMS:
			return "uniform by uniform";
		default:
			return "by value";
	}
}

bool LangDialect::get_property_facts(const String &p_name, PropertyFacts &r_facts) {
	const CssProp prop = css_property_from_name(StringName(p_name));
	if (prop == CSS_PROP_INVALID) {
		return false;
	}
	const CssPropertyInfo &info = css_property_info(prop);
	r_facts.canonical_name = info.name;
	r_facts.initial = info.initial;
	r_facts.inherited = info.inherited;
	r_facts.animation = animation_words(info.anim);
	r_facts.animatable = info.anim != CSS_ANIM_NONE;
	r_facts.is_shorthand = info.longhand_count > 0;
	for (int i = 0; i < info.longhand_count; i++) {
		r_facts.longhands.push_back(css_property_info((CssProp)css_shorthand_longhands[info.longhand_start + i]).name);
	}
	return true;
}

String LangDialect::describe_property_facts(const String &p_name) {
	PropertyFacts facts;
	if (!get_property_facts(p_name, facts)) {
		return String();
	}
	return vformat("Initial value: `%s`. Inherited: %s. Animation: %s.", facts.initial, facts.inherited ? "yes" : "no", facts.animation);
}

static bool is_ident_char(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '-' || p_c == '_';
}

Vector<String> LangDialect::scan_pseudo_elements(const String &p_style_sheet_text) {
	Vector<String> found;
	const String marker = "::-godot-";
	int from = 0;
	while (true) {
		const int at = p_style_sheet_text.find(marker, from);
		if (at < 0) {
			break;
		}
		int end = at + 2;
		while (end < p_style_sheet_text.length() && is_ident_char(p_style_sheet_text[end])) {
			end++;
		}
		from = end;
		const String name = p_style_sheet_text.substr(at + 2, end - at - 2);
		// `::-godot-media-*` in a comment is a family, not a name.
		if (name.length() > 7 && !name.ends_with("-") && !found.has(name)) {
			found.push_back(name);
		}
	}
	return found;
}

static LangDialectAttribute make_attribute(const String &p_name, const String &p_description, const String &p_url, const String &p_pattern = String(), bool p_hidden = false) {
	LangDialectAttribute a;
	a.name = p_name;
	a.description = p_description;
	a.doc_url = p_url;
	a.pattern = p_pattern;
	a.hidden = p_hidden;
	return a;
}

static void add_binding_attributes(Vector<LangDialectAttribute> &r_out) {
	const String url = LangCatalog::get_binding_docs_url();
	for (const LangBindingKind &kind : LangCatalog::get_binding_kinds()) {
		const String prefix = "bind:" + kind.name;
		if (!kind.takes_suffix) {
			r_out.push_back(make_attribute(prefix, kind.description, url));
			continue;
		}
		if (kind.suffix_is_optional) {
			// bind:class on its own, and bind:class.<name>.
			r_out.push_back(make_attribute(prefix, kind.description, url));
		}
		// Completion offers `bind:attr.` for the kinds that must have a name after the dot; the pattern accepts what is typed after it.
		if (!kind.suffix_is_optional) {
			r_out.push_back(make_attribute(prefix + ".", kind.description, url));
		}
		r_out.push_back(make_attribute(kind.syntax, kind.description, url, "bind:" + kind.name + "\\..+", true));
	}
}

static void add_event_attributes(Vector<LangDialectAttribute> &r_out) {
	const String url = LangCatalog::get_event_docs_url();
	for (const String &event : LangCatalog::get_event_names()) {
		r_out.push_back(make_attribute("on:" + event, LangCatalog::get_event_description(event), url));
	}
	// Any event type works, and `action` takes the action's name after a dot.
	r_out.push_back(make_attribute("on:<event>", "Calls the method the value names when the element gets an event of that type. Any event type works, including custom ones; `on:action.<name>` is for an input action.", url, "on:[A-Za-z][\\w-]*(\\.[\\w-]+)?", true));
}

// Every colour, constant and font size of the default theme and of the project's, as `--theme-<Type>-<item>`: the names a page can
// read with var(). Sorted, so the same theme makes the same bytes.
static void add_theme_items(Vector<LangDialectCssItem> &r_out) {
	ThemeDB *db = ThemeDB::get_singleton();
	if (!db) {
		return;
	}
	HashMap<String, String> found;
	const Ref<Theme> themes[2] = { db->get_default_theme(), db->get_project_theme() };
	for (const Ref<Theme> &theme : themes) {
		if (theme.is_null()) {
			continue;
		}
		List<StringName> types;
		theme->get_type_list(&types);
		for (const StringName &type : types) {
			const auto add = [&](const List<StringName> &p_items, const char *p_what) {
				for (const StringName &item : p_items) {
					const String name = "--theme-" + String(type) + "-" + String(item);
					if (!found.has(name)) {
						found[name] = vformat("The `%s` %s of `%s`.", String(item), p_what, String(type));
					}
				}
			};
			List<StringName> items;
			theme->get_color_list(type, &items);
			add(items, "colour");
			items.clear();
			theme->get_constant_list(type, &items);
			add(items, "constant, in px");
			items.clear();
			theme->get_font_size_list(type, &items);
			add(items, "font size, in px");
		}
	}
	Vector<String> names;
	for (const KeyValue<String, String> &E : found) {
		names.push_back(E.key);
	}
	names.sort();
	for (const String &name : names) {
		LangDialectCssItem item;
		item.name = name;
		item.description = found[name];
		r_out.push_back(item);
	}
}

LangDialect LangDialect::build(const Ref<ProjectIndexSnapshot> &p_snapshot) {
	LangDialect out;

	// ---- HTML ----
	for (const LangElementInfo &e : LangCatalog::get_elements()) {
		LangDialectElement element;
		element.name = e.name;
		element.description = e.description;
		element.doc_url = e.doc_url;
		for (const LangNameDoc &a : e.attributes) {
			element.attributes.push_back(make_attribute(a.name, a.description, a.doc_url));
			element.attributes.write[element.attributes.size() - 1].flag = a.flag;
		}
		out.elements.push_back(element);
	}
	if (p_snapshot.is_valid()) {
		for (const LangComponentInfo &c : p_snapshot->get_components()) {
			LangDialectElement element;
			element.name = c.tag;
			element.is_component = true;
			element.description = vformat("A component of this project, from `%s`.", c.html_path);
			element.doc_url = LangCatalog::get_component_docs_url();
			element.source_file = c.html_path;
			element.script_file = c.script_path;
			element.slots = c.slots;
			for (const String &prop : c.props) {
				if (const LangComponentExport *ex = c.find_export(prop)) {
					element.attributes.push_back(make_attribute(prop, vformat("Sets the script's exported variable `%s: %s` (`%s`).", ex->variable, ex->type.is_empty() ? String("Variant") : ex->type, c.script_path), element.doc_url));
					continue;
				}
				element.attributes.push_back(make_attribute(prop, vformat("Read by the component's script (`%s`).", c.script_path), element.doc_url));
			}
			out.elements.push_back(element);
		}
	}
	for (const LangNameDoc &a : LangCatalog::get_global_attributes()) {
		out.attributes.push_back(make_attribute(a.name, a.description, a.doc_url));
	}
	add_binding_attributes(out.attributes);
	add_event_attributes(out.attributes);

	// ---- CSS ----
	// Only what is the dialect's own: the engine supports the standard properties and pseudo-classes too, but an IDE knows those.
	for (const StringName &name : css_get_supported_properties()) {
		const String n = name;
		if (!n.begins_with("-godot-")) {
			continue;
		}
		const LangNameDoc d = LangCatalog::get_css_doc(LANG_CSS_PROPERTY, n);
		LangDialectCssItem item;
		item.name = n;
		item.description = d.description.is_empty() ? String("A property of the HTML UI dialect.") : d.description;
		const String facts = describe_property_facts(n);
		if (!facts.is_empty()) {
			item.description += " " + facts;
		}
		item.doc_url = d.doc_url.is_empty() ? LangCatalog::get_docs_url("tutorials/ui/html_ui/supported_css.html#godot-properties") : d.doc_url;
		out.properties.push_back(item);
	}
	for (const LangNameDoc &family : LangCatalog::get_custom_property_families()) {
		LangDialectCssItem item;
		item.name = family.name + "<name>";
		item.description = family.description;
		item.doc_url = family.doc_url;
		item.pattern = family.name + ".+";
		out.properties.push_back(item);
	}
	// The pattern covers a project's own items; the theme's known ones are named, so they complete and are documented.
	add_theme_items(out.properties);

	for (const String &name : css_get_pseudo_class_names()) {
		if (!name.begins_with("-godot-")) {
			continue;
		}
		const LangNameDoc d = LangCatalog::get_css_doc(LANG_CSS_PSEUDO_CLASS, name);
		LangDialectCssItem item;
		item.name = name;
		item.description = d.description.is_empty() ? String("A pseudo-class of the HTML UI dialect.") : d.description;
		item.doc_url = d.doc_url;
		out.pseudo_classes.push_back(item);
	}
	{
		const LangNameDoc d = LangCatalog::get_css_doc(LANG_CSS_PSEUDO_CLASS, "-godot-device");
		LangDialectCssItem item;
		item.name = "-godot-device";
		item.arguments = true;
		String devices;
		for (const String &device : css_get_device_names()) {
			devices += (devices.is_empty() ? "" : ", ") + String("`") + device + "`";
		}
		item.description = d.description + " Takes one of " + devices + ".";
		item.doc_url = d.doc_url;
		out.pseudo_classes.push_back(item);
	}

	const Vector<String> pseudo_class_names = css_get_pseudo_class_names();
	for (const String &name : scan_pseudo_elements(css_get_ua_stylesheet_text())) {
		if (pseudo_class_names.has(name)) {
			continue; // Named in a comment next to the one-colon form.
		}
		const LangNameDoc d = LangCatalog::get_css_doc(LANG_CSS_PSEUDO_ELEMENT, name);
		LangDialectCssItem item;
		item.name = name;
		item.description = d.description;
		item.doc_url = d.doc_url;
		out.pseudo_elements.push_back(item);
	}
	return out;
}

} // namespace HtmlUI
