/**************************************************************************/
/*  html_ui_gallery.cpp                                                   */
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

#ifdef TOOLS_ENABLED

#include "html_ui_gallery.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/viewport.h"
#include "servers/display/display_server.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_ui_tester.h"
#include "modules/html_ui/view/html_view.h"

static const char *STATE_NAMES[] = { "rest", "hover", "focus", "pressed", "disabled", "pad_focus" };
static const int STATE_COUNT = 6;

// The elements the non-rest states act on, in the order a page's author would pick them: the one marked for it, the one the page focuses
// first, then the first thing a player can use.
static const char *TARGET_SELECTORS[] = {
	"[data-gallery-target]",
	"[autofocus]",
	"button, [role=button], a[href], input:not([type=hidden]), select, textarea, summary, [tabindex]:not([tabindex='-1'])",
};

static Vector<String> _strings_of(const Variant &p_value, const Vector<String> &p_default) {
	Vector<String> out;
	switch (p_value.get_type()) {
		case Variant::NIL:
			return p_default;
		case Variant::STRING:
		case Variant::STRING_NAME: {
			out.push_back(String(p_value));
		} break;
		case Variant::ARRAY:
		case Variant::PACKED_STRING_ARRAY: {
			const Array a = p_value;
			for (int i = 0; i < a.size(); i++) {
				out.push_back(String(a[i]));
			}
		} break;
		default:
			return p_default;
	}
	return out;
}

static Vector<double> _numbers_of(const Variant &p_value, double p_default) {
	Vector<double> out;
	switch (p_value.get_type()) {
		case Variant::INT:
		case Variant::FLOAT:
			out.push_back(p_value);
			break;
		case Variant::ARRAY:
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
		case Variant::PACKED_INT32_ARRAY: {
			const Array a = p_value;
			for (int i = 0; i < a.size(); i++) {
				out.push_back(double(a[i]));
			}
		} break;
		default:
			break;
	}
	if (out.is_empty()) {
		out.push_back(p_default);
	}
	return out;
}

static bool _is_state(const String &p_name) {
	for (int i = 0; i < STATE_COUNT; i++) {
		if (p_name == STATE_NAMES[i]) {
			return true;
		}
	}
	return false;
}

static String _read_text(const String &p_path) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (f.is_null()) {
		return String();
	}
	return f->get_as_text();
}

static String _title_of(const String &p_source, const String &p_fallback) {
	const int a = p_source.findn("<title>");
	if (a >= 0) {
		const int b = p_source.findn("</title>", a);
		if (b > a) {
			const String t = p_source.substr(a + 7, b - a - 7).strip_edges();
			if (!t.is_empty()) {
				return t;
			}
		}
	}
	return p_fallback;
}

PackedStringArray HtmlUIGallery::get_state_names() {
	PackedStringArray out;
	for (int i = 0; i < STATE_COUNT; i++) {
		out.push_back(STATE_NAMES[i]);
	}
	return out;
}

String HtmlUIGallery::file_safe(const String &p_text) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
		out += ok ? String::chr(c) : String("_");
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The pages

int HtmlUIGallery::_find_entry(const String &p_id) const {
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i].id == p_id) {
			return i;
		}
	}
	return -1;
}

int HtmlUIGallery::scan(const String &p_root) {
	entries.clear();
	problems.clear();
	root = p_root.trim_suffix("/");
	if (root.ends_with(":/") || root.ends_with(":")) {
		root = p_root; // "res://" keeps its slashes
	}
	if (!DirAccess::exists(p_root)) {
		problems.push_back(vformat("The folder '%s' does not exist.", p_root));
		return 0;
	}
	int count = 0;
	_scan_folder(p_root, count);
	for (Entry &e : entries) {
		_probe(e);
	}
	return entries.size();
}

