/**************************************************************************/
/*  html_css.cpp                                                          */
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

#include "html_css.h"

#include "../style/css_values.h"
#include "html_animation.h"
#include "html_element.h"
#include "html_view.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

using namespace HtmlUI;

namespace HtmlUI {

namespace {

bool css_proxy_as_number(const String &p_text, double &r_value, const char *p_unit) {
	String s = p_text.strip_edges();
	const String unit(p_unit);
	if (!unit.is_empty()) {
		if (!s.ends_with(unit)) {
			return false;
		}
		s = s.substr(0, s.length() - unit.length());
	}
	if (s.is_empty() || !s.is_valid_float()) {
		return false;
	}
	r_value = s.to_float();
	return true;
}

// translate: none | <length> [<length>], scale: none | <number> [<number>]: always a Vector2, so a track keeps its type.
Vector2 css_proxy_pair_value(const String &p_text, bool p_scale) {
	const String text = p_text.strip_edges();
	const Vector2 none = p_scale ? Vector2(1, 1) : Vector2();
	if (text.is_empty() || text == "none") {
		return none;
	}
	const Vector<String> parts = text.split(" ", false);
	double x = 0.0, y = 0.0;
	if (!parts.is_empty() && (css_proxy_as_number(parts[0], x, p_scale ? "" : "px") || css_proxy_as_number(parts[0], x, ""))) {
		y = p_scale ? x : 0.0;
		if (parts.size() > 1) {
			if (!css_proxy_as_number(parts[1], y, p_scale ? "" : "px") && !css_proxy_as_number(parts[1], y, "")) {
				return none;
			}
		}
		return Vector2((float)x, (float)y);
	}
	return none;
}

} // namespace

Variant html_css_typed_value(const StringName &p_property, const String &p_text, const Vector2 &p_size) {
	const String name = p_property;
	if (name == "translate" || name == "transform-origin" || name == "object-position") {
		if (name == "translate") {
			return css_proxy_pair_value(p_text, false);
		}
		const Vector<String> parts = p_text.strip_edges().split(" ", false);
		double x = 0.0, y = 0.0;
		if (parts.size() == 2 && css_proxy_as_number(parts[0], x, "px") && css_proxy_as_number(parts[1], y, "px")) {
			return Vector2((float)x, (float)y);
		}
		return p_text;
	}
	if (name == "scale") {
		return css_proxy_pair_value(p_text, true);
	}
	if (name == "rotate") {
		double a = 0.0;
		if (p_text.strip_edges() == "none") {
			return 0.0;
		}
		return css_proxy_as_number(p_text, a, "deg") ? Variant(a) : Variant(p_text);
	}
	if ((name == "width" || name == "height") && !p_text.strip_edges().ends_with("px")) {
		return name == "width" ? p_size.x : p_size.y;
	}
	return html_css_value_variant(p_text);
}

} // namespace HtmlUI

Variant HtmlCss::get_value(const String &p_property) const {
	ERR_FAIL_COND_V_MSG(element.is_null() || !element->is_valid(), Variant(), "HtmlCss: the element is no longer valid.");
	const StringName name = html_css_property_name(p_property);
	ERR_FAIL_COND_V_MSG(!String(name).begins_with("--") && !css_is_supported_property(name), Variant(), vformat("HtmlCss: '%s' is not a CSS property this view supports.", p_property));
	const String text = element->get_computed_style(name);
	Vector2 size;
	if (name == SNAME("width") || name == SNAME("height")) {
		size = element->get_bounding_rect().size;
	}
	return html_css_typed_value(name, text, size);
}

void HtmlCss::set_value(const String &p_property, const Variant &p_value) {
	ERR_FAIL_COND_MSG(element.is_null() || !element->is_valid(), "HtmlCss: the element is no longer valid.");
	const StringName name = html_css_property_name(p_property);
	ERR_FAIL_COND_MSG(!String(name).begins_with("--") && !css_is_supported_property(name), vformat("HtmlCss: '%s' is not a CSS property this view supports.", p_property));
	if (element->set_style_typed(name, p_value)) {
		return; // the value went into the style as it is: no text, no tokens
	}
	element->set_style(name, html_css_value_text(name, p_value));
}

bool HtmlCss::_get(const StringName &p_name, Variant &r_ret) const {
	const String n = p_name;
	if (n.is_empty() || element.is_null() || !element->is_valid()) {
		return false;
	}
	const StringName name = html_css_property_name(n);
	if (!String(name).begins_with("--") && !css_is_supported_property(name)) {
		return false;
	}
	r_ret = get_value(n);
	return true;
}

bool HtmlCss::_set(const StringName &p_name, const Variant &p_value) {
	const String n = p_name;
	if (n.is_empty() || element.is_null() || !element->is_valid()) {
		return false;
	}
	const StringName name = html_css_property_name(n);
	if (!String(name).begins_with("--") && !css_is_supported_property(name)) {
		return false;
	}
	set_value(n, p_value);
	return true;
}

void HtmlCss::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_value", "property"), &HtmlCss::get_value);
	ClassDB::bind_method(D_METHOD("set_value", "property", "value"), &HtmlCss::set_value);
	ClassDB::bind_method(D_METHOD("get_element"), &HtmlCss::get_element);
}

// ---- HtmlElement: element.css and the css/ and style/ properties ----

Ref<HtmlCss> HtmlElement::get_css() const {
	Ref<HtmlCss> c;
	c.instantiate();
	c->element = Ref<HtmlElement>(const_cast<HtmlElement *>(this));
	return c;
}

