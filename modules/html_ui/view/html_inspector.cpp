/**************************************************************************/
/*  html_inspector.cpp                                                    */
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

#include "html_inspector.h"

#include "../style/style_engine.h"
#include "html_element.h"
#include "html_view.h"

#include "core/object/object.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"

namespace HtmlUI {

uint64_t Inspector::view_id(const HtmlView *p_view) {
	return p_view ? (uint64_t)p_view->get_instance_id() : 0;
}

HtmlView *Inspector::find_view(uint64_t p_id) {
	if (p_id == 0) {
		return nullptr;
	}
	for (HtmlView *v : HtmlView::get_live_views()) {
		if (view_id(v) == p_id) {
			return v;
		}
	}
	return nullptr;
}

Array Inspector::list_views() {
	Array out;
	for (HtmlView *v : HtmlView::get_live_views()) {
		Dictionary d;
		d["id"] = (int64_t)view_id(v);
		d["name"] = String(v->get_name());
		d["path"] = String(v->get_path());
		d["document"] = v->get_base_path();
		d["size"] = v->get_size();
		d["visible"] = v->is_visible_in_tree();
		d["focused"] = v->has_focus();
		int elements = 0;
		Dom &dom = v->get_dom();
		for (uint32_t i = 0; i < dom.size(); i++) {
			if (dom.is_alive(i) && dom.get(i).type == NODE_ELEMENT) {
				elements++;
			}
		}
		d["elements"] = elements;
		out.push_back(d);
	}
	return out;
}

Array Inspector::serialize_tree(HtmlView *p_view, int p_limit) {
	Array out;
	ERR_FAIL_NULL_V(p_view, out);
	p_view->update_now();
	Dom &dom = p_view->get_dom();
	const NodeId root = dom.get_document_element();
	if (root == INVALID_NODE) {
		return out;
	}
	const LayoutTree &layout = p_view->get_layout_tree();
	// Depth first by hand: next_in_tree_order() does not say how deep it went.
	struct Frame {
		NodeId node = INVALID_NODE;
		int depth;
	};
	Vector<Frame> stack;
	stack.push_back({ root, 0 });
	while (!stack.is_empty() && out.size() < p_limit) {
		const Frame f = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Node &node = dom.get(f.node);
		String classes;
		for (const StringName &c : node.classes) {
			classes += (classes.is_empty() ? "" : " ") + String(c);
		}
		String text;
		int element_children = 0;
		Vector<NodeId> kids;
		for (NodeId c = node.first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			const Node &cn = dom.get(c);
			if (cn.type == NODE_ELEMENT) {
				element_children++;
				kids.push_back(c);
			} else if (cn.type == NODE_TEXT && text.is_empty()) {
				text = cn.text.strip_edges().replace("\n", " ");
				if (text.length() > 48) {
					text = text.substr(0, 48) + "...";
				}
			}
		}
		Array entry;
		entry.push_back((int64_t)f.node);
		entry.push_back((int64_t)node.generation);
		entry.push_back(f.depth);
		entry.push_back(String(node.tag));
		entry.push_back(String(node.id));
		entry.push_back(classes);
		entry.push_back(text);
		entry.push_back(element_children);
		entry.push_back(layout.node_to_box.has(f.node));
		out.push_back(entry);
		for (int i = kids.size() - 1; i >= 0; i--) {
			stack.push_back({ kids[i], f.depth + 1 });
		}
	}
	return out;
}

Dictionary Inspector::serialize_element(HtmlView *p_view, NodeId p_node) {
	Dictionary d;
	ERR_FAIL_NULL_V(p_view, d);
	p_view->update_now();
	Dom &dom = p_view->get_dom();
	ERR_FAIL_COND_V(p_node == INVALID_NODE || !dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT, d);
	dom.materialize_style_text(p_node);
	const Node &node = dom.get(p_node);
	d["view"] = (int64_t)view_id(p_view);
	d["node"] = (int64_t)p_node;
	d["generation"] = (int64_t)node.generation;
	d["tag"] = String(node.tag);
	d["id"] = String(node.id);
	Array classes;
	for (const StringName &c : node.classes) {
		classes.push_back(String(c));
	}
	d["classes"] = classes;
	Dictionary attributes;
	for (const Attribute &a : node.attributes) {
		attributes[String(a.name)] = a.value;
	}
	d["attributes"] = attributes;
	bool only_text = true;
	for (NodeId c = node.first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		only_text = only_text && dom.get(c).type != NODE_ELEMENT;
	}
	d["text"] = only_text ? dom.get_text_content(p_node) : String();
	d["has_text_only"] = only_text;
	d["source"] = p_view->get_source_location(p_node);

	Dictionary box;
	d["has_box"] = p_view->get_box_model(p_node, box);
	d["box"] = box;

	Dictionary computed;
	const ComputedStyle *style = p_view->get_style_result().get(dom, p_node);
	ComputedStyle *owned_style = nullptr;
	if (!style) {
		owned_style = memnew(ComputedStyle);
		if (p_view->get_style_engine().compute_on_demand(dom, p_view->get_style_result(), p_node, *owned_style)) {
			style = owned_style;
		} else {
			memdelete(owned_style);
			owned_style = nullptr;
		}
	}
	if (style) {
		for (const StringName &prop : css_get_supported_properties()) {
			const String value = StyleEngine::get_property_value_text(*style, prop);
			if (!value.is_empty()) {
				computed[String(prop)] = value;
			}
		}
	}
	if (owned_style) {
		memdelete(owned_style);
	}
	d["computed"] = computed;
	d["computed_default"] = p_view->get_default_computed_properties(p_view->get_element_handle(p_node));

	Array matched = p_view->get_matched_declarations(p_view->get_element_handle(p_node));
	d["matched"] = matched;

	// "Inherited from <ancestor>": what the ancestors' rules set that reaches this element, nearest ancestor first.
	Array inherited = p_view->get_inherited_declarations(p_view->get_element_handle(p_node));
	d["inherited"] = inherited;
	d["sheets"] = p_view->get_sheet_list();
	return d;
}

static Dictionary edit_result(bool p_ok, const String &p_error = String()) {
	Dictionary r;
	r["ok"] = p_ok;
	r["error"] = p_error;
	return r;
}

Dictionary Inspector::apply_edit(HtmlView *p_view, NodeId p_node, const Dictionary &p_edit) {
	ERR_FAIL_NULL_V(p_view, edit_result(false, "No such view."));
	Dom &dom = p_view->get_dom();
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return edit_result(false, "The element is gone.");
	}
	const String kind = p_edit.get("kind", String());
	Ref<HtmlElement> el = p_view->get_element_handle(p_node);
	if (kind == "style") {
		const String property = String(p_edit.get("property", String())).strip_edges();
		if (property.is_empty()) {
			return edit_result(false, "No property.");
		}
		const String value = String(p_edit.get("value", String())).strip_edges();
		if (!value.is_empty() && !css_is_supported_property(StringName(property.to_lower())) && !property.begins_with("--")) {
			return edit_result(false, vformat("'%s' is not a property this engine has.", property));
		}
		el->set_style(property, value);
	} else if (kind == "rule") {
		const String error = p_view->edit_sheet_declaration(p_edit.get("sheet_index", -1), p_edit.get("rule_index", -1), p_edit.get("declaration_index", -1), p_edit.get("value", String()));
		if (!error.is_empty()) {
			return edit_result(false, error);
		}
	} else if (kind == "sheet_text") {
		const String error = p_view->edit_sheet_source(p_edit.get("sheet_index", -1), p_edit.get("text", String()));
		if (!error.is_empty()) {
			return edit_result(false, error);
		}
	} else if (kind == "class") {
		const String name = String(p_edit.get("name", String())).strip_edges();
		if (name.is_empty()) {
			return edit_result(false, "No class name.");
		}
		el->toggle_class(name, bool(p_edit.get("on", true)));
	} else if (kind == "attribute") {
		const String name = String(p_edit.get("name", String())).strip_edges();
		if (name.is_empty()) {
			return edit_result(false, "No attribute name.");
		}
		if (bool(p_edit.get("remove", false))) {
			el->remove_attribute(name);
		} else {
			el->set_attribute(name, p_edit.get("value", String()));
		}
	} else if (kind == "text") {
		el->set_text_content(p_edit.get("value", String()));
	} else {
		return edit_result(false, vformat("Unknown edit kind '%s'.", kind));
	}
	p_view->update_now();
	return edit_result(true);
}

