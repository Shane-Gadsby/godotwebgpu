/**************************************************************************/
/*  html_binding.h                                                        */
/*  html_localization.cpp                                                  */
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

#include "html_localization.h"

#include "html_view.h"

#include "core/string/translation_server.h"
#include "servers/text/text_server.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// Messages

static _FORCE_INLINE_ bool _ws(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == '\f';
}

// Something worth looking up: a letter of any script. Numbers and punctuation have no translation.
static bool _has_letter(const String &p_s) {
	for (int i = 0; i < p_s.length(); i++) {
		const char32_t c = p_s[i];
		if (c > 0x7F || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
			return true;
		}
	}
	return false;
}

// White space runs become one space and the ends are trimmed: the text as the page shows it.
String ViewLocalization::message_of(const String &p_text) {
	String out;
	bool pending = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (_ws(c)) {
			pending = !out.is_empty();
			continue;
		}
		if (pending) {
			out += ' ';
			pending = false;
		}
		out += String::chr(c);
	}
	return out;
}

String ViewLocalization::locale_to_language_tag(const String &p_locale) {
	String l = p_locale;
	const int at = l.find_char('@');
	if (at >= 0) {
		l = l.substr(0, at);
	}
	const int dot = l.find_char('.');
	if (dot >= 0) {
		l = l.substr(0, dot);
	}
	return l.replace("_", "-");
}

String ViewLocalization::get_locale() const {
	TranslationServer *ts = TranslationServer::get_singleton();
	if (!ts) {
		return "en";
	}
	if (view) {
		Ref<TranslationDomain> domain = ts->get_or_add_domain(view->get_translation_domain());
		if (domain.is_valid() && !domain->get_locale_override().is_empty()) {
			return domain->get_locale_override();
		}
	}
	return ts->get_locale();
}

bool ViewLocalization::is_locale_right_to_left() const {
	if (view) {
		return view->is_layout_rtl();
	}
	return TS->is_locale_right_to_left(get_locale());
}

// ---------------------------------------------------------------------------------------------------------------------
// What decides whether an element's text is translated

