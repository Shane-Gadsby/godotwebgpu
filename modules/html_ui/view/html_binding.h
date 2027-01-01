/**************************************************************************/
/*  html_binding.h                                                        */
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

#include "../dom/html_dom.h"

#include "core/math/expression.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

class HtmlView;

#include "scene/animation/canvas_item_motion.h"

namespace HtmlUI {

class HtmlBindProxy;

// One step of a path: `.name`, `["name"]` or `[3]`.
struct BindSeg {
	StringName name; // Also set for an index (its decimal text), so paths compare as names.
	bool is_index = false;
	int64_t index = 0;
};

// A model path a binding reads. `*` stands for any list index. A deep dependency reads the whole subtree under the path, a
// shallow one only the value (a list's membership and order, not its elements).
struct BindDep {
	Vector<StringName> path;
	bool deep = true;
	// The row indexes the `*` steps stand for, outermost first (the live `index` of each row's scope): a change to
	// `items[3].name` then wakes the binding of row 3 only. A `*` without an entry here matches any index.
	Vector<int64_t *> wild;
};

// Declarative data binding (modules/html_ui/DESIGN.md, "Data binding"): `bind:*` attributes tie text, attributes, classes,
// inline styles, visibility, lists and form values to a model (an Object, Dictionary or Array) without script poking the DOM.
// All the work is in this file and html_binding.cpp; HtmlView, HtmlElement and ViewComponents only call the hooks listed in
// DESIGN.md.
//
// Every expression is parsed once (Godot's Expression class, or a direct path walk when it is a plain `a.b[3].c`), its
// dependencies are read out of the expression text, and a binding is evaluated only when something it depends on was
// announced (HtmlView.notify_changed(), an observed Object's `changed` signal, a form event, or a for-row whose item changed),
// or every frame in poll mode. Results are compared with the last one and the DOM is written only on a difference. All of
// it runs in flush(), before style, so one frame does one style and layout pass however many bindings changed.
class ModelHistory;

class ViewBindings {
public:
	struct Stats {
		uint64_t evaluations = 0; // Binding expressions run (a poll frame counts every binding).
		uint64_t key_evaluations = 0; // bind:key expressions run.
		uint64_t dom_writes = 0; // Times a result differed from the last one and the DOM was written.
		uint64_t rows_created = 0;
		uint64_t rows_removed = 0;
		uint64_t rows_moved = 0;
		uint64_t rows_recycled = 0; // Rows of a bind:virtual list rebound to another item instead of being destroyed and made again (task 631).
		uint64_t write_backs = 0; // Form values written into the model.
		uint64_t errors = 0; // Evaluations that failed (each warns once per binding).
		uint64_t flushes = 0; // flush() calls that did any work.
		uint64_t handler_compiles = 0; // on:* receivers and arguments compiled (evaluate_at with an event): one per handler until a row or the page changes (task 721).
	};

private:
	struct Row;
	struct Roll {
		uint32_t generation = 0;
		String final_text;
		int begin = 0, end = 0; // the number in final_text
		double from = 0, to = 0;
		double elapsed = 0, duration = 0.5;
		CanvasItemMotion::Easing easing;
	};
	HashMap<NodeId, Roll> rolls; // by text node

	// A row element that slides to its place.
	struct Slide {
		uint32_t generation = 0;
		Vector2 was; // the corner it was seen at, in the page without scrolling
		Vector2 from; // how far from its place it started
		double elapsed = 0, duration = 0;
		CanvasItemMotion::Easing easing;
		uint32_t animation = 0;
		bool placed = false; // false: waiting for the layout that says where it goes
		Vector2 get_offset() const;
	};
	struct Leaving {
		NodeId node = INVALID_NODE;
		uint32_t generation = 0;
		Rect2 was;
		double left = 0;
		bool placed = false;
	};
	HashMap<NodeId, Slide> slides;
	LocalVector<Leaving> leavings;
	bool lists_wait_for_layout = false;
	void _note_places(HtmlView &p_view, const LocalVector<Row *> &p_rows, const String &p_how);
	bool _start_leaving(HtmlView &p_view, Row *p_row, double p_duration);
	void _write_text(HtmlView &p_view, NodeId p_text, const String &p_value, bool p_first);