NodeId Inspector::pick(HtmlView *p_view, const Point2 &p_point) {
	ERR_FAIL_NULL_V(p_view, INVALID_NODE);
	p_view->update_now();
	return p_view->get_node_at(p_point);
}

bool Inspector::pick_global(const Point2 &p_window_point, HtmlView *&r_view, NodeId &r_node) {
	HtmlView *best = nullptr;
	for (HtmlView *v : HtmlView::get_live_views()) {
		if (!v->is_visible_in_tree() || !v->get_global_rect().has_point(p_window_point)) {
			continue;
		}
		// Later in the tree is drawn later, so it is on top (z-index aside).
		if (!best || best->is_greater_than(v) == false) {
			best = v;
		}
	}
	if (!best) {
		return false;
	}
	const Point2 local = best->get_global_transform_with_canvas().affine_inverse().xform(p_window_point);
	r_view = best;
	r_node = pick(best, local);
	return true;
}

HtmlView *Inspector::_view_arg(const Array &p_args, int p_index) {
	ERR_FAIL_INDEX_V(p_index, p_args.size(), nullptr);
	return find_view((uint64_t)(int64_t)p_args[p_index]);
}

NodeId Inspector::_node_arg(HtmlView *p_view, const Array &p_args, int p_index) {
	ERR_FAIL_INDEX_V(p_index, p_args.size(), INVALID_NODE);
	const int64_t n = p_args[p_index];
	if (n < 0 || !p_view || !p_view->get_dom().is_alive((NodeId)n)) {
		return INVALID_NODE;
	}
	return (NodeId)n;
}

