/**************************************************************************/
/*  test_html_ui_pool.h                                                   */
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

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_new_view.h"
#include "modules/html_ui/view/html_view.h"

// HtmlView.from_pool() and release_to_pool() (task 625): a view that is driven by its model alone is kept for its page and used again.
// The rule is equality: after from_pool() the view equals a view made new for the same page and given the same model. The tests below
// compare the two on the DOM, every computed style of every element, the layout, the display list, focus, scroll, animations, the
// typewriter, the bindings, sound, the console and the properties, at 0, 350 and 700 ms of the animation. One test for each reset step
// (html_view_pool_members.inc) leaves the step out and shows that the comparison then fails, and one for each refusal rule shows that
// the view is refused and is taken once the rule is left out. [Members] reads html_view.h and fails for a member nobody has decided on.

namespace TestHtmlUIPool {

using namespace HtmlUI;

// What a test hands to the view as a callable.
struct Probe : public Object {
	HtmlView *view = nullptr;
	bool taken = true;
	void on_event(const Ref<HtmlEvent> &p_event) {}
	void nothing() {}
	void on_draw(const Ref<HtmlDrawContext> &p_context) {}
	bool release() {
		taken = view->release_to_pool();
		return taken;
	}
};

static Probe *probe_ptr = nullptr; // (the running test's: an Object made at start-up would outlive the ObjectDB)

static const String DIR = "user://html_ui_pool";
static const String PAGE = DIR + "/pool.html";
// A sound asked for by path that is not a stream (the audio server is not what is tested): the view remembers that the path is no stream, and
// tells the console once. A view that was taken back must tell it again to its next user, as a new view does.
static bool play_click(HtmlView *p_view) {
	return p_view->play_ui_sound(DIR + "/missing.wav");
}

static void write_text(const String &p_name, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(DIR.path_join(p_name), FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

// A card a game would show for a moment: a title, a number that counts, a picture or a note, a bar, a list, a line that types itself,
// and what the checks below reach (a dialog, a scroller, a focusable button, a handler nobody has).
static void write_fixture() {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(DIR));
	write_text("pool.css", R"(body { margin: 0; }
.card { width: 200px; background-color: #223344; color: #112233; animation: fade 700ms linear forwards; transition: background-color 400ms linear; }
.card.hot { background-color: #aa2200; }
.title { font-size: 20px; margin: 0; }
.tag { opacity: 1; transition: opacity 300ms linear; }
.bar { height: 6px; background-color: #008800; }
.row { height: 14px; }
.btn:focus-visible { background-color: #ff00ff; }
.scroller { height: 20px; overflow: auto; }
.tall { height: 100px; }
@keyframes fade { 0% { opacity: 0.7; } 100% { opacity: 0.2; } }
)");
	write_text("pool.html", R"(<!DOCTYPE html>
<html><head><link rel="stylesheet" href="pool.css"></head>
<body>
<div class="card" bind:class.hot="hot" style="color: #123456">
	<h1 class="title" bind:text="title">Untitled</h1>
	<p class="amount" bind:roll="400ms linear">{{ amount }} gold</p>
	<img class="icon" bind:if="icon" bind:attr.src="icon" alt="">
	<span class="tag" bind:if="not icon">no icon</span>
	<div class="bar" bind:style.width="percent" bind:show="shown">bar</div>
	<ul class="list"><li class="row" bind:for="item in items" bind:key="item.id" bind:text="item.name"></li></ul>
	<p class="typed" style="-godot-typewriter: 40ms">Hello there, friend.</p>
	<button class="btn">Go</button>
	<div class="clicker" on:click="nobody_home">click</div>
	<div class="scroller"><div class="tall"></div></div>
	<div class="drag" draggable="true">drag</div>
	<dialog class="dlg">hi</dialog>
</div>
</body></html>)");
	Ref<Image> img = Image::create_empty(8, 8, false, Image::FORMAT_RGBA8);
	img->fill(Color(0.9, 0.5, 0.2));
	img->save_png(DIR.path_join("food.png"));
}

static Dictionary model_a() {
	Dictionary m;
	m["title"] = "Boss";
	m["amount"] = 100;
	m["hot"] = true;
	m["icon"] = DIR.path_join("food.png");
	m["percent"] = 80;
	m["shown"] = true;
	Array items;
	for (int i = 1; i <= 3; i++) {
		Dictionary item;
		item["id"] = i;
		item["name"] = "row " + itos(i);
		items.push_back(item);
	}
	m["items"] = items;
	return m;
}

static Dictionary model_b() {
	Dictionary m;
	m["title"] = "Next";
	m["amount"] = 7;
	m["hot"] = false;
	m["icon"] = Variant();
	m["percent"] = 20;
	m["shown"] = false;
	Array items;
	Dictionary item;
	item["id"] = 9;
	item["name"] = "nine";
	items.push_back(item);
	m["items"] = items;
	return m;
}

static ::Node *tree_root() {
	return SceneTree::get_singleton()->get_root();
}

// A view made new for the page, as a game that does not pool makes it.
static HtmlView *fresh(const Dictionary &p_model) {
	HtmlView *view = memnew(HtmlView);
	view->set_manual_clock(true);
	Ref<HtmlDocument> doc = ResourceLoader::load(PAGE);
	REQUIRE(doc.is_valid());
	view->set_document(doc);
	view->set_model(p_model);
	view->set_size(Size2(240, 300));
	tree_root()->add_child(view);
	return view;
}

static HtmlView *pooled(const Dictionary &p_model) {
	HtmlView *view = HtmlView::from_pool(PAGE);
	view->set_manual_clock(true);
	view->set_model(p_model);
	view->set_size(Size2(240, 300));
	tree_root()->add_child(view);
	return view;
}

static void discard(HtmlView *p_view) {
	if (p_view->get_parent()) {
		p_view->get_parent()->remove_child(p_view);
	}
	memdelete(p_view);
}

static String elements_differ(HtmlView *p_a, HtmlView *p_b) {
	const TypedArray<HtmlElement> a = p_a->query_selector_all("*");
	const TypedArray<HtmlElement> b = p_b->query_selector_all("*");
	if (a.size() != b.size()) {
		return vformat("the DOM has %d elements, not %d", a.size(), b.size());
	}
	for (int i = 0; i < a.size(); i++) {
		const Ref<HtmlElement> x = a[i];
		const Ref<HtmlElement> y = b[i];
		for (int p = 0; p < CSS_PROP_LONGHAND_COUNT; p++) {
			const String name = css_property_table[p].name;
			const String vx = x->get_computed_style(name);
			const String vy = y->get_computed_style(name);
			if (vx != vy) {
				return vformat("<%s class=%s> %s is '%s', not '%s'", x->get_tag_name(), x->get_attribute("class"), name, vx, vy);
			}
		}
	}
	return String();
}

static String properties_differ(HtmlView *p_a, HtmlView *p_b) {
	static const char *const classes[] = { "HtmlView", "Control", "CanvasItem", "Node", nullptr };
	for (int c = 0; classes[c]; c++) {
		List<PropertyInfo> props;
		ClassDB::get_property_list(StringName(classes[c]), &props, true);
		for (const PropertyInfo &pi : props) {
			if (!(pi.usage & (PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_EDITOR)) || pi.name == "name" || pi.name.begins_with("css/") || pi.name == "owner" || pi.name == "scene_file_path") {
				continue;
			}
			bool va = false, vb = false;
			const Variant x = p_a->get(pi.name, &va);
			const Variant y = p_b->get(pi.name, &vb);
			if (va && vb && !x.hash_compare(y)) {
				return vformat("property %s is %s, not %s", pi.name, x, y);
			}
		}
	}
	return String();
}

// The first thing in which two views differ, or "" when they are equal.
static String differ(HtmlView *p_a, HtmlView *p_b) {
	{
		const Ref<HtmlElement> ta = p_a->query_selector(".typed");
		const Ref<HtmlElement> tb = p_b->query_selector(".typed");
		if (ta->get_typewriter_revealed() != tb->get_typewriter_revealed() || ta->is_typewriter_running() != tb->is_typewriter_running()) {
			return vformat("the typewriter has revealed %d characters (running %s), not %d (running %s)", ta->get_typewriter_revealed(), ta->is_typewriter_running(), tb->get_typewriter_revealed(), tb->is_typewriter_running());
		}
	}
	const Ref<HtmlElement> ra = p_a->get_document_element();
	const Ref<HtmlElement> rb = p_b->get_document_element();
	if (ra->get_outer_html() != rb->get_outer_html()) {
		return "the DOM differs:\n" + ra->get_outer_html() + "\nagainst\n" + rb->get_outer_html();
	}
	String d = elements_differ(p_a, p_b);
	if (!d.is_empty()) {
		return "computed style: " + d;
	}
	const String layout_a = JSON::stringify(p_a->dump_layout(), "\t", true);
	const String layout_b = JSON::stringify(p_b->dump_layout(), "\t", true);
	if (layout_a != layout_b) {
		const Vector<String> la = layout_a.split("\n");
		const Vector<String> lb = layout_b.split("\n");
		for (int i = 0; i < MAX(la.size(), lb.size()); i++) {
			const String x = i < la.size() ? la[i] : String("(none)");
			const String y = i < lb.size() ? lb[i] : String("(none)");
			if (x != y) {
				String context;
				for (int k = MAX(0, i - 14); k < i; k++) {
					context += la[k] + " ";
				}
				return vformat("the layout differs at line %d (after: %s):\n  %s\n  %s", i, context, x, y);
			}
		}
		return "the layout differs";
	}
	if (!TestHtmlUINewView::same_ops(p_a->get_display_list(), p_b->get_display_list())) {
		return "the display lists differ";
	}
	{
		// (node ids are not compared: a view that was used has handed out others)
		const Ref<HtmlElement> fa = p_a->get_focused_element();
		const Ref<HtmlElement> fb = p_b->get_focused_element();
		const String ca = fa.is_valid() ? fa->get_tag_name() + "." + fa->get_attribute("class") : String("nothing");
		const String cb = fb.is_valid() ? fb->get_tag_name() + "." + fb->get_attribute("class") : String("nothing");
		if (ca != cb) {
			return vformat("focus differs: %s against %s", ca, cb);
		}
	}
	if (p_a->get_scroll_offset() != p_b->get_scroll_offset()) {
		return "the scroll differs";
	}
	if (p_a->get_style_engine().has_active_animations() != p_b->get_style_engine().has_active_animations()) {
		return "an animation runs in only one";
	}
	if (p_a->get_bindings().get_binding_count() != p_b->get_bindings().get_binding_count()) {
		return "the bindings differ in number";
	}
	const ViewBindings::Stats sa = p_a->get_bindings().get_stats();
	const ViewBindings::Stats sb = p_b->get_bindings().get_stats();
	if (sa.evaluations != sb.evaluations || sa.dom_writes != sb.dom_writes || sa.rows_created != sb.rows_created) {
		return vformat("the bindings did different work: %d evaluations, %d writes, %d rows against %d, %d, %d", sa.evaluations, sa.dom_writes, sa.rows_created, sb.evaluations, sb.dom_writes, sb.rows_created);
	}
	if (p_a->get_child_count(true) != p_b->get_child_count(true)) {
		return "the views have different internal children (sound players)";
	}
	const HtmlConsole &ca = p_a->get_console();
	const HtmlConsole &cb = p_b->get_console();
	if (ca.get_entries().size() != cb.get_entries().size()) {
		String texts;
		for (const HtmlConsole::Entry &e : ca.get_entries()) {
			texts += "\n  A: " + e.text;
		}
		for (const HtmlConsole::Entry &e : cb.get_entries()) {
			texts += "\n  B: " + e.text;
		}
		return vformat("the console has %d entries, not %d:%s", ca.get_entries().size(), cb.get_entries().size(), texts);
	}
	for (int i = 0; i < ca.get_entries().size(); i++) {
		if (ca.get_entries()[i].text != cb.get_entries()[i].text || ca.get_entries()[i].count != cb.get_entries()[i].count) {
			return "a console entry differs: " + ca.get_entries()[i].text + " against " + cb.get_entries()[i].text;
		}
	}
	d = properties_differ(p_a, p_b);
	if (!d.is_empty()) {
		return d;
	}
	return String();
}

static String focus_probe(HtmlView *p_view) {
	p_view->query_selector(".btn")->focus();
	p_view->process_frame_for_test(0.05);
	const Ref<HtmlElement> focused = p_view->get_focused_element();
	String out = focused.is_valid() ? focused->get_tag_name() + "." + focused->get_attribute("class") : String("nothing");
	out += " " + p_view->query_selector(".btn")->get_computed_style("background-color");
	p_view->release_focus();
	p_view->process_frame_for_test(0.05);
	return out;
}

// Both views through the same frames: at 0, 350 and 700 ms of their animation.
static String differ_over_time(HtmlView *p_a, HtmlView *p_b) {
	const double steps[] = { 0.0, 0.35, 0.35 };
	for (const double dt : steps) {
		p_a->process_frame_for_test(dt);
		p_b->process_frame_for_test(dt);
		const String d = differ(p_a, p_b);
		if (!d.is_empty()) {
			return vformat("after %f s: %s", dt, d);
		}
	}
	// A script focuses the button, one view at a time (the viewport has one focus owner): whether it shows as focused with the keyboard
	// (:focus-visible) is the view's modality.
	const String fa = focus_probe(p_a);
	const String fb = focus_probe(p_b);
	if (fa != fb) {
		return "after focusing the button: " + fa + " against " + fb;
	}
	return String();
}

// One use of the page that touches what the model drives (the number counts, a list grows, the typewriter types, the animation ends),
// then back to the pool. Returns whether the pool took the view.
static bool first_use(bool p_pool = true) {
	HtmlView *view = pooled(model_a());
	for (int i = 0; i < 9; i++) {
		view->process_frame_for_test(0.1);
	}
	Dictionary m = view->get_model();
	m["amount"] = 250;
	view->notify_changed("amount");
	Array items = m["items"];
	Dictionary extra;
	extra["id"] = 4;
	extra["name"] = "row 4";
	items.push_back(extra);
	view->notify_list_changed("items");
	view->set_modulate(Color(1, 0.5, 0.5));
	view->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	view->set_text_scale(1.5f);
	for (int i = 0; i < 3; i++) {
		view->process_frame_for_test(0.1);
	}
	if (!p_pool) {
		discard(view);
		return false;
	}
	const bool taken = view->release_to_pool();
	if (!taken) {
		MESSAGE("not taken: ", view->get_pool_refusal());
		discard(view);
	}
	return taken;
}

struct SkipStep {
	uint32_t saved = HtmlView::pool_skip_for_test;
	explicit SkipStep(const String &p_step) { HtmlView::pool_skip_for_test = HtmlView::get_pool_step_bit_for_test(p_step); }
	~SkipStep() { HtmlView::pool_skip_for_test = saved; }
};

struct SkipRule {
	uint64_t saved = HtmlView::pool_skip_rules_for_test;
	explicit SkipRule(const String &p_rule) { HtmlView::pool_skip_rules_for_test = HtmlView::get_pool_rule_bit_for_test(p_rule); }
	~SkipRule() { HtmlView::pool_skip_rules_for_test = saved; }
};

// A use of the pooled page, and a fresh one beside it, over the same model.
static String compare_pooled_with_fresh() {
	HtmlView *a = pooled(model_b());
	HtmlView *b = fresh(model_b());
	const String d = differ_over_time(a, b);
	discard(a);
	discard(b);
	return d;
}

} // namespace TestHtmlUIPool

TEST_CASE("[SceneTree][HtmlUI][Pool] a pooled view equals a new one, over the animation") {
	using namespace TestHtmlUIPool;
	write_fixture();
	HtmlView::clear_pool();
	REQUIRE(first_use());
	CHECK(HtmlView::get_pool_idle_count(PAGE) == 1);
	const String d = compare_pooled_with_fresh();
	CHECK_MESSAGE(d.is_empty(), d);
	CHECK(HtmlView::get_pool_idle_count(PAGE) == 0);
	// and a second round, from the second view
	HtmlView *again = pooled(model_a());
	for (int i = 0; i < 5; i++) {
		again->process_frame_for_test(0.2);
	}
	REQUIRE(again->release_to_pool());
	const String d2 = compare_pooled_with_fresh();
	CHECK_MESSAGE(d2.is_empty(), d2);
	HtmlView::clear_pool();
}

TEST_CASE("[SceneTree][HtmlUI][Pool][Steps] every reset step is needed: the comparison fails without it") {
	using namespace TestHtmlUIPool;
	write_fixture();
	for (const String &step : HtmlView::get_pool_steps_for_test()) {
#ifndef DEBUG_ENABLED
		if (step == "HANDLERS") {
			continue; // (it runs, but what this comparison sees of it is the check for on:* methods, which only debug builds make)
		}
#endif // DEBUG_ENABLED
		HtmlView::clear_pool();
		{
			// what this step puts back, dirtied on top of the use every step has
			HtmlView *view = pooled(model_a());
			for (int i = 0; i < 9; i++) {
				view->process_frame_for_test(0.1);
			}
			view->navigate_tab(false); // (a Tab: the view is in keyboard modality from now on)
			view->blur_node(view->get_focused_node());
			Dictionary m = view->get_model();
			m["amount"] = 250;
			view->notify_changed("amount");
			view->set_modulate(Color(1, 0.5, 0.5));
			view->set_text_scale(1.5f);
			view->process_frame_for_test(0.1);
			play_click(view); // (the last thing the use did: a new use asks inside the minimum interval)
			SkipStep skip(step);
			SkipRule focus("FOCUS"); // (the remembered focus is what the INTERACTION step puts back; the rule would refuse the view first)
			REQUIRE_MESSAGE(view->release_to_pool(), step, ": ", view->get_pool_refusal());
		}
		SkipStep skip(step);
		HtmlView *a = HtmlView::from_pool(PAGE);
		a->set_manual_clock(true);
		a->set_model(model_b());
		a->set_size(Size2(240, 300));
		tree_root()->add_child(a);
		const bool played_a = play_click(a);
		HtmlView *b = fresh(model_b());
		const bool played_b = play_click(b);
		String d = played_a != played_b ? String("the sound played in only one of them") : String();
		d = d.is_empty() ? differ_over_time(a, b) : d;
		CHECK_MESSAGE(!d.is_empty(), "the comparison still passes with the step ", step, " left out");
		MESSAGE(step, ": ", d.left(160));
		discard(a);
		discard(b);
	}
	HtmlView::clear_pool();
}

TEST_CASE("[SceneTree][HtmlUI][Pool][Steps] and all of them together put it right") {
	using namespace TestHtmlUIPool;
	write_fixture();
	HtmlView::clear_pool();
	{
		HtmlView *view = pooled(model_a());
		for (int i = 0; i < 9; i++) {
			view->process_frame_for_test(0.1);
		}
		view->navigate_tab(false); // (a Tab: the view is in keyboard modality from now on)
		view->blur_node(view->get_focused_node());
		Dictionary m = view->get_model();
		m["amount"] = 250;
		view->notify_changed("amount");
		view->set_modulate(Color(1, 0.5, 0.5));
		view->set_text_scale(1.5f);
		view->process_frame_for_test(0.1);
		play_click(view);
		SkipRule focus("FOCUS");
		REQUIRE_MESSAGE(view->release_to_pool(), view->get_pool_refusal());
	}
	HtmlView *a = HtmlView::from_pool(PAGE);
	a->set_manual_clock(true);
	a->set_model(model_b());
	a->set_size(Size2(240, 300));
	tree_root()->add_child(a);
	const bool played_a = play_click(a);
	HtmlView *b = fresh(model_b());
	const bool played_b = play_click(b);
	CHECK(played_a);
	CHECK(played_b);
	const String d = differ_over_time(a, b);
	CHECK_MESSAGE(d.is_empty(), d);
	discard(a);
	discard(b);
	HtmlView::clear_pool();
}

namespace TestHtmlUIPool {

static HtmlView *used() {
	HtmlView *view = pooled(model_a());
	for (int i = 0; i < 3; i++) {
		view->process_frame_for_test(0.1);
	}
	return view;
}

// What makes a view refused by a rule: a name, and what to do to the view.
struct Refusal {
	const char *rule;
	void (*dirty)(HtmlView *); // not a std::function: a Vector moves its items as bytes, and MSVC's points into itself
	const char *also = nullptr; // another rule the same act breaks (a pointer event also hovers an element)
};

static Ref<HtmlElement> held_handle;

static Vector<Refusal> refusals() {
	Vector<Refusal> r;
	r.push_back({ "INPUT", [](HtmlView *v) {
					 Ref<InputEventMouseMotion> motion;
					 motion.instantiate();
					 motion->set_position(Vector2(10, 10));
					 v->gui_input(motion);
				 },
			"FOCUS" });
	r.push_back({ "DOM_EDIT", [](HtmlView *v) { v->query_selector(".title")->set_attribute("title", "edited"); } });
	r.push_back({ "LISTENER", [](HtmlView *v) {
					 Ref<HtmlElement> e = v->query_selector(".btn");
					 e->add_event_listener("click", callable_mp(probe_ptr, &Probe::on_event));
				 } });
	r.push_back({ "SHEETS", [](HtmlView *v) { v->add_stylesheet_string(".x { color: red; }"); } });
	r.push_back({ "SHEETS", [](HtmlView *v) { v->query_selector(".title")->on_draw(callable_mp(probe_ptr, &Probe::on_draw)); } });
	r.push_back({ "FOCUS", [](HtmlView *v) { v->query_selector(".btn")->focus(); } });
	r.push_back({ "SCROLL", [](HtmlView *v) {
					 v->query_selector(".scroller")->scroll_to(Vector2(0, 10));
					 v->process_frame_for_test(0.0);
				 } });
	r.push_back({ "DIALOG", [](HtmlView *v) { v->query_selector(".dlg")->show_modal(); } });
	r.push_back({ "FIND", [](HtmlView *v) { v->find_text("Boss"); } });
	r.push_back({ "SCRIPT_ANIMATION", [](HtmlView *v) {
					 Array frames;
					 Dictionary a, b;
					 a["opacity"] = 0.0;
					 b["opacity"] = 1.0;
					 frames.push_back(a);
					 frames.push_back(b);
					 v->query_selector(".title")->animate(frames, 1000);
				 } });
	r.push_back({ "SCRIPT_STATE", [](HtmlView *v) { v->set_env_variable("safe-area", "4px"); } });
	r.push_back({ "NODE_MODEL", [](HtmlView *v) { v->query_selector(".title")->set_model(Dictionary()); } });
	r.push_back({ "CHILDREN", [](HtmlView *v) { v->add_child(memnew(Control)); }, "SIGNAL" });
	r.push_back({ "HANDLE", [](HtmlView *v) { held_handle = v->query_selector(".title"); } });
	r.push_back({ "GROUP", [](HtmlView *v) { v->add_to_group("kept"); } });
	r.push_back({ "META", [](HtmlView *v) { v->set_meta("note", 1); } });
	return r;
}

} // namespace TestHtmlUIPool

TEST_CASE("[SceneTree][HtmlUI][Pool][Refusals] a view that is not idle is refused, and the rule is the one that did it") {
	using namespace TestHtmlUIPool;
	write_fixture();
	HtmlView::clear_pool();
	Probe probe_object;
	probe_ptr = &probe_object;
	const Vector<String> rules = HtmlView::get_pool_rules_for_test();
	Vector<String> tested;
	for (const Refusal &r : refusals()) {
		HtmlView *view = used();
		r.dirty(view);
		const String why = view->get_pool_refusal();
		CHECK_MESSAGE(!why.is_empty(), r.rule, ": the view was not refused");
		CHECK_FALSE_MESSAGE(view->release_to_pool(), r.rule, ": the view was taken");
		CHECK_MESSAGE(view->get_parent() == tree_root(), r.rule, ": a refused view was left alone, in its place");
		{
			SkipRule skip(r.rule);
			if (r.also) {
				HtmlView::pool_skip_rules_for_test |= HtmlView::get_pool_rule_bit_for_test(r.also);
			}
			CHECK_MESSAGE(view->get_pool_refusal().is_empty(), r.rule, ": something else refuses it too: ", view->get_pool_refusal());
		}
		held_handle.unref();
		tested.push_back(r.rule);
		discard(view);
	}
	CHECK(HtmlView::get_pool_idle_count(PAGE) == 0);
	// the rules whose test needs more than a call: each has its own case below
	static const char *const own[] = { "NOT_POOLED", "PAGE", "UPDATING", "SIGNAL", "SCRIPT", "TRANSITION", "DRAG", "BUDGET", nullptr };
	for (int i = 0; own[i]; i++) {
		tested.push_back(own[i]);
	}
	for (const String &rule : rules) {
		CHECK_MESSAGE(tested.has(rule), "the refusal rule ", rule, " has no test");
	}
	HtmlView::clear_pool();
}

TEST_CASE("[SceneTree][HtmlUI][Pool][Refusals] a view that was not made by from_pool, a page with a form, a full pool") {
	using namespace TestHtmlUIPool;
	write_fixture();
	HtmlView::clear_pool();
	{
		HtmlView *plain = fresh(model_a());
		CHECK_FALSE(plain->release_to_pool());
		CHECK(plain->get_pool_refusal().contains("from_pool"));
		discard(plain);
	}
	{
		write_text("form.html", "<!DOCTYPE html><html><body><input class=\"f\"><p bind:text=\"title\"></p></body></html>");
		HtmlView *form = HtmlView::from_pool(DIR + "/form.html");
		tree_root()->add_child(form);
		CHECK_FALSE(form->release_to_pool());
		CHECK_MESSAGE(form->get_pool_refusal().contains("input"), form->get_pool_refusal());
		{
			SkipRule skip("PAGE");
			CHECK(form->get_pool_refusal().is_empty());
		}
		discard(form);
	}
	{
		HtmlView *a = pooled(model_a());
		HtmlView *b = pooled(model_a());
		HtmlView *c = pooled(model_a());
		CHECK(a->release_to_pool(2));
		CHECK(b->release_to_pool(2));
		CHECK_FALSE(c->release_to_pool(2)); // two are idle already
		CHECK(c->get_parent() == tree_root());
		discard(c);
	}
	HtmlView::clear_pool();
}

TEST_CASE("[SceneTree][HtmlUI][Pool][Refusals] a view in the middle of an update, with a signal connected, a script, or a transition") {
	using namespace TestHtmlUIPool;
	write_fixture();
	HtmlView::clear_pool();
	Probe probe_object;
	probe_ptr = &probe_object;
	{
		// UPDATING: a binding that asks for the release while the update runs
		write_text("update.html", "<!DOCTYPE html><html><body><p bind:text=\"release.call()\"></p></body></html>");
		HtmlView *runner = HtmlView::from_pool(DIR + "/update.html");
		runner->set_manual_clock(true);
		probe_ptr->view = runner;
		probe_ptr->taken = true;
		Dictionary m2;
		m2["release"] = callable_mp(probe_ptr, &Probe::release);
		runner->set_model(m2);
		runner->set_size(Size2(100, 100));
		tree_root()->add_child(runner);
		// This binding has a side effect, which the debug build's detector of unnotified changes (task 654) would run again after the update.
		ProjectSettings::get_singleton()->set_setting("html_ui/debug/warn_unnotified_changes", false);
		runner->process_frame_for_test(0.0);
		ProjectSettings::get_singleton()->set_setting("html_ui/debug/warn_unnotified_changes", true);
		CHECK_FALSE_MESSAGE(probe_ptr->taken, "a view asked to be taken inside its own update was");
		CHECK_MESSAGE(runner->get_pool_refusal().is_empty(), "idle again after the update: ", runner->get_pool_refusal());
		discard(runner);
	}
	{
		HtmlView *view = used();
		::Node *other = memnew(::Node);
		tree_root()->add_child(other);
		view->connect("resized", callable_mp(other, &::Node::is_inside_tree));
		CHECK_FALSE(view->release_to_pool());
		CHECK(view->get_pool_refusal().contains("signal"));
		{
			SkipRule skip("SIGNAL");
			CHECK(view->get_pool_refusal().is_empty());
		}
		discard(view);
		tree_root()->remove_child(other);
		memdelete(other);
	}
	{
		HtmlView *view = used();
		Ref<HtmlViewTransition> transition = view->start_view_transition(callable_mp(probe_ptr, &Probe::nothing));
		view->process_frame_for_test(0.0);
		CHECK_FALSE(transition->is_finished());
		CHECK_FALSE(view->release_to_pool());
		{
			SkipRule skip("TRANSITION");
			CHECK_MESSAGE(view->get_pool_refusal().is_empty(), view->get_pool_refusal());
		}
		discard(view);
	}
	{
		HtmlView *view = used();
		CHECK(view->pick_up(view->query_selector(".drag")));
		CHECK_FALSE(view->release_to_pool());
		{
			SkipRule skip("DRAG");
			CHECK_MESSAGE(view->get_pool_refusal().is_empty(), view->get_pool_refusal());
		}
		view->cancel_drag();
		discard(view);
	}
	{
		HtmlView *view = used();
		UpdateBudget::set_test_call_limit(1); // (the update that follows is over its time before it is done)
		view->set_model(model_b());
		view->process_frame_for_test(0.0);
		UpdateBudget::set_test_call_limit(-1);
		CHECK_FALSE(view->release_to_pool());
		{
			SkipRule skip("BUDGET");
			CHECK_MESSAGE(view->get_pool_refusal().is_empty(), view->get_pool_refusal());
		}
		discard(view);
	}
	{
		HtmlView *view = used();
#ifdef MODULE_GDSCRIPT_ENABLED
		Ref<GDScript> script;
		script.instantiate();
		script->set_source_code("extends HtmlView\nvar kept = 1\n");
		if (script->reload() == OK) {
			view->set_script(script);
			CHECK_FALSE(view->release_to_pool());
			{
				SkipRule skip("SCRIPT");
				CHECK(view->get_pool_refusal().is_empty());
			}
		}
#endif
		discard(view);
	}
	HtmlView::clear_pool();
}

static String flatten(const String &p_text) {
	String out;
	bool space = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
			space = !out.is_empty();
		} else {
			if (space) {
				out += ' ';
				space = false;
			}
			out += c;
		}
	}
	return out;
}

TEST_CASE("[SceneTree][HtmlUI][Pool][Members] every data member of HtmlView says how a pooled view stays equal in it") {
	// The members of html_view.h's class HtmlView, read from the file: a data member declared at class level, not a function, a type or a static.
	Ref<FileAccess> f = FileAccess::open("modules/html_ui/view/html_view.h", FileAccess::READ);
	REQUIRE(f.is_valid());
	String src = f->get_as_text();
	// comments and preprocessor lines out
	String clean;
	{
		int i = 0;
		const int n = src.length();
		bool line_start = true;
		while (i < n) {
			const char32_t c = src[i];
			if (c == '/' && i + 1 < n && src[i + 1] == '/') {
				while (i < n && src[i] != '\n') {
					i++;
				}
				continue;
			}
			if (c == '/' && i + 1 < n && src[i + 1] == '*') {
				i += 2;
				while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) {
					i++;
				}
				i += 2;
				continue;
			}
			if (line_start && c == '#') {
				while (i < n) {
					if (src[i] == '\n' && (i == 0 || src[i - 1] != '\\')) {
						break;
					}
					i++;
				}
				continue;
			}
			if (c == '\n') {
				line_start = true;
			} else if (c != ' ' && c != '\t') {
				line_start = false;
			}
			clean += c;
			i++;
		}
	}
	const int start = clean.find("class HtmlView : public Control");
	REQUIRE(start >= 0);
	int i = clean.find("{", start) + 1;
	int depth = 1;
	String stmt, pre;
	Vector<String> statements;
	const int n = clean.length();
	while (i < n && depth > 0) {
		const char32_t c = clean[i];
		if (c == '{') {
			if (depth == 1) {
				pre = stmt;
			}
			depth++;
		} else if (c == '}') {
			depth--;
			if (depth == 0) {
				break;
			}
			if (depth == 1) {
				const String head = pre.strip_edges();
				const String before_eq = head.get_slicec('=', 0);
				if (before_eq.contains("(")) {
					stmt = String(); // a function body
				} else if (head.begins_with("struct ") || head.begins_with("class ") || head.begins_with("enum ") || head.begins_with("public: struct") || head.begins_with("private: struct") || head.begins_with("public: enum") || head.begins_with("private: enum")) {
					stmt = head + " }";
				} else {
					stmt = head + " {} ";
				}
			}
		} else if (depth == 1) {
			stmt += c;
			if (c == ';') {
				statements.push_back(flatten(stmt));
				stmt = String();
			}
		}
		i++;
	}
	Vector<String> found;
	for (String s : statements) {
		while (s.begins_with("public:") || s.begins_with("private:") || s.begins_with("protected:")) {
			s = s.substr(s.find(":") + 1).strip_edges();
		}
		if (s.is_empty() || s == ";") {
			continue;
		}
		static const char *const skipped[] = { "friend ", "typedef ", "using ", "static ", "enum ", "virtual ", "template", "explicit ", nullptr };
		bool skip = false;
		for (int k = 0; skipped[k]; k++) {
			skip = skip || s.begins_with(skipped[k]);
		}
		if (skip) {
			continue;
		}
		if (s.begins_with("struct ") || s.begins_with("class ") || s.begins_with("union ")) {
			// `struct X { ... } name;` has a member; `struct X { ... };` has none
			const int close = s.rfind("}");
			if (close >= 0) {
				const String tail = s.substr(close + 1).strip_edges().trim_suffix(";").strip_edges();
				for (const String &nm : tail.split(",")) {
					const String name = nm.strip_edges().get_slicec('[', 0).strip_edges();
					if (!name.is_empty()) {
						found.push_back(name);
					}
				}
			}
			continue;
		}
		const String head = s.get_slicec('=', 0).get_slicec('{', 0);
		if (head.contains("(")) {
			continue; // a function
		}
		String decl = s.trim_suffix(";").replace("{}", "");
		if (decl.find("=") >= 0 && decl.get_slicec('=', 0).find(",") < 0) {
			decl = decl.get_slicec('=', 0);
		}
		String part;
		int angle = 0;
		Vector<String> parts;
		for (int k = 0; k < decl.length(); k++) {
			const char32_t c = decl[k];
			if (c == '<') {
				angle++;
			} else if (c == '>') {
				angle--;
			}
			if (c == ',' && angle == 0) {
				parts.push_back(part);
				part = String();
			} else {
				part += c;
			}
		}
		parts.push_back(part);
		for (String p : parts) {
			p = p.get_slicec('=', 0).get_slicec('[', 0).strip_edges();
			int e = p.length();
			int b = e;
			while (b > 0 && (is_ascii_alphanumeric_char(p[b - 1]) || p[b - 1] == '_')) {
				b--;
			}
			if (b < e) {
				found.push_back(p.substr(b, e - b));
			}
		}
	}
	CHECK_MESSAGE(found.size() > 150, "only ", found.size(), " members were found in html_view.h: the reader is broken");
	HashSet<String> listed;
	const Vector<String> steps = HtmlView::get_pool_steps_for_test();
	for (const String &line : HtmlView::get_pool_members_for_test()) {
		const Vector<String> parts = line.split("|", true, 2);
		REQUIRE(parts.size() == 3);
		CHECK_MESSAGE(!listed.has(parts[0]), parts[0], " is listed twice in html_view_pool_members.inc");
		listed.insert(parts[0]);
		static const char *const known[] = { "RESET", "REFUSED", "PROPERTY", "KEEP", "COUNTER", "CALLER", nullptr };
		bool ok = false;
		for (int k = 0; known[k]; k++) {
			ok = ok || parts[1] == known[k];
		}
		CHECK_MESSAGE(ok, parts[0], " has the class ", parts[1], ", which is none of RESET, REFUSED, PROPERTY, KEEP, COUNTER, CALLER");
		CHECK_MESSAGE(parts[2].length() > 10, parts[0], " has no note");
		if (parts[1] == "RESET") {
			const String step = parts[2].get_slicec(':', 0);
			CHECK_MESSAGE(steps.has(step), parts[0], " is RESET by the step '", step, "', which is not a POOL_STEP");
		}
	}
	for (const String &name : found) {
		CHECK_MESSAGE(listed.has(name), "HtmlView::", name, " is a data member that html_view_pool_members.inc does not list. Say there how a pooled view stays equal to a new one in it (RESET by a step, REFUSED by a rule, a PROPERTY, KEEP, COUNTER or CALLER); a member a model-driven page can change must be reset or refused, with a test.");
	}
	for (const String &name : listed) {
		CHECK_MESSAGE(found.has(name), name, " is listed in html_view_pool_members.inc but html_view.h has no such member any more");
	}
}