	enum Kind : uint8_t {
		K_FOR, // phase 0: structure first
		K_IF,
		K_TEXT, // phase 1
		K_ATTR,
		K_CLASS,
		K_CLASS_TOGGLE,
		K_STYLE,
		K_SHOW,
		K_VALUE, // phase 2: after the rows a <select>'s options come from
		K_CHECKED,
		K_HTML, // phase 1: bind:html, sanitised markup
		K_INTERP_TEXT, // `{{ }}` in a text node
		K_INTERP_ATTR, // `{{ }}` in an attribute value
	};

	struct Scope;
	struct ForState;
	struct IfState;
	struct InterpState;
	struct Binding;
	struct Program;
	struct HandlerProgram;

	// A path expression found in an expression text, resolved against the scopes in force where the binding sits.
	struct Chain {
		StringName root;
		Vector<BindSeg> segs;
		Scope *scope = nullptr; // The scope declaring `root` when it is a row variable, else null (a model member).
		bool is_index = false; // The row's index variable rather than its item.
		bool whole = false; // The chain is the entire expression, so it can be walked without Expression.
		bool global = false; // `root` names an autoload or engine singleton, read when the model has no member of that name.
	};

	struct QueueEntry {
		uint32_t id = 0;
		uint32_t serial = 0;
	};

	LocalVector<Binding *> slots;
	LocalVector<uint32_t> free_slots;
	uint32_t next_serial = 1;
	int live_count = 0;

	// A page that is used again (HtmlView.from_pool(), task 625): what each binding found in the page before it first wrote anything, so that
	// pool_reset() can put it back. Made by pool_begin(); a view that is not pooled never has it.
	struct PoolOriginal {
		bool present = false; // an attribute (or the inline property) was there
		String text; // its value, or the text of the element or text node
	};
	LazyBox<HashMap<uint32_t, PoolOriginal>> pool_originals;
	void _pool_restore(HtmlView &p_view, Binding &p_binding, const PoolOriginal &p_original);

	HashMap<NodeId, LocalVector<uint32_t>> by_node;
	HashMap<StringName, HashSet<uint32_t>> by_root; // first segment of a dependency path -> bindings
	// What a page with a list or a repeated expression needs and an empty view does not (made on first use, task 724).
	struct ListCounts {
		uint32_t dep_tests = 0; // Dependencies tested against a notified path (a candidate binding costs one test per dependency until one matches).
		uint32_t candidates = 0; // Bindings a notified path looked at before testing them.
		uint32_t parses = 0; // Expression texts parsed by Godot's Expression (a path read directly is never parsed; a text a list has parsed before is shared).
		uint32_t reconcile_hashes = 0; // Variant keys hashed by a list reconcile (a lookup, an insert into the duplicate check).
	};
	struct ListTables {
		ListCounts counts;
		HashMap<String, Ref<Expression>> expressions; // parsed texts shared by the bindings that have them (_parse_shared)
		HashMap<StringName, LocalVector<uint32_t>> lists_by_root; // first word of the path of a list at the top level -> its bind:for bindings (their rows' bindings are found through them)
	};
	LazyBox<ListTables> list_tables;
	ListCounts &_counts() { return list_tables.make().counts; }
	static constexpr uint32_t MAX_SHARED_EXPRESSIONS = 4096;
	HashSet<uint32_t> wide_bindings; // depend on everything (a call on the model, `self`)
	// An Object a binding reads through, connected by its `changed` and `property_changed` signals. A binding is in `bindings` always, and in
	// one of the other two: `by_member[name]` when it reads only that member of the object and the member announces itself by name (it has a
	// setter, task 654), `any` when it reads the object whole, calls a method on it or reads a member that has no setter (a derived value).
	struct Observed {
		bool connected = false;
		bool names_property = false; // `property_changed` takes the property's name as its first argument
		HashSet<uint32_t> bindings;
		HashSet<uint32_t> any;
		HashMap<StringName, HashSet<uint32_t>> by_member;
	};
	struct ObsRef {
		ObjectID object;
		StringName member; // empty: the binding is in Observed::any
	};
	HashMap<ObjectID, Observed> observed;
	HashMap<NodeId, Variant> node_models;
	HashMap<NodeId, uint32_t> anchors; // a hidden bind:if element's placeholder comment -> its binding
	HashMap<NodeId, Scope *> row_scopes; // a row's top-level node -> the scope of its variables
	LocalVector<QueueEntry> queues[3];
	Array scratch_inputs; // The inputs of the Expression being run (one per run, reused: nothing is allocated for them).
	bool scratch_busy = false; // An Expression run is using it (a getter that evaluates another binding gets an Array of its own).
	// What an on:* handler's receiver and arguments compile to (evaluate_at with an event), kept per row scope and text so a handler
	// that fires many times is parsed once (task 721). A program holds pointers to the row scopes it was compiled against, so every
	// place that deletes a scope drops the whole table first (_drop_handler_programs): a new scope at the same address is then never
	// met by a program of the old one. One in use is not deleted under the run: the table is dropped when the last one is let go.
	HashMap<Scope *, HashMap<String, HandlerProgram *>> handler_programs;
	uint32_t handler_program_count = 0;
	int handler_programs_running = 0;
	bool handler_programs_stale = false; // a scope went while a program was running: the table is not used until it is dropped
	static constexpr uint32_t MAX_HANDLER_PROGRAMS = 256;
	HandlerProgram *_lease_handler_program(Scope *p_scope, const String &p_text, String &r_error, bool &r_failed);
	void _release_handler_program(HandlerProgram *p_entry);
	void _drop_handler_programs();
	void _free_handler_programs();
	bool _globals_current(const Program &p_program) const;
	static constexpr int MAX_FLUSH_ROUNDS = 64; // Rounds of one flush, a round being one pass over the three phases.
	static constexpr int MAX_FLUSH_PASSES = 64; // Passes over one phase in a round: a bind:for inside a bind:for takes one pass per level.

