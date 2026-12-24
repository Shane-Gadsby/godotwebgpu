/**************************************************************************/
/*  html_view_pool.cpp                                                    */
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

#include "html_view.h"

#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"

using namespace HtmlUI;

// Views kept for a page that a game makes again and again while it plays (damage numbers, name tags, ghosts, pickups): a view that is
// driven by its model alone is taken back after its use and given out again as if it were new, with the page, its styles and its layout
// kept (task 625; webgpu_notes/pending/625.md). The rule is equality: after from_pool() the view equals a view made new for the same page
// and given the same model, in everything a game or a test can see. What it takes to be sure of that is in three places:
//   - get_pool_refusal() (below): a view that is not idle is not taken (it was given input, a script changed the page, it holds a
//     script's listener, it is scrolled, focused, showing a dialog ...). Every rule is one test.
//   - the reset steps (html_view_pool_members.inc, POOL_STEP): what a model-driven session changes and the reset puts back. Every step is
//     one test that fails with the step left out (HtmlView::pool_skip_for_test).
//   - the member list (html_view_pool_members.inc, POOL_MEMBER): every data member of HtmlView says which of those covers it, and a test
//     reads html_view.h and fails for a member that is not listed, so a field added later is not left out by accident.

struct HtmlView::PoolState {
	String key; // the page's path
	uint64_t source_hash = 0; // of the document's text when the view was made
	String reason; // why the page cannot be pooled (a form control, a video ...); empty when it can
	HtmlUI::HtmlConsole console; // what the load left in the console
};

enum PoolStep : uint32_t {
#define POOL_RULE(m_name, m_what)
#define POOL_STEP(m_name, m_what) POOL_STEP_##m_name,
#define POOL_MEMBER(m_name, m_class, m_note)
#include "html_view_pool_members.inc"
#undef POOL_RULE
#undef POOL_STEP
#undef POOL_MEMBER
	POOL_STEP_COUNT
};

enum PoolRule : uint32_t {
#define POOL_RULE(m_name, m_what) POOL_RULE_##m_name,
#define POOL_STEP(m_name, m_what)
#define POOL_MEMBER(m_name, m_class, m_note)
#include "html_view_pool_members.inc"
#undef POOL_RULE
#undef POOL_STEP
#undef POOL_MEMBER
	POOL_RULE_COUNT
};

static _FORCE_INLINE_ bool step_on(PoolStep p_step) {
	return (HtmlView::pool_skip_for_test & (1u << p_step)) == 0;
}

static _FORCE_INLINE_ bool rule_on(PoolRule p_rule) {
	return (HtmlView::pool_skip_rules_for_test & (uint64_t(1) << p_rule)) == 0;
}

HashMap<String, LocalVector<ObjectID>> &HtmlView::_pool_table() {
	static HashMap<String, LocalVector<ObjectID>> table;
	return table;
}

void HtmlView::_pool_free_state() {
	if (pool) {
		memdelete(pool);
		pool = nullptr;
	}
}

Vector<String> HtmlView::get_pool_steps_for_test() {
	Vector<String> steps;
#define POOL_RULE(m_name, m_what)
#define POOL_STEP(m_name, m_what) steps.push_back(#m_name);
#define POOL_MEMBER(m_name, m_class, m_note)
#include "html_view_pool_members.inc"
#undef POOL_RULE
#undef POOL_STEP
#undef POOL_MEMBER
	return steps;
}

uint32_t HtmlView::get_pool_step_bit_for_test(const String &p_step) {
	const Vector<String> steps = get_pool_steps_for_test();
	const int at = steps.find(p_step);
	ERR_FAIL_COND_V_MSG(at < 0, 0, vformat("No pool reset step is called '%s'.", p_step));
	return 1u << at;
}