void HtmlUIGallery::_scan_folder(const String &p_dir, int &r_count) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	Vector<String> files;
	Vector<String> dirs;
	da->list_dir_begin();
	for (String n = da->get_next(); !n.is_empty(); n = da->get_next()) {
		if (n.begins_with(".")) {
			continue;
		}
		if (da->current_is_dir()) {
			if (n != "addons" && n != "tests" && n != "node_modules") {
				dirs.push_back(n);
			}
		} else if (n.ends_with(".html") || n.ends_with(".htm")) {
			files.push_back(n);
		}
	}
	da->list_dir_end();
	files.sort();
	dirs.sort();
	for (const String &f : files) {
		if (r_count >= MAX_PAGES) {
			problems.push_back(vformat("More than %d pages: the rest of '%s' was not read.", (int)MAX_PAGES, p_dir));
			return;
		}
		_add_page(p_dir.path_join(f), p_dir);
		r_count++;
	}
	for (const String &d : dirs) {
		_scan_folder(p_dir.path_join(d), r_count);
	}
}

void HtmlUIGallery::_add_page(const String &p_path, const String &p_dir) {
	const String file = p_path.get_file();
	const String base = file.get_basename();
	const String dir_name = p_dir.get_file();
	Entry e;
	e.path = p_path;
	String rel = p_path.trim_prefix(root).trim_prefix("/");
	rel = rel.get_basename();
	if (file.ends_with(".sample.html")) {
		e.kind = "component";
		e.tag = base.get_basename(); // "ui-meter.sample" -> "ui-meter"
		rel = rel.get_basename();
		const String template_path = p_dir.path_join(e.tag + ".html");
		if (FileAccess::exists(template_path)) {
			e.component_html = template_path;
		}
		const String script_path = p_dir.path_join(e.tag + ".gd");
		if (FileAccess::exists(script_path)) {
			e.component_script = script_path;
		}
	} else {
		if (FileAccess::exists(p_dir.path_join(base + ".sample.html"))) {
			return; // the component's template: its sample page stands for it
		}
		if (dir_name == "components") {
			problems.push_back(vformat("The component '%s' has no sample page: add %s.sample.html next to it, a page that shows it.", base, base));
			return;
		}
		e.kind = dir_name == "screens" ? "screen" : "page";
	}
	e.id = rel.is_empty() ? base : rel;
	e.title = _title_of(_read_text(p_path), e.id);
	// The nearest styles/ folder, up to the root.
	String d = p_dir;
	for (int i = 0; i < 16; i++) {
		const String candidate = d.path_join("styles");
		if (DirAccess::exists(candidate)) {
			Vector<String> sheets;
			Ref<DirAccess> da = DirAccess::open(candidate);
			if (da.is_valid()) {
				da->list_dir_begin();
				for (String n = da->get_next(); !n.is_empty(); n = da->get_next()) {
					if (!da->current_is_dir() && n.ends_with(".css")) {
						sheets.push_back(n.get_basename());
					}
				}
				da->list_dir_end();
			}
			sheets.sort();
			if (!sheets.is_empty()) {
				e.styles_dir = candidate;
				for (const String &s : sheets) {
					e.styles.push_back(s);
				}
				break;
			}
		}
		if (d == root || d.length() <= root.length() || d.get_base_dir() == d) {
			break;
		}
		d = d.get_base_dir();
	}
	entries.push_back(e);
}

// Loads a page into a view the way the editor's preview does: bindings read the page's html-sample-model block, a component of the page is
// registered first.
static void _load_page(HtmlView *p_view, const HtmlUIGallery::Entry &p_entry) {
	if (!p_entry.tag.is_empty() && !p_entry.component_html.is_empty()) {
		HtmlView::register_component(p_entry.tag, p_entry.component_html, p_entry.component_script);
	}
	p_view->set_bind_preview(true);
	p_view->load_html_string(_read_text(p_entry.path), p_entry.path);
}

void HtmlUIGallery::_probe(Entry &r_entry) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(cell_size));
	_load_page(view, r_entry);
	view->update_now();
	r_entry.variants = view->get_theme_variants();
	r_entry.scheme_aware = r_entry.variants.has("dark") || r_entry.variants.has("light");
	Ref<HtmlElement> target = _find_target(view);
	r_entry.target = _describe_element(target);
	memdelete(view);
}

