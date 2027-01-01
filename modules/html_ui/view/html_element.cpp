/**************************************************************************/
/*  html_element.cpp                                                      */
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

#include "html_element.h"
#include "html_element.compat.inc"

#include "../css/css_types.h"
#include "../layout/image_source.h"
#include "html_animation.h"
#include "html_api_check.h"
#include "html_css.h"
#include "html_event.h"
#include "html_mods_sandbox.h"
#include "html_parser_decl.h"
#include "html_view.h"

#include "core/io/image.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/viewport.h"

using namespace HtmlUI;

#define ELEMENT_VIEW(m_ret) \
	HtmlView *view = _view(); \
	ERR_FAIL_NULL_V_MSG(view, m_ret, "HtmlElement is no longer valid (its element was removed or its view freed).");
// A write on an element that is gone (removed, replaced by bind:if or inner_html, or its view freed) does nothing, and says so once: the
// console of the view counts a repeat, so a timer that goes on firing after its element was removed costs one line, not one a frame.
#define ELEMENT_VIEW_QUIET() \
	HtmlView *view = _view(); \
	if (!view) { \
		_warn_dead_write(FUNCTION_STR); \
		return; \
	}
#define ELEMENT_VIEW_VOID() \
	HtmlView *view = _view(); \
	ERR_FAIL_NULL_MSG(view, "HtmlElement is no longer valid (its element was removed or its view freed).");

HtmlView *HtmlElement::_view() const {
	HtmlView *view = ObjectDB::get_instance<HtmlView>(view_id);
	if (!view || !view->is_handle_valid(node, generation, epoch)) {
		return nullptr;
	}
	return view;
}

void HtmlElement::_warn_dead_write(const char *p_method) const {
	const String method = String(p_method).get_slice("::", String(p_method).get_slice_count("::") - 1); // MSVC puts the class in front
	const String what = vformat("the element is no longer on the page (it was removed, replaced by bind:if, bind:for or inner_html, or its view was freed), so this does nothing.");
	const String fix = "Check is_valid() before using a handle that may be gone, or find the element again with query_selector().";
	if (HtmlView *owner = ObjectDB::get_instance<HtmlView>(view_id)) {
		owner->report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, INVALID_NODE, vformat("HtmlElement.%s()", method), what, fix);
		return;
	}
	// The view is gone too: there is no console to count the repeat, so each method says it once.
	static HashSet<String> told;
	if (!told.has(p_method)) {
		told.insert(p_method);
		WARN_PRINT(vformat("HtmlElement.%s(): %s %s", method, what, fix));
	}
}

bool HtmlElement::is_same(const Ref<HtmlElement> &p_other) const {
	return p_other.is_valid() && view_id == p_other->view_id && node == p_other->node && generation == p_other->generation && epoch == p_other->epoch;
}

bool HtmlElement::is_valid() const {
	return _view() != nullptr;
}

Ref<HtmlElement> HtmlElement::_wrap(NodeId p_node) const {
	if (p_node == INVALID_NODE) {
		return Ref<HtmlElement>();
	}
	HtmlView *view = ObjectDB::get_instance<HtmlView>(view_id);
	return view ? view->get_element_handle(p_node) : Ref<HtmlElement>();
}

HtmlElement::~HtmlElement() {
	HtmlView *view = ObjectDB::get_instance<HtmlView>(view_id);
	if (view) {
		HashMap<NodeId, HtmlElement *>::Iterator it = view->handles.find(node);
		if (it && it->value == this) {
			view->handles.remove(it);
			if (!view->detached.is_empty()) {
				view->element_handle_released(node);
			}
		}
	}
}

String HtmlElement::get_tag_name() const {
	ELEMENT_VIEW(String());
	return String(view->dom.get(node).tag);
}

String HtmlElement::get_id() const {
	ELEMENT_VIEW(String());
	return String(view->dom.get(node).id);
}

String HtmlElement::get_attribute(const String &p_name) const {
	ELEMENT_VIEW(String());
	const String *v = view->dom.get_attribute(node, StringName(normalize_attribute_name(p_name)));
	return v ? *v : String();
}

// Expands the components in markup just written. What the game's own code writes into a mod's page is not the mod's markup.
static void expand_written(HtmlView &p_view, ViewComponents &p_components, NodeId p_node) {
	const bool host = !ModSandbox::is_running_mod_code();
	if (host) {
		p_components.begin_host_write();
	}
	p_components.expand_subtree(p_view, p_node);
	if (host) {
		p_components.end_host_write();
	}
}

// What a mod's sandboxed script writes as HTML is inert outside the mod's own page, like its templates (Node::inert).
static void mark_mod_markup(HtmlView &p_view, const Vector<NodeId> &p_roots) {
	if (!p_view.get_mod_page().is_empty() || !ModSandbox::is_running_mod_code()) {
		return;
	}
	Dom &dom = p_view.get_dom();
	for (const NodeId root : p_roots) {
		for (NodeId n = root; n != INVALID_NODE; n = dom.next_in_tree_order(n, root)) {
			dom.get_mut(n).inert = true;
		}
	}
}

// A mod's sandboxed script writing on an element the game wrote, on a page that is not the mod's.
bool HtmlElement::_mod_on_game_element(const HtmlView &p_view, NodeId p_node) {
	return p_view.get_mod_page().is_empty() && !p_view.dom.get(p_node).inert && ModSandbox::is_running_mod_code();
}

void HtmlElement::set_attribute(const String &p_name, const String &p_value) {
	ELEMENT_VIEW_QUIET();
	const StringName name(normalize_attribute_name(p_name));
	// A mod's sandboxed script writes no handler, binding or cross-reference on the page's own elements (task 823): the page
	// would run it as its own markup. add_event_listener() is how a script listens.
	if (_mod_on_game_element(*view, node)) {
		const String n = name;
		// (`id` and `name` are what the game finds its elements by, and `style` can move one over another, task 829; a class borrows
		// the game's own rules, which can move the component element out of its box, task 924.)
		ERR_FAIL_COND_MSG(n.begins_with("on:") || n.begins_with("bind:") || n == "for" || n == "form" || n == "popovertarget" || n == "href" || n == "id" || n == "name" || n == "style" || n == "class",
				vformat("A sandboxed mod's script may not set '%s' on an element of the game's page.", n));
	}
	if (ModSandbox::is_running_mod_code()) {
		String why;
		ERR_FAIL_COND_MSG(!view->components.mod_script_may_set(*view, node, name, why), why);
	}
	const String *old_ptr = view->dom.get_attribute(node, name); // components: attribute_changed needs the old value
	const String old = old_ptr ? *old_ptr : String();
	const bool had = old_ptr != nullptr;
	view->dom.set_attribute(node, name, p_value);
	view->note_node_changed(node);
	view->components.attribute_changed(*view, node, String(name), old, p_value, had, true);
	if (String(name).begins_with("bind:")) {
		view->bindings.attribute_changed(*view, node, name); // binding
	}
}

void HtmlElement::remove_attribute(const String &p_name) {
	ELEMENT_VIEW_QUIET();
	const StringName name(normalize_attribute_name(p_name));
	if (ModSandbox::is_running_mod_code()) {
		String why;
		ERR_FAIL_COND_MSG(!view->components.mod_script_may_set(*view, node, String(), why), why);
	}
	ERR_FAIL_COND_MSG(name == SNAME("class") && _mod_on_game_element(*view, node), "A sandboxed mod's script may not set 'class' on an element of the game's page.");
	const String *old_ptr = view->dom.get_attribute(node, name);
	const String old = old_ptr ? *old_ptr : String();
	view->dom.remove_attribute(node, name);
	view->note_node_changed(node);
	if (old_ptr) {
		view->components.attribute_changed(*view, node, String(name), old, String(), true, false);
		if (String(name).begins_with("bind:")) {
			view->bindings.attribute_changed(*view, node, name); // binding
		}
	}
}

bool HtmlElement::has_attribute(const String &p_name) const {
	ELEMENT_VIEW(false);
	return view->dom.has_attribute(node, StringName(normalize_attribute_name(p_name)));
}

String HtmlElement::_class_string() const {
	HtmlView *view = _view();
	if (!view) {
		return String();
	}
	const String *v = view->dom.get_attribute(node, SNAME("class"));
	return v ? *v : String();
}

void HtmlElement::_set_classes(const Vector<String> &p_classes) {
	HtmlView *view = _view();
	ERR_FAIL_NULL(view);
	ERR_FAIL_COND_MSG(_mod_on_game_element(*view, node), "A sandboxed mod's script may not set 'class' on an element of the game's page.");
	if (p_classes.is_empty()) {
		view->dom.remove_attribute(node, SNAME("class"));
	} else {
		view->dom.set_attribute(node, SNAME("class"), String(" ").join(p_classes));
	}
}

void HtmlElement::add_class(const String &p_class) {
	ELEMENT_VIEW_QUIET();
	ERR_FAIL_COND_MSG(p_class.is_empty() || p_class.contains_char(' '), "A class name must be one non-empty token.");
	if (view->dom.has_class(node, StringName(p_class))) {
		return;
	}
	Vector<String> classes = _class_string().split_spaces();
	classes.push_back(p_class);
	_set_classes(classes);
}

void HtmlElement::remove_class(const String &p_class) {
	ELEMENT_VIEW_QUIET();
	Vector<String> classes = _class_string().split_spaces();
	Vector<String> kept;
	bool found = false;
	for (const String &c : classes) {
		if (c == p_class) {
			found = true;
		} else {
			kept.push_back(c);
		}
	}
	if (found) {
		_set_classes(kept);
	}
}

