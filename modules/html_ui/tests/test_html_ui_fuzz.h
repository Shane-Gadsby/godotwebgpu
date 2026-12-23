/**************************************************************************/
/*  test_html_ui_fuzz.h                                                   */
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

#include "core/core_globals.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/object.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Fuzzing the HTML parser, the CSS parser, the cascade and layout (modules/html_ui/tests/fuzz/README.md). Every target is a plain
// function over a byte string, so the same code runs three ways:
//
//   - as part of the test suite, replaying tests/fuzz/corpus/regression (what past runs found) and tests/fuzz/corpus/seed when it
//     exists: no fuzzer needed, any compiler;
//   - under libFuzzer, when the engine is built with html_ui_fuzz=yes (clang, usually with use_asan and use_ubsan too) and the run
//     says which target: HTML_UI_FUZZ=layout HTML_UI_FUZZ_ARGS="-max_total_time=600 corpus_dir" godot --headless --test --test-case="*[Fuzz] run*";
//   - from a unit test that calls the function with one input.
//
// The two structured targets read their input as `html 0x1F css 0x1F ops`: the page, the stylesheet, and a string of bytes that is
// a viewport size and then a list of edits to make to the page after the first layout.

namespace TestHtmlUIFuzz {

using namespace HtmlUI;

enum Target {
	TARGET_HTML,
	TARGET_CSS,
	TARGET_CASCADE,
	TARGET_LAYOUT,
	TARGET_COUNT,
};

static const char *target_names[TARGET_COUNT] = { "html", "css", "cascade", "layout" };

struct Input {
	String html;
	String css;
	Vector<uint8_t> ops;
};

static Input split_input(const uint8_t *p_data, size_t p_size) {
	Input in;
	size_t a = p_size, b = p_size;
	for (size_t i = 0; i < p_size; i++) {
		if (p_data[i] == 0x1F) {
			if (a == p_size) {
				a = i;
			} else {
				b = i;
				break;
			}
		}
	}
	in.html = String::utf8(reinterpret_cast<const char *>(p_data), a);
	if (a < p_size) {
		in.css = String::utf8(reinterpret_cast<const char *>(p_data + a + 1), (b > a ? b - a - 1 : 0));
	}
	if (b + 1 < p_size) {
		in.ops.resize(p_size - b - 1);
		memcpy(in.ops.ptrw(), p_data + b + 1, p_size - b - 1);
	}
	return in;
}

// A reader over the ops bytes that never runs out: past the end it answers 0.
struct Bytes {
	const Vector<uint8_t> &v;
	int pos = 0;
	Bytes(const Vector<uint8_t> &p_v) :
			v(p_v) {}
	bool more() const { return pos < v.size(); }
	int next() { return pos < v.size() ? v[pos++] : 0; }
	int next(int p_mod) { return p_mod > 0 ? next() % p_mod : 0; }
};

static NodeId nth_element(const Dom &p_dom, int p_n) {
	const NodeId root = p_dom.get_document();
	NodeId last = INVALID_NODE;
	int i = 0;
	for (NodeId n = p_dom.next_in_tree_order(root, root); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, root)) {
		if (p_dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		last = n;
		if (i++ == p_n) {
			return n;
		}
	}
	return last; // fewer elements than asked for: the last one
}

static const char *fuzz_tags[] = { "div", "span", "p", "button", "input", "ul", "li", "table", "tr", "td", "img", "a", "select", "textarea", "dialog", "svg", "godot-slot", "template", "details", "b", "i" };
static const char *fuzz_attrs[] = { "class", "id", "style", "hidden", "disabled", "dir", "lang", "type", "value", "href", "src", "width", "height", "colspan", "draggable", "tabindex", "contenteditable", "open", "checked" };
static const char *fuzz_values[] = { "a", "b c", "", "0", "100", "-1", "rtl", "true", "display:none", "width:50%;height:30px", "position:absolute;left:10px;top:5px", "display:flex;gap:4px", "display:grid;grid-template-columns:1fr 2fr", "float:left;width:30px", "overflow:scroll;height:20px", "transform:rotate(30deg)", "transition:all 1s", "animation:x 1s infinite" };
static const char *fuzz_props[] = { "display", "position", "width", "height", "margin", "padding", "float", "overflow", "flex", "grid-template-columns", "transform", "opacity", "font-size", "line-height", "content", "z-index", "color", "background" };
static const char *fuzz_prop_values[] = { "none", "block", "flex", "grid", "inline-block", "table", "absolute", "fixed", "sticky", "50%", "calc(100% - 20px)", "1e9px", "-5px", "auto", "0", "scroll", "rotate(45deg) scale(2)", "red", "var(--x)", "attr(id)", "\"x\"", "10px 20px 30px" };

// ---- The targets ----

static void run_html(const Input &p_in) {
	Dom dom;
	Vector<String> errors;
	html_parse_document(p_in.html, dom, &errors);
	// What the parser built serialises, and the text parses again.
	const String out = dom.serialize_children(dom.get_document());
	Dom again;
	html_parse_document(out, again);
	// A fragment parsed into an element the page already has.
	const NodeId ctx = nth_element(dom, 0);
	if (ctx != INVALID_NODE) {
		Vector<NodeId> made;
		html_parse_fragment(p_in.css.is_empty() ? p_in.html : p_in.css, dom, ctx, made);
		for (const NodeId n : made) {
			dom.append_child(ctx, n);
		}
		(void)dom.serialize(ctx);
	}
	// Text, comments and attributes through the DOM API.
	Bytes ops(p_in.ops);
	while (ops.more()) {
		const NodeId e = nth_element(dom, ops.next());
		if (e == INVALID_NODE) {
			break;
		}
		switch (ops.next(4)) {
			case 0:
				dom.set_attribute(e, StringName(fuzz_attrs[ops.next(19)]), fuzz_values[ops.next(18)]);
				break;
			case 1:
				dom.set_text_content(e, p_in.css);
				break;
			case 2:
				dom.remove_child(e);
				dom.destroy_subtree(e);
				break;
			default:
				(void)dom.get_text_content(e);
				break;
		}
	}
}

static void run_css(const Input &p_in) {
	CssStyleSheetData sheet;
	css_parse_stylesheet(p_in.html, sheet);
	css_parse_stylesheet(p_in.css, sheet);
	Vector<CssDeclaration> decls;
	css_parse_declaration_list(p_in.html, decls);
	SelectorList list;
	css_parse_selector_list(p_in.html, list);
	css_parse_selector_list(p_in.css, list);
	CssTokenList tokens;
	css_tokenize(p_in.css, tokens);
	// A resource: parsing again on every change, as the editor does while someone types.
	Ref<CssStyleSheet> res;
	res.instantiate();
	res->set_source(p_in.html);
	res->get_errors();
	res->set_source(p_in.css);
}

static void run_cascade(const Input &p_in) {
	Dom dom;
	html_parse_document(p_in.html, dom);
	CssStyleSheetData sheet;
	css_parse_stylesheet(p_in.css, sheet);
	StyleEngine engine;
	Vector<StyleSheetEntry> entries;
	StyleSheetEntry e;
	e.sheet = &sheet;
	entries.push_back(e);
	engine.set_sheets(entries);
	Bytes ops(p_in.ops);
	MediaEnvironment env;
	env.viewport_size = Vector2(64 + ops.next() * 4, 64 + ops.next() * 4);
	engine.set_environment(env);
	StyleResult result;
	engine.update(dom, result, true);
	double time = 0.0;
	int budget = 64;
	while (ops.more() && budget-- > 0) {
		const NodeId el = nth_element(dom, ops.next());
		if (el == INVALID_NODE) {
			break;
		}
		switch (ops.next(9)) {
			case 0:
				dom.set_attribute(el, StringName(fuzz_attrs[ops.next(19)]), fuzz_values[ops.next(18)]);
				break;
			case 1:
				dom.remove_attribute(el, StringName(fuzz_attrs[ops.next(19)]));
				break;
			case 2:
				dom.set_state(el, 1u << ops.next(8), ops.next(2) != 0);
				break;
			case 3: {
				const NodeId n = dom.create_element(StringName(fuzz_tags[ops.next(21)]));
				dom.append_child(el, n);
			} break;
			case 4:
				if (dom.get(el).parent != INVALID_NODE && dom.get(el).parent != dom.get_document()) {
					dom.remove_child(el);
					dom.destroy_subtree(el);
				}
				break;
			case 5:
				engine.set_inline_property(dom, el, StringName(fuzz_props[ops.next(18)]), fuzz_prop_values[ops.next(22)]);
				break;
			case 6:
				for (int i = 0; i < 12; i++) {
					(void)engine.get_computed_value_text(dom, result, el, StringName(fuzz_props[ops.next(18)]));
				}
				engine.get_matched_declarations(dom, el);
				break;
			case 7:
				time += 0.05 * (1 + ops.next(20));
				engine.animate(dom, result, time);
				engine.take_events();
				break;
			default:
				env.viewport_size = Vector2(64 + ops.next() * 4, 64 + ops.next() * 4);
				engine.set_environment(env);
				break;
		}
		engine.update(dom, result, false);
	}
	engine.update(dom, result, true);
}

static void run_layout(const Input &p_in) {
	Bytes ops(p_in.ops);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(64 + ops.next() * 4, 64 + ops.next() * 4));
	view->set_content_minimum_size(ops.next(2) != 0);
	view->set_manual_clock(true);
	view->load_html_string(p_in.html);
	if (!p_in.css.is_empty()) {
		view->add_stylesheet_string(p_in.css);
	}
	view->update_now();
	view->process_frame_for_test(0.0);
	Dom &dom = view->get_dom();
	int budget = 48;
	while (ops.more() && budget-- > 0) {
		const NodeId node = nth_element(dom, ops.next());
		Ref<HtmlElement> el = node != INVALID_NODE ? view->get_element_handle(node) : Ref<HtmlElement>();
		switch (ops.next(14)) {
			case 0:
				if (el.is_valid()) {
					el->set_attribute(fuzz_attrs[ops.next(19)], fuzz_values[ops.next(18)]);
				}
				break;
			case 1:
				if (el.is_valid()) {
					el->set_inner_html(p_in.html.substr(ops.next() * 8, 200));
				}
				break;
			case 2:
				if (el.is_valid() && el->get_parent().is_valid() && el->get_parent()->get_tag_name() != "html") {
					el->remove();
				}
				break;
			case 3:
				if (el.is_valid()) {
					Ref<HtmlElement> n = view->create_element(fuzz_tags[ops.next(21)]);
					if (n.is_valid()) {
						el->append_child(n);
					}
				}
				break;
			case 4:
				view->set_size(Size2(64 + ops.next() * 4, 64 + ops.next() * 4));
				break;
			case 5:
				if (el.is_valid()) {
					el->set_style(fuzz_props[ops.next(18)], fuzz_prop_values[ops.next(22)]);
				}
				break;
			case 6:
				if (el.is_valid()) {
					el->toggle_class(ops.next(2) ? "a" : "b");
				}
				break;
			case 7: {
				Ref<InputEventMouseButton> mb;
				mb.instantiate();
				mb->set_position(Vector2(ops.next() * 3, ops.next() * 3));
				mb->set_button_index(MouseButton::LEFT);
				mb->set_pressed(true);
				view->gui_input(mb);
				mb = mb->duplicate();
				mb->set_pressed(false);
				view->gui_input(mb);
			} break;
			case 8:
				view->process_frame_for_test(0.016 * (1 + ops.next(30)));
				break;
			case 9:
				if (el.is_valid()) {
					el->set_text_content(p_in.css.substr(ops.next() * 4, 80));
				}
				break;
			case 10:
				view->add_stylesheet_string(p_in.css.substr(ops.next() * 16, 400));
				break;
			case 11:
				view->set_scroll_offset(Vector2(ops.next() * 8, ops.next() * 8));
				break;
			case 12:
				if (el.is_valid()) {
					el->focus();
				}
				view->navigate_tab(ops.next(2) != 0);
				break;
			default:
				view->dump_layout();
				break;
		}
		view->update_now();
	}
	view->process_frame_for_test(0.5);
	(void)view->get_combined_minimum_size();
	memdelete(view);
}

