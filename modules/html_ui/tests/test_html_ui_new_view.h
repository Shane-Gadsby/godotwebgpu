/**************************************************************************/
/*  test_html_ui_new_view.h                                               */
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
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_perf.h"
#include "modules/html_ui/view/html_view.h"

// A view made while the game runs (Tuckr's flying ghost: a view of a few elements made in code, given a size, added to the scene, bound
// to a model that is filled in after it was made) does its work once. It used to run the whole pipeline twice before its first frame:
// asking for its minimum size at construction ran an update at 0 x 0 outside the tree, and entering the tree, a new size and a theme
// that might have changed went through every stage again (task 534).

namespace TestHtmlUINewView {

using namespace HtmlUI;

static const String DIR = "user://html_ui_new_view";

// Tuckr's pages are a document linking two style sheets that are shared by every view of it: the project's theme (a palette of custom
// properties, a font face, a few rules) and the page's own.
static void write_text(const String &p_name, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(DIR.path_join(p_name), FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

// Returns the font the pages share: held by the caller for as long as it makes views, as an exported project's resources are.
static Ref<FontFile> write_fixture() {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(DIR));
	String theme = "@font-face { font-family: \"Custombet\"; src: url(\"font.ttf\"); font-weight: 400; }\n@font-face { font-family: \"Custombet\"; src: url(\"font.ttf\"); font-weight: 700; }\nhtml {\n";
	for (int i = 1; i <= 42; i++) {
		theme += vformat("\t--palette-%d: #%02x%02x%02x;\n", i, i * 5, 255 - i * 4, i * 3);
	}
	theme += "}\nhtml {\n\t--game-font: \"Custombet\";\n\t--food-stroke: drop-shadow(1px 0 var(--palette-1)) drop-shadow(-1px 0 var(--palette-1)) drop-shadow(0 1px var(--palette-1)) drop-shadow(0 -1px var(--palette-1));\n\t--outline-colour: var(--palette-6);\n}\n";
	theme += "html, body { margin: 0; padding: 0; font-family: \"Custombet\"; }\n.button { padding: 14px 10px 6px; border: 1px solid var(--palette-39); border-radius: 6px; background-color: var(--palette-5); cursor: pointer; transition: all 60ms ease-in-out; width: 200px; color: var(--palette-36); font-family: var(--game-font); font-size: 32px; line-height: 1; text-transform: uppercase; }\n.button:hover { border-color: var(--palette-3); background-color: var(--palette-39); }\n.button:active, .button:active:hover { background-color: var(--palette-37); }\n";
	write_text("theme.css", theme);
	String ghost_css = R"(.ghost { display: flex; align-items: center; justify-content: center; height: 100vh; animation: ghost-fade 700ms linear forwards; }
.ghost.held { opacity: 0.7; animation: none; }
.ghost-food { position: relative; top: 0.1px; left: 0.1px; width: 35px; height: 35px; image-rendering: pixelated; filter: var(--food-stroke); }
.ghost-money { color: var(--palette-21); font-family: var(--game-font); font-size: 32px; font-weight: bold; white-space: nowrap; filter: var(--food-stroke); }
@keyframes ghost-fade { 0%, 85% { opacity: 0.7; } 100% { opacity: 0.2; } })";
	if (OS::get_singleton()->has_environment("GHOST_NOANIM")) { // for telling what the animation costs
		ghost_css = ghost_css.replace("animation: ghost-fade 700ms linear forwards;", "");
	}
	write_text("ghost.css", ghost_css + "\n");
	write_text("ghost.html", R"(<!DOCTYPE html>
<html lang="en">
<head>
	<meta charset="utf-8">
	<title>Ghost</title>
	<link rel="stylesheet" href="theme.css">
	<link rel="stylesheet" href="ghost.css">
</head>
<body>
<div class="ghost" bind:class.held="isHeld">
	<img class="ghost-food" bind:if="food" bind:attr.src="food.texture.resource_path" alt="">
	<span class="ghost-money" bind:if="not food">+${{ money }}</span>
</div>
</body>
</html>)");
	Ref<Image> img = Image::create_empty(35, 35, false, Image::FORMAT_RGBA8);
	img->fill(Color(0.9, 0.5, 0.2));
	img->save_png(DIR.path_join("food.png"));
	Ref<FileAccess> in = FileAccess::open("modules/html_ui/tests/fonts/TestLineGap.ttf", FileAccess::READ);
	REQUIRE(in.is_valid());
	Ref<FileAccess> out = FileAccess::open(DIR.path_join("font.ttf"), FileAccess::WRITE);
	out->store_buffer(in->get_buffer(in->get_length()));
	out.unref();
	// An exported project holds its fonts as imported resources that the resource cache shares between views.
	Ref<FontFile> font;
	font.instantiate();
	REQUIRE(font->load_dynamic_font(DIR.path_join("font.ttf")) == OK);
	font->set_path(DIR.path_join("font.ttf"));
	return font;
}

static Dictionary make_model(bool p_food) {
	Dictionary model;
	model["money"] = 5;
	model["isHeld"] = false;
	if (p_food) {
		Dictionary texture;
		texture["resource_path"] = DIR.path_join("food.png");
		Dictionary food;
		food["texture"] = texture;
		model["food"] = food;
	} else {
		model["food"] = Variant(); // (an unset name is an error in the console, not a missing food)
	}
	return model;
}

static uint64_t serial_of(HtmlView *p_view) {
	return (uint64_t)(int64_t)p_view->get_paint_stats()["updates"];
}

// Made as Tuckr's Ghost makes itself (a document, a model, a size), then filled in and added to the scene the way the game does it.
static HtmlView *make_ghost(bool p_food = true, float p_width = 100) {
	HtmlView *view = memnew(HtmlView);
	Ref<FileAccess> f = FileAccess::open(DIR.path_join("ghost.html"), FileAccess::READ);
	view->load_html_string(f->get_as_text(), DIR.path_join("ghost.html"));
	Dictionary model = make_model(false);
	view->set_model(model);
	view->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	view->set_size(Size2(p_width, 45));
	if (p_food) {
		model["food"] = make_model(true)["food"];
		view->notify_changed("food");
	}
	SceneTree::get_singleton()->get_root()->add_child(view);
	return view;
}

TEST_CASE("[SceneTree][HtmlUI][NewView] a view made during play settles after one full update") {
	const Ref<FontFile> font = write_fixture();
	HtmlView *view = make_ghost();
	// Its first frame.
	SceneTree::get_singleton()->process(0.016);
	const uint64_t after_first_frame = serial_of(view);
	const Dictionary first = view->get_update_timings();
	MESSAGE("updates before and in its first frame: ", after_first_frame, "; first frame style ", first["style"], " us, sheets ", first["sheets"], " us");
	// The animation keeps asking for frames, but a frame with nothing to do does little: no stage but the animated style runs.
	for (int i = 0; i < 3; i++) {
		SceneTree::get_singleton()->process(0.016);
	}
	const Dictionary later = view->get_update_timings();
	CHECK_MESSAGE(after_first_frame == 1, "the pipeline ran ", after_first_frame, " times before the first frame was drawn");
	CHECK(int64_t(later["sheets"]) < 100); // (microseconds: the sheets are not collected again)
	CHECK(int64_t(later["layout"]) < 100);
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][NewView] a size that changes by float rounding is not a resize") {
	const Ref<FontFile> font = write_fixture();
	HtmlView *view = make_ghost(false);
	for (int i = 0; i < 4; i++) {
		SceneTree::get_singleton()->process(0.016);
	}
	// A control that translate_to() moves has its size derived from its offsets again: 1e-5 px a frame. The page is 100vh tall, so a
	// resize would restyle, lay out and paint it all.
	// (The animation runs a cheap update every frame; what a resize adds is a display list and a paint. A frame that builds neither
	// reports 0 us for both: it used to report a 1 us paint when the clock ticked between two reads, which failed this on a loaded PC, task 569.)
	int64_t rebuilt = 0;
	for (int i = 0; i < 6; i++) {
		view->set_size(Size2(100.0f + (i % 2) * 0.00002f, 45.0f));
		SceneTree::get_singleton()->process(0.016);
		const Dictionary t = view->get_update_timings();
		rebuilt += int64_t(t["display_list"]) + int64_t(t["paint"]);
	}
	CHECK_MESSAGE(rebuilt == 0, "rounding noise in the size rebuilt the page for ", rebuilt, " us");
	// ... and a real resize still is.
	view->set_size(Size2(100.0f, 60.0f));
	SceneTree::get_singleton()->process(0.016);
	const Dictionary t = view->get_update_timings();
	CHECK(int64_t(t["display_list"]) + int64_t(t["paint"]) > 0);
	CHECK(view->query_selector(".ghost")->get_bounding_rect().size.y == doctest::Approx(60.0f));
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][NewView] a view made during play: the answers a game asks of it are the same") {
	const Ref<FontFile> font = write_fixture();
	// What the pipeline gave before it ran once: the view's size (the content's width wins over a smaller size given) and where the
	// content sits in it, with a picture and with the money.
	struct Case {
		bool food;
		float width;
		Size2 size;
		Rect2 rect;
		const char *selector;
	};
	const Case cases[] = {
		{ true, 100, Size2(100, 45), Rect2(32.6, 5.1, 35, 35), ".ghost-food" },
		{ false, 100, Size2(100, 45), Rect2(22.5, -0.5, 55, 46), ".ghost-money" }, // (food is null: the picture is not there, only the money, centred)
		{ false, 20, Size2(55, 45), Rect2(0, -0.5, 55, 46), ".ghost-money" }, // given less than its content needs: the content wins
	};
	for (const Case &c : cases) {
		HtmlView *view = make_ghost(c.food, c.width);
		SceneTree::get_singleton()->process(0.016);
		const Ref<HtmlElement> element = view->query_selector(c.selector);
		REQUIRE(element.is_valid());
		const Rect2 rect = element->get_bounding_rect();
		MESSAGE(c.selector, " given ", c.width, ": size ", view->get_size(), " rect ", rect);
		CHECK(view->get_size() == c.size);
		CHECK_MESSAGE(rect.is_equal_approx(c.rect), c.selector, " at ", rect, " not ", c.rect);
		SceneTree::get_singleton()->get_root()->remove_child(view);
		memdelete(view);
	}
}