bool HtmlElement::toggle_class(const String &p_class, const Variant &p_force) {
	HtmlView *view = _view();
	if (!view) {
		return false;
	}
	const bool has = view->dom.has_class(node, StringName(p_class));
	const bool want = p_force.get_type() == Variant::NIL ? !has : bool(p_force);
	if (want && !has) {
		add_class(p_class);
	} else if (!want && has) {
		remove_class(p_class);
	}
	return want;
}

bool HtmlElement::has_class(const String &p_class) const {
	ELEMENT_VIEW(false);
	return view->dom.has_class(node, StringName(p_class));
}

void HtmlElement::set_text_content(const String &p_text) {
	ELEMENT_VIEW_QUIET();
	// An element whose only child is a text node, given other text (a score, a timer, a label every frame): the text node stays and
	// takes the new text, so the owner's child list, and with it its boxes, are not rebuilt, and nothing is removed (a text node holds
	// no listener, focus, hover or state to forget). The same as the "text" binding (view/html_binding.cpp). Text that is empty
	// goes the long way: the element then has no child at all.
	if (!p_text.is_empty() && view->dom.is_alive(node)) {
		const NodeId first = view->dom.public_first_child(node);
		if (first != INVALID_NODE && view->dom.get(first).type == NODE_TEXT && view->dom.public_next_sibling(first) == INVALID_NODE) {
			if (view->dom.get(first).text == p_text) {
				return; // the same text: nothing to mark, and no update to queue
			}
			view->dom.set_text(first, p_text);
			view->note_node_changed(node);
			return;
		}
	}
	// As in set_inner_html(): dropping one child's bindings may destroy others.
	LocalVector<NodeId> children;
	LocalVector<uint32_t> generations;
	for (NodeId c = view->dom.public_first_child(node); c != INVALID_NODE; c = view->dom.public_next_sibling(c)) {
		children.push_back(c);
		generations.push_back(view->dom.get(c).generation);
	}
	for (uint32_t i = 0; i < children.size(); i++) {
		if (view->dom.is_alive(children[i], generations[i])) {
			view->notify_subtree_removed(children[i]);
		}
	}
	view->dom.set_text_content(node, p_text);
	view->note_node_changed(node);
}

String HtmlElement::get_text_content() const {
	ELEMENT_VIEW(String());
	return view->dom.get_text_content(node);
}

void HtmlElement::set_inner_html(const String &p_html) {
	ELEMENT_VIEW_QUIET();
	Vector<NodeId> fresh;
	const Error err = html_parse_fragment(p_html, view->dom, node, fresh);
	ERR_FAIL_COND_MSG(err != OK, "Could not parse the HTML fragment.");
	mark_mod_markup(*view, fresh);
	// The first child is asked for again each time: dropping the template of a bind:for takes its rows, the next siblings, with it.
	for (NodeId c = view->dom.public_first_child(node); c != INVALID_NODE; c = view->dom.public_first_child(node)) {
		const uint32_t child_generation = view->dom.get(c).generation;
		view->notify_subtree_removed(c);
		if (view->dom.is_alive(c, child_generation)) {
			view->dom.destroy_subtree(c);
		}
	}
	for (const NodeId n : fresh) {
		view->dom.append_child(node, n);
		view->note_sheets_inserted(n);
	}
	view->note_node_changed(node);
	expand_written(*view, view->components, node); // components
	view->bindings.scan(*view, node); // binding
}

// Parses p_html as a fragment and puts it at one of the four places around this element (as in a browser): "beforebegin" (before the
// element), "afterbegin" (its first children), "beforeend" (its last children) and "afterend" (after the element). Only the fragment
// is parsed, and only the nodes it makes are styled and laid out: what is already in the page is not scanned or rebuilt, which is what
// set_inner_html() and a rebuilt list cannot say (task 638).
void HtmlElement::insert_adjacent_html(const String &p_position, const String &p_html) {
	ELEMENT_VIEW_VOID();
	const String where = p_position.to_lower();
	Dom &dom = view->dom;
	NodeId parent = INVALID_NODE;
	NodeId reference = INVALID_NODE; // the node the fragment goes before (INVALID_NODE: at the end)
	if (where == "beforebegin" || where == "afterend") {
		parent = dom.get(node).parent;
		ERR_FAIL_COND_MSG(parent == INVALID_NODE || dom.get(parent).type != NODE_ELEMENT, "insert_adjacent_html(): the element has no parent element to put the fragment in.");
		reference = where == "beforebegin" ? node : dom.public_next_sibling(node);
	} else if (where == "afterbegin" || where == "beforeend") {
		parent = node;
		reference = where == "afterbegin" ? dom.public_first_child(node) : INVALID_NODE;
	} else {
		ERR_FAIL_MSG(vformat("insert_adjacent_html(): '%s' is not a position (beforebegin, afterbegin, beforeend or afterend).", p_position));
	}
	if (p_html.is_empty()) {
		return;
	}
	Vector<NodeId> fresh;
	const Error err = html_parse_fragment(p_html, dom, parent, fresh);
	mark_mod_markup(*view, fresh);
	ERR_FAIL_COND_MSG(err != OK, "Could not parse the HTML fragment.");
	for (const NodeId n : fresh) {
		if (reference == INVALID_NODE) {
			dom.append_child(parent, n);
		} else {
			dom.insert_before(parent, n, reference);
		}
	}
	for (const NodeId n : fresh) {
		view->note_node_changed(n);
		view->note_sheets_inserted(n);
		if (dom.get(n).type == NODE_ELEMENT) {
			expand_written(*view, view->components, n); // components
			view->bindings.scan(*view, n); // binding
		}
	}
}

String HtmlElement::get_inner_html() const {
	ELEMENT_VIEW(String());
	return view->dom.serialize_children(node);
}

String HtmlElement::get_outer_html() const {
	ELEMENT_VIEW(String());
	return view->dom.serialize(node);
}

void HtmlElement::set_value(const String &p_value) {
	ELEMENT_VIEW_QUIET();
	view->forms.set_value(*view, node, p_value);
}

PackedStringArray HtmlElement::get_files() const {
	ELEMENT_VIEW(PackedStringArray());
	PackedStringArray out;
	for (const String &f : view->forms.get_files(node)) {
		out.push_back(f);
	}
	return out;
}

void HtmlElement::set_files(const PackedStringArray &p_paths, bool p_emit_events) {
	ELEMENT_VIEW_QUIET();
	Vector<String> paths;
	for (const String &f : p_paths) {
		paths.push_back(f);
	}
	view->forms.set_files(*view, node, paths, p_emit_events);
}

String HtmlElement::get_value() const {
	ELEMENT_VIEW(String());
	return view->forms.get_value(*view, node);
}

bool HtmlElement::check_validity() const {
	ELEMENT_VIEW(true);
	return view->forms.check_validity(*view, node);
}

bool HtmlElement::report_validity() {
	ELEMENT_VIEW(true);
	return view->forms.report_validity(*view, node);
}

bool HtmlElement::will_validate() const {
	ELEMENT_VIEW(false);
	return HtmlUI::FormControls::will_validate(view->dom, node);
}

String HtmlElement::get_validation_message() const {
	ELEMENT_VIEW(String());
	return view->forms.validation_message(*view, node);
}

void HtmlElement::set_custom_validity(const String &p_message) {
	ELEMENT_VIEW_QUIET();
	view->forms.set_custom_validity(*view, node, p_message);
}

Dictionary HtmlElement::get_validity() const {
	Dictionary d;
	ELEMENT_VIEW(d);
	const HtmlUI::Validity v = view->forms.get_validity(*view, node);
	d["value_missing"] = v.value_missing;
	d["type_mismatch"] = v.type_mismatch;
	d["pattern_mismatch"] = v.pattern_mismatch;
	d["too_long"] = v.too_long;
	d["too_short"] = v.too_short;
	d["range_underflow"] = v.range_underflow;
	d["range_overflow"] = v.range_overflow;
	d["step_mismatch"] = v.step_mismatch;
	d["bad_input"] = v.bad_input;
	d["custom_error"] = v.custom_error;
	d["valid"] = v.is_valid();
	return d;
}

void HtmlElement::request_submit() {
	ELEMENT_VIEW_QUIET();
	view->forms.request_submit(*view, node, HtmlUI::INVALID_NODE);
}

void HtmlElement::reset_form() {
	ELEMENT_VIEW_QUIET();
	view->forms.reset_form(*view, node);
}

void HtmlElement::set_checked(bool p_checked) {
	ELEMENT_VIEW_QUIET();
	view->forms.set_checked(*view, node, p_checked);
}

bool HtmlElement::is_checked() const {
	ELEMENT_VIEW(false);
	return view->forms.get_checked(*view, node);
}

void HtmlElement::set_selection_range(int p_start, int p_end) {
	ELEMENT_VIEW_QUIET();
	view->forms.set_selection(*view, node, p_start, p_end);
}

Vector2i HtmlElement::get_selection_range() const {
	ELEMENT_VIEW(Vector2i());
	return view->forms.get_selection(*view, node);
}

String HtmlElement::get_selected_text() const {
	ELEMENT_VIEW(String());
	return view->forms.get_selected_text(*view, node);
}