// Which classes the objects in the ObjectDB belong to, to say what a run left behind.
static void count_classes(Object *p_object, void *p_user) {
	(*static_cast<HashMap<StringName, int> *>(p_user))[p_object->get_class_name()]++;
}

static HashMap<StringName, int> class_census() {
	HashMap<StringName, int> census;
	ObjectDB::debug_objects(count_classes, &census);
	return census;
}

// Process-wide caches the engine fills on first use and replaces later (fonts and their glyph atlases, images, shared shaders):
// objects of these classes come and go between runs without a leak behind it.
static bool is_cache_class(const StringName &p_class) {
	static const char *names[] = { "FontFile", "FontVariation", "SystemFont", "Image", "ImageTexture", "AtlasTexture", "CanvasTexture", "TextLine", "TextParagraph", "ShaderMaterial", "Shader", "ViewportTexture" };
	for (const char *n : names) {
		if (p_class == StringName(n)) {
			return true;
		}
	}
	return false;
}

// The built-in sheets (standard and quirks) and their indexes are shared by every view and engine, built on first use and kept until
// StyleEngine::release_shared_sheets() (the module's teardown, and a test of the snapshot). They hold objects of their own (the
// tooltip's clamp(..., anchor(...), calc(...)) is three CalcNodes), so the first run after they were released would count them as
// left behind, and whether it did depended on which test had run before it: a replay run alone failed, a full run passed. Build
// them before the census, so a run is judged by what it leaves and not by when it happened to start.
static void build_shared_sheets() {
	for (int quirks = 0; quirks < 2; quirks++) {
		(void)StyleEngine::get_user_agent_sheet_for_test(quirks != 0);
		(void)StyleEngine::get_shared_user_agent_index_for_test(quirks != 0);
	}
}