namespace {

struct Settings {
	bool enabled = true;
	bool explicit_yes = false; // `translate="yes"` decided it: the author asks for a bound value to be translated too.
	bool has_context = false;
	String context;
};

Settings _settings_of(const Dom &p_dom, NodeId p_element) {
	static const StringName translate_name("translate"), context_name("data-tr-context");
	Settings s;
	bool decided = false;
	for (NodeId n = p_element; n != INVALID_NODE && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		if (!decided) {
			if (const String *t = p_dom.get_attribute(n, translate_name)) {
				const String v = t->strip_edges().to_lower();
				if (v == "no") {
					s.enabled = false;
					return s;
				}
				if (v == "yes" || v.is_empty()) {
					s.explicit_yes = true;
					decided = true;
				}
			}
		}
		if (!s.has_context) {
			if (const String *c = p_dom.get_attribute(n, context_name)) {
				s.has_context = true;
				s.context = *c;
			}
		}
		if (decided && s.has_context) {
			break;
		}
	}
	return s;
}

bool _is_preformatted(const Dom &p_dom, NodeId p_element) {
	static const StringName pre("pre"), listing("listing"), xmp("xmp");
	for (NodeId n = p_element; n != INVALID_NODE && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		const StringName &tag = p_dom.get(n).tag;
		if (tag == pre || tag == listing || tag == xmp) {
			return true;
		}
	}
	return false;
}

// The `%d` of a plural message and `{n}` are the count.
String _fill_count(const String &p_message, int p_n) {
	String out = p_message;
	if (out.find("%d") >= 0) {
		out = out.replace("%d", itos(p_n));
	}
	if (out.find("{n}") >= 0) {
		out = out.replace("{n}", itos(p_n));
	}
	return out;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// TextLocalizer

void ViewLocalization::init(HtmlView *p_view) {
	view = p_view;
}

bool ViewLocalization::localize_text(const Dom &p_dom, NodeId p_text_node, String &r_out) {
	static const StringName script_tag("script"), style_tag("style"), textarea_tag("textarea"), template_tag("template");
	static const StringName key_name("data-tr"), plural_name("data-tr-plural"), n_name("data-tr-n"), bind_text("bind:text");
	if (!view || !TranslationServer::get_singleton() || !view->can_auto_translate()) {
		return false;
	}
	const Node &tn = p_dom.get(p_text_node);
	const NodeId parent = tn.parent;
	if (parent == INVALID_NODE || p_dom.get(parent).type != NODE_ELEMENT) {
		return false;
	}
	const Node &pn = p_dom.get(parent);
	if (pn.tag == script_tag || pn.tag == style_tag || pn.tag == textarea_tag || pn.tag == template_tag) {
		return false;
	}
	const Settings settings = _settings_of(p_dom, parent);
	if (!settings.enabled) {
		return false;
	}
	if ((p_dom.has_attribute(parent, bind_text) || p_dom.has_attribute(parent, StringName("bind:html")) || view->get_bindings().is_interpolated(p_text_node, StringName())) && !settings.explicit_yes) {
		return false; // binding: what a binding writes is not a message
	}

	// The text and the white space around it, which is put back as it was.
	const String &source = tn.text;
	int a = 0, b = source.length();
	const bool preformatted = _is_preformatted(p_dom, parent);
	if (!preformatted) {
		while (a < b && _ws(source[a])) {
			a++;
		}
		while (b > a && _ws(source[b - 1])) {
			b--;
		}
	}
	if (a >= b) {
		return false;
	}
	const String lead = source.substr(0, a), trail = source.substr(b);
	const String core = preformatted ? source.substr(a, b - a) : message_of(source.substr(a, b - a));

	// A key names the message when the element's text is this one node.
	String msgid = core;
	bool keyed = false;
	if (const String *key = p_dom.get_attribute(parent, key_name)) {
		const String k = key->strip_edges();
		if (!k.is_empty() && pn.first_child == p_text_node && pn.last_child == p_text_node) {
			msgid = k;
			keyed = true;
		}
	}
	const StringName context = settings.has_context ? StringName(settings.context) : StringName();
	TranslationServer *ts = TranslationServer::get_singleton();
	Ref<TranslationDomain> domain = ts->get_or_add_domain(view->get_translation_domain());
	if (domain.is_null()) {
		return false;
	}
	const bool pseudo = domain->is_pseudolocalization_enabled();

	String result;
	const String *plural = p_dom.get_attribute(parent, plural_name);
	if (plural && !plural->strip_edges().is_empty()) {
		int n = 1;
		if (const String *nv = p_dom.get_attribute(parent, n_name)) {
			n = (int)nv->strip_edges().to_float();
		}
		result = _fill_count(String(domain->translate_plural(StringName(msgid), StringName(plural->strip_edges()), n, context)), n);
	} else {
		if (!keyed && !_has_letter(core)) {
			return false;
		}
		const String translated = String(domain->translate(StringName(msgid), context));
		if (keyed) {
			// A key that has no translation shows the page's own text (which pseudolocalisation still reaches).
			const bool missing = translated == msgid || (pseudo && translated == String(domain->pseudolocalize(StringName(msgid))));
			if (missing) {
				if (!pseudo) {
					return false;
				}
				result = String(domain->pseudolocalize(StringName(core)));
			} else {
				result = translated;
			}
		} else {
			if (translated == core) {
				return false;
			}
			result = translated;
		}
	}
	r_out = lead + result + trail;
	return true;
}

bool ViewLocalization::localize_attribute(const Dom &p_dom, NodeId p_element, const StringName &p_name, const String &p_source, String &r_out) {
	static const StringName placeholder("placeholder"), title("title"), alt("alt"), aria_label("aria-label"), aria_description("aria-description");
	static const StringName aria_placeholder("aria-placeholder"), value("value"), label("label"), type("type");
	static const StringName input_tag("input"), option_tag("option"), optgroup_tag("optgroup");
	if (!view || !TranslationServer::get_singleton() || !view->can_auto_translate()) {
		return false;
	}
	const Node &en = p_dom.get(p_element);
	bool translatable = p_name == placeholder || p_name == title || p_name == alt || p_name == aria_label || p_name == aria_description || p_name == aria_placeholder;
	if (!translatable && p_name == value && en.tag == input_tag) {
		const String *t = p_dom.get_attribute(p_element, type);
		const String ty = t ? t->strip_edges().to_lower() : String();
		translatable = ty == "button" || ty == "submit" || ty == "reset";
	}
	if (!translatable && p_name == label && (en.tag == option_tag || en.tag == optgroup_tag)) {
		translatable = true;
	}
	if (!translatable) {
		return false;
	}
	const Settings settings = _settings_of(p_dom, p_element);
	if (!settings.enabled) {
		return false;
	}
	if ((p_dom.has_attribute(p_element, StringName("bind:attr." + String(p_name))) || view->get_bindings().is_interpolated(p_element, p_name)) && !settings.explicit_yes) {
		return false;
	}
	const String msg = message_of(p_source);
	if (!_has_letter(msg)) {
		return false;
	}
	Ref<TranslationDomain> domain = TranslationServer::get_singleton()->get_or_add_domain(view->get_translation_domain());
	if (domain.is_null()) {
		return false;
	}
	const String translated = String(domain->translate(StringName(msg), settings.has_context ? StringName(settings.context) : StringName()));
	if (translated == msg) {
		return false;
	}
	r_out = translated;
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The root element and a locale change

void ViewLocalization::apply_root_attributes(Dom &p_dom) {
	const NodeId root = p_dom.get_document_element();
	if (root == INVALID_NODE) {
		return;
	}
	if (auto_lang) {
		const String tag = locale_to_language_tag(get_locale());
		if (!tag.is_empty()) {
			p_dom.set_attribute(root, StringName("lang"), tag);
		}
	}
	if (auto_direction) {
		// The author's own `dir` on <html> (in the page source) stays. What this sets is remembered, so a later locale takes it back.
		static const StringName dir("dir");
		if (!p_dom.has_attribute(root, dir) || applied_dir) {
			if (is_locale_right_to_left()) {
				p_dom.set_attribute(root, dir, "rtl");
				applied_dir = true;
			} else if (applied_dir) {
				p_dom.remove_attribute(root, dir);
				applied_dir = false;
			}
		}
	}
}

void ViewLocalization::invalidate_all(Dom &p_dom) {
	p_dom.bump_localization();
	p_dom.mark_all_dirty(DIRTY_LAYOUT | DIRTY_PAINT);
}