void HtmlElement::set_style(const String &p_property, const String &p_value) {
	ELEMENT_VIEW_QUIET();
	const StringName name(p_property.begins_with("--") ? p_property : p_property.to_lower()); // a custom property name is case-sensitive
	ERR_FAIL_COND_MSG(_mod_on_game_element(*view, node), "A sandboxed mod's script may not set the style of an element of the game's page.");
	bool invalid = false;
	if (view->style_engine.set_inline_property(view->dom, node, name, p_value, &invalid)) {
		view->queue_update();
	} else if (invalid) {
		// Like CSSStyleDeclaration.setProperty the write is dropped, but a script is told (task 650), and get_css_warnings() lists it.
		const bool unknown = !css_is_supported_property(name);
		const String subject = vformat("HtmlElement.set_style(\"%s\", \"%s\")", p_property, p_value);
		const String what = unknown ? vformat("'%s' is not a CSS property this engine has, so nothing was changed.", p_property) : vformat("'%s' is not a valid value for '%s', so nothing was changed.", p_value, p_property);
		const String fix = unknown ? api_css_property_hint(p_property).strip_edges() : String("Check the value's units: a length needs one, as in \"10px\".");
		view->report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, node, subject, what, fix);
		bool listed = false;
		for (const Dictionary &d : view->script_style_rejections) {
			listed = listed || (String(d["property"]) == p_property && String(d["value"]) == p_value);
		}
		if (!listed) {
			if (view->script_style_rejections.size() >= 64) {
				view->script_style_rejections.remove_at(0);
			}
			Dictionary d;
			d["kind"] = String(unknown ? "unknown_property" : "invalid_value");
			d["message"] = what + (fix.is_empty() ? String() : " " + fix);
			d["property"] = p_property;
			d["value"] = p_value;
			d["selector"] = String(view->dom.get(node).tag);
			d["severity"] = String("warning");
			d["source"] = String("script"); // not a sheet or a style attribute: there is no line to name
			view->script_style_rejections.push_back(d);
		}
	}
}

bool HtmlElement::set_style_typed(const StringName &p_property, const Variant &p_value) {
	HtmlView *view = _view();
	if (!view) {
		return false;
	}
	StyleEngine::InlineTypedValue typed;
	if (!html_css_typed_value(p_property, p_value, typed)) {
		return false;
	}
	bool handled = false;
	if (view->style_engine.set_inline_typed(view->dom, node, p_property, typed, handled)) {
		view->queue_update();
	}
	return handled;
}

// A uniform of the element's -godot-material set from script. It wins over -godot-shader-params; a null value takes it back.
void HtmlElement::set_shader_parameter(const String &p_name, const Variant &p_value) {
	ELEMENT_VIEW_QUIET();
	const uint32_t slot_generation = view->dom.get(node).generation;
	ScriptShaderParams &held = view->script_shader_params[node];
	if (held.node_generation != slot_generation) {
		held.values.clear(); // the element that had this node's place before
		held.node_generation = slot_generation;
	}
	HashMap<StringName, Variant> &params = held.values;
	if (p_value.get_type() == Variant::NIL) {
		params.erase(StringName(p_name));
	} else {
		params[StringName(p_name)] = p_value;
	}
	// The element's own paint is what changed: its chunk is painted again and nothing else (task 711). Every place a script value can reach is
	// in the boxes of this node, which is what DIRTY_PAINT names.
	view->dom.mark_dirty(node, DIRTY_PAINT);
	view->queue_update();
}

// What the script draws in the element (task 641). The element's own paint is what changed, so its chunk is painted again and nothing else.
void HtmlElement::on_draw(const Callable &p_callback) {
	ELEMENT_VIEW_VOID();
	if (p_callback.is_null()) {
		view->element_draws.erase(node);
	} else {
		// (A box of an element that is gone holds its callback: they are let go of when another element takes a callback.)
		if (!view->element_draws.has(node)) {
			Vector<NodeId> dead;
			for (const KeyValue<NodeId, Ref<HtmlElementDraw>> &kv : view->element_draws) {
				if (!view->dom.is_alive(kv.key, kv.value->node_generation)) {
					dead.push_back(kv.key);
				}
			}
			for (const NodeId &d : dead) {
				view->element_draws.erase(d);
			}
		}
		Ref<HtmlElementDraw> &box = view->element_draws[node];
		if (box.is_null()) {
			box.instantiate();
		}
		box->node_generation = view->dom.get(node).generation;
		box->set_callback(p_callback);
	}
	view->dom.mark_dirty(node, DIRTY_PAINT);
	view->queue_update();
}

void HtmlElement::queue_draw() {
	ELEMENT_VIEW_QUIET();
	const Ref<HtmlElementDraw> *box = view->element_draws.getptr(node);
	if (!box || box->is_null()) {
		return;
	}
	(*box)->invalidate();
	view->dom.mark_dirty(node, DIRTY_PAINT);
	view->queue_update();
}

Variant HtmlElement::get_shader_parameter(const String &p_name) const {
	ELEMENT_VIEW(Variant());
	const ScriptShaderParams *params = view->script_shader_params.getptr(node);
	const Variant *v = params && params->node_generation == view->dom.get(node).generation ? params->values.getptr(StringName(p_name)) : nullptr;
	return v ? *v : Variant();
}

String HtmlElement::get_style(const String &p_property) const {
	ELEMENT_VIEW(String());
	return view->style_engine.get_inline_property(view->dom, node, StringName(p_property.begins_with("--") ? p_property : p_property.to_lower()));
}

String HtmlElement::get_computed_style(const String &p_property) const {
	ELEMENT_VIEW(String());
	return view->get_computed_style(Ref<HtmlElement>(const_cast<HtmlElement *>(this)), p_property);
}

Ref<HtmlElement> HtmlElement::get_parent() const {
	ELEMENT_VIEW(Ref<HtmlElement>());
	const NodeId p = view->dom.get(node).parent;
	if (p == INVALID_NODE || view->dom.get(p).type != NODE_ELEMENT) {
		return Ref<HtmlElement>();
	}
	return _wrap(p);
}

static NodeId next_element(const Dom &p_dom, NodeId p_node) {
	while (p_node != INVALID_NODE && (p_dom.get(p_node).type != NODE_ELEMENT || p_dom.get(p_node).internal)) {
		p_node = p_dom.get(p_node).next_sibling;
	}
	return p_node;
}

static NodeId prev_element(const Dom &p_dom, NodeId p_node) {
	while (p_node != INVALID_NODE && (p_dom.get(p_node).type != NODE_ELEMENT || p_dom.get(p_node).internal)) {
		p_node = p_dom.get(p_node).prev_sibling;
	}
	return p_node;
}

TypedArray<HtmlElement> HtmlElement::get_children() const {
	TypedArray<HtmlElement> result;
	ELEMENT_VIEW(result);
	for (NodeId c = next_element(view->dom, view->dom.get(node).first_child); c != INVALID_NODE; c = next_element(view->dom, view->dom.get(c).next_sibling)) {
		result.push_back(_wrap(c));
	}
	return result;
}

int HtmlElement::get_child_count() const {
	ELEMENT_VIEW(0);
	int n = 0;
	for (NodeId c = next_element(view->dom, view->dom.get(node).first_child); c != INVALID_NODE; c = next_element(view->dom, view->dom.get(c).next_sibling)) {
		n++;
	}
	return n;
}

Ref<HtmlElement> HtmlElement::get_first_child() const {
	ELEMENT_VIEW(Ref<HtmlElement>());
	return _wrap(next_element(view->dom, view->dom.get(node).first_child));
}

Ref<HtmlElement> HtmlElement::get_last_child() const {
	ELEMENT_VIEW(Ref<HtmlElement>());
	return _wrap(prev_element(view->dom, view->dom.get(node).last_child));
}

Ref<HtmlElement> HtmlElement::get_next_sibling() const {
	ELEMENT_VIEW(Ref<HtmlElement>());
	return _wrap(next_element(view->dom, view->dom.get(node).next_sibling));
}

Ref<HtmlElement> HtmlElement::get_previous_sibling() const {
	ELEMENT_VIEW(Ref<HtmlElement>());
	return _wrap(prev_element(view->dom, view->dom.get(node).prev_sibling));
}

void HtmlElement::append_child(const Ref<HtmlElement> &p_child) {
	insert_before(p_child, Ref<HtmlElement>());
}

void HtmlElement::insert_before(const Ref<HtmlElement> &p_child, const Ref<HtmlElement> &p_reference) {
	ELEMENT_VIEW_VOID();
	ERR_FAIL_COND_MSG(p_child.is_null() || !p_child->is_valid(), "The child is not a valid HtmlElement.");
	ERR_FAIL_COND_MSG(p_child->view_id != view_id, "The child belongs to another HtmlView.");
	NodeId ref_node = INVALID_NODE;
	if (p_reference.is_valid()) {
		ERR_FAIL_COND_MSG(!p_reference->is_valid() || p_reference->view_id != view_id, "The reference is not a valid HtmlElement of this view.");
		ref_node = p_reference->node;
		ERR_FAIL_COND_MSG(view->dom.get(ref_node).parent != node, "The reference is not a child of this element.");
	}
	ERR_FAIL_COND_MSG(view->dom.is_inclusive_ancestor(p_child->node, node), "An element cannot be inserted into itself or its descendants.");
	if (ref_node == p_child->node) {
		return;
	}
	if (view->dom.get(p_child->node).parent != INVALID_NODE) {
		view->dom.remove_child(p_child->node);
	}
	if (ref_node == INVALID_NODE) {
		view->dom.append_child(node, p_child->node);
	} else {
		view->dom.insert_before(node, p_child->node, ref_node);
	}
	view->element_attached(p_child->node);
	view->note_node_changed(p_child->node);
	view->note_sheets_inserted(p_child->node);
	expand_written(*view, view->components, p_child->node); // components
	view->bindings.scan(*view, p_child->node); // binding
}

void HtmlElement::remove() {
	ELEMENT_VIEW_QUIET();
	ERR_FAIL_COND_MSG(node == view->dom.get_document(), "The document cannot be removed.");
	if (view->dom.get(node).parent != INVALID_NODE) {
		view->detach_element(node);
	}
}

// ---- Selectors ----

static NodeId subtree_first(const Dom &p_dom, NodeId p_root) {
	return p_dom.next_in_tree_order(p_root, p_root);
}