// Runs one input through one target. Returns how many objects of the module's own kinds (and any other not in a cache) the run
// left behind: 0 when it cleaned up after itself.
static int64_t run_target(Target p_target, const uint8_t *p_data, size_t p_size) {
	const bool verbose = !OS::get_singleton()->get_environment("HTML_UI_FUZZ_VERBOSE").is_empty();
	build_shared_sheets();
	const HashMap<StringName, int> census_before = class_census();
	const Input in = split_input(p_data, p_size);
	switch (p_target) {
		case TARGET_HTML:
			run_html(in);
			break;
		case TARGET_CSS:
			run_css(in);
			break;
		case TARGET_CASCADE:
			run_cascade(in);
			break;
		case TARGET_LAYOUT:
			run_layout(in);
			break;
		default:
			break;
	}
	const HashMap<StringName, int> after = class_census();
	int64_t left = 0;
	for (const KeyValue<StringName, int> &kv : after) {
		const int *b = census_before.getptr(kv.key);
		const int d = kv.value - (b ? *b : 0);
		if (d != 0 && !is_cache_class(kv.key)) {
			left += d;
			if (verbose) {
				fprintf(stderr, "  %s: %+d\n", String(kv.key).utf8().get_data(), d);
			}
		}
	}
	return left;
}