Vector<String> HtmlView::get_pool_rules_for_test() {
	Vector<String> rules;
#define POOL_RULE(m_name, m_what) rules.push_back(#m_name);
#define POOL_STEP(m_name, m_what)
#define POOL_MEMBER(m_name, m_class, m_note)
#include "html_view_pool_members.inc"
#undef POOL_RULE
#undef POOL_STEP
#undef POOL_MEMBER
	return rules;
}

uint64_t HtmlView::get_pool_rule_bit_for_test(const String &p_rule) {
	const Vector<String> rules = get_pool_rules_for_test();
	const int at = rules.find(p_rule);
	ERR_FAIL_COND_V_MSG(at < 0, 0, vformat("No pool refusal rule is called '%s'.", p_rule));
	return uint64_t(1) << at;
}

Vector<String> HtmlView::get_pool_members_for_test() {
	Vector<String> members;
#define POOL_RULE(m_name, m_what)
#define POOL_STEP(m_name, m_what)
#define POOL_MEMBER(m_name, m_class, m_note) members.push_back(String(#m_name) + "|" + #m_class + "|" + m_note);
#include "html_view_pool_members.inc"
#undef POOL_RULE
#undef POOL_STEP
#undef POOL_MEMBER
	return members;
}

// Pages the pool does not take: what a form control, a medium or a component keeps is not something a reset can show to be put back.
static String page_refusal(HtmlView &p_view) {
	static const char *tags[] = { "input", "textarea", "select", "video", "audio", "canvas", "iframe", "lottie", "object", "embed", "godot-slot", "godot-input", nullptr };
	const Dom &dom = p_view.get_dom();
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		for (int i = 0; tags[i]; i++) {
			if (dom.get(n).tag == StringName(tags[i])) {
				return vformat("the page has a <%s>, whose state the pool does not take back", tags[i]);
			}
		}
	}
	if (p_view.get_components().has_instances()) {
		return "the page has components, which keep a script's state";
	}
	return String();
}

HtmlView *HtmlView::from_pool(const String &p_path) {
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), memnew(HtmlView), "HtmlView.from_pool(): no page was named.");
	Ref<HtmlDocument> doc = ResourceLoader::load(p_path);
	if (doc.is_null()) {
		ERR_PRINT(vformat("HtmlView.from_pool(): '%s' could not be loaded as a page.", p_path));
		return memnew(HtmlView);
	}
	const uint64_t hash = doc->get_source().hash64();
	if (LocalVector<ObjectID> *idle = _pool_table().getptr(p_path)) {
		while (!idle->is_empty()) {
			const ObjectID id = (*idle)[idle->size() - 1];
			idle->resize(idle->size() - 1);
			HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(id));
			if (!view) {
				continue;
			}
			if (!view->pool || view->pool_dirty != 0 || view->document != doc || view->pool->source_hash != hash) {
				memdelete(view); // (the page was loaded again while it waited, or it is not the page now)
				continue;
			}
			return view;
		}
	}
	HtmlView *view = memnew(HtmlView);
	view->set_document(doc);
	view->pool = memnew(PoolState);
	view->pool->key = p_path;
	view->pool->source_hash = hash;
	view->pool->reason = view->bindings.pool_begin(*view);
	if (view->pool->reason.is_empty()) {
		view->pool->reason = page_refusal(*view);
	}
	view->pool->console = view->console;
	view->pool_dirty = 0;
	return view;
}

int HtmlView::get_pool_idle_count(const String &p_path) {
	const LocalVector<ObjectID> *idle = _pool_table().getptr(p_path);
	return idle ? (int)idle->size() : 0;
}

void HtmlView::clear_pool() {
	HashMap<String, LocalVector<ObjectID>> &table = _pool_table();
	for (KeyValue<String, LocalVector<ObjectID>> &kv : table) {
		for (const ObjectID id : kv.value) {
			if (HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(id))) {
				memdelete(view);
			}
		}
	}
	table.clear();
}

// ---------------------------------------------------------------------------------------------------------------------
// Refusals: a view that is not idle stays as it is