String HtmlUIGallery::_describe_element(const Ref<HtmlElement> &p_element) {
	if (p_element.is_null() || !p_element->is_valid()) {
		return String();
	}
	String s = p_element->get_tag_name();
	const String id = p_element->get_id();
	if (!id.is_empty()) {
		s += "#" + id;
	}
	const String cls = p_element->get_attribute("class").strip_edges();
	if (!cls.is_empty()) {
		s += "." + cls.replace(" ", ".");
	}
	return s;
}

Ref<HtmlElement> HtmlUIGallery::_find_target(HtmlView *p_view) const {
	const Rect2 screen(Vector2(), p_view->get_size());
	for (const char *selector : TARGET_SELECTORS) {
		const TypedArray<HtmlElement> found = p_view->query_selector_all(selector);
		for (int i = 0; i < found.size(); i++) {
			Ref<HtmlElement> el = found[i];
			if (el.is_null() || !el->is_valid() || el->has_attribute("disabled")) {
				continue;
			}
			const Rect2 r = p_view->get_node_transformed_rect(el->get_node());
			if (r.size.x > 0.0f && r.size.y > 0.0f && r.intersects(screen)) {
				return el;
			}
		}
	}
	return Ref<HtmlElement>();
}

Dictionary HtmlUIGallery::_entry_to_dictionary(const Entry &p_entry) const {
	Dictionary d;
	d["id"] = p_entry.id;
	d["kind"] = p_entry.kind;
	d["title"] = p_entry.title;
	d["path"] = p_entry.path;
	d["tag"] = p_entry.tag;
	d["styles"] = p_entry.styles;
	d["variants"] = p_entry.variants;
	d["target"] = p_entry.target;
	d["scheme_aware"] = p_entry.scheme_aware;
	return d;
}

TypedArray<Dictionary> HtmlUIGallery::get_entries() const {
	TypedArray<Dictionary> out;
	for (const Entry &e : entries) {
		out.push_back(_entry_to_dictionary(e));
	}
	return out;
}

Dictionary HtmlUIGallery::get_entry(const String &p_id) const {
	const int i = _find_entry(p_id);
	return i < 0 ? Dictionary() : _entry_to_dictionary(entries[i]);
}

// ---------------------------------------------------------------------------------------------------------------------
// The cells

Dictionary HtmlUIGallery::_make_cell(const Entry &p_entry, const String &p_state, const String &p_style, const String &p_variant, const String &p_scheme, double p_scale) const {
	String id = p_entry.id + "/" + p_state;
	if (!p_style.is_empty()) {
		id += "--" + file_safe(p_style);
	}
	if (!p_variant.is_empty()) {
		id += "--v-" + file_safe(p_variant);
	}
	if (!p_scheme.is_empty()) {
		id += "--" + file_safe(p_scheme);
	}
	if (!Math::is_equal_approx(p_scale, 1.0)) {
		id += "--x" + String::num(p_scale, 2).trim_suffix("0").trim_suffix("0").trim_suffix(".");
	}
	Dictionary c;
	c["id"] = id;
	c["entry"] = p_entry.id;
	c["state"] = p_state;
	c["style"] = p_style;
	c["variant"] = p_variant;
	c["scheme"] = p_scheme;
	c["scale"] = p_scale;
	return c;
}