#ifdef HTML_UI_FUZZ
extern "C" int LLVMFuzzerRunDriver(int *argc, char ***argv, int (*UserCb)(const uint8_t *Data, size_t Size));
static Target fuzz_target = TARGET_HTML;
static int fuzz_callback(const uint8_t *p_data, size_t p_size) {
	const int64_t left = run_target(fuzz_target, p_data, p_size);
	if (left != 0) {
		fprintf(stderr, "html_ui fuzz: the run left %d objects behind\n", (int)left);
		abort(); // a leak is a finding like any other
	}
	return 0;
}
#endif

struct Quiet {
	bool errors = CoreGlobals::print_error_enabled;
	bool lines = CoreGlobals::print_line_enabled;
	Quiet() {
		CoreGlobals::print_error_enabled = false;
		CoreGlobals::print_line_enabled = false;
	}
	~Quiet() {
		CoreGlobals::print_error_enabled = errors;
		CoreGlobals::print_line_enabled = lines;
	}
};

// Every file under p_dir (one level of folders), through every target. Returns how many inputs ran.
static int replay_corpus(const String &p_dir, int64_t &r_leaked) {
	int ran = 0;
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return 0;
	}
	Vector<String> files;
	dir->list_dir_begin();
	for (String f = dir->get_next(); !f.is_empty(); f = dir->get_next()) {
		if (dir->current_is_dir()) {
			if (f != "." && f != "..") {
				ran += replay_corpus(p_dir.path_join(f), r_leaked);
			}
		} else {
			files.push_back(p_dir.path_join(f));
		}
	}
	dir->list_dir_end();
	files.sort();
	for (const String &f : files) {
		const Vector<uint8_t> data = FileAccess::get_file_as_bytes(f);
		for (int t = 0; t < TARGET_COUNT; t++) {
			const int64_t left = run_target((Target)t, data.ptr(), data.size());
			if (left != 0) {
				fprintf(stderr, "%s through %s left %d objects behind\n", f.utf8().get_data(), target_names[t], (int)left);
			}
			r_leaked += left;
		}
		ran++;
	}
	return ran;
}