	Variant model;
	bool poll = false;
	bool preview = false;
	Variant sample_model;
	bool sample_loaded = false;
	bool flushing = false;
	ModelHistory *history = nullptr; // the model history (task 664), made when something asks for it; null while nobody looks
	void _record_run(HtmlView &p_view, Binding &p_binding, const Variant &p_before, bool p_had_before, const Variant &p_after, bool p_wrote);
	int own_writes = 0; // step_rolls(), step_lists() and after_layout() are running
	bool settled_warned = false;
	HtmlBindProxy *proxy = nullptr;
	Stats stats;

#ifdef DEBUG_ENABLED
	// The detector of unnotified changes (task 654).
	static constexpr int SAMPLES_PER_FRAME = 8;
	uint32_t sample_cursor = 0;
	bool unnotified_check_on = true;
	void _sample_unnotified(HtmlView &p_view);
#endif

	// ---- Parsing and registration ----
	void _scan_node(HtmlView &p_view, NodeId p_node, Scope *p_scope, NodeId p_root, bool p_has_context, LocalVector<uint32_t> *r_created);
	void _register_attribute(HtmlView &p_view, NodeId p_node, const StringName &p_attr, const String &p_text, Scope *p_scope, NodeId p_root, bool p_has_context, LocalVector<uint32_t> *r_created);
	bool _parse_shared(Ref<Expression> &r_expr, const String &p_text, const Vector<String> &p_names, bool p_with_event);
	bool _compile(Program &r_program, const String &p_text, Scope *p_scope, String &r_error, bool p_with_event = false, bool p_fast = true);
	void _build_deps(const Program &p_program, bool p_shallow_first, Vector<BindDep> &r_deps) const;
	NodeId _resolve_root(HtmlView &p_view, NodeId p_node) const;
	NodeId _wrap_for_element(HtmlView &p_view, NodeId p_node);
	void _register_interpolation(HtmlView &p_view, NodeId p_node, const StringName &p_attr, const String &p_text, int p_source_offset, Scope *p_scope, NodeId p_root, bool p_has_context, LocalVector<uint32_t> *r_created);
	Binding *_alloc_binding(HtmlView &p_view, Kind p_kind, NodeId p_node, const StringName &p_attr, Scope *p_scope, NodeId p_root, bool p_has_context);
	Scope *_scope_at(HtmlView &p_view, NodeId p_node) const;
	String _where(HtmlView &p_view, NodeId p_node, int p_source_offset, const String &p_expect) const;
	// The page's file and the line of the text at p_source_offset (0 when the source does not say), and the console entry about it.
	void _locate(HtmlView &p_view, int p_source_offset, const String &p_expect, String &r_file, int &r_line) const;
	void _console_note(HtmlView &p_view, NodeId p_node, int p_source_offset, const String &p_expect, const String &p_subject, const String &p_message) const;
	void _normalize_template_content(HtmlView &p_view, NodeId p_template);
	void _adopt_template_content(HtmlView &p_view, ForState &p_state);