TypedArray<Dictionary> HtmlUIGallery::make_cells(const Dictionary &p_options) const {
	TypedArray<Dictionary> out;
	Vector<String> all_states;
	for (int i = 0; i < STATE_COUNT; i++) {
		all_states.push_back(STATE_NAMES[i]);
	}
	const Vector<String> wanted = _strings_of(p_options.get("entries", Variant()), Vector<String>());
	const Vector<String> states = _strings_of(p_options.get("states", Variant()), all_states);
	Vector<String> blank;
	blank.push_back("");
	const Vector<String> styles = _strings_of(p_options.get("styles", Variant()), blank);
	const Vector<String> variants = _strings_of(p_options.get("variants", Variant()), blank);
	const Vector<String> schemes = _strings_of(p_options.get("schemes", Variant()), blank);
	const Vector<double> scales = _numbers_of(p_options.get("scales", Variant()), 1.0);
	for (const Entry &e : entries) {
		if (!wanted.is_empty() && !wanted.has(e.id)) {
			continue;
		}
		Vector<String> entry_styles;
		for (const String &s : styles) {
			if (s == "*") {
				entry_styles.push_back("");
				for (const String &own : e.styles) {
					entry_styles.push_back(own);
				}
			} else if (s.is_empty() || e.styles.has(s)) {
				entry_styles.push_back(s);
			}
		}
		Vector<String> entry_variants;
		for (const String &v : variants) {
			if (v == "*") {
				entry_variants.push_back("");
				for (const String &own : e.variants) {
					entry_variants.push_back(own);
				}
			} else if (v.is_empty() || e.variants.has(v)) {
				entry_variants.push_back(v);
			}
		}
		for (const String &state : states) {
			if (!_is_state(state) || (state != "rest" && e.target.is_empty())) {
				continue;
			}
			for (const String &style : entry_styles) {
				for (const String &variant : entry_variants) {
					for (const String &scheme : schemes) {
						for (const double scale : scales) {
							out.push_back(_make_cell(e, state, style, variant, scheme, scale));
						}
					}
				}
			}
		}
	}
	return out;
}

TypedArray<Dictionary> HtmlUIGallery::make_standard_cells(const PackedStringArray &p_entries) const {
	TypedArray<Dictionary> out;
	for (const Entry &e : entries) {
		if (!p_entries.is_empty() && !p_entries.has(e.id)) {
			continue;
		}
		out.push_back(_make_cell(e, "rest", "", "", "", 1.0));
		for (const String &style : e.styles) {
			out.push_back(_make_cell(e, "rest", style, "", "", 1.0));
		}
		for (const String &variant : e.variants) {
			if (variant == "dark" || variant == "light") {
				continue; // the colour scheme cells below
			}
			out.push_back(_make_cell(e, "rest", "", variant, "", 1.0));
		}
		if (e.scheme_aware) {
			out.push_back(_make_cell(e, "rest", "", "", "dark", 1.0));
			out.push_back(_make_cell(e, "rest", "", "", "light", 1.0));
		}
		out.push_back(_make_cell(e, "rest", "", "", "", 1.5));
		if (!e.target.is_empty()) {
			for (int i = 1; i < STATE_COUNT; i++) {
				out.push_back(_make_cell(e, STATE_NAMES[i], "", "", "", 1.0));
			}
		}
	}
	return out;
}

String HtmlUIGallery::get_golden_path(const Dictionary &p_cell, const String &p_golden_dir) const {
	return p_golden_dir.trim_suffix("/").path_join(String(p_cell.get("id", "")) + ".png");
}

void HtmlUIGallery::_enter_device(const String &p_state) {
	if (!device_saved) {
		saved_device = HtmlView::get_input_device();
		saved_family = HtmlView::get_gamepad_family();
		saved_lock = HtmlView::is_input_device_locked();
		device_saved = true;
	}
	HtmlView::set_input_device_locked(false);
	if (p_state == "pad_focus") {
		HtmlView::set_input_device("gamepad", "xbox");
	} else {
		HtmlView::set_input_device("keyboard", "generic");
	}
	HtmlView::set_input_device_locked(true); // what a test does to the pointer meanwhile does not change the glyphs
}

void HtmlUIGallery::_restore_device() {
	if (!device_saved) {
		return;
	}
	HtmlView::set_input_device_locked(false);
	HtmlView::set_input_device(saved_device, saved_family);
	HtmlView::set_input_device_locked(saved_lock);
	device_saved = false;
}

void HtmlUIGallery::restore_input_device() {
	_restore_device();
}