String HtmlView::_pool_refusal() const {
	if (rule_on(POOL_RULE_NOT_POOLED) && !pool) {
		return "the view was not made by HtmlView.from_pool()";
	}
	if (!pool) {
		return "the view was not made by HtmlView.from_pool()"; // (nothing below can say anything about a view with no pool state)
	}
	if (rule_on(POOL_RULE_PAGE) && !pool->reason.is_empty()) {
		return pool->reason;
	}
	if (rule_on(POOL_RULE_UPDATING) && (updating || bindings.is_flushing())) {
		return "the view is in the middle of an update";
	}
	if (rule_on(POOL_RULE_INPUT) && (pool_dirty & POOL_INPUT)) {
		return "the view was given input (a pointer, a key or a touch)";
	}
	if (rule_on(POOL_RULE_DOM_EDIT) && (pool_dirty & POOL_DOM_EDIT)) {
		return "the page was changed by a script, a component or a reload, not by its bindings";
	}
	if (rule_on(POOL_RULE_LISTENER) && !listeners.is_empty()) {
		return "a script added an event listener";
	}
	if (rule_on(POOL_RULE_SHEETS) && (!stylesheets.is_empty() || !string_sheets.is_empty() || !script_shader_params.is_empty() || !element_draws.is_empty())) {
		return "a script added a style sheet, a shader parameter or a draw callback";
	}
	if (rule_on(POOL_RULE_HANDLE) && !handles.is_empty()) {
		return "a script holds an element of the page";
	}
	if (rule_on(POOL_RULE_FOCUS) && (_alive(focused) || _alive(remembered_focus) || _alive(hovered) || _alive(active_chain) || _alive(pressed_target[0]) || _alive(pressed_target[1]) || _alive(pressed_target[2]))) {
		return "an element has focus, is under the pointer or is pressed";
	}
	if (rule_on(POOL_RULE_SCROLL)) {
		bool scrolled = document_scroll != Vector2();
		for (const KeyValue<NodeId, Vector2> &kv : scroll_positions) {
			scrolled = scrolled || kv.value != Vector2();
		}
		if (scrolled) {
			return "the page or an element of it is scrolled";
		}
	}
	if (rule_on(POOL_RULE_DIALOG) && (!modals.is_empty() || !popovers.is_empty() || !pending_toggles.is_empty() || !inert_roots.is_empty() || view_inert || !dialog_previous_focus.is_empty())) {
		return "a dialog, a popover or an inert region is open";
	}
	if (rule_on(POOL_RULE_FIND) && find.active) {
		return "find in page is open";
	}
	if (rule_on(POOL_RULE_TRANSITION) && (view_transitions.is_active() || view_transitions.is_navigating())) {
		return "a view transition is running";
	}
	if (rule_on(POOL_RULE_BUDGET) && update_suspended) {
		return "an update ran over its time budget";
	}
	if (rule_on(POOL_RULE_SCRIPT_ANIMATION) && style_engine.has_script_animations()) {
		return "a script animated an element";
	}
	if (rare.is_made()) {
		const Rare &r = *rare;
		if (rule_on(POOL_RULE_SCRIPT_STATE) && (!r.animation_handles.is_empty() || !r.env_overrides.is_empty() || !r.dialog_return_values.is_empty() || !r.group_memory.is_empty() || !r.sheet_overrides.is_empty())) {
			return "a script set a value the page keeps (an env() variable, a dialog result, an edited sheet)";
		}
		if (rule_on(POOL_RULE_DRAG) && (r.drag_drop.is_active() || r.drag_drop.is_pending() || r.drag_drop.has_ghost() || r.touch_selection.is_active() || r.touch.active || r.touch.inertia)) {
			return "a drag, a touch or a text selection is going on";
		}
	}
	if (rule_on(POOL_RULE_NODE_MODEL)) {
		const String why = bindings.pool_refusal();
		if (!why.is_empty()) {
			return why;
		}
	}
	if (rule_on(POOL_RULE_CHILDREN) && get_child_count(false) > 0) {
		return "the view has child nodes";
	}
	if (rule_on(POOL_RULE_SCRIPT) && (get_script_instance() || !get_script().is_null())) {
		return "a script is attached to the view";
	}
	if (rule_on(POOL_RULE_SIGNAL)) {
		// What something else connected to the view's signals would still be connected to for the next user.
		List<MethodInfo> signal_list;
		get_signal_list(&signal_list);
		for (const MethodInfo &s : signal_list) {
			List<Connection> conns;
			get_signal_connection_list(s.name, &conns);
			for (const Connection &c : conns) {
				if (c.callable.get_object() != this) {
					return vformat("something is connected to the view's signal '%s'", s.name);
				}
			}
		}
	}
	if (rule_on(POOL_RULE_GROUP)) {
		List<GroupInfo> groups;
		get_groups(&groups);
		for (const GroupInfo &g : groups) {
			if (!String(g.name).begins_with("_")) {
				return "the view is in a group";
			}
		}
	}
	if (rule_on(POOL_RULE_META)) {
		List<StringName> meta;
		get_meta_list(&meta);
		if (!meta.is_empty()) {
			return "the view has metadata";
		}
	}
	return String();
}

