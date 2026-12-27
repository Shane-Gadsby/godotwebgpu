/**************************************************************************/
/*  test_html_ui_gallery.h                                                */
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

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_gallery.h"
#include "modules/html_ui/editor/html_ui_gallery_dock.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The gallery (editor/html_ui_gallery.h, task 656): a folder of pages turned into cells, a cell applied to a view (the state, look, scheme
// and text scale), the golden compare, and the dock that draws them. The picture side needs a window and is held by
// modules/html_ui/tests/gallery/run.sh; these tests need none.

namespace TestHtmlUIGallery {

template <typename... Args>
static Array list_of(Args... p_args) {
	Array a;
	(a.push_back(Variant(p_args)), ...);
	return a;
}

static String make_folder(const String &p_name) {
	TestHtmlUIUserDir::ensure();
	const String dir = OS::get_singleton()->get_user_data_dir().path_join("gallery_" + p_name);
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

static void write(const String &p_path, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

// A kit in miniature: two screens (one with something to act on, one without), a component with its sample page and one without, a
// styles/ folder, and a page with rules for the dark scheme.
static String make_kit(const String &p_name) {
	const String root = make_folder(p_name);
	write(root.path_join("tokens.css"), "body { margin: 0; background: #fff; color: #111; } button { color: #123456; background: #eee; }");
	write(root.path_join("styles/loud.css"), "button { color: #ff0000; }");
	write(root.path_join("styles/quiet.css"), "button { color: #00aa00; }");
	write(root.path_join("screens/menu.html"),
			"<!DOCTYPE html><html><head><title>Main menu</title><link rel='stylesheet' href='../tokens.css'></head>"
			"<body><h1>Menu</h1><button id='play' autofocus>Play</button><button id='quit'>Quit</button>"
			"<span id='who' bind:text='player.name'>x</span>"
			"<script type='application/json' id='html-sample-model'>{\"player\": {\"name\": \"Sample\"}}</script></body></html>");
	write(root.path_join("screens/credits.html"),
			"<!DOCTYPE html><html><head><title>Credits</title><link rel='stylesheet' href='../tokens.css'></head><body><p>Thanks</p></body></html>");
	write(root.path_join("components/ui-chip.html"), "<span class='chip'>{{ 'chip' }}</span>");
	write(root.path_join("components/ui-chip.sample.html"),
			"<!DOCTYPE html><html><head><link rel='stylesheet' href='../tokens.css'></head><body><button id='c'>Chip</button></body></html>");
	write(root.path_join("components/ui-orphan.html"), "<b>no sample</b>");
	write(root.path_join("themed.html"),
			"<!DOCTYPE html><html><head><style>body { background: #fff; } @media (prefers-color-scheme: dark) { body { background: #000; } }</style></head>"
			"<body><a href='#x' id='lnk'>link</a></body></html>");
	return root;
}

static Dictionary cell_of(HtmlUIGallery &p_gallery, const String &p_id) {
	const TypedArray<Dictionary> all = p_gallery.make_cells();
	for (int i = 0; i < all.size(); i++) {
		const Dictionary c = all[i];
		if (String(c["id"]) == p_id) {
			return c;
		}
	}
	return Dictionary();
}

TEST_CASE("[HtmlUI][Gallery][EditorTools] a folder is read into pages, components with their sample page, styles and variants") {
	const String root = make_kit("scan");
	HtmlUIGallery *g = memnew(HtmlUIGallery);
	CHECK(g->scan(root) == 4);
	CHECK(String(g->get_entry("screens/menu")["kind"]) == "screen");
	CHECK(String(g->get_entry("screens/menu")["title"]) == "Main menu");
	CHECK(String(g->get_entry("components/ui-chip")["kind"]) == "component");
	CHECK(String(g->get_entry("components/ui-chip")["tag"]) == "ui-chip");
	CHECK(String(g->get_entry("themed")["kind"]) == "page");
	CHECK(g->get_entry("components/ui-orphan").is_empty()); // no sample page: a problem, not a page
	CHECK(String(g->get_problems()[0]).contains("ui-orphan"));
	// What a non-rest state acts on: the page's autofocus element, else the first thing to use; nothing on a page of text.
	CHECK(String(g->get_entry("screens/menu")["target"]) == "button#play");
	CHECK(String(g->get_entry("components/ui-chip")["target"]) == "button#c");
	CHECK(String(g->get_entry("themed")["target"]) == "a#lnk");
	CHECK(String(g->get_entry("screens/credits")["target"]).is_empty());
	// The styles/ folder up the tree, and the variants the page's own sheets answer to.
	const PackedStringArray styles = g->get_entry("screens/menu")["styles"];
	CHECK(styles.size() == 2);
	CHECK(styles.has("loud"));
	CHECK(styles.has("quiet"));
	CHECK(PackedStringArray(g->get_entry("screens/menu")["variants"]).is_empty());
	CHECK(bool(g->get_entry("themed")["scheme_aware"]));
	CHECK_FALSE(bool(g->get_entry("screens/menu")["scheme_aware"]));
	CHECK(g->scan(root.path_join("nowhere")) == 0);
	CHECK(g->get_problems().size() == 1);
	memdelete(g);
}

TEST_CASE("[HtmlUI][Gallery][EditorTools] cells: every combination, ids that are file names, and no state with nothing to act on") {
	const String root = make_kit("cells");
	HtmlUIGallery *g = memnew(HtmlUIGallery);
	g->scan(root);
	// All states of all pages: rest for the four, five more for each of the three that have something to act on.
	CHECK(g->make_cells().size() == 4 + 3 * 5);
	Dictionary opts;
	opts["entries"] = list_of("screens/credits");
	CHECK(g->make_cells(opts).size() == 1); // only rest
	opts["entries"] = list_of("screens/menu");
	opts["states"] = list_of("rest", "hover", "nonsense");
	opts["styles"] = list_of("*");
	opts["scales"] = list_of(1.0, 1.5);
	TypedArray<Dictionary> cells = g->make_cells(opts);
	CHECK(cells.size() == 2 * 3 * 2); // (rest, hover) x (as is, loud, quiet) x two scales
	PackedStringArray ids;
	for (int i = 0; i < cells.size(); i++) {
		ids.push_back(Dictionary(cells[i])["id"]);
	}
	CHECK(ids.has("screens/menu/rest"));
	CHECK(ids.has("screens/menu/hover--loud--x1.5"));
	CHECK(ids.has("screens/menu/rest--quiet"));
	CHECK(g->get_golden_path(cells[0], "res://golden/") == String("res://golden/screens/menu/rest.png"));
	// Unknown styles and variants are left out, not drawn as the page's own look.
	opts.erase("scales");
	opts["styles"] = list_of("missing");
	opts["variants"] = list_of("dark");
	CHECK(g->make_cells(opts).is_empty());
	// The standard set: rest in every look and at 1.5 times the text, dark and light for the page with rules for a scheme, the other
	// states in the page's own look.
	const TypedArray<Dictionary> standard = g->make_standard_cells();
	PackedStringArray standard_ids;
	for (int i = 0; i < standard.size(); i++) {
		standard_ids.push_back(Dictionary(standard[i])["id"]);
	}
	CHECK(standard_ids.has("screens/menu/rest--loud"));
	CHECK(standard_ids.has("screens/menu/rest--x1.5"));
	CHECK(standard_ids.has("screens/menu/pad_focus"));
	CHECK(standard_ids.has("themed/rest--dark"));
	CHECK_FALSE(standard_ids.has("screens/menu/rest--dark"));
	CHECK_FALSE(standard_ids.has("screens/credits/hover"));
	CHECK(standard_ids.size() == 9 + 4 + 9 + 11); // menu, credits (no states), chip, themed (dark and light, as the page answers to a scheme)
	memdelete(g);
}

static Ref<HtmlElement> find(HtmlView *p_view, const String &p_selector) {
	return p_view->query_selector(p_selector);
}

TEST_CASE("[HtmlUI][Gallery][EditorTools] a cell puts its state, look, scheme and text scale on the page") {
	const String root = make_kit("apply");
	HtmlUIGallery *g = memnew(HtmlUIGallery);
	g->scan(root);
	const String before_device = HtmlView::get_input_device();
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(640, 360));

	// Rest: nothing is held, the page's sample model fills its bindings, the page's own look.
	Dictionary r = g->apply_cell(view, cell_of(*g, "screens/menu/rest"));
	CHECK(String(r["state"]) == "rest");
	CHECK(int(Dictionary(view->get_forced_state())["node"]) == -1);
	CHECK(view->get_focused_node() == HtmlUI::INVALID_NODE); // the autofocus button is not focused at rest
	CHECK_FALSE(find(view, "#play")->matches(":focus"));
	CHECK(find(view, "#who")->get_text_content() == "Sample");
	CHECK(find(view, "#play")->get_computed_style("color") != "");
	const String own_color = find(view, "#play")->get_computed_style("color");

	// Hover and pressed are held on the page's first thing to use (the autofocus button), not on the one after it.
	r = g->apply_cell(view, cell_of(*g, "screens/menu/hover"));
	CHECK(bool(r["found"]));
	CHECK(String(r["target"]) == "button#play");
	Dictionary forced = view->get_forced_state();
	CHECK(bool(forced["hover"]));
	CHECK_FALSE(bool(forced["active"]));
	CHECK_FALSE(bool(forced["focus"]));
	CHECK(int(forced["node"]) == int(find(view, "#play")->get_node()));
	CHECK(find(view, "#play")->matches(":hover"));
	CHECK_FALSE(find(view, "#quit")->matches(":hover"));
	g->apply_cell(view, cell_of(*g, "screens/menu/pressed"));
	forced = view->get_forced_state();
	CHECK(bool(forced["hover"]));
	CHECK(bool(forced["active"]));
	CHECK(find(view, "#play")->matches(":active"));

	// Focus and pad focus: the same ring, and the pad's glyphs for the second. The input device is the gallery's until it is given back.
	g->apply_cell(view, cell_of(*g, "screens/menu/focus"));
	CHECK(bool(Dictionary(view->get_forced_state())["focus"]));
	CHECK(find(view, "#play")->matches(":focus-visible"));
	CHECK(HtmlView::get_input_device() == "keyboard");
	g->apply_cell(view, cell_of(*g, "screens/menu/pad_focus"));
	CHECK(bool(Dictionary(view->get_forced_state())["focus"]));
	CHECK(HtmlView::get_input_device() == "gamepad");
	g->restore_input_device();
	CHECK(HtmlView::get_input_device() == before_device);

	// Disabled is the attribute, on the target only.
	g->apply_cell(view, cell_of(*g, "screens/menu/disabled"));
	CHECK(find(view, "#play")->has_attribute("disabled"));
	CHECK_FALSE(find(view, "#quit")->has_attribute("disabled"));
	CHECK(find(view, "#play")->matches(":disabled"));

	// A look is a sheet of the folder's styles/ over the page's own; a text scale and a scheme are the view's.
	Dictionary opts;
	opts["entries"] = list_of("screens/menu");
	opts["states"] = list_of("rest");
	opts["styles"] = list_of("loud");
	opts["scales"] = list_of(1.5);
	const TypedArray<Dictionary> styled = g->make_cells(opts);
	REQUIRE(styled.size() == 1);
	g->apply_cell(view, styled[0]);
	CHECK(find(view, "#play")->get_computed_style("color") != own_color);
	CHECK(Math::is_equal_approx(view->get_text_scale(), 1.5f));
	Dictionary dark_opts;
	dark_opts["entries"] = list_of("themed");
	dark_opts["states"] = list_of("rest");
	dark_opts["schemes"] = list_of("dark");
	const TypedArray<Dictionary> dark = g->make_cells(dark_opts);
	REQUIRE(dark.size() == 1);
	g->apply_cell(view, dark[0]);
	CHECK(view->get_color_scheme() == HtmlView::COLOR_SCHEME_DARK);
	const String dark_background = view->get_body()->get_computed_style("background-color");
	g->apply_cell(view, cell_of(*g, "themed/rest"));
	CHECK(view->get_body()->get_computed_style("background-color") != dark_background);
	g->restore_input_device();

	// A cell of a page the gallery does not hold is an empty answer, and inspect_cell() gives the same facts with no view of the caller's.
	Dictionary ghost;
	ghost["entry"] = "nowhere";
	ERR_PRINT_OFF;
	CHECK(g->apply_cell(view, ghost).is_empty());
	ERR_PRINT_ON;
	const Dictionary seen = g->inspect_cell(cell_of(*g, "screens/menu/disabled"));
	CHECK(bool(seen["found"]));
	CHECK(bool(seen["disabled_present"]));
	CHECK(HtmlView::get_input_device() == before_device);
	memdelete(view);
	memdelete(g);
}

TEST_CASE("[HtmlUI][Gallery][EditorTools] compare_cell writes, matches and mismatches a golden under the cell's own id") {
	const String root = make_kit("compare");
	const String golden_dir = make_folder("compare_golden");
	// The first compare wants no golden, and an earlier run that used the same user:// folder left one.
	REQUIRE(DirAccess::open(golden_dir)->erase_contents_recursive() == OK);
	HtmlUIGallery *g = memnew(HtmlUIGallery);
	g->scan(root);
	g->set_output_dir(make_folder("compare_out"));
	const Dictionary cell = cell_of(*g, "screens/menu/hover");
	const Dictionary other = cell_of(*g, "screens/menu/focus");
	Ref<Image> red = Image::create_empty(8, 4, false, Image::FORMAT_RGBA8);
	red->fill(Color(1, 0, 0));
	Ref<Image> blue = Image::create_empty(8, 4, false, Image::FORMAT_RGBA8);
	blue->fill(Color(0, 0, 1));
	CHECK_FALSE(g->compare_cell(cell, red, golden_dir)); // no golden yet
	CHECK(g->get_last_failure().contains("does not exist"));
	CHECK(g->compare_cell(cell, red, golden_dir, 0.0, true)); // written
	CHECK(FileAccess::exists(g->get_golden_path(cell, golden_dir)));
	CHECK(g->compare_cell(cell, red, golden_dir));
	CHECK_FALSE(g->compare_cell(cell, blue, golden_dir));
	CHECK(g->get_last_failure().contains("differ"));
	CHECK(FileAccess::exists(g->get_output_dir().path_join("screens/menu").path_join("hover.actual.png")));
	// Another cell of the page has a golden of its own: the one for hover does not stand for it.
	CHECK_FALSE(g->compare_cell(other, red, golden_dir));
	memdelete(g);
}

struct Counts : public Object {
	int failed = 0;
	int finished = 0;
	int rendered = 0;
	String message;
	void on_failed(const Dictionary &, const String &p_message) {
		failed++;
		message = p_message;
	}
	void on_rendered(const Dictionary &, const Ref<Image> &) { rendered++; }
	void on_finished(int) { finished++; }
};

TEST_CASE("[HtmlUI][Gallery][EditorTools][SceneTree] without a renderer a queued cell fails with a reason, the queue ends and the device is given back") {
	const String root = make_kit("queue");
	HtmlUIGallery *g = memnew(HtmlUIGallery);
	g->scan(root);
	Counts counts;
	g->connect("cell_failed", callable_mp(&counts, &Counts::on_failed));
	g->connect("cell_rendered", callable_mp(&counts, &Counts::on_rendered));
	g->connect("queue_finished", callable_mp(&counts, &Counts::on_finished));
	SceneTree::get_singleton()->get_root()->add_child(g);
	const TypedArray<Dictionary> cells = g->make_cells();
	g->queue_cells(cells);
	CHECK(g->get_queue_size() == cells.size());
	if (DisplayServer::get_singleton()->get_name() == "headless") {
		for (int i = 0; i < cells.size() + 1; i++) {
			g->notification(Node::NOTIFICATION_PROCESS);
		}
		CHECK(counts.failed == cells.size());
		CHECK(counts.rendered == 0);
		CHECK(counts.finished == 1);
		CHECK(counts.message.contains("--headless"));
		CHECK(g->get_queue_size() == 0);
	}
	g->queue_cells(cells);
	g->clear_queue();
	CHECK(g->get_queue_size() == 0);
	SceneTree::get_singleton()->get_root()->remove_child(g);
	memdelete(g);
}

TEST_CASE("[HtmlUI][Gallery][EditorTools][SceneTree] the dock lists the pages and turns its pick lists into cell options") {
	const String root = make_kit("dock");
	HtmlUIGalleryDock *dock = memnew(HtmlUIGalleryDock);
	dock->set_root(root);
	dock->scan_now();
	CHECK(dock->get_gallery()->get_entries().size() == 4);
	const Dictionary options = dock->get_options();
	CHECK(PackedStringArray(options["states"]).size() == 6);
	CHECK_FALSE(options.has("entries")); // all pages
	CHECK(dock->get_gallery()->make_cells(options).size() == 4 + 3 * 5);
	memdelete(dock);
}

} // namespace TestHtmlUIGallery

#endif // TOOLS_ENABLED