Dictionary HtmlUIGallery::apply_cell(HtmlView *p_view, const Dictionary &p_cell) {
	ERR_FAIL_NULL_V(p_view, Dictionary());
	const int index = _find_entry(p_cell.get("entry", ""));
	ERR_FAIL_COND_V_MSG(index < 0, Dictionary(), vformat("The gallery has no page '%s'.", String(p_cell.get("entry", ""))));
	const Entry &e = entries[index];
	const String state = p_cell.get("state", "rest");
	const String style = p_cell.get("style", "");
	const String variant = p_cell.get("variant", "");
	const String scheme = p_cell.get("scheme", "");
	const double scale = p_cell.get("scale", 1.0);
	_enter_device(state);
	_load_page(p_view, e);
	if (!style.is_empty() && !e.styles_dir.is_empty() && e.styles.has(style)) {
		p_view->add_stylesheet_string(_read_text(e.styles_dir.path_join(style + ".css")));
	}
	// A view that held another cell goes back to the page's own variant and the machine's scheme when this one names none.
	p_view->set_theme_variant(variant);
	p_view->set_color_scheme(scheme == "dark" ? HtmlView::COLOR_SCHEME_DARK : (scheme == "light" ? HtmlView::COLOR_SCHEME_LIGHT : HtmlView::COLOR_SCHEME_AUTO));
	p_view->set_text_scale(scale);
	p_view->update_now();
	// A page that focuses an element when it opens (autofocus) is not at rest with a ring on it: the focus states put it back.
	if (p_view->get_focused_node() != HtmlUI::INVALID_NODE) {
		p_view->blur_node(p_view->get_focused_node());
		p_view->update_now();
	}
	Dictionary result;
	result["state"] = state;
	result["found"] = false;
	result["target"] = String();
	if (state != "rest") {
		Ref<HtmlElement> target = _find_target(p_view);
		if (target.is_valid()) {
			result["found"] = true;
			result["target"] = _describe_element(target);
			if (state == "hover") {
				p_view->set_forced_state(target, true, false, false);
			} else if (state == "pressed") {
				p_view->set_forced_state(target, true, true, false);
			} else if (state == "focus" || state == "pad_focus") {
				p_view->set_forced_state(target, false, false, true);
			} else if (state == "disabled") {
				const String tag = target->get_tag_name();
				if (tag == "button" || tag == "input" || tag == "select" || tag == "textarea" || tag == "fieldset") {
					target->set_attribute("disabled", "");
				} else {
					target->set_attribute("aria-disabled", "true");
				}
			}
			p_view->update_now();
		}
	}
	result["device"] = HtmlView::get_input_device();
	return result;
}

Dictionary HtmlUIGallery::inspect_cell(const Dictionary &p_cell) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(cell_size));
	Dictionary r = apply_cell(view, p_cell);
	if (!r.is_empty()) {
		r["id"] = p_cell.get("id", "");
		r["forced"] = view->get_forced_state();
		r["theme_variant"] = view->get_theme_variant();
		r["text_scale"] = view->get_text_scale();
		r["color_scheme"] = (int)view->get_color_scheme();
		const Ref<HtmlElement> target = view->query_selector("[disabled], [aria-disabled='true']");
		r["disabled_present"] = target.is_valid() && target->is_valid();
	}
	memdelete(view);
	_restore_device();
	return r;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pictures

String HtmlUIGallery::get_output_dir() const {
	if (!output_dir.is_empty()) {
		return output_dir;
	}
	const String env = OS::get_singleton()->get_environment("HTML_UI_TEST_OUTPUT");
	return env.is_empty() ? String("user://html_ui_gallery_output") : env.path_join("gallery");
}

void HtmlUIGallery::queue_cell(const Dictionary &p_cell) {
	ERR_FAIL_COND_MSG(!is_inside_tree(), "HtmlUIGallery.queue_cell(): the gallery must be in the scene tree to draw.");
	queue.push_back(p_cell);
	set_process(true);
}

void HtmlUIGallery::queue_cells(const TypedArray<Dictionary> &p_cells) {
	for (int i = 0; i < p_cells.size(); i++) {
		queue_cell(p_cells[i]);
	}
}

void HtmlUIGallery::clear_queue() {
	queue.clear();
	if (!current.is_empty()) {
		_clear_current();
	}
	_restore_device();
	set_process(false);
}

void HtmlUIGallery::_clear_current() {
	current_tester = Ref<HtmlUITester>();
	if (current_view) {
		current_view->get_parent()->remove_child(current_view);
		memdelete(current_view);
		current_view = nullptr;
	}
	current = Dictionary();
	if (viewport) {
		viewport->set_update_mode(SubViewport::UPDATE_DISABLED);
	}
}