// A second ghost links the same two sheet files as the first, so it reads the index the first one made instead of indexing them again
// (task 564), and still looks the same.
TEST_CASE("[SceneTree][HtmlUI][NewView] a second view of the page reads the index of the first") {
	const Ref<FontFile> font = write_fixture();
	const uint64_t builds = HtmlUI::StyleEngine::get_shared_index_builds_for_test();
	const uint64_t hits = HtmlUI::StyleEngine::get_shared_index_hits_for_test();
	HtmlView *first = make_ghost();
	SceneTree::get_singleton()->process(0.016);
	HtmlView *second = make_ghost();
	SceneTree::get_singleton()->process(0.016);
	HtmlView *third = make_ghost(false);
	SceneTree::get_singleton()->process(0.016);
	CHECK_MESSAGE(HtmlUI::StyleEngine::get_shared_index_builds_for_test() == builds + 1, "the first view indexed the sheets once: ", HtmlUI::StyleEngine::get_shared_index_builds_for_test() - builds);
	CHECK_MESSAGE(HtmlUI::StyleEngine::get_shared_index_hits_for_test() >= hits + 2, "the others took that index: ", HtmlUI::StyleEngine::get_shared_index_hits_for_test() - hits);
	const Ref<HtmlElement> a = first->query_selector(".ghost-food");
	const Ref<HtmlElement> b = second->query_selector(".ghost-food");
	REQUIRE(a.is_valid());
	REQUIRE(b.is_valid());
	CHECK(a->get_bounding_rect() == b->get_bounding_rect());
	CHECK(a->get_computed_style("filter") == b->get_computed_style("filter"));
	CHECK(first->get_size() == second->get_size());
	for (HtmlView *v : { first, second, third }) {
		SceneTree::get_singleton()->get_root()->remove_child(v);
		memdelete(v);
	}
}