Array Inspector::collect_stats() {
	Array out;
	for (HtmlView *v : HtmlView::get_live_views()) {
		Dictionary d = v->get_update_stats();
		d["view"] = (int64_t)view_id(v);
		d["dom_version"] = (int64_t)v->get_dom().get_version();
		out.push_back(d);
	}
	return out;
}

static void push_reply(Vector<Inspector::Reply> &r_replies, const String &p_message, const Array &p_args) {
	Inspector::Reply r;
	r.message = p_message;
	r.args = p_args;
	r_replies.push_back(r);
}

void Inspector::handle_message(const String &p_message, const Array &p_args, Vector<Reply> &r_replies) {
	if (p_message == "list_views") {
		Array a;
		a.push_back(list_views());
		push_reply(r_replies, "views", a);
	} else if (p_message == "get_tree") {
		HtmlView *v = _view_arg(p_args, 0);
		Array a;
		a.push_back(v ? (int64_t)view_id(v) : (int64_t)0);
		a.push_back(v ? serialize_tree(v) : Array());
		push_reply(r_replies, "tree", a);
	} else if (p_message == "get_element") {
		HtmlView *v = _view_arg(p_args, 0);
		const NodeId n = _node_arg(v, p_args, 1);
		if (v && n != INVALID_NODE) {
			Array a;
			a.push_back((int64_t)view_id(v));
			a.push_back(serialize_element(v, n));
			push_reply(r_replies, "element", a);
		}
	} else if (p_message == "select" || p_message == "hover") {
		const bool hover = p_message == "hover";
		for (HtmlView *other : HtmlView::get_live_views()) {
			other->highlight_node(INVALID_NODE, hover); // One highlight at a time across the views.
		}
		HtmlView *v = _view_arg(p_args, 0);
		const NodeId n = _node_arg(v, p_args, 1);
		if (v && n != INVALID_NODE) {
			v->highlight_node(n, hover);
		}
	} else if (p_message == "highlight_layer") {
		// [view, layer]: the debugger tab's box model diagram has the pointer on a layer (-1 none): the selected element's highlight shows it.
		const int layer = p_args.size() > 1 ? int(p_args[1]) : -1;
		for (HtmlView *other : HtmlView::get_live_views()) {
			other->set_highlight_layer(other == _view_arg(p_args, 0) ? layer : -1);
		}
	} else if (p_message == "force_state") {
		// [view, node, hover, active, focus]: the Styles pane's :hov menu in the editor's debugger tab. A node of -1 lets go.
		HtmlView *v = _view_arg(p_args, 0);
		const NodeId n = _node_arg(v, p_args, 1);
		if (v) {
			v->set_forced_node_state(n, p_args.size() > 2 && bool(p_args[2]), p_args.size() > 3 && bool(p_args[3]), p_args.size() > 4 && bool(p_args[4]));
		}
	} else if (p_message == "edit") {
		HtmlView *v = _view_arg(p_args, 0);
		const NodeId n = _node_arg(v, p_args, 1);
		const Dictionary result = v && p_args.size() > 2 ? apply_edit(v, n, p_args[2]) : edit_result(false, "No such view.");
		Array a;
		a.push_back(p_args.size() > 0 ? p_args[0] : Variant(0));
		a.push_back(p_args.size() > 1 ? p_args[1] : Variant(-1));
		a.push_back(bool(result.get("ok", false)));
		a.push_back(result.get("error", String()));
		push_reply(r_replies, "edit_result", a);
		if (v && n != INVALID_NODE) {
			Array e;
			e.push_back((int64_t)view_id(v));
			e.push_back(serialize_element(v, n));
			push_reply(r_replies, "element", e);
		}
	} else if (p_message == "pick_at") {
		HtmlView *v = nullptr;
		NodeId n = INVALID_NODE;
		if (p_args.size() > 0 && pick_global(p_args[0], v, n)) {
			Array a;
			a.push_back((int64_t)view_id(v));
			a.push_back(n == INVALID_NODE ? (int64_t)-1 : (int64_t)n);
			push_reply(r_replies, "picked", a);
		}
	} else if (p_message == "debug_draw") {
		const int64_t id = p_args.size() > 0 ? (int64_t)p_args[0] : -1;
		const int mode = p_args.size() > 1 ? (int)p_args[1] : 0;
		for (HtmlView *v : HtmlView::get_live_views()) {
			if (id < 0 || (int64_t)view_id(v) == id) {
				v->set_debug_draw((HtmlView::DebugDraw)CLAMP(mode, 0, 2));
			}
		}
	} else if (p_message == "get_warnings") {
		HtmlView *v = _view_arg(p_args, 0);
		Array a;
		a.push_back(v ? (int64_t)view_id(v) : (int64_t)0);
		a.push_back(v ? v->get_css_warnings() : Array());
		push_reply(r_replies, "warnings", a);
	}
	// pick_mode and profile change the glue's state, not a view: view/html_debugger.cpp handles them.
}

} // namespace HtmlUI