// The viewport a cell is drawn in is made when the first one is, so a gallery with no renderer (a headless run) never puts one in the tree.
void HtmlUIGallery::_ensure_viewport() {
	if (viewport) {
		return;
	}
	viewport = memnew(SubViewport);
	viewport->set_disable_input(true);
	viewport->set_transparent_background(false);
	viewport->set_clear_mode(SubViewport::CLEAR_MODE_ALWAYS);
	viewport->set_update_mode(SubViewport::UPDATE_DISABLED);
	viewport->set_size(cell_size);
	add_child(viewport, false, INTERNAL_MODE_FRONT);
}

void HtmlUIGallery::_begin_next() {
	if (queue.is_empty()) {
		_restore_device();
		set_process(false);
		emit_signal(SNAME("queue_finished"), finished_count);
		finished_count = 0;
		return;
	}
	current = queue[0];
	queue.remove_at(0);
	if (DisplayServer::get_singleton()->get_name() == "headless") {
		const Dictionary failed = current;
		_clear_current();
		emit_signal(SNAME("cell_failed"), failed, String("This run has no renderer (--headless). Draw the gallery in a window (xvfb-run in CI)."));
		return;
	}
	_ensure_viewport();
	viewport->set_size(cell_size);
	viewport->set_update_mode(SubViewport::UPDATE_ALWAYS);
	current_view = memnew(HtmlView);
	viewport->add_child(current_view);
	current_view->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	current_view->set_size(Size2(cell_size));
	const Dictionary applied = apply_cell(current_view, current);
	if (applied.is_empty()) {
		const Dictionary failed = current;
		_clear_current();
		emit_signal(SNAME("cell_failed"), failed, String("The page is not in the gallery."));
		return;
	}
	current_tester = HtmlUITester::create(current_view);
	current_tester->set_print_failures(false);
	current_tester->settle();
	wait_frames = 3; // the pass that draws what settle() left, and the frames the draw and the read-back take
}

void HtmlUIGallery::_finish_current(const Ref<Image> &p_image, const String &p_error) {
	const Dictionary done = current;
	_clear_current();
	if (p_image.is_null()) {
		emit_signal(SNAME("cell_failed"), done, p_error);
	} else {
		finished_count++;
		emit_signal(SNAME("cell_rendered"), done, p_image);
	}
}

void HtmlUIGallery::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PROCESS: {
			if (current.is_empty()) {
				_begin_next();
				return;
			}
			if (current_view) {
				current_view->update_now();
			}
			if (--wait_frames > 0) {
				return;
			}
			Ref<Image> image = viewport->get_texture()->get_image();
			if (image.is_null() || image->is_empty()) {
				_finish_current(Ref<Image>(), "The viewport gave no picture.");
				return;
			}
			image->convert(Image::FORMAT_RGBA8);
			if (!Math::is_equal_approx((double)image_scale, 1.0)) {
				image->resize(MAX(1, (int)Math::round(image->get_width() * image_scale)), MAX(1, (int)Math::round(image->get_height() * image_scale)), Image::INTERPOLATE_LANCZOS);
			}
			_finish_current(image, String());
		} break;
		case NOTIFICATION_EXIT_TREE: {
			clear_queue();
		} break;
	}
}

bool HtmlUIGallery::compare_cell(const Dictionary &p_cell, const Ref<Image> &p_image, const String &p_golden_dir, double p_tolerance, bool p_update) {
	ERR_FAIL_COND_V(p_image.is_null(), false);
	if (comparer.is_null()) {
		comparer.instantiate();
		comparer->set_print_failures(false);
	}
	comparer->clear_failures();
	String out = get_output_dir();
	if (out.begins_with("res://") || out.begins_with("user://")) {
		out = ProjectSettings::get_singleton()->globalize_path(out);
	}
	comparer->set_output_dir(out.path_join(String(p_cell.get("entry", ""))));
	comparer->set_update_goldens(p_update);
	return comparer->compare_image_golden(p_image, get_golden_path(p_cell, p_golden_dir), p_tolerance);
}