TEST_CASE("[SceneTree][HtmlUI][NewView][.] cost of making a view during play") {
	const Ref<FontFile> font = write_fixture();
#if defined(__linux__) && !defined(__ANDROID__)
	const String prof_out = OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT");
	if (!prof_out.is_empty()) {
		Vector<HtmlView *> live;
		TestHtmlUIPerf::profile_fn([&](int p_iter) {
			HtmlView *view = make_ghost();
			SceneTree::get_singleton()->process(0.016);
			live.push_back(view);
			if (live.size() > 8) {
				SceneTree::get_singleton()->get_root()->remove_child(live[0]);
				memdelete(live[0]);
				live.remove_at(0);
			}
		},
				prof_out);
		for (HtmlView *v : live) {
			SceneTree::get_singleton()->get_root()->remove_child(v);
			memdelete(v);
		}
		return;
	}
#endif
	const int count = 300;
	Vector<HtmlView *> views;
	uint64_t made = 0, frames = 0;
	for (int i = 0; i < count; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		HtmlView *view = make_ghost();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		SceneTree::get_singleton()->process(0.016);
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		made += t1 - t0;
		frames += t2 - t1;
		views.push_back(view);
		if (views.size() > 8) {
			SceneTree::get_singleton()->get_root()->remove_child(views[0]);
			memdelete(views[0]);
			views.remove_at(0);
		}
	}
	MESSAGE("made+added: ", made / count, " us; first frame: ", frames / count, " us");
	MESSAGE("index builds ", HtmlUI::StyleEngine::get_shared_index_builds_for_test(), ", views that took one ", HtmlUI::StyleEngine::get_shared_index_hits_for_test());
	// What a frame costs while the ghosts fly: eight views, each animating its opacity.
	SceneTree::get_singleton()->process(0.016);
	uint64_t steady = 0;
	for (int i = 0; i < 100; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		SceneTree::get_singleton()->process(0.016);
		steady += OS::get_singleton()->get_ticks_usec() - t0;
	}
	MESSAGE("a frame with ", views.size(), " animating ghosts: ", steady / 100.0, " us");
	for (HtmlView *v : views) {
		SceneTree::get_singleton()->get_root()->remove_child(v);
		memdelete(v);
	}
}