static String corpus_dir(const char *p_sub) {
	String base = OS::get_singleton()->get_environment("HTML_UI_FUZZ_CORPUS");
	if (base.is_empty()) {
		base = "modules/html_ui/tests/fuzz/corpus";
	}
	return base.path_join(p_sub);
}

TEST_CASE("[HtmlUI][Fuzz] replay the regression corpus: what past fuzzing found stays fixed, and no run leaves an object behind") {
	Quiet quiet;
	int64_t leaked = 0;
	const int ran = replay_corpus(corpus_dir("regression"), leaked);
	if (ran == 0) {
		MESSAGE("no corpus at ", corpus_dir("regression").utf8().get_data(), " (run from the repository root)");
	}
	CHECK(leaked == 0);
}

TEST_CASE("[HtmlUI][Fuzz] the shared user-agent sheets built by the first run after they were released are not a leak") {
	// The replay above passes in a full run only because an earlier test has built the sheets; released first, the same inputs
	// must still leave nothing, whichever test ran before (task 752).
	Quiet quiet;
	const String page = "<div class=a><div class=b></div></div>";
	const String sheet = ".a{position:absolute;width:50%;height:calc(100% - 9999px)}";
	const String input = page + String::chr(0x1F) + sheet; // the page, then the sheet
	const CharString utf8 = input.utf8();
	for (int t = 0; t < TARGET_COUNT; t++) {
		StyleEngine::release_shared_sheets();
		CHECK_MESSAGE(run_target((Target)t, (const uint8_t *)utf8.get_data(), utf8.length()) == 0, target_names[t]);
	}
	StyleEngine::release_shared_sheets();
	const String quirks_page = "<table><tr><td>x</td></tr></table>"; // no doctype: quirks mode
	const CharString quirks_utf8 = quirks_page.utf8();
	CHECK(run_target(TARGET_LAYOUT, (const uint8_t *)quirks_utf8.get_data(), quirks_utf8.length()) == 0);
}

TEST_CASE("[HtmlUI][Fuzz] replay the seed corpus (made from the parity fixtures by tests/fuzz/make_seeds.py) when it is there") {
	Quiet quiet;
	int64_t leaked = 0;
	const int ran = replay_corpus(corpus_dir("seed"), leaked);
	MESSAGE("seed inputs replayed: ", ran);
	CHECK(leaked == 0);
}