// A query from a game element does not go into a confined mod's markup (task 829); one from the mod's component element, from
// inside it, or by the mod's own script does.
static bool _skips_mod_markup(const Dom &p_dom, NodeId p_scope) {
	return !p_dom.get(p_scope).inert && !p_dom.get(p_scope).mod_box && !ModSandbox::is_running_mod_code();
}

Ref<HtmlElement> HtmlElement::query_selector(const String &p_selectors) const {
	ELEMENT_VIEW(Ref<HtmlElement>());
	SelectorList list;
	ERR_FAIL_COND_V_MSG(!css_parse_selector_list_cached(p_selectors, list), Ref<HtmlElement>(), vformat("'%s' is not a valid selector.", p_selectors));
	const bool skip_mods = _skips_mod_markup(view->dom, node);
	for (NodeId n = subtree_first(view->dom, node); n != INVALID_NODE; n = view->dom.next_in_tree_order(n, node)) {
		if (view->dom.get(n).type == NODE_ELEMENT && !(skip_mods && view->dom.get(n).inert) && css_selector_list_matches(list, view->dom, n, node)) {
			return _wrap(n);
		}
	}
	return Ref<HtmlElement>();
}

TypedArray<HtmlElement> HtmlElement::query_selector_all(const String &p_selectors) const {
	TypedArray<HtmlElement> result;
	ELEMENT_VIEW(result);
	SelectorList list;
	ERR_FAIL_COND_V_MSG(!css_parse_selector_list_cached(p_selectors, list), result, vformat("'%s' is not a valid selector.", p_selectors));
	const bool skip_mods = _skips_mod_markup(view->dom, node);
	for (NodeId n = subtree_first(view->dom, node); n != INVALID_NODE; n = view->dom.next_in_tree_order(n, node)) {
		if (view->dom.get(n).type == NODE_ELEMENT && !(skip_mods && view->dom.get(n).inert) && css_selector_list_matches(list, view->dom, n, node)) {
			result.push_back(_wrap(n));
		}
	}
	return result;
}

bool HtmlElement::matches(const String &p_selector) const {
	ELEMENT_VIEW(false);
	SelectorList list;
	ERR_FAIL_COND_V_MSG(!css_parse_selector_list_cached(p_selector, list), false, vformat("'%s' is not a valid selector.", p_selector));
	return css_selector_list_matches(list, view->dom, node, node);
}

Ref<RefCounted> HtmlElement::get_component() const {
	ELEMENT_VIEW(Ref<RefCounted>());
	return view->components.get_component(node);
}

void HtmlElement::set_model(const Variant &p_model) {
	ELEMENT_VIEW_VOID();
	view->bindings.set_node_model(*view, node, p_model);
}

Variant HtmlElement::get_model() const {
	ELEMENT_VIEW(Variant());
	return view->bindings.get_node_model(node);
}

void HtmlElement::notify_changed(const String &p_path) {
	ELEMENT_VIEW_QUIET();
	// The bindings whose model is this element's: its own model if set, else its component's script object.
	view->bindings.notify_changed(*view, p_path, node, false);
}

void HtmlElement::notify_list_changed(const String &p_path) {
	ELEMENT_VIEW_QUIET();
	view->bindings.notify_list_changed(*view, p_path, node);
}

void HtmlElement::notify_bound_changed(const String &p_attribute) {
	ELEMENT_VIEW_QUIET();
	view->bindings.notify_bound_changed(*view, node, p_attribute);
}

Variant HtmlElement::get_binding_variable(const String &p_name) const {
	ELEMENT_VIEW(Variant());
	bool found = false;
	return view->bindings.get_variable(*view, node, p_name, found);
}

Ref<HtmlElement> HtmlElement::closest(const String &p_selector) const {
	ELEMENT_VIEW(Ref<HtmlElement>());
	SelectorList list;
	ERR_FAIL_COND_V_MSG(!css_parse_selector_list_cached(p_selector, list), Ref<HtmlElement>(), vformat("'%s' is not a valid selector.", p_selector));
	for (NodeId n = node; n != INVALID_NODE && view->dom.get(n).type == NODE_ELEMENT; n = view->dom.get(n).parent) {
		if (css_selector_list_matches(list, view->dom, n, node)) {
			return _wrap(n);
		}
	}
	return Ref<HtmlElement>();
}

// ---- Events, geometry, focus ----

void HtmlElement::add_event_listener(const String &p_type, const Callable &p_callback, bool p_capture) {
	ELEMENT_VIEW_VOID();
	ERR_FAIL_COND_MSG(!p_callback.is_valid(), "The listener callable is not valid.");
	String nearest;
	if (api_event_type_is_typo(p_type, nearest)) {
		// Still added (a game may mean a custom name), but nothing the engine fires has this name: a typo is the likelier reason.
		view->report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, node, vformat("HtmlElement.add_event_listener(\"%s\")", p_type), "the engine fires no event of this name, so the listener runs only if a script dispatches one.", vformat("Did you mean '%s'? (A custom event is dispatched with dispatch_event(), and its name is the one used here.)", nearest));
	}
	view->add_listener(node, StringName(p_type), p_callback, p_capture);
}

void HtmlElement::remove_event_listener(const String &p_type, const Callable &p_callback, bool p_capture) {
	ELEMENT_VIEW_VOID();
	view->remove_listener(node, StringName(p_type), p_callback, p_capture);
}

bool HtmlElement::dispatch_event(const Ref<HtmlEvent> &p_event) {
	ELEMENT_VIEW(false);
	ERR_FAIL_COND_V(p_event.is_null(), false);
	return view->dispatch_event(p_event, node);
}

void HtmlElement::set_pointer_capture(int p_pointer_id) {
	ELEMENT_VIEW_VOID();
	view->pointers.set_capture(*view, node, p_pointer_id);
}

void HtmlElement::release_pointer_capture(int p_pointer_id) {
	ELEMENT_VIEW_QUIET();
	view->pointers.release_capture(*view, node, p_pointer_id);
}

bool HtmlElement::has_pointer_capture(int p_pointer_id) const {
	ELEMENT_VIEW(false);
	return view->pointers.has_capture(*view, node, p_pointer_id);
}

Rect2 HtmlElement::get_bounding_rect() const {
	ELEMENT_VIEW(Rect2());
	return view->get_node_rect(node, true);
}

Rect2 HtmlElement::get_transformed_bounding_rect() const {
	ELEMENT_VIEW(Rect2());
	return view->get_node_transformed_rect(node);
}

void HtmlElement::focus() {
	ELEMENT_VIEW_QUIET();
	view->focus_node(node, false);
}

void HtmlElement::blur() {
	ELEMENT_VIEW_QUIET();
	view->blur_node(node);
}

void HtmlElement::click() {
	ELEMENT_VIEW_QUIET();
	view->click_node(node);
}

// ---- <canvas>, <video>, <iframe> ----

#define MEDIA_ELEMENT(m_tag, m_ret) \
	ELEMENT_VIEW(m_ret); \
	ERR_FAIL_COND_V_MSG(view->dom.get(node).tag != StringName(m_tag), m_ret, "This HtmlElement is not a <" m_tag ">.");
#define MEDIA_ELEMENT_VOID(m_tag) \
	ELEMENT_VIEW_VOID(); \
	ERR_FAIL_COND_MSG(view->dom.get(node).tag != StringName(m_tag), "This HtmlElement is not a <" m_tag ">.");

void HtmlElement::set_canvas_texture(const Ref<Texture2D> &p_texture) {
	MEDIA_ELEMENT_VOID("canvas");
	view->media.set_canvas_texture(node, p_texture);
}

Ref<Texture2D> HtmlElement::get_canvas_texture() const {
	MEDIA_ELEMENT("canvas", Ref<Texture2D>());
	return view->media.get_canvas_texture(node);
}

void HtmlElement::set_canvas_viewport(SubViewport *p_viewport, bool p_resize_to_box, const Vector2i &p_max_size) {
	MEDIA_ELEMENT_VOID("canvas");
	view->media.set_canvas_viewport(node, p_viewport, p_resize_to_box, p_max_size);
}

Ref<Image> HtmlElement::get_canvas_image() {
	MEDIA_ELEMENT("canvas", Ref<Image>());
	return view->media.get_canvas_image(node);
}

void HtmlElement::update_canvas() {
	MEDIA_ELEMENT_VOID("canvas");
	view->media.update_canvas(node);
}

// <video>, <lottie> and an <img> of a Lottie file share play(), pause(), the time and the duration.
#define IS_LOTTIE_ELEMENT(m_view, m_node) (m_view->dom.get(m_node).tag == SNAME("lottie") || m_view->media.is_lottie(m_node))
#define TIMED_ELEMENT(m_ret) \
	ELEMENT_VIEW(m_ret); \
	ERR_FAIL_COND_V_MSG(view->dom.get(node).tag != SNAME("video") && !IS_LOTTIE_ELEMENT(view, node), m_ret, "This HtmlElement is not a <video> or <lottie>.");
#define TIMED_ELEMENT_VOID() \
	ELEMENT_VIEW_VOID(); \
	ERR_FAIL_COND_MSG(view->dom.get(node).tag != SNAME("video") && !IS_LOTTIE_ELEMENT(view, node), "This HtmlElement is not a <video> or <lottie>.");
// What only a Lottie animation has; the page is brought up to date first, so a <lottie> just added has loaded its file.
#define LOTTIE_ELEMENT(m_ret) \
	ELEMENT_VIEW(m_ret); \
	ERR_FAIL_COND_V_MSG(!IS_LOTTIE_ELEMENT(view, node), m_ret, "This HtmlElement is not a <lottie> (or an <img> of a .json Lottie file)."); \
	view->update_now(); \
	LottiePlayer *lottie = view->media.get_lottie(node); \
	if (!lottie || !lottie->is_loaded()) { \
		return m_ret; \
	}