void HtmlElement::set_css(const Ref<HtmlCss> &) {
	// Writing `css:opacity` through Object.set_indexed() hands the proxy back here: nothing to store.
}

bool HtmlElement::_get(const StringName &p_name, Variant &r_ret) const {
	const String n = p_name;
	if (n.begins_with("css/") || n.begins_with("style/")) {
		const Ref<HtmlCss> c = get_css();
		return c->_get(n.substr(n.find("/") + 1), r_ret);
	}
	return false;
}

bool HtmlElement::_set(const StringName &p_name, const Variant &p_value) {
	const String n = p_name;
	if (n.begins_with("css/") || n.begins_with("style/")) {
		const Ref<HtmlCss> c = get_css();
		return c->_set(n.substr(n.find("/") + 1), p_value);
	}
	return false;
}

// ---- HtmlView: css/<selector>/<property> ----

bool HtmlView::_css_target(const String &p_path, Ref<HtmlElement> &r_element, String &r_property) const {
	const int slash = p_path.rfind("/");
	if (slash <= 0) {
		return false;
	}
	const String selector = p_path.substr(0, slash);
	r_property = p_path.substr(slash + 1);
	HtmlView *self = const_cast<HtmlView *>(this);
	if (selector.begins_with("#") && selector.find(" ") < 0 && selector.find(".") < 0 && selector.find(">") < 0 && selector.find("[") < 0) {
		r_element = self->get_element_by_id(selector.substr(1));
	} else {
		r_element = self->query_selector(selector);
	}
	return r_element.is_valid();
}

bool HtmlView::_get(const StringName &p_name, Variant &r_ret) const {
#ifndef DISABLE_DEPRECATED
	// Old property names, for scenes and scripts saved with them. Not properties, so doctool keeps their methods listed.
	if (p_name == SNAME("content_minimum_size")) {
		r_ret = _deprecated_get_content_minimum_size();
		return true;
	}
#endif
	const String n = p_name;
	if (!n.begins_with("css/")) {
		return false;
	}
	Ref<HtmlElement> element;
	String property;
	if (!_css_target(n.substr(4), element, property)) {
		return false;
	}
	Ref<HtmlCss> c = element->get_css();
	return c->_get(property, r_ret);
}

bool HtmlView::_set(const StringName &p_name, const Variant &p_value) {
#ifndef DISABLE_DEPRECATED
	if (p_name == SNAME("content_minimum_size")) {
		_deprecated_set_content_minimum_size(p_value);
		return true;
	}
#endif
	const String n = p_name;
	if (!n.begins_with("css/")) {
		return false;
	}
	Ref<HtmlElement> element;
	String property;
	if (!_css_target(n.substr(4), element, property)) {
		return false;
	}
	Ref<HtmlCss> c = element->get_css();
	return c->_set(property, p_value);
}

// For the editor's animation track picker (and the inspector's key buttons): the elements that have an id, each with the properties
// worth animating, as `css/#id/<property>`. Never saved, never listed in a running game.
void HtmlView::_get_property_list(List<PropertyInfo> *p_list) const {
	if (Engine::get_singleton()->is_editor_hint()) {
		list_css_properties(p_list);
	}
}

void HtmlView::list_css_properties(List<PropertyInfo> *p_list) const {
	if (dom.size() == 0 || !dom.is_alive(dom.get_document())) {
		return;
	}
	struct Entry {
		const char *name;
		Variant::Type type;
		const char *hint;
	};
	static const Entry entries[] = {
		{ "opacity", Variant::FLOAT, "0,1,0.01" },
		{ "translate", Variant::VECTOR2, "" },
		{ "rotate", Variant::FLOAT, "-360,360,0.1,or_greater,or_less,suffix:deg" },
		{ "scale", Variant::VECTOR2, "" },
		{ "left", Variant::FLOAT, "" },
		{ "top", Variant::FLOAT, "" },
		{ "width", Variant::FLOAT, "" },
		{ "height", Variant::FLOAT, "" },
		{ "color", Variant::COLOR, "" },
		{ "background-color", Variant::COLOR, "" },
		{ "border-color", Variant::COLOR, "" },
		{ "font-size", Variant::FLOAT, "" },
	};
	int listed = 0;
	LocalVector<NodeId> stack;
	stack.push_back(dom.get_document());
	bool group = false;
	while (!stack.is_empty() && listed < 64) {
		const NodeId n = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		const HtmlUI::Node &node = dom.get(n);
		if (node.type == NODE_ELEMENT) {
			const String *id = dom.get_attribute(n, SNAME("id"));
			if (id && !id->is_empty()) {
				if (!group) {
					p_list->push_back(PropertyInfo(Variant::NIL, "CSS", PROPERTY_HINT_NONE, "css/", PROPERTY_USAGE_GROUP));
					group = true;
				}
				p_list->push_back(PropertyInfo(Variant::NIL, "#" + *id, PROPERTY_HINT_NONE, "css/#" + *id + "/", PROPERTY_USAGE_SUBGROUP));
				for (const Entry &e : entries) {
					p_list->push_back(PropertyInfo(e.type, "css/#" + *id + "/" + e.name, e.hint[0] ? PROPERTY_HINT_RANGE : PROPERTY_HINT_NONE, e.hint, PROPERTY_USAGE_EDITOR));
				}
				listed++;
			}
		}
		LocalVector<NodeId> kids;
		for (NodeId c = node.first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			kids.push_back(c);
		}
		for (int i = kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
}