	// ---- Evaluation ----
	enum Status : uint8_t { ST_OK,
		ST_UNAVAILABLE,
		ST_ERROR };
	Variant _get_model(HtmlView &p_view, NodeId p_root);
	Status _run(HtmlView &p_view, Program &p_program, NodeId p_root, Variant &r_value, String &r_error, bool p_observe, uint32_t p_binding_id, bool p_const_calls = true);
	// The values of p_program's inputs (row variables, `$event`, autoloads); false when an autoload it reads is not there.
	Expression *_legacy_expression(Program &p_program);
	Object *_expression_base(const Program &p_program, const Variant &p_model);
	bool _fill_inputs(HtmlView &p_view, const Program &p_program, NodeId p_root, Array &r_inputs);
	Status _resolve_chain(HtmlView &p_view, const Chain &p_chain, NodeId p_root, Variant &r_value, String &r_error, bool p_observe, uint32_t p_binding_id, bool p_parent_only = false, BindSeg *r_last = nullptr);
	void _observe_value(HtmlView &p_view, const Variant &p_value, uint32_t p_binding_id, const StringName &p_member = StringName());
	void _process(HtmlView &p_view, Binding &p_binding);
	void _apply(HtmlView &p_view, Binding &p_binding, const Variant &p_value);
	NodeId _placed(Dom &p_dom, NodeId p_node);
	void _apply_for(HtmlView &p_view, Binding &p_binding, const Variant &p_source);
	void _apply_if(HtmlView &p_view, Binding &p_binding, bool p_on);
	void _apply_value(HtmlView &p_view, Binding &p_binding, const Variant &p_value);
	void _apply_html(HtmlView &p_view, Binding &p_binding, const Variant &p_value);
	void _process_interpolation(HtmlView &p_view, Binding &p_binding);
	void _report(HtmlView &p_view, Binding &p_binding, const String &p_message, bool p_force = false);

	// ---- Rows ----
	Row *_create_row(HtmlView &p_view, Binding &p_binding, const Variant &p_item, int p_index, const Variant &p_key);
	void _destroy_row(HtmlView &p_view, Row *p_row);
	NodeId _clone(HtmlView &p_view, NodeId p_source, NodeId p_like);
	NodeId _clone_by_calls(HtmlView &p_view, NodeId p_source, NodeId p_like);
	void _refresh_selects(HtmlView &p_view, NodeId p_from);
	void _suspend_subtree(HtmlView &p_view, NodeId p_root, int p_delta, uint32_t p_except);
	void _expand_inserted(HtmlView &p_view, const LocalVector<NodeId> &p_inserted);

	// ---- Virtual lists (bind:virtual, task 631) ----
	void _apply_for_virtual(HtmlView &p_view, Binding &p_binding, const Variant &p_source);
	// The scroll offset and the height of the scrollport of the list's container, from the last layout (the view's size and offset 0 before there is one).
	void _virtual_viewport(HtmlView &p_view, const ForState &p_state, NodeId p_container, float &r_scroll, float &r_height, bool *r_laid_out = nullptr, float *r_raw_height = nullptr) const;
	// The rows [r_first, r_last) a scrollport at p_scroll and p_height needs of a list of p_count (the rows in view and the overscan).
	static void _virtual_window(const ForState &p_state, int p_count, float p_scroll, float p_height, int &r_first, int &r_last);
	void _virtual_set_spacer(HtmlView &p_view, NodeId p_spacer, float &r_last, float p_height);
	bool _virtual_after_layout(HtmlView &p_view);
	Binding *_virtual_binding(const HtmlView &p_view, NodeId p_container) const;

	// ---- Dirty tracking ----
	void _mark(Binding &p_binding);
	void _mark_id(uint32_t p_id);
	void _mark_all(bool p_poll_only);
	// p_membership: the entries of the list at p_path came, went or moved and none changed in place, so what reads inside them is left alone.
	void _mark_path(const Vector<StringName> &p_path, NodeId p_root, bool p_any_root, uint32_t p_skip, bool p_membership = false);
	void _register_deps(Binding *p_binding);
	void _free_binding(HtmlView &p_view, Binding *p_binding, bool p_destroy_rows);
	Binding *_get(uint32_t p_id, uint32_t p_serial) const;
	void _observe_object(HtmlView &p_view, Object *p_object, uint32_t p_binding_id, const StringName &p_member = StringName());
	void _unobserve_all(HtmlView &p_view, Binding &p_binding);