// The timing job of task 625 (bq, machine media). Set HTMLUI_BENCH=1 to run it for real: it prints `BENCH {...}`, microseconds, the median
// and 90th percentile of one spawn of a ghost (made, sized, added, its first frame drawn, and the one it replaces freed), eight alive at a
// time as the flying row has them. Without HTMLUI_BENCH a few rounds run as a test.
TEST_CASE("[SceneTree][HtmlUI][NewView][NewViewBench] benchmark: the cost of one spawned ghost (task 625)") {
	const bool real = OS::get_singleton()->has_environment("HTMLUI_BENCH");
	const Ref<FontFile> font = write_fixture();
	const int warmup = real ? 100 : 4;
	const int count = real ? 1500 : 12;
	Vector<HtmlView *> live;
	Vector<double> cycle, first_frame;
	for (int i = 0; i < warmup + count; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		HtmlView *view = make_ghost(i % 2 == 0);
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		SceneTree::get_singleton()->process(0.016);
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		live.push_back(view);
		if (live.size() > 8) {
			SceneTree::get_singleton()->get_root()->remove_child(live[0]);
			memdelete(live[0]);
			live.remove_at(0);
		}
		const uint64_t t3 = OS::get_singleton()->get_ticks_usec();
		if (i >= warmup) {
			cycle.push_back(double(t3 - t0));
			first_frame.push_back(double(t2 - t1));
		}
	}
	for (HtmlView *v : live) {
		SceneTree::get_singleton()->get_root()->remove_child(v);
		memdelete(v);
	}
	cycle.sort();
	first_frame.sort();
	if (real) {
		print_line(vformat("BENCH {\"spawn\":{\"p50\":%d,\"p90\":%d},\"first_frame\":{\"p50\":%d}}", (int64_t)cycle[cycle.size() / 2], (int64_t)cycle[cycle.size() * 9 / 10], (int64_t)first_frame[first_frame.size() / 2]));
	}
}