bool HtmlView::release_to_pool(int p_max_idle) {
	const String why = _pool_refusal();
	if (!why.is_empty()) {
		return false;
	}
	LocalVector<ObjectID> &idle = _pool_table()[pool->key];
	// (views freed meanwhile do not count)
	for (int i = (int)idle.size() - 1; i >= 0; i--) {
		if (!ObjectDB::get_instance(idle[i])) {
			idle.remove_at(i);
		}
	}
	if ((int)idle.size() >= p_max_idle) {
		return false;
	}
	// The reset is made in the tree, and the view leaves it after: a Control keeps the minimum size it last answered until
	// update_minimum_size() is called, and that call does nothing outside a tree (the next use would be sized by the last one's content).
	const bool reset_ok = _pool_reset();
	if (Node *parent = get_parent()) {
		parent->remove_child(this);
	}
	if (!reset_ok) {
		ERR_PRINT(vformat("HtmlView.release_to_pool(): '%s' could not be put back as it was loaded, so the view is freed.", pool->key));
		queue_free();
		return true;
	}
	idle.push_back(get_instance_id());
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The reset

static const char *const POOL_SKIPPED_PROPERTIES[] = {
	"name", "owner", "scene_file_path", "unique_name_in_owner", "editor_description", "multiplayer", "script", "document", "stylesheets", nullptr
};

// Every property of the view and of what it is made of goes back to what a new HtmlView has, except the page itself.
static void reset_properties(HtmlView &p_view) {
	static const char *const classes[] = { "HtmlView", "Control", "CanvasItem", "Node", nullptr };
	HashSet<StringName> done;
	for (int c = 0; classes[c]; c++) {
		List<PropertyInfo> props;
		ClassDB::get_property_list(StringName(classes[c]), &props, true);
		for (const PropertyInfo &pi : props) {
			if ((pi.usage & (PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP)) || !(pi.usage & (PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_SCRIPT_VARIABLE)) || done.has(pi.name)) {
				continue;
			}
			done.insert(pi.name);
			bool skip = pi.name.begins_with("metadata/") || pi.name.begins_with("css/");
			for (int i = 0; POOL_SKIPPED_PROPERTIES[i] && !skip; i++) {
				skip = pi.name == POOL_SKIPPED_PROPERTIES[i];
			}
			if (skip) {
				continue;
			}
			bool valid = false;
			const Variant current = p_view.get(pi.name, &valid);
			if (!valid) {
				continue;
			}
			const Variant fallback = ClassDB::class_get_default_property_value(SNAME("HtmlView"), pi.name, &valid);
			if (!valid) {
				continue;
			}
			if (!current.hash_compare(fallback)) {
				p_view.set(pi.name, fallback);
			}
		}
	}
}

bool HtmlView::_pool_reset() {
	bool ok = true;
	if (step_on(POOL_STEP_BINDINGS)) {
		ok = bindings.pool_reset(*this) && ok;
	}
	if (step_on(POOL_STEP_MOTION)) {
		style_engine.reset_motion(dom, style_result, 0.0);
		anim_time = 0.0;
		animation_time_scale = 1.0;
		animating = false;
		anim_dirty = false;
		timelines_dirty = false;
	}
	if (step_on(POOL_STEP_TEXT_FX) && rare.is_made()) {
		rare->text_fx.clear();
		paint_soft = true;
	}
	if (step_on(POOL_STEP_INTERACTION)) {
		_clear_interaction_state();
		last_mouse_pos = Vector2();
		pointer_inside = false;
		keyboard_modality = false;
		last_press_double = false;
		focus_value = String();
		actions_down.clear();
		tooltips.clear();
		hit_memo.filled = false;
		scroll_anchors.clear(); // the scroll anchors a layout chose (task 638): a new view has none
		if (clip_released_for_layer) { // the view's clip is back on (task 632); the next update finds the open popups again and releases it if one is still there
			set_clip_contents(true);
			clip_released_for_layer = false;
		}
	}
	if (step_on(POOL_STEP_SOUND)) {
		for (const ObjectID id : ui_sound.players) {
			if (Node *player = Object::cast_to<Node>(ObjectDB::get_instance(id))) {
				if (player->get_parent()) {
					player->get_parent()->remove_child(player);
				}
				memdelete(player);
			}
		}
		ui_sound = UiSoundState();
	}
	if (step_on(POOL_STEP_CONSOLE)) {
		console = pool->console;
		script_style_rejections.clear(); // set_style() refusals listed by get_css_warnings() (task 650): a new view has none
	}
	if (step_on(POOL_STEP_HANDLERS)) {
		on_handlers.clear();
		if (rare.is_made()) {
			rare->reported_handlers.clear();
		}
		schedule_handler_check();
	}
	if (step_on(POOL_STEP_PROPERTIES)) {
		reset_properties(*this);
		// (set by a setter that is not a property)
		manual_clock = false;
		raster_scale_override = 0.0f;
		vk_height_override = -1;
	}
	// (after the properties: setting the size asks for the minimum size, and that is the first measurement the next use has to make itself)
	if (step_on(POOL_STEP_FIRST_USE)) {
		entered_tree_once = false;
		first_enter_translation = false;
		autofocus_pending = true;
		update_serial = 0;
		sheet_rebuilds = 0;
		// The first answer of get_minimum_size() is measured at the size the view is given, from an update of the new model, not read from
		// the layout the last use left (a view that was taller then would keep its height).
		min_size_cache = Size2();
		min_size_requested = false;
		measure_size_given = false;
		pool_measure_due = true;
		update_minimum_size();
	}
	pool_dirty = 0;
	queue_update();
	return ok;
}

void HtmlView::_bind_pool_methods() {
	ClassDB::bind_static_method("HtmlView", D_METHOD("from_pool", "path"), &HtmlView::from_pool);
	ClassDB::bind_method(D_METHOD("release_to_pool", "max_idle"), &HtmlView::release_to_pool, DEFVAL(16));
	ClassDB::bind_method(D_METHOD("get_pool_refusal"), &HtmlView::get_pool_refusal);
	ClassDB::bind_static_method("HtmlView", D_METHOD("get_pool_idle_count", "path"), &HtmlView::get_pool_idle_count);
	ClassDB::bind_static_method("HtmlView", D_METHOD("clear_pool"), &HtmlView::clear_pool);
}