	// ---- Form write-back ----
	bool _write_back(HtmlView &p_view, Binding &p_binding);
	bool _assign_chain(HtmlView &p_view, const Chain &p_chain, NodeId p_root, uint32_t p_binding_id, const Variant &p_value, String &r_error);
	bool _assign_row_variable(HtmlView &p_view, Scope *p_scope, const Variant &p_value, String &r_error);

public:
	// Tests only: the old ways, in the same binary, so a count can be shown to fail (task 724). Set before the view loads its page: every path of a
	// list filed under its first word and scanned, an Expression parsed for every row, the whole of a list hashed by every reconcile, a row cloned
	// through the public calls.
	static inline bool test_old_lists = false;
	bool is_active() const { return live_count > 0; }
	// Whether the bindings are the ones writing to the page now (a flush, a roll, a list that moves): a write then is not a script's.
	bool is_flushing() const { return flushing || own_writes > 0; }
	// Pooling (view/html_view_pool.cpp, task 625). pool_begin() records what the bindings will overwrite, after the page is loaded and before the
	// first flush; it says why the page cannot be pooled when it cannot (bind:html and the form bindings keep state this does not undo).
	// pool_refusal() says why the view as it is cannot be taken back now (a model set on an element, a list leaving): empty when it can.
	// pool_reset() undoes what the model made: rows, hidden elements, written values, rolls, slides, observed objects, the model itself, and
	// queues every binding again, so the next model starts from the page as it was loaded. False when something could not be put back.
	String pool_begin(HtmlView &p_view);
	String pool_refusal() const;
	bool pool_reset(HtmlView &p_view);
	bool pool_recorded() const { return pool_originals.is_made(); }
	bool has_pending() const { return !queues[0].is_empty() || !queues[1].is_empty() || !queues[2].is_empty(); }
	const Stats &get_stats() const { return stats; }
	ListCounts get_list_counts() const { return list_tables.is_made() ? list_tables->counts : ListCounts(); } // what the lists cost (zero until a page has bindings that need them)
	int get_binding_count() const { return live_count; }

	void clear(HtmlView &p_view);
	// A scroll container's offset or scrollbar changed (HtmlView::_mark_scrolled_box): a bind:virtual list in it follows the scroll.
	void virtual_scrolled(HtmlView &p_view, NodeId p_container);
	// What a screen reader is told about a row of a bind:virtual list (the real position and size of the list, not the built rows') and about its container.
	bool get_virtual_position(NodeId p_row_node, int &r_position, int &r_count) const;
	bool get_virtual_count(const HtmlView &p_view, NodeId p_container, int &r_count) const;
	// Scripts: scroll a bind:virtual list so that item p_index is in view (p_align: "start", "center", "end" or "nearest"), the rows built, and the node of a built row.
	bool virtual_scroll_to(HtmlView &p_view, NodeId p_container, int p_index, const String &p_align);
	bool get_virtual_range(const HtmlView &p_view, NodeId p_container, int &r_first, int &r_last) const;
	NodeId get_virtual_row(const HtmlView &p_view, NodeId p_container, int p_index) const;
	// Registers the bind:* attributes of p_root and its descendants (skipping the content of <template>), once per attribute.
	void scan(HtmlView &p_view, NodeId p_root);
	void subtree_removed(HtmlView &p_view, NodeId p_root);
	// A bind:* attribute was set or removed by script on p_node.
	void attribute_changed(HtmlView &p_view, NodeId p_node, const StringName &p_name);

	void set_model(HtmlView &p_view, const Variant &p_model);
	Variant get_model() const { return model; }
	void set_node_model(HtmlView &p_view, NodeId p_node, const Variant &p_model);
	Variant get_node_model(NodeId p_node) const;
	bool has_node_models() const { return !node_models.is_empty(); }
	void set_poll(bool p_poll) { poll = p_poll; }
	bool get_poll() const { return poll; }
	void set_preview(HtmlView &p_view, bool p_preview);
	bool get_preview() const { return preview; }