// Tuckr's inventory bar: a grid of two flex rows of food (a picture and a count each, both outlined by a filter), where a ghost landing
// changes one count.
TEST_CASE("[SceneTree][HtmlUI][NewView][.] one count changes in an inventory bar") {
	const Ref<FontFile> font = write_fixture();
	write_text("bar.css", R"(.inventory-bar { box-sizing: border-box; display: grid; grid-template-columns: minmax(0, 1fr) 3px minmax(0, 1fr); width: 1147px; height: 69px; margin: 11px auto 0; padding: 11px 11px 0; image-rendering: pixelated; }
.inventory-side { display: flex; align-items: center; padding: 0 8px; }
.inventory-divider { margin: 4px 0 8px; background: var(--palette-36); }
.inventory-item { position: relative; flex: 0 1 56px; min-width: 0; height: 56px; }
.inventory-icon { position: absolute; top: 6.6px; left: calc(50% - 17.9px); width: 35px; height: 35px; filter: var(--food-stroke); }
.inventory-count { position: absolute; right: 0; bottom: -1px; color: var(--palette-36); font-family: var(--game-font); font-size: 24px; font-weight: bold; line-height: 1; filter: drop-shadow(2px 0 var(--palette-4)) drop-shadow(-2px 0 var(--palette-4)) drop-shadow(0 2px var(--palette-4)) drop-shadow(0 -2px var(--palette-4)); }
)");
	String items;
	for (int i = 0; i < 12; i++) {
		items += vformat("<div class='inventory-item'><img class='inventory-icon' src='%s'><span class='inventory-count'>%d</span></div>\n", DIR.path_join("food.png"), i);
	}
	String html = "<!DOCTYPE html><html><head><link rel='stylesheet' href='theme.css'><link rel='stylesheet' href='bar.css'></head><body><div class='inventory-bar'><div class='inventory-side'>" + items + "</div><div class='inventory-divider'></div><div class='inventory-side'>" + items + "</div></div></body></html>";
	HtmlView *view = memnew(HtmlView);
	view->load_html_string(html, DIR.path_join("bar.html"));
	view->set_size(Size2(1195, 80));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->update_now();
	TypedArray<HtmlElement> counts = view->query_selector_all(".inventory-count");
	REQUIRE(counts.size() == 24);
	uint64_t layout = 0, list = 0, paint = 0, style = 0;
	const int rounds = 300;
	uint64_t total = 0;
	for (int i = 0; i < rounds; i++) {
		Ref<HtmlElement> c = counts[i % 24];
		c->set_text_content(itos(100 + i));
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		total += OS::get_singleton()->get_ticks_usec() - t0;
		const Dictionary t = view->get_update_timings();
		style += (int64_t)t["style"];
		layout += (int64_t)t["layout"];
		list += (int64_t)t["display_list"];
		paint += (int64_t)t["paint"];
	}
	MESSAGE("a count changes: update ", total / rounds, " us: style ", style / rounds, ", layout ", layout / rounds, ", display list ", list / rounds, ", paint ", paint / rounds);
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

// Eight ghosts in flight, frames 16 ms of real time apart (their animation runs on the clock): what one frame costs.
TEST_CASE("[SceneTree][HtmlUI][NewView][.] a frame while ghosts fly") {
	const Ref<FontFile> font = write_fixture();
	Vector<HtmlView *> views;
	for (int i = 0; i < 8; i++) {
		views.push_back(make_ghost(i % 2 == 0));
		views[i]->set_position(Vector2(i * 10, 0));
	}
	Control *target = memnew(Control); // where they fly to, as the game's inventory bar is
	target->set_position(Vector2(900, 10));
	target->set_size(Size2(50, 50));
	SceneTree::get_singleton()->get_root()->add_child(target);
	for (HtmlView *v : views) {
		Dictionary options;
		options["from"] = Vector2(100, 300);
		options["duration"] = 0.7;
		options["easing"] = "ease-in-quad";
		v->call("translate_to", target, options);
	}
	SceneTree::get_singleton()->process(0.016);
	uint64_t total = 0;
	int frames = 0;
	auto frame = [&]() {
		OS::get_singleton()->delay_usec(16000);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		SceneTree::get_singleton()->process(0.016);
		total += OS::get_singleton()->get_ticks_usec() - t0;
		frames++;
	};
#if defined(__linux__) && !defined(__ANDROID__)
	const String prof_out = OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT");
	if (!prof_out.is_empty()) {
		TestHtmlUIPerf::profile_fn([&](int p_iter) { frame(); }, prof_out);
	} else
#endif
	{
		String line;
		for (int i = 0; i < 40; i++) { // 640 ms of the 700 ms they live
			const uint64_t before = total;
			frame();
			const Dictionary t = views[0]->get_update_timings();
			line += vformat(" %d[%d:%d/%d/%d/%d]", int(total - before), int(views[0]->get_paint_stats()["updates"]), int64_t(t["style"]), int64_t(t["layout"]), int64_t(t["display_list"]), int64_t(t["paint"]));
		}
		MESSAGE("frame us [updates:style/layout/list/paint of ghost 0]:", line);
		MESSAGE("a frame with 8 ghosts flying: ", total / double(frames), " us");
	}
	SceneTree::get_singleton()->get_root()->remove_child(target);
	memdelete(target);
	for (HtmlView *v : views) {
		SceneTree::get_singleton()->get_root()->remove_child(v);
		memdelete(v);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// A page that reads the viewport is styled once (task 575). set_size() asks the view for its minimum size before it has the new size,
// and that first measurement used to style the whole page at 0 x 0; the first frame then saw the real size and styled it all again.

static const char *VIEWPORT_PAGE_CSS = R"(html, body { margin: 0; }
.a { height: 100vh; background-color: #aa0000; }
.b { width: 50vw; font-size: 10vh; height: 2em; margin-top: 3vmin; background-color: #00aa00; }
.c { height: 4px; background-color: #111111; }
@media (min-width: 80px) { .c { background-color: #0000aa; } }
@media (orientation: landscape) { .c { width: 20px; } }
.wrap { container-type: inline-size; width: 60vw; }
.d { height: 5px; }
@container (min-width: 50px) { .d { background-color: #aaaa00; height: 7px; } }
.e { font-size: calc(1vmax * 25); padding-left: 1em; }
.e span { display: block; height: 1em; background-color: #00aaaa; })";

static const char *VIEWPORT_PAGE_BODY = "<div class='a'></div><div class='b'></div><div class='c'></div><div class='wrap'><div class='d'></div></div><div class='e'><span>x</span></div>";

// The pages that count: no container query (a container's size is known only after a layout, so such a page is styled again for it, a
// restyle that has nothing to do with the viewport).
static const char *COUNT_PAGE_BODY = "<div class='a'></div><div class='b'></div><div class='c'></div><div class='e'><span>x</span></div>";
static const char *COUNT_PAGE_CSS = R"(html, body { margin: 0; }
.a { height: 100vh; background-color: #aa0000; }
.b { width: 50vw; font-size: 10vh; height: 2em; margin-top: 3vmin; background-color: #00aa00; }
.c { height: 4px; background-color: #111111; }
@media (min-width: 80px) { .c { background-color: #0000aa; } }
.e { font-size: calc(1vmax * 25); padding-left: 1em; }
.e span { display: block; height: 1em; background-color: #00aaaa; })";
static const char *COUNT_PLAIN_CSS = R"(html, body { margin: 0; }
.a { height: 45px; background-color: #aa0000; }
.b { width: 50px; font-size: 4.5px; height: 2em; margin-top: 1.35px; background-color: #00aa00; }
.c { height: 4px; background-color: #0000aa; }
.e { font-size: 25px; padding-left: 1em; }
.e span { display: block; height: 1em; background-color: #00aaaa; })";

// A view made as the game makes one: a document, then set_size() (which asks for the minimum size), then added to the tree.
// With p_measure_first, the minimum size is asked for before the size is given: measured at 0 x 0, as every view used to be.
static HtmlView *make_page(const String &p_body, const String &p_css, bool p_measure_first, const Size2 &p_size = Size2(100, 45)) {
	HtmlView *view = memnew(HtmlView);
	view->load_html_string("<!DOCTYPE html><html><head><style>" + p_css + "</style></head><body>" + p_body + "</body></html>", DIR.path_join("page.html"));
	view->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	if (p_measure_first) {
		(void)view->get_combined_minimum_size();
	}
	view->set_size(p_size);
	SceneTree::get_singleton()->get_root()->add_child(view);
	return view;
}

static void free_page(HtmlView *p_view) {
	SceneTree::get_singleton()->get_root()->remove_child(p_view);
	memdelete(p_view);
}

static bool same_ops(const DisplayList &p_a, const DisplayList &p_b) {
	if (p_a.ops.size() != p_b.ops.size()) {
		return false;
	}
	for (int i = 0; i < p_a.ops.size(); i++) {
		const PaintOp &a = p_a.ops[i];
		const PaintOp &b = p_b.ops[i];
		if (a.type != b.type || a.shape.rect != b.shape.rect || a.color != b.color || a.x().opacity != b.x().opacity || a.x().transform != b.x().transform || a.src_rect != b.src_rect) {
			return false;
		}
		for (int j = 0; j < 4; j++) {
			if (a.border_widths[j] != b.border_widths[j]) {
				return false;
			}
		}
	}
	return true;
}

TEST_CASE("[SceneTree][HtmlUI][NewView] a page that reads the viewport is styled once, as one that does not") {
	const Ref<FontFile> font = write_fixture();
	// The style pass that set_size() asked for (the minimum size): every element once. Nothing may style them again in the first frame.
	HtmlView *plain = make_page(COUNT_PAGE_BODY, COUNT_PLAIN_CSS, false);
	const uint64_t pass = plain->get_style_engine().get_restyled_element_count();
	CHECK(pass > 0);
	CHECK_FALSE(plain->get_style_engine().is_viewport_height_dependent());
	SceneTree::get_singleton()->process(0.016);
	CHECK_MESSAGE(plain->get_style_engine().get_restyled_element_count() == pass, "a page that reads nothing of the viewport restyled ", plain->get_style_engine().get_restyled_element_count() - pass, " elements in its first frame");

	HtmlView *view = make_page(COUNT_PAGE_BODY, COUNT_PAGE_CSS, false);
	CHECK(view->get_style_engine().get_restyled_element_count() == pass);
	SceneTree::get_singleton()->process(0.016);
	CHECK(view->get_style_engine().is_viewport_height_dependent()); // (the page does read the viewport)
	CHECK_MESSAGE(view->get_style_engine().get_restyled_element_count() == pass, "a page that reads the viewport restyled ", view->get_style_engine().get_restyled_element_count() - pass, " elements in its first frame");

	// The control: measured at 0 x 0 first, the page is styled in full again when the frame sees its size.
	HtmlView *twice = make_page(COUNT_PAGE_BODY, COUNT_PAGE_CSS, true);
	SceneTree::get_singleton()->process(0.016);
	CHECK(twice->get_style_engine().get_restyled_element_count() == 2 * pass);
	free_page(plain);
	free_page(view);
	free_page(twice);
}

TEST_CASE("[SceneTree][HtmlUI][NewView] a page made at the size it is given has the styles and the picture of one measured at 0 x 0 first") {
	const Ref<FontFile> font = write_fixture();
	HtmlView *once = make_page(VIEWPORT_PAGE_BODY, VIEWPORT_PAGE_CSS, false);
	HtmlView *twice = make_page(VIEWPORT_PAGE_BODY, VIEWPORT_PAGE_CSS, true);
	SceneTree::get_singleton()->process(0.016);
	const char *selectors[] = { "html", "body", ".a", ".b", ".c", ".wrap", ".d", ".e", ".e span" };
	auto compare = [&](const String &p_when, const Size2 &p_size) {
		// (the values are the ones of the size the view has, not only equal to each other: a view never gets less than its content needs)
		CHECK_MESSAGE(once->get_size().x >= p_size.x - 0.01f, p_when);
		for (HtmlView *v : { once, twice }) {
			CHECK_MESSAGE(v->query_selector(".a")->get_bounding_rect().size.y == doctest::Approx(v->get_size().y), p_when);
			CHECK_MESSAGE(v->query_selector(".b")->get_bounding_rect().size.x == doctest::Approx(v->get_size().x / 2.0f), p_when);
			CHECK_MESSAGE(v->get_computed_style(v->query_selector(".e"), "font-size").to_float() == doctest::Approx(MAX(v->get_size().x, v->get_size().y) / 4.0f), p_when); // calc(1vmax * 25)
		}
		for (const char *selector : selectors) {
			Ref<HtmlElement> a = once->query_selector(selector);
			Ref<HtmlElement> b = twice->query_selector(selector);
			REQUIRE(a.is_valid());
			REQUIRE(b.is_valid());
			const Dictionary sa = once->get_computed_styles(a);
			const Dictionary sb = twice->get_computed_styles(b);
			CHECK_MESSAGE(sa.size() > 50, selector);
			CHECK_MESSAGE(Variant(sa).hash() == Variant(sb).hash(), p_when, ": computed styles of ", selector, " differ");
			CHECK_MESSAGE(a->get_bounding_rect() == b->get_bounding_rect(), p_when, ": the box of ", selector, " differs");
		}
		CHECK_MESSAGE(same_ops(once->get_display_list(), twice->get_display_list()), p_when, ": the display lists differ");
	};
	// The values are the real ones for the size: 100 x 45.
	CHECK(once->query_selector(".a")->get_bounding_rect().size.y == doctest::Approx(45.0f));
	CHECK(once->query_selector(".b")->get_bounding_rect().size.x == doctest::Approx(50.0f));
	CHECK(once->query_selector(".b")->get_bounding_rect().size.y == doctest::Approx(9.0f));
	CHECK(once->query_selector(".d")->get_bounding_rect().size.y == doctest::Approx(7.0f)); // the container query
	CHECK(once->get_computed_style(once->query_selector(".c"), "background-color") == "rgb(0, 0, 170)"); // the media query
	compare("first frame", Size2(100, 45));
	// A later real resize: the same.
	for (const Size2 size : { Size2(60, 30), Size2(200, 120), Size2(100, 45) }) {
		once->set_size(size);
		twice->set_size(size);
		SceneTree::get_singleton()->process(0.016);
		compare(vformat("resized to %s", size), size);
	}
	free_page(once);
	free_page(twice);
}

TEST_CASE("[SceneTree][HtmlUI][NewView] a page given more room than the size asked for is styled for the size it gets") {
	const Ref<FontFile> font = write_fixture();
	// Wider content than the size given: the view grows to the content (its minimum width), so the frame's viewport is not the size set_size() was given.
	const String body = "<div class='w'></div><div class='v'></div>";
	const String css = "html, body { margin: 0; } .w { width: 90px; height: 1px; } .v { width: 50vw; height: 10vh; }";
	HtmlView *once = make_page(body, css, false, Size2(20, 40));
	HtmlView *twice = make_page(body, css, true, Size2(20, 40));
	SceneTree::get_singleton()->process(0.016);
	CHECK(once->get_size().x == doctest::Approx(90.0f));
	CHECK(twice->get_size().x == doctest::Approx(90.0f));
	CHECK(once->query_selector(".v")->get_bounding_rect().size == twice->query_selector(".v")->get_bounding_rect().size);
	CHECK(once->query_selector(".v")->get_bounding_rect().size.x == doctest::Approx(45.0f));
	CHECK(once->query_selector(".v")->get_bounding_rect().size.y == doctest::Approx(4.0f));
	CHECK(once->get_computed_styles(once->query_selector(".v")).hash() == twice->get_computed_styles(twice->query_selector(".v")).hash());
	free_page(once);
	free_page(twice);
}

} // namespace TestHtmlUINewView
