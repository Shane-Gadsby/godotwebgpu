/**************************************************************************/
/*  test_html_ui_leaks.h                                                  */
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

#include "core/object/object.h"
#include "core/os/memory.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/layout/layout_internal.h"
#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_ui_tester.h"
#include "modules/html_ui/view/html_view.h"

#ifdef TOOLS_ENABLED
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#endif

// Leak checks: pages, components, bindings, animations, dialogs, drags, views and testers are made and freed again and again, and
// afterwards the ObjectDB holds the same objects and (debug builds) the heap the same bytes as before the loop.

namespace TestHtmlUILeaks {

using namespace HtmlUI;

// Process-wide caches (fonts and their glyph atlases, decoded images): their objects come and go without a leak.
static bool is_cache_class(const StringName &p_class) {
	static const char *names[] = { "FontFile", "FontVariation", "SystemFont", "Image", "ImageTexture", "AtlasTexture", "CanvasTexture", "TextLine", "TextParagraph", "ShaderMaterial", "Shader", "ViewportTexture" };
	for (const char *n : names) {
		if (p_class == StringName(n)) {
			return true;
		}
	}
	return false;
}

static void count_class(Object *p_object, void *p_user) {
	(*static_cast<HashMap<StringName, int> *>(p_user))[p_object->get_class_name()]++;
}

static HashMap<StringName, int> census() {
	HashMap<StringName, int> c;
	ObjectDB::debug_objects(count_class, &c);
	return c;
}

// The classes whose object count differs between two censuses, as text.
static String census_difference(const HashMap<StringName, int> &p_before, const HashMap<StringName, int> &p_after) {
	String out;
	for (const KeyValue<StringName, int> &kv : p_after) {
		const int *b = p_before.getptr(kv.key);
		const int d = kv.value - (b ? *b : 0);
		if (d != 0 && !is_cache_class(kv.key)) {
			out += vformat("%s %+d; ", kv.key, d);
		}
	}
	for (const KeyValue<StringName, int> &kv : p_before) {
		if (!p_after.has(kv.key) && !is_cache_class(kv.key)) {
			out += vformat("%s %+d; ", kv.key, -kv.value);
		}
	}
	return out;
}

// What the module's own process-wide caches hold on to between views: shaped paragraphs (keyed by the font object, so another view
// shapes its own), font metrics, decoded images. They are bounded and the module clears them at shutdown; a leak check clears them
// itself so that what is left is what leaked.
static void clear_caches() {
	paragraph_cache_clear();
	clear_font_metrics_cache();
	html_ui_clear_image_cache();
}

// Runs p_one a few times to fill the caches, then p_count times with the census and the heap watched.
template <typename F>
static void check_no_leak(F p_one, int p_count = 30, int64_t p_heap_slack = 256 * 1024) {
	for (int i = 0; i < 4; i++) {
		p_one();
		clear_caches();
	}
	const HashMap<StringName, int> before = census();
	const uint64_t heap_before = Memory::get_mem_usage();
	for (int i = 0; i < p_count; i++) {
		p_one();
		clear_caches();
	}
	const HashMap<StringName, int> after = census();
	const uint64_t heap_after = Memory::get_mem_usage();
	const String diff = census_difference(before, after);
	CHECK_MESSAGE(diff.is_empty(), diff.utf8().get_data());
	if (heap_before != 0) { // 0: this build does not count
		CHECK_MESSAGE((int64_t)heap_after - (int64_t)heap_before < p_heap_slack, vformat("the heap grew by %d bytes over %d runs", (int64_t)heap_after - (int64_t)heap_before, p_count).utf8().get_data());
	}
}

static const char *PAGE = "<style>body{margin:0} .row{display:flex;gap:4px;padding:2px} .row:hover{background:#334} #fade{opacity:0;transition:opacity .3s} #fade.on{opacity:1}"
						  " @keyframes spin{to{transform:rotate(360deg)}} .spin{animation:spin 1s infinite}"
						  " [draggable]{width:40px;height:40px} dialog{width:200px}</style>"
						  "<div class='row'><span>a</span><b>b</b><i>c</i></div>"
						  "<ul id='list'><li draggable='true' id='d1'>one</li><li id='d2'>two</li></ul>"
						  "<div id='fade'>fade</div><div class='spin' id='s'>spin</div>"
						  "<input id='in' value='text'><button id='open'>open</button>"
						  "<dialog id='dlg'><button id='ok'>ok</button></dialog>";

TEST_CASE("[HtmlUI][Leaks] views: load, interact, edit and free, over and over") {
	check_no_leak([]() {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->set_manual_clock(true);
		view->load_html_string(PAGE);
		view->update_now();
		view->get_element_by_id("fade")->add_class("on");
		view->process_frame_for_test(0.2);
		view->process_frame_for_test(0.3);
		view->get_element_by_id("in")->set_value("typed");
		view->get_element_by_id("list")->set_inner_html("<li>x</li><li>y</li><li>z</li>");
		Ref<HtmlElement> el = view->create_element("section");
		view->get_body()->append_child(el);
		el->set_text_content("made by script");
		el->remove();
		view->add_stylesheet_string(".row{color:red}");
		view->set_size(Size2(300, 500));
		view->update_now();
		view->query_selector_all("*");
		view->dump_layout();
		memdelete(view);
	});
}

TEST_CASE("[HtmlUI][Leaks] dialogs: show, modal, cancel, close, with listeners attached") {
	struct Sink : public Object {
		int n = 0;
		void on(const Ref<HtmlEvent> &) { n++; }
	} sink;
	check_no_leak([&]() {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->load_html_string(PAGE);
		view->update_now();
		Ref<HtmlElement> dlg = view->get_element_by_id("dlg");
		dlg->add_event_listener("close", callable_mp(&sink, &Sink::on));
		dlg->add_event_listener("cancel", callable_mp(&sink, &Sink::on));
		dlg->show_modal();
		view->request_cancel();
		dlg->show();
		dlg->close("done");
		dlg->show_modal();
		memdelete(view); // freed while a modal dialog is open
	});
}

TEST_CASE("[HtmlUI][Leaks] drags: started, dropped, cancelled and freed in the middle of one") {
	check_no_leak([]() {
		Ref<HtmlUITester> t = HtmlUITester::from_html(PAGE, Vector2(400, 400));
		t->set_print_failures(false);
		t->drag_by("#d1", Vector2(0, 40));
		t->pick_up("#d1");
		t->cancel();
		t->pick_up("#d1");
		t->put_down();
		// Press, move far enough to start a drag, and free the view with the drag in the air.
		t->hover("#d1");
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(t->get_rect("#d1").get_center());
		mb->set_button_index(MouseButton::LEFT);
		mb->set_pressed(true);
		t->get_view()->gui_input(mb);
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_position(t->get_rect("#d1").get_center() + Vector2(0, 60));
		mm->set_button_mask(MouseButtonMask::LEFT);
		t->get_view()->gui_input(mm);
		t->step();
	});
}

TEST_CASE("[HtmlUI][Leaks] bindings: a model, a list that changes, and the view freed with its observers") {
	check_no_leak([]() {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		Array items;
		for (int i = 0; i < 20; i++) {
			Dictionary d;
			d["id"] = i;
			d["name"] = "item " + itos(i);
			items.push_back(d);
		}
		Dictionary model;
		model["items"] = items;
		model["title"] = "Inventory";
		view->set_model(model);
		view->load_html_string("<body><h1 bind:text='title'></h1><ul><template bind:for='it in items' bind:key='it.id'><li class='r' bind:text='it.name'></li></template></ul></body>");
		view->update_now();
		items.remove_at(3);
		Dictionary added;
		added["id"] = 99;
		added["name"] = "new";
		items.push_back(added);
		model["title"] = "Changed";
		view->notify_changed("");
		view->update_now();
		memdelete(view);
	});
}

TEST_CASE("[HtmlUI][Leaks] components, scripted and not, and their registration") {
	GDScriptLanguage::get_singleton()->init();
	const bool was = ScriptServer::is_scripting_enabled();
	ScriptServer::set_scripting_enabled(true);
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlComponent\nvar n = 0\nfunc _ready(_h):\n\tn += 1\n");
	REQUIRE(script->reload() == OK);
	HtmlView::register_component_source("leak-slot", "<span class='c'>slot</span><godot-slot></godot-slot>");
	HtmlView::register_component_source("leak-script", "<b class='s'>x</b>", script);
	check_no_leak([]() {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->load_html_string("<body><leak-slot>kids</leak-slot><leak-script></leak-script><leak-slot><leak-script></leak-script></leak-slot></body>");
		view->update_now();
		view->get_body()->set_inner_html("<leak-script></leak-script>");
		view->update_now();
		memdelete(view);
	});
	HtmlView::unregister_component("leak-slot");
	HtmlView::unregister_component("leak-script");
	ScriptServer::set_scripting_enabled(was);
	script.unref();
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Leaks] testers own their view and give it back") {
	check_no_leak([]() {
		Ref<HtmlUITester> t = HtmlUITester::from_html(PAGE, Vector2(400, 400));
		t->set_print_failures(false);
		t->click("#open");
		t->type_text("abc", "#in");
		t->wait_for("#fade", 1.0);
		t->assert_text("#open", "open");
		t->assert_exists(".nothing"); // a failure, with its outline
		t->settle();
	});
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][HtmlUI][Leaks] the editor preview: open, reload from disk, change text, close") {
	const String file = "user://html_ui_leak_test.html";
	const String text_a = "<body><div id='a'><p>one</p></div></body>";
	const String text_b = "<body><div id='b'><p>two</p><ul><li>x</li><li>y</li></ul></div></body>";
	TestHtmlUIUserDir::ensure();
	check_no_leak([&]() {
		{
			Ref<FileAccess> f = FileAccess::open(file, FileAccess::WRITE);
			f->store_string(text_a);
		}
		HtmlUIEditor *editor = memnew(HtmlUIEditor);
		Ref<Resource> doc;
		doc.instantiate();
		doc->set_path(file, true);
		editor->edit_document(doc);
		for (int i = 0; i < 4; i++) {
			editor->call("set_file_text", file, i % 2 ? text_a : text_b);
		}
		editor->clear_document();
		memdelete(editor);
		// The Styles pane frees its old rows with queue_free() (a row may be the one whose signal rebuilt it); in the editor the next
		// frame deletes them, so one frame runs here too, or they count as a leak.
		SceneTree::get_singleton()->process(0);
	},
			20);
}
#endif

} // namespace TestHtmlUILeaks