#define LOTTIE_ELEMENT_VOID() \
	ELEMENT_VIEW_VOID(); \
	ERR_FAIL_COND_MSG(!IS_LOTTIE_ELEMENT(view, node), "This HtmlElement is not a <lottie> (or an <img> of a .json Lottie file)."); \
	view->update_now(); \
	LottiePlayer *lottie = view->media.get_lottie(node); \
	if (!lottie || !lottie->is_loaded()) { \
		return; \
	}

void HtmlElement::play() {
	TIMED_ELEMENT_VOID();
	view->media.video_play(node);
}

void HtmlElement::pause() {
	TIMED_ELEMENT_VOID();
	view->media.video_pause(node);
}

bool HtmlElement::is_paused() const {
	TIMED_ELEMENT(true);
	return view->media.video_is_paused(node);
}

bool HtmlElement::has_ended() const {
	TIMED_ELEMENT(false);
	return view->media.video_has_ended(node);
}

double HtmlElement::get_current_time() const {
	TIMED_ELEMENT(0.0);
	return view->media.video_get_time(node);
}

void HtmlElement::set_current_time(double p_seconds) {
	TIMED_ELEMENT_VOID();
	view->media.video_set_time(node, p_seconds);
}

double HtmlElement::get_duration() const {
	TIMED_ELEMENT(0.0);
	return view->media.video_get_duration(node);
}

void HtmlElement::set_preserves_pitch(bool p_preserves) {
	MEDIA_ELEMENT_VOID("video");
	view->media.video_set_preserves_pitch(node, p_preserves);
}

bool HtmlElement::get_preserves_pitch() const {
	MEDIA_ELEMENT("video", true);
	return view->media.video_get_preserves_pitch(node);
}

void HtmlElement::set_muted(bool p_muted) {
	MEDIA_ELEMENT_VOID("video");
	view->media.video_set_muted(node, p_muted);
}

void HtmlElement::set_fullscreen(bool p_fullscreen) {
	MEDIA_ELEMENT_VOID("video");
	view->video_controls.set_fullscreen(*view, node, p_fullscreen);
}

bool HtmlElement::is_fullscreen() const {
	MEDIA_ELEMENT("video", false);
	return view->video_controls.is_fullscreen(view->dom, node);
}

bool HtmlElement::is_muted() const {
	MEDIA_ELEMENT("video", true);
	return view->media.video_is_muted(node);
}

void HtmlElement::set_volume(float p_volume) {
	MEDIA_ELEMENT_VOID("video");
	view->media.video_set_volume(node, p_volume);
}

float HtmlElement::get_volume() const {
	MEDIA_ELEMENT("video", 0.0f);
	return view->media.video_get_volume(node);
}

double HtmlElement::get_current_frame() const {
	LOTTIE_ELEMENT(0.0);
	return lottie->get_frame();
}

void HtmlElement::set_current_frame(double p_frame) {
	LOTTIE_ELEMENT_VOID();
	lottie->set_frame(p_frame);
	view->media.lottie_refresh(node);
}

double HtmlElement::get_frame_count() const {
	LOTTIE_ELEMENT(0.0);
	return lottie->get_frame_count();
}

double HtmlElement::get_frame_rate() const {
	LOTTIE_ELEMENT(0.0);
	return lottie->get_frame_rate();
}

double HtmlElement::get_progress() const {
	LOTTIE_ELEMENT(0.0);
	return lottie->get_progress();
}

void HtmlElement::set_progress(double p_progress) {
	LOTTIE_ELEMENT_VOID();
	lottie->set_progress(p_progress);
	view->media.lottie_refresh(node);
}

String HtmlElement::get_current_src() const {
	MEDIA_ELEMENT("video", String());
	return view->media.video_get_current_src(node);
}

String HtmlElement::can_play_type(const String &p_type) const {
	MEDIA_ELEMENT("video", String());
	const int answer = HtmlUI::video_can_play_type(p_type);
	return answer == 2 ? "probably" : (answer == 1 ? "maybe" : "");
}

double HtmlElement::get_playback_rate() const {
	TIMED_ELEMENT(1.0);
	if (view->dom.get(node).tag == SNAME("video")) {
		return view->media.video_get_rate(node);
	}
	LottiePlayer *lottie = view->media.get_lottie(node);
	return lottie && lottie->is_loaded() ? lottie->get_speed() : 1.0;
}

void HtmlElement::set_playback_rate(double p_rate) {
	TIMED_ELEMENT_VOID();
	if (view->dom.get(node).tag == SNAME("video")) {
		view->media.video_set_rate(node, p_rate);
		return;
	}
	view->update_now();
	LottiePlayer *lottie = view->media.get_lottie(node);
	if (lottie && lottie->is_loaded()) {
		lottie->set_speed(p_rate);
	}
}

bool HtmlElement::set_segment(double p_begin, double p_end) {
	LOTTIE_ELEMENT(false);
	lottie->set_segment(p_begin, p_end);
	view->media.lottie_refresh(node);
	return true;
}

bool HtmlElement::set_marker(const String &p_name) {
	LOTTIE_ELEMENT(false);
	const bool found = lottie->set_marker(p_name);
	view->media.lottie_refresh(node);
	return found;
}

TypedArray<Dictionary> HtmlElement::get_markers() const {
	TypedArray<Dictionary> markers;
	LOTTIE_ELEMENT(markers);
	for (int i = 0; i < lottie->get_marker_count(); i++) {
		const LottiePlayer::Marker m = lottie->get_marker(i);
		Dictionary d;
		d["name"] = m.name;
		d["begin"] = m.begin;
		d["end"] = m.end;
		markers.push_back(d);
	}
	return markers;
}

// ---- A <lottie>'s dotLottie state machine ----

PackedStringArray HtmlElement::get_state_machine_ids() const {
	PackedStringArray ids;
	LOTTIE_ELEMENT(ids);
	for (const String &id : view->media.machine_get_ids(node)) {
		ids.push_back(id);
	}
	return ids;
}

bool HtmlElement::state_machine_load(const String &p_id) {
	LOTTIE_ELEMENT(false);
	return view->media.machine_load(node, p_id);
}

bool HtmlElement::state_machine_load_data(const String &p_json) {
	LOTTIE_ELEMENT(false);
	return view->media.machine_load_data(node, p_json);
}

bool HtmlElement::state_machine_start() {
	LOTTIE_ELEMENT(false);
	return view->media.machine_start(node);
}

void HtmlElement::state_machine_stop() {
	LOTTIE_ELEMENT_VOID();
	view->media.machine_stop(node);
}

String HtmlElement::get_state_machine_state() const {
	LOTTIE_ELEMENT(String());
	const HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node);
	return m ? m->get_current_state() : String();
}

String HtmlElement::get_state_machine_status() const {
	LOTTIE_ELEMENT(String("stopped"));
	const HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node);
	if (!m) {
		return "stopped";
	}
	return m->get_status() == HtmlUI::DotLottieStateMachine::STATUS_RUNNING ? "running" : (m->get_status() == HtmlUI::DotLottieStateMachine::STATUS_TWEENING ? "tweening" : "stopped");
}

Dictionary HtmlElement::get_state_machine_inputs() const {
	LOTTIE_ELEMENT(Dictionary());
	const HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node);
	return m ? m->get_inputs() : Dictionary();
}

bool HtmlElement::state_machine_set_input(const String &p_name, const Variant &p_value) {
	LOTTIE_ELEMENT(false);
	HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node);
	if (!m) {
		return false;
	}
	bool ok = false;
	switch (p_value.get_type()) {
		case Variant::BOOL:
			ok = m->set_boolean_input(p_name, p_value);
			break;
		case Variant::INT:
		case Variant::FLOAT:
			ok = m->set_numeric_input(p_name, (float)(double)p_value);
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
			ok = m->set_string_input(p_name, p_value);
			break;
		default:
			ERR_PRINT("state_machine_set_input() takes a bool, a number or a String.");
			break;
	}
	view->media.machine_changed(node);
	return ok;
}

Variant HtmlElement::state_machine_get_input(const String &p_name) const {
	LOTTIE_ELEMENT(Variant());
	const HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node);
	float f = 0.0f;
	bool b = false;
	String text;
	if (m && m->get_numeric_input(p_name, f)) {
		return f;
	}
	if (m && m->get_boolean_input(p_name, b)) {
		return b;
	}
	if (m && m->get_string_input(p_name, text)) {
		return text;
	}
	return Variant();
}

bool HtmlElement::state_machine_fire(const String &p_name) {
	LOTTIE_ELEMENT(false);
	HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node);
	const bool ok = m && m->fire(p_name);
	view->media.machine_changed(node);
	return ok;
}

void HtmlElement::state_machine_reset_input(const String &p_name) {
	LOTTIE_ELEMENT_VOID();
	if (HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node)) {
		m->reset_input(p_name);
		view->media.machine_changed(node);
	}
}

bool HtmlElement::state_machine_override_state(const String &p_state, bool p_tick) {
	LOTTIE_ELEMENT(false);
	HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node);
	const bool ok = m && m->override_state(p_state, p_tick);
	view->media.machine_changed(node);
	return ok;
}