String HtmlUIGallery::get_last_failure() const {
	if (comparer.is_null()) {
		return String();
	}
	return String("\n").join(comparer->get_failures());
}

void HtmlUIGallery::_bind_methods() {
	ClassDB::bind_static_method("HtmlUIGallery", D_METHOD("get_state_names"), &HtmlUIGallery::get_state_names);
	ClassDB::bind_method(D_METHOD("scan", "root"), &HtmlUIGallery::scan);
	ClassDB::bind_method(D_METHOD("get_root"), &HtmlUIGallery::get_root);
	ClassDB::bind_method(D_METHOD("get_entries"), &HtmlUIGallery::get_entries);
	ClassDB::bind_method(D_METHOD("get_entry", "id"), &HtmlUIGallery::get_entry);
	ClassDB::bind_method(D_METHOD("get_problems"), &HtmlUIGallery::get_problems);
	ClassDB::bind_method(D_METHOD("make_cells", "options"), &HtmlUIGallery::make_cells, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("make_standard_cells", "entries"), &HtmlUIGallery::make_standard_cells, DEFVAL(PackedStringArray()));
	ClassDB::bind_method(D_METHOD("get_golden_path", "cell", "golden_dir"), &HtmlUIGallery::get_golden_path);
	ClassDB::bind_method(D_METHOD("apply_cell", "view", "cell"), &HtmlUIGallery::apply_cell);
	ClassDB::bind_method(D_METHOD("inspect_cell", "cell"), &HtmlUIGallery::inspect_cell);
	ClassDB::bind_method(D_METHOD("restore_input_device"), &HtmlUIGallery::restore_input_device);
	ClassDB::bind_method(D_METHOD("set_cell_size", "size"), &HtmlUIGallery::set_cell_size);
	ClassDB::bind_method(D_METHOD("get_cell_size"), &HtmlUIGallery::get_cell_size);
	ClassDB::bind_method(D_METHOD("set_image_scale", "scale"), &HtmlUIGallery::set_image_scale);
	ClassDB::bind_method(D_METHOD("get_image_scale"), &HtmlUIGallery::get_image_scale);
	ClassDB::bind_method(D_METHOD("set_output_dir", "dir"), &HtmlUIGallery::set_output_dir);
	ClassDB::bind_method(D_METHOD("get_output_dir"), &HtmlUIGallery::get_output_dir);
	ClassDB::bind_method(D_METHOD("queue_cell", "cell"), &HtmlUIGallery::queue_cell);
	ClassDB::bind_method(D_METHOD("queue_cells", "cells"), &HtmlUIGallery::queue_cells);
	ClassDB::bind_method(D_METHOD("clear_queue"), &HtmlUIGallery::clear_queue);
	ClassDB::bind_method(D_METHOD("get_queue_size"), &HtmlUIGallery::get_queue_size);
	ClassDB::bind_method(D_METHOD("is_rendering"), &HtmlUIGallery::is_rendering);
	ClassDB::bind_method(D_METHOD("compare_cell", "cell", "image", "golden_dir", "tolerance", "update"), &HtmlUIGallery::compare_cell, DEFVAL(0.004), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_last_failure"), &HtmlUIGallery::get_last_failure);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "cell_size"), "set_cell_size", "get_cell_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "image_scale", PROPERTY_HINT_RANGE, "0.05,4,0.05"), "set_image_scale", "get_image_scale");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "output_dir"), "set_output_dir", "get_output_dir");

	ADD_SIGNAL(MethodInfo("cell_rendered", PropertyInfo(Variant::DICTIONARY, "cell"), PropertyInfo(Variant::OBJECT, "image", PROPERTY_HINT_RESOURCE_TYPE, "Image")));
	ADD_SIGNAL(MethodInfo("cell_failed", PropertyInfo(Variant::DICTIONARY, "cell"), PropertyInfo(Variant::STRING, "message")));
	ADD_SIGNAL(MethodInfo("queue_finished", PropertyInfo(Variant::INT, "rendered")));
}

HtmlUIGallery::HtmlUIGallery() {}

HtmlUIGallery::~HtmlUIGallery() {
	_restore_device();
}

#endif // TOOLS_ENABLED