	// Marks the bindings that read p_path (or something under or over it) dirty. An empty path marks them all. p_root is the
	// model root (INVALID_NODE for the view's model); p_any_root widens an empty path to every root.
	void notify_changed(HtmlView &p_view, const String &p_path, NodeId p_root, bool p_any_root);
	// The entries of the list at p_path were added, removed or moved and none changed in place (task 724): the list is reconciled and what
	// reads the list as a whole (its size) is evaluated, but not the bindings inside the rows.
	void notify_list_changed(HtmlView &p_view, const String &p_path, NodeId p_root);
	// A component (or any script) changed in place the data a `bind:attr.<name>` on p_node handed it (p_attribute empty: every attribute binding on the node):
	// what that binding reads is announced as changed, so the other bindings on it update and the debug build's check stays quiet.
	void notify_bound_changed(HtmlView &p_view, NodeId p_node, const String &p_attribute);
	void object_changed(HtmlView &p_view, ObjectID p_object);
	void object_property_changed(HtmlView &p_view, ObjectID p_object, const Variant &p_name);

	// Runs every dirty binding. Called at the start of HtmlView::_update().
	void flush(HtmlView &p_view);
	// Per frame: poll mode marks every binding for comparison.
	// Whether the per-frame work of the bindings (tick, step_lists, step_rolls, after_layout) would do anything.
	bool needs_tick() const {
		if (!slides.is_empty() || !leavings.is_empty() || !rolls.is_empty() || has_pending()) {
			return true;
		}
#ifdef DEBUG_ENABLED
		if (unnotified_check_on && live_count > 0) {
			return true; // the debug check samples the bindings for changes nobody told the view about
		}
#endif
		return poll && live_count > 0;
	}
	void tick(HtmlView &p_view);
	// Numbers that count to their new value (bind:roll).
	void step_rolls(HtmlView &p_view, double p_delta);
	// Lists that move (bind:move, bind:leave): removes rows that have left, and after a layout starts the rows that changed
	// place from where they were. True when the page has to be brought up to date once more before it is drawn.
	void step_lists(HtmlView &p_view, double p_delta);
	bool after_layout(HtmlView &p_view);
	// What a text node says in the end, for a screen reader: not the numbers on the way.
	const String &get_final_text(const Dom &p_dom, NodeId p_text) const;
	// An input or change event reached p_target: write the control's value into the model.
	void form_event(HtmlView &p_view, NodeId p_target);
	// The value of a for-row variable (`item`, `index` or the names used in bind:for) visible at p_node.
	Variant get_variable(HtmlView &p_view, NodeId p_node, const String &p_name, bool &r_found);

	// Evaluates p_text as a binding expression where p_node sits: the row variables around it (and `$index`, `$item` for the
	// innermost row), then the model. This is what the arguments of `on:click="select(item.id)"` use, when the handler runs.
	// Returns false with r_error set when it does not parse or fails; r_unavailable is set when there is no model to read.
	// A name the model does not have may be an autoload or an engine singleton (`gm.scenes`, `Input.is_action_pressed(...)`).
	// When that fails too and p_fallback_bases is given (a handler), the expression is run on each of them in turn as `self`, so a
	// handler can reach the view's and its scene owner's members and methods (`get_tree().paused`).
	bool evaluate_at(HtmlView &p_view, NodeId p_node, const String &p_text, Variant &r_value, String &r_error, bool &r_unavailable, const Variant *p_event = nullptr, const Vector<Object *> &p_fallback_bases = Vector<Object *>());
	// Whether p_name names an autoload (Project Settings) or an engine singleton, which expressions can read by name.
	static bool is_global_name(const StringName &p_name);
	// The autoload node or engine singleton named p_name, when it exists now (autoloads are only in the tree when the game runs).
	static bool get_global(const StringName &p_name, Variant &r_value);
	static bool _get_global_for(HtmlView &p_view, const StringName &p_name, Variant &r_value);
	// The object of the nearest model (a model set on an element around p_node, then the view's) that has a method of that name, for an
	// on:* handler the view's script and its scene owner do not have. Null when none does.
	Object *find_model_method(HtmlView &p_view, NodeId p_node, const StringName &p_method);
	// Warns (print_verbose in the editor preview) that the expression in attribute p_attr of p_node failed: the file, the line
	// when the source is known, the element, the attribute and the message.
	void report_attribute_error(HtmlView &p_view, NodeId p_node, const StringName &p_attr, const String &p_message);
	// Whether the text node p_node (p_attr empty) or the attribute p_attr of the element p_node is written by `{{ }}`.
	bool is_interpolated(NodeId p_node, const StringName &p_attr) const;

	// The model history (task 664, view/html_model_history.h): null until something asks for it (make = true).
	ModelHistory *get_history(bool p_make = false);
	bool is_history_on() const;

	~ViewBindings();
};

} // namespace HtmlUI