void HtmlElement::state_machine_post_pointer(const String &p_kind, const Vector2 &p_position) {
	LOTTIE_ELEMENT_VOID();
	String k = p_kind.to_lower();
	if (k.begins_with("pointer")) {
		k = k.substr(7);
	}
	HtmlUI::DotLottieStateMachine::PointerKind kind;
	if (k == "down") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_DOWN;
	} else if (k == "up") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_UP;
	} else if (k == "move") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_MOVE;
	} else if (k == "enter") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_ENTER;
	} else if (k == "exit" || k == "leave") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_EXIT;
	} else if (k == "click") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_CLICK;
	} else {
		ERR_FAIL_MSG("state_machine_post_pointer(): the kind is \"down\", \"up\", \"move\", \"enter\", \"exit\" or \"click\".");
	}
	view->media.machine_post_pointer(node, kind, p_position);
}

void HtmlElement::state_machine_set_open_url_policy(const PackedStringArray &p_whitelist, bool p_require_user_interaction) {
	LOTTIE_ELEMENT_VOID();
	if (HtmlUI::DotLottieStateMachine *m = view->media.get_machine(node)) {
		Vector<String> list;
		for (const String &s : p_whitelist) {
			list.push_back(s);
		}
		m->set_open_url_policy(list, p_require_user_interaction);
	}
}

VideoStreamPlayer *HtmlElement::get_video_player() const {
	MEDIA_ELEMENT("video", nullptr);
	return view->media.get_video_player(node);
}

HtmlView *HtmlElement::get_frame_view() const {
	MEDIA_ELEMENT("iframe", nullptr);
	return view->media.get_frame_view(node);
}

void HtmlElement::scroll_into_view() {
	ELEMENT_VIEW_QUIET();
	view->scroll_node_into_view(node);
}

bool HtmlElement::scroll_to_index(int p_index, const String &p_align) {
	ELEMENT_VIEW(false);
	ERR_FAIL_COND_V_MSG(p_align != "start" && p_align != "center" && p_align != "end" && p_align != "nearest", false, "scroll_to_index(): align is \"start\", \"center\", \"end\" or \"nearest\".");
	return view->bindings.virtual_scroll_to(*view, node, p_index, p_align);
}

Vector2i HtmlElement::get_virtual_range() const {
	ELEMENT_VIEW(Vector2i());
	int first = 0, last = 0;
	return view->bindings.get_virtual_range(*view, node, first, last) ? Vector2i(first, last) : Vector2i();
}

Ref<HtmlElement> HtmlElement::get_virtual_row(int p_index) const {
	ELEMENT_VIEW(Ref<HtmlElement>());
	const HtmlUI::NodeId row = view->bindings.get_virtual_row(*view, node, p_index);
	return row == HtmlUI::INVALID_NODE ? Ref<HtmlElement>() : view->get_element_handle(row);
}

void HtmlElement::scroll_to(const Vector2 &p_position, int p_behavior) {
	ELEMENT_VIEW_VOID();
	view->scroll_node_to(node, p_position, (HtmlView::ScrollBehavior)CLAMP(p_behavior, 0, 2));
}

void HtmlElement::scroll_by(const Vector2 &p_delta, int p_behavior) {
	ELEMENT_VIEW_VOID();
	view->scroll_node_by(node, p_delta, (HtmlView::ScrollBehavior)CLAMP(p_behavior, 0, 2));
}

Vector2 HtmlElement::get_scroll_position() const {
	ELEMENT_VIEW(Vector2());
	return view->get_node_scroll(node);
}

Vector2 HtmlElement::get_scroll_size() const {
	ELEMENT_VIEW(Vector2());
	return view->get_node_scroll_size(node);
}

Vector2 HtmlElement::get_client_size() const {
	ELEMENT_VIEW(Vector2());
	return view->get_node_client_size(node);
}

void HtmlElement::show() {
	ELEMENT_VIEW_VOID();
	view->dialog_show(node, false);
}

void HtmlElement::show_modal() {
	ELEMENT_VIEW_VOID();
	view->dialog_show(node, true);
}

bool HtmlElement::play_sound(const String &p_event) {
	ELEMENT_VIEW(false);
	return view->play_element_sound(node, p_event);
}

void HtmlElement::close(const Variant &p_return_value) {
	ELEMENT_VIEW_QUIET();
	if (p_return_value.get_type() == Variant::NIL) {
		view->dialog_close(node);
	} else {
		const String value = p_return_value;
		view->dialog_close(node, &value);
	}
}

bool HtmlElement::is_open() const {
	ELEMENT_VIEW(false);
	return view->dialog_is_open(node);
}

bool HtmlElement::is_modal() const {
	ELEMENT_VIEW(false);
	return view->dialog_is_modal(node);
}

void HtmlElement::set_return_value(const String &p_value) {
	ELEMENT_VIEW_QUIET();
	view->dialog_set_return_value(node, p_value);
}

String HtmlElement::get_return_value() const {
	ELEMENT_VIEW(String());
	return view->dialog_get_return_value(node);
}

void HtmlElement::show_popover(const Ref<HtmlElement> &p_source) {
	ELEMENT_VIEW_VOID();
	NodeId source = INVALID_NODE;
	if (p_source.is_valid()) {
		HtmlView *sv = p_source->_view();
		if (sv == view) {
			source = p_source->node;
		}
	}
	view->popover_show(node, source);
}

void HtmlElement::hide_popover() {
	ELEMENT_VIEW_QUIET();
	view->popover_hide(node);
}

bool HtmlElement::toggle_popover(const Variant &p_force, const Ref<HtmlElement> &p_source) {
	ELEMENT_VIEW(false);
	NodeId source = INVALID_NODE;
	if (p_source.is_valid() && p_source->_view() == view) {
		source = p_source->node;
	}
	const int force = p_force.get_type() == Variant::NIL ? -1 : (bool)p_force ? 1
																			  : 0;
	return view->popover_toggle(node, force, source);
}

bool HtmlElement::is_popover_open() const {
	ELEMENT_VIEW(false);
	return view->popover_is_open(node);
}

void HtmlElement::set_popover(const String &p_type) {
	ELEMENT_VIEW_VOID();
	const String t = p_type.strip_edges().to_lower();
	if (t.is_empty() || t == "none") {
		view->get_dom().remove_attribute(node, SNAME("popover"));
	} else {
		view->get_dom().set_attribute(node, SNAME("popover"), t);
	}
	view->queue_update();
}

String HtmlElement::get_popover() const {
	ELEMENT_VIEW(String());
	return view->popover_get_type(node);
}

bool HtmlElement::is_inert() const {
	ELEMENT_VIEW(false);
	return view->is_node_inert(node);
}

Dictionary HtmlElement::get_computed_styles() {
	HtmlView *view = _view();
	ERR_FAIL_NULL_V_MSG(view, Dictionary(), "HtmlElement.get_computed_styles(): the element is no longer valid (its element was removed or its view freed).");
	return view->get_computed_styles(Ref<HtmlElement>(this));
}

String HtmlElement::get_part_computed_style(const String &p_part, const String &p_property) {
	HtmlView *view = _view();
	ERR_FAIL_NULL_V_MSG(view, String(), "HtmlElement.get_part_computed_style(): the element is no longer valid (its element was removed or its view freed).");
	return view->get_part_computed_style(Ref<HtmlElement>(this), p_part, p_property);
}

TypedArray<Dictionary> HtmlElement::get_matched_declarations() {
	HtmlView *view = _view();
	ERR_FAIL_NULL_V_MSG(view, TypedArray<Dictionary>(), "HtmlElement.get_matched_declarations(): the element is no longer valid (its element was removed or its view freed).");
	return TypedArray<Dictionary>(view->get_matched_declarations(Ref<HtmlElement>(this)));
}

TypedArray<Dictionary> HtmlElement::get_inherited_declarations() {
	HtmlView *view = _view();
	ERR_FAIL_NULL_V_MSG(view, TypedArray<Dictionary>(), "HtmlElement.get_inherited_declarations(): the element is no longer valid (its element was removed or its view freed).");
	return TypedArray<Dictionary>(view->get_inherited_declarations(Ref<HtmlElement>(this)));
}

PackedStringArray HtmlElement::get_default_computed_properties() {
	HtmlView *view = _view();
	ERR_FAIL_NULL_V_MSG(view, PackedStringArray(), "HtmlElement.get_default_computed_properties(): the element is no longer valid (its element was removed or its view freed).");
	return view->get_default_computed_properties(Ref<HtmlElement>(this));
}