TEST_CASE("[HtmlUI][Fuzz] run the target named by HTML_UI_FUZZ under libFuzzer") {
	const String name = OS::get_singleton()->get_environment("HTML_UI_FUZZ");
	if (name.is_empty()) {
		return; // not a fuzzing run
	}
#ifdef HTML_UI_FUZZ
	fuzz_target = TARGET_COUNT;
	for (int t = 0; t < TARGET_COUNT; t++) {
		if (name == target_names[t]) {
			fuzz_target = (Target)t;
		}
	}
	REQUIRE_MESSAGE(fuzz_target != TARGET_COUNT, "HTML_UI_FUZZ must be html, css, cascade or layout");
	Quiet quiet;
	Vector<String> args = OS::get_singleton()->get_environment("HTML_UI_FUZZ_ARGS").split(" ", false);
	Vector<CharString> storage;
	storage.push_back(CharString("godot"));
	for (const String &a : args) {
		storage.push_back(a.utf8());
	}
	Vector<char *> argv;
	for (CharString &s : storage) {
		argv.push_back(const_cast<char *>(s.get_data()));
	}
	argv.push_back(nullptr);
	int argc = storage.size();
	char **argv_ptr = argv.ptrw();
	LLVMFuzzerRunDriver(&argc, &argv_ptr, fuzz_callback);
#else
	FAIL("this engine was not built with html_ui_fuzz=yes");
#endif
}

// ---- What fuzzing found: each is the smallest page that did it, and the check that it no longer does ----

static int64_t run_page(Target p_target, const String &p_html, const String &p_css = String()) {
	Quiet quiet;
	const CharString text = (p_html + "\x1f" + p_css + "\x1f").utf8();
	return run_target(p_target, reinterpret_cast<const uint8_t *>(text.get_data()), text.length());
}

TEST_CASE("[HtmlUI][Fuzz] regression: a font size of a billion pixels is clamped, not multiplied by 64 in an int") {
	// UBSan: signed integer overflow in text_server_fb (1000000000 * 64), and a negative size cast to unsigned in the metrics cache.
	CHECK(run_page(TARGET_LAYOUT, "<p style='font-size:1000000000px'>text</p><p style='font-size:calc(-5px)'>x</p><p style='font-size:1e30px'>y</p>") == 0);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 300));
	view->load_html_string("<p id='a' style='font-size:1000000000px'>text</p><p id='b' style='font-size:-5px'>x</p>");
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("a"), "font-size") == "16384px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Fuzz] regression: numbers and lengths past what a float holds are clamped, so layout and paint stay finite") {
	// UBSan: String::to_float overflowed an int on a seven hundred million exponent; a billion-px margin minus another gave NaN
	// positions, which the text server turned into an int.
	CssTokenList tokens;
	css_tokenize("1e777777777 1e-777777777 -1e999999999 1e400", tokens);
	Vector<double> numbers;
	for (const CssToken &t : tokens) {
		if (t.type == CSS_TOKEN_NUMBER) {
			numbers.push_back(t.number);
		}
	}
	REQUIRE(numbers.size() == 4);
	CHECK(numbers[0] == doctest::Approx(3.4e38));
	CHECK(numbers[1] == 0.0);
	CHECK(numbers[2] == doctest::Approx(-3.4e38));
	CHECK(numbers[3] == doctest::Approx(3.4e38));
	Quiet quiet;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 300));
	view->load_html_string("<div id='a' style='width:1e30px;margin-left:-1e30px;margin-right:1e30px;padding:1e300px'>text</div><p id='b' style='margin:calc(1e30px - 1e30px);width:calc(0px / 0)'>y</p>");
	view->update_now();
	for (const char *id : { "a", "b" }) {
		const Rect2 r = view->get_element_by_id(id)->get_bounding_rect();
		CHECK(r.position.is_finite());
		CHECK(r.size.is_finite());
		CHECK(Math::abs(r.size.x) <= 1e9f);
	}
	memdelete(view);
}

} // namespace TestHtmlUIFuzz