void HtmlElement::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_css"), &HtmlElement::get_css);
	ClassDB::bind_method(D_METHOD("set_css", "css"), &HtmlElement::set_css);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "css", PROPERTY_HINT_RESOURCE_TYPE, "HtmlCss", PROPERTY_USAGE_NONE), "set_css", "get_css");
	ClassDB::bind_method(D_METHOD("translate_to", "target", "options"), &HtmlElement::translate_to, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("play_effect", "effect", "options"), &HtmlElement::play_effect, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("burst", "look", "options"), &HtmlElement::burst, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("follow", "target", "options"), &HtmlElement::follow, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("stop_following"), &HtmlElement::stop_following);
	ClassDB::bind_method(D_METHOD("is_following"), &HtmlElement::is_following);
	ClassDB::bind_method(D_METHOD("animate", "keyframes", "options"), &HtmlElement::animate, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("get_animations", "subtree"), &HtmlElement::get_animations, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_view"), &HtmlElement::get_view);
	ClassDB::bind_method(D_METHOD("is_valid"), &HtmlElement::is_valid);
	ClassDB::bind_method(D_METHOD("is_same", "other"), &HtmlElement::is_same);
	ClassDB::bind_method(D_METHOD("get_tag_name"), &HtmlElement::get_tag_name);
	ClassDB::bind_method(D_METHOD("get_id"), &HtmlElement::get_id);

	ClassDB::bind_method(D_METHOD("get_attribute", "name"), &HtmlElement::get_attribute);
	ClassDB::bind_method(D_METHOD("set_attribute", "name", "value"), &HtmlElement::set_attribute);
	ClassDB::bind_method(D_METHOD("remove_attribute", "name"), &HtmlElement::remove_attribute);
	ClassDB::bind_method(D_METHOD("has_attribute", "name"), &HtmlElement::has_attribute);

	ClassDB::bind_method(D_METHOD("add_class", "class_name"), &HtmlElement::add_class);
	ClassDB::bind_method(D_METHOD("remove_class", "class_name"), &HtmlElement::remove_class);
	ClassDB::bind_method(D_METHOD("toggle_class", "class_name", "force"), &HtmlElement::toggle_class, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_class", "class_name"), &HtmlElement::has_class);

	ClassDB::bind_method(D_METHOD("set_text_content", "text"), &HtmlElement::set_text_content);
	ClassDB::bind_method(D_METHOD("get_text_content"), &HtmlElement::get_text_content);
	ClassDB::bind_method(D_METHOD("set_inner_html", "html"), &HtmlElement::set_inner_html);
	ClassDB::bind_method(D_METHOD("get_inner_html"), &HtmlElement::get_inner_html);
	ClassDB::bind_method(D_METHOD("insert_adjacent_html", "position", "html"), &HtmlElement::insert_adjacent_html);
	ClassDB::bind_method(D_METHOD("get_outer_html"), &HtmlElement::get_outer_html);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text_content"), "set_text_content", "get_text_content");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "inner_html"), "set_inner_html", "get_inner_html");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "outer_html", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_outer_html");

	ClassDB::bind_method(D_METHOD("check_validity"), &HtmlElement::check_validity);
	ClassDB::bind_method(D_METHOD("report_validity"), &HtmlElement::report_validity);
	ClassDB::bind_method(D_METHOD("will_validate"), &HtmlElement::will_validate);
	ClassDB::bind_method(D_METHOD("get_validation_message"), &HtmlElement::get_validation_message);
	ClassDB::bind_method(D_METHOD("set_custom_validity", "message"), &HtmlElement::set_custom_validity);
	ClassDB::bind_method(D_METHOD("get_validity"), &HtmlElement::get_validity);
	ClassDB::bind_method(D_METHOD("request_submit"), &HtmlElement::request_submit);
	ClassDB::bind_method(D_METHOD("reset_form"), &HtmlElement::reset_form);
	ClassDB::bind_method(D_METHOD("set_value", "value"), &HtmlElement::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &HtmlElement::get_value);
	ClassDB::bind_method(D_METHOD("get_files"), &HtmlElement::get_files);
	ClassDB::bind_method(D_METHOD("set_files", "paths", "emit_events"), &HtmlElement::set_files, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("set_checked", "checked"), &HtmlElement::set_checked);
	ClassDB::bind_method(D_METHOD("is_checked"), &HtmlElement::is_checked);
	ClassDB::bind_method(D_METHOD("set_selection_range", "start", "end"), &HtmlElement::set_selection_range);
	ClassDB::bind_method(D_METHOD("get_selection_range"), &HtmlElement::get_selection_range);
	ClassDB::bind_method(D_METHOD("get_selected_text"), &HtmlElement::get_selected_text);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "checked"), "set_checked", "is_checked");

	ClassDB::bind_method(D_METHOD("set_style", "property", "value"), &HtmlElement::set_style);
	ClassDB::bind_method(D_METHOD("set_shader_parameter", "name", "value"), &HtmlElement::set_shader_parameter);
	ClassDB::bind_method(D_METHOD("on_draw", "callback"), &HtmlElement::on_draw);
	ClassDB::bind_method(D_METHOD("queue_redraw"), &HtmlElement::queue_draw);
	ClassDB::bind_method(D_METHOD("get_shader_parameter", "name"), &HtmlElement::get_shader_parameter);
	ClassDB::bind_method(D_METHOD("get_style", "property"), &HtmlElement::get_style);
	ClassDB::bind_method(D_METHOD("get_computed_style", "property"), &HtmlElement::get_computed_style);
	_bind_text_fx_methods();

	ClassDB::bind_method(D_METHOD("get_parent"), &HtmlElement::get_parent);
	ClassDB::bind_method(D_METHOD("get_children"), &HtmlElement::get_children);
	ClassDB::bind_method(D_METHOD("get_child_count"), &HtmlElement::get_child_count);
	ClassDB::bind_method(D_METHOD("get_first_child"), &HtmlElement::get_first_child);
	ClassDB::bind_method(D_METHOD("get_last_child"), &HtmlElement::get_last_child);
	ClassDB::bind_method(D_METHOD("get_next_sibling"), &HtmlElement::get_next_sibling);
	ClassDB::bind_method(D_METHOD("get_previous_sibling"), &HtmlElement::get_previous_sibling);
	ClassDB::bind_method(D_METHOD("append_child", "child"), &HtmlElement::append_child);
	ClassDB::bind_method(D_METHOD("insert_before", "child", "reference"), &HtmlElement::insert_before);
	ClassDB::bind_method(D_METHOD("remove"), &HtmlElement::remove);

	ClassDB::bind_method(D_METHOD("query_selector", "selectors"), &HtmlElement::query_selector);
	ClassDB::bind_method(D_METHOD("query_selector_all", "selectors"), &HtmlElement::query_selector_all);
	ClassDB::bind_method(D_METHOD("matches", "selector"), &HtmlElement::matches);
	ClassDB::bind_method(D_METHOD("closest", "selector"), &HtmlElement::closest);
	ClassDB::bind_method(D_METHOD("get_component"), &HtmlElement::get_component);
	ClassDB::bind_method(D_METHOD("set_model", "model"), &HtmlElement::set_model);
	ClassDB::bind_method(D_METHOD("get_model"), &HtmlElement::get_model);
	ClassDB::bind_method(D_METHOD("notify_changed", "path"), &HtmlElement::notify_changed, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("notify_bound_changed", "attribute"), &HtmlElement::notify_bound_changed, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("notify_list_changed", "path"), &HtmlElement::notify_list_changed);
	ClassDB::bind_method(D_METHOD("get_binding_variable", "name"), &HtmlElement::get_binding_variable);
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "model", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_model", "get_model");

	ClassDB::bind_method(D_METHOD("add_event_listener", "type", "callback", "capture"), &HtmlElement::add_event_listener, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("remove_event_listener", "type", "callback", "capture"), &HtmlElement::remove_event_listener, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("dispatch_event", "event"), &HtmlElement::dispatch_event);

	ClassDB::bind_method(D_METHOD("get_bounding_rect"), &HtmlElement::get_bounding_rect);
	ClassDB::bind_method(D_METHOD("get_transformed_bounding_rect"), &HtmlElement::get_transformed_bounding_rect);
	ClassDB::bind_method(D_METHOD("focus"), &HtmlElement::focus);
	ClassDB::bind_method(D_METHOD("blur"), &HtmlElement::blur);
	ClassDB::bind_method(D_METHOD("click"), &HtmlElement::click);
	ClassDB::bind_method(D_METHOD("set_canvas_texture", "texture"), &HtmlElement::set_canvas_texture);
	ClassDB::bind_method(D_METHOD("get_canvas_texture"), &HtmlElement::get_canvas_texture);
	ClassDB::bind_method(D_METHOD("set_canvas_viewport", "viewport", "resize_to_box", "max_size"), &HtmlElement::set_canvas_viewport, DEFVAL(false), DEFVAL(Vector2i()));
	ClassDB::bind_method(D_METHOD("get_canvas_image"), &HtmlElement::get_canvas_image);
	ClassDB::bind_method(D_METHOD("update_canvas"), &HtmlElement::update_canvas);
	ClassDB::bind_method(D_METHOD("play"), &HtmlElement::play);
	ClassDB::bind_method(D_METHOD("pause"), &HtmlElement::pause);
	ClassDB::bind_method(D_METHOD("set_fullscreen", "fullscreen"), &HtmlElement::set_fullscreen);
	ClassDB::bind_method(D_METHOD("is_fullscreen"), &HtmlElement::is_fullscreen);
	ClassDB::bind_method(D_METHOD("is_paused"), &HtmlElement::is_paused);
	ClassDB::bind_method(D_METHOD("has_ended"), &HtmlElement::has_ended);
	ClassDB::bind_method(D_METHOD("get_current_time"), &HtmlElement::get_current_time_msec);
	ClassDB::bind_method(D_METHOD("set_current_time", "msec"), &HtmlElement::set_current_time_msec);
	ClassDB::bind_method(D_METHOD("get_duration"), &HtmlElement::get_duration_msec);
	ClassDB::bind_method(D_METHOD("set_preserves_pitch", "preserves"), &HtmlElement::set_preserves_pitch);
	ClassDB::bind_method(D_METHOD("is_preserves_pitch"), &HtmlElement::get_preserves_pitch);
	ClassDB::bind_method(D_METHOD("set_muted", "muted"), &HtmlElement::set_muted);
	ClassDB::bind_method(D_METHOD("is_muted"), &HtmlElement::is_muted);
	ClassDB::bind_method(D_METHOD("set_volume", "volume"), &HtmlElement::set_volume);
	ClassDB::bind_method(D_METHOD("get_volume"), &HtmlElement::get_volume);
	ClassDB::bind_method(D_METHOD("get_video_player"), &HtmlElement::get_video_player);
	ClassDB::bind_method(D_METHOD("get_frame"), &HtmlElement::get_current_frame);
	ClassDB::bind_method(D_METHOD("set_frame", "frame"), &HtmlElement::set_current_frame);
	ClassDB::bind_method(D_METHOD("get_frame_count"), &HtmlElement::get_frame_count);
	ClassDB::bind_method(D_METHOD("get_frame_rate"), &HtmlElement::get_frame_rate);
	ClassDB::bind_method(D_METHOD("get_progress"), &HtmlElement::get_progress);
	ClassDB::bind_method(D_METHOD("set_progress", "progress"), &HtmlElement::set_progress);
	ClassDB::bind_method(D_METHOD("get_current_src"), &HtmlElement::get_current_src);
	ClassDB::bind_method(D_METHOD("can_play_type", "type"), &HtmlElement::can_play_type);
	ClassDB::bind_method(D_METHOD("get_playback_rate"), &HtmlElement::get_playback_rate);
	ClassDB::bind_method(D_METHOD("set_playback_rate", "rate"), &HtmlElement::set_playback_rate);
	ClassDB::bind_method(D_METHOD("set_segment", "begin", "end"), &HtmlElement::set_segment);
	ClassDB::bind_method(D_METHOD("set_marker", "name"), &HtmlElement::set_marker);
	ClassDB::bind_method(D_METHOD("get_markers"), &HtmlElement::get_markers);
	ClassDB::bind_method(D_METHOD("get_state_machine_ids"), &HtmlElement::get_state_machine_ids);
	ClassDB::bind_method(D_METHOD("load_state_machine", "id"), &HtmlElement::state_machine_load);
	ClassDB::bind_method(D_METHOD("load_state_machine_data", "json"), &HtmlElement::state_machine_load_data);
	ClassDB::bind_method(D_METHOD("start_state_machine"), &HtmlElement::state_machine_start);
	ClassDB::bind_method(D_METHOD("stop_state_machine"), &HtmlElement::state_machine_stop);
	ClassDB::bind_method(D_METHOD("get_state_machine_state"), &HtmlElement::get_state_machine_state);
	ClassDB::bind_method(D_METHOD("get_state_machine_status"), &HtmlElement::get_state_machine_status);
	ClassDB::bind_method(D_METHOD("get_state_machine_inputs"), &HtmlElement::get_state_machine_inputs);
	ClassDB::bind_method(D_METHOD("set_state_machine_input", "name", "value"), &HtmlElement::state_machine_set_input);
	ClassDB::bind_method(D_METHOD("get_state_machine_input", "name"), &HtmlElement::state_machine_get_input);
	ClassDB::bind_method(D_METHOD("fire_state_machine_event", "name"), &HtmlElement::state_machine_fire);
	ClassDB::bind_method(D_METHOD("reset_state_machine_input", "name"), &HtmlElement::state_machine_reset_input);
	ClassDB::bind_method(D_METHOD("override_state_machine_state", "state", "tick"), &HtmlElement::state_machine_override_state, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("post_pointer_event", "kind", "position"), &HtmlElement::state_machine_post_pointer);
	ClassDB::bind_method(D_METHOD("set_state_machine_open_url_policy", "whitelist", "require_user_interaction"), &HtmlElement::state_machine_set_open_url_policy, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("get_frame_view"), &HtmlElement::get_frame_view);
	ClassDB::bind_method(D_METHOD("scroll_into_view"), &HtmlElement::scroll_into_view);
	ClassDB::bind_method(D_METHOD("scroll_to", "position", "behavior"), &HtmlElement::scroll_to_as<HtmlView::ScrollBehavior>, DEFVAL(HtmlView::SCROLL_BEHAVIOR_AUTO));
	ClassDB::bind_method(D_METHOD("scroll_by", "delta", "behavior"), &HtmlElement::scroll_by_as<HtmlView::ScrollBehavior>, DEFVAL(HtmlView::SCROLL_BEHAVIOR_AUTO));
	ClassDB::bind_method(D_METHOD("scroll_to_index", "index", "align"), &HtmlElement::scroll_to_index, DEFVAL("start"));
	ClassDB::bind_method(D_METHOD("get_virtual_range"), &HtmlElement::get_virtual_range);
	ClassDB::bind_method(D_METHOD("get_virtual_row", "index"), &HtmlElement::get_virtual_row);
	ClassDB::bind_method(D_METHOD("get_scroll_offset"), &HtmlElement::get_scroll_position);
	ClassDB::bind_method(D_METHOD("set_scroll_offset", "offset"), &HtmlElement::set_scroll_offset);
	ClassDB::bind_method(D_METHOD("get_scroll_size"), &HtmlElement::get_scroll_size);
	ClassDB::bind_method(D_METHOD("get_client_size"), &HtmlElement::get_client_size);
	ClassDB::bind_method(D_METHOD("set_pointer_capture", "pointer_id"), &HtmlElement::set_pointer_capture);
	ClassDB::bind_method(D_METHOD("release_pointer_capture", "pointer_id"), &HtmlElement::release_pointer_capture);
	ClassDB::bind_method(D_METHOD("has_pointer_capture", "pointer_id"), &HtmlElement::has_pointer_capture);
	ClassDB::bind_method(D_METHOD("show"), &HtmlElement::show);
	ClassDB::bind_method(D_METHOD("show_modal"), &HtmlElement::show_modal);
	ClassDB::bind_method(D_METHOD("play_ui_sound_for", "event"), &HtmlElement::play_sound);
	ClassDB::bind_method(D_METHOD("close", "return_value"), &HtmlElement::close, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("is_open"), &HtmlElement::is_open);
	ClassDB::bind_method(D_METHOD("is_modal"), &HtmlElement::is_modal);
	ClassDB::bind_method(D_METHOD("set_return_value", "value"), &HtmlElement::set_return_value);
	ClassDB::bind_method(D_METHOD("get_return_value"), &HtmlElement::get_return_value);
	ClassDB::bind_method(D_METHOD("is_inert"), &HtmlElement::is_inert);
	ClassDB::bind_method(D_METHOD("show_popover", "source"), &HtmlElement::show_popover, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("hide_popover"), &HtmlElement::hide_popover);
	ClassDB::bind_method(D_METHOD("toggle_popover", "force", "source"), &HtmlElement::toggle_popover, DEFVAL(Variant()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("is_popover_open"), &HtmlElement::is_popover_open);
	ClassDB::bind_method(D_METHOD("set_popover", "type"), &HtmlElement::set_popover);
	ClassDB::bind_method(D_METHOD("get_popover"), &HtmlElement::get_popover);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "popover"), "set_popover", "get_popover");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "return_value"), "set_return_value", "get_return_value");

	// The media and page state as properties, as `value` and `checked` are (tween_property() works on them).
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "current_time", PROPERTY_HINT_NONE, "suffix:ms", PROPERTY_USAGE_NONE), "set_current_time", "get_current_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_volume", "get_volume");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "muted", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_muted", "is_muted");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "playback_rate", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_playback_rate", "get_playback_rate");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "preserves_pitch", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_preserves_pitch", "is_preserves_pitch");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "frame", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_frame", "get_frame");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "progress", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_progress", "get_progress");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "fullscreen", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_fullscreen", "is_fullscreen");

	// Deprecated names (html_deprecation.h).
	ClassDB::bind_method(D_METHOD("state_machine_load", "id"), &HtmlElement::_deprecated_state_machine_load);
	ClassDB::bind_method(D_METHOD("state_machine_load_data", "json"), &HtmlElement::_deprecated_state_machine_load_data);
	ClassDB::bind_method(D_METHOD("state_machine_start"), &HtmlElement::_deprecated_state_machine_start);
	ClassDB::bind_method(D_METHOD("state_machine_stop"), &HtmlElement::_deprecated_state_machine_stop);
	ClassDB::bind_method(D_METHOD("state_machine_set_input", "name", "value"), &HtmlElement::_deprecated_state_machine_set_input);
	ClassDB::bind_method(D_METHOD("state_machine_get_input", "name"), &HtmlElement::_deprecated_state_machine_get_input);
	ClassDB::bind_method(D_METHOD("state_machine_fire", "name"), &HtmlElement::_deprecated_state_machine_fire);
	ClassDB::bind_method(D_METHOD("state_machine_reset_input", "name"), &HtmlElement::_deprecated_state_machine_reset_input);
	ClassDB::bind_method(D_METHOD("state_machine_override_state", "state", "tick"), &HtmlElement::_deprecated_state_machine_override_state, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("state_machine_post_pointer", "kind", "position"), &HtmlElement::_deprecated_state_machine_post_pointer);
	ClassDB::bind_method(D_METHOD("state_machine_set_open_url_policy", "whitelist", "require_user_interaction"), &HtmlElement::_deprecated_state_machine_set_open_url_policy, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("queue_draw"), &HtmlElement::_deprecated_queue_draw);
	ClassDB::bind_method(D_METHOD("play_sound", "event"), &HtmlElement::_deprecated_play_sound);
	ClassDB::bind_method(D_METHOD("get_scroll_position"), &HtmlElement::_deprecated_get_scroll_position);
	ClassDB::bind_method(D_METHOD("get_current_frame"), &HtmlElement::_deprecated_get_current_frame);
	ClassDB::bind_method(D_METHOD("set_current_frame", "frame"), &HtmlElement::_deprecated_set_current_frame);
	ClassDB::bind_method(D_METHOD("get_preserves_pitch"), &HtmlElement::_deprecated_get_preserves_pitch);

	ClassDB::bind_method(D_METHOD("get_computed_styles"), &HtmlElement::get_computed_styles);
	ClassDB::bind_method(D_METHOD("get_part_computed_style", "part", "property"), &HtmlElement::get_part_computed_style);
	ClassDB::bind_method(D_METHOD("get_matched_declarations"), &HtmlElement::get_matched_declarations);
	ClassDB::bind_method(D_METHOD("get_inherited_declarations"), &HtmlElement::get_inherited_declarations);
	ClassDB::bind_method(D_METHOD("get_default_computed_properties"), &HtmlElement::get_default_computed_properties);
}
