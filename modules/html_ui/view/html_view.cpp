/**************************************************************************/
/*  html_view.cpp                                                         */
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

#include "../dom/html_message.h"
#include "../layout/hyphenation.h"
#include "../layout/image_source.h"
#include "../layout/layout_used_values.h"
#include "../layout/layout_work_stats.h"
#include "../layout/transform_context.h"
#include "../paint/display_list_builder.h"
#include "../paint/image_decode.h"
#include "../paint/shader_picture.h"
#include "../style/css_lint.h"
#include "../style/css_values.h"
#include "../theme/stylesheet_links.h"
#include "html_locale_format.h"
#include "html_model_history.h"
#include "html_mods.h"
#include "html_parser_decl.h"
#include "html_system_env.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/main_loop.h"
#include "core/os/os.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/control_pending_size.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/display/display_server.h"
#include "servers/text/text_server.h"

#include "modules/html_ui/view/html_motion.h"

// Not under AddressSanitizer and ThreadSanitizer: their allocators answer mallinfo2() with zeros, so the method says -1 (not available) there.
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33)) && !defined(ASAN_ENABLED) && !defined(TSAN_ENABLED)
#include <malloc.h>
#define HTML_UI_HAVE_MALLINFO2 1
#endif

using namespace HtmlUI;

static const StringName &tag_slot() {
	static const StringName s("godot-slot");
	return s;
}

HtmlView::InputTap HtmlView::input_tap = nullptr;

HtmlView::HtmlView() {
	if (ProjectSettings::get_singleton()) {
		text_rendering = (TextRendering)CLAMP((int)GLOBAL_GET("html_ui/text/rendering"), 0, 2);
		msdf_min_size = MAX(1.0f, (float)GLOBAL_GET("html_ui/text/msdf_min_size"));
		async_image_decode = (bool)GLOBAL_GET("html_ui/images/async_decode") && !Engine::get_singleton()->is_editor_hint();
		touch_text_selection = (bool)GLOBAL_GET("html_ui/gestures/touch_text_selection");
		mouse_text_selection = (bool)GLOBAL_GET("html_ui/gestures/mouse_text_selection");
		// The editor's own views are written back to their files through the spans.
		dom.set_keep_source_spans((bool)GLOBAL_GET("html_ui/debug/keep_source_spans") || Engine::get_singleton()->is_editor_hint());
	}
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);
	scrollbar_support.init(this);
	timelines.init(this);
	style_engine.set_timeline_provider(&timelines);
	layout_engine.scrollbars = &scrollbar_support;
	style_engine.set_user_agent_sheet_enabled(true);
	limits = Limits::from_project_settings();
	gate.set_limits(&limits);
	gate.set_reporter(
			[](void *p_view, const String &p_text) {
				// What a sandbox refused goes to the view's console as well as the log.
				HtmlView *view = static_cast<HtmlView *>(p_view);
				view->console_page_entry(HtmlUI::HtmlConsole::LEVEL_WARNING, p_text.begins_with("HtmlView: ") ? p_text.substr(10) : p_text, view->get_base_path());
			},
			this);
	layout_engine.gate = &gate;
	layout_engine.media = &media;
	layout_engine.media_env = &last_env;
	dom.set_limits(limits.max_dom_nodes > 0 ? limits.max_dom_nodes : INT32_MAX, limits.max_dom_depth > 0 ? limits.max_dom_depth : INT32_MAX);
	style_engine.set_max_animations(limits.max_animations);
	localization.init(this); // localisation
	dom.set_localizer(&localization);
}

// A child Control is matched to its <godot-slot> by name, so a Control that arrives, leaves, moves or is renamed changes what
// the slots hold even when the page itself is untouched: queue the placement (the slot's size is the page's, so no layout).
void HtmlView::_on_children_changed() {
	for (int i = 0; i < get_child_count(false); i++) {
		Node *child = get_child(i);
		if (!child->is_connected(SNAME("renamed"), callable_mp(this, &HtmlView::_on_child_renamed))) {
			child->connect(SNAME("renamed"), callable_mp(this, &HtmlView::_on_child_renamed));
		}
	}
	slots_dirty = true;
	queue_update();
}

void HtmlView::_on_child_renamed() {
	slots_dirty = true;
	queue_update();
}

HtmlView::Measure &HtmlView::_measure() {
	if (!measure) {
		measure = memnew(Measure);
		HtmlUI::layout_work().min_size_trees++;
		measure->engine.gate = &gate;
		measure->engine.media_env = &last_env;
		measure->engine.media = &media;
	}
	return *measure;
}

HtmlView::~HtmlView() {
	_pool_free_state();
	_note_face_list(0);
	HtmlUI::html_ui_shader_pictures_release((uint64_t)get_instance_id()); // the pictures of its shader() masks and border images
	view_transitions.clear(*this);
	_tooling_exit_tree();
	_tooling_free();
	if (rare.is_made()) {
		rare->touch_selection.free_overlay();
	}
	_clear_overflow_overlay();
	if (rare.is_made()) {
		rare->drag_drop.clear(*this);
	}
	bindings.clear(*this); // binding: disconnects the signals of the Objects it observes
	components.clear(*this, false); // components: their scripts hold element handles, which unregister from `handles`
	painter.clear();
	for (const Ref<Shader> &sh : watched_shaders) {
		if (sh.is_valid() && sh->is_connected(CoreStringName(changed), callable_mp(this, &HtmlView::_on_shader_changed))) {
			sh->disconnect(CoreStringName(changed), callable_mp(this, &HtmlView::_on_shader_changed));
		}
	}
	for (const Ref<StyleBox> &sb : watched_styleboxes) {
		if (sb.is_valid() && sb->is_connected(CoreStringName(changed), callable_mp(this, &HtmlView::_on_stylebox_changed))) {
			sb->disconnect(CoreStringName(changed), callable_mp(this, &HtmlView::_on_stylebox_changed));
		}
	}
	for (const Ref<CssStyleSheet> &s : stylesheets) {
		_disconnect_sheet(s);
	}
	for (const Ref<CssStyleSheet> &s : document_sheets) {
		_disconnect_sheet(s);
	}
	for (const Ref<CssStyleSheet> &s : import_sheets) {
		_disconnect_sheet(s);
	}
	if (document.is_valid()) {
		document->disconnect_changed(callable_mp(this, &HtmlView::_on_document_changed));
	}
	memdelete(measure);
	measure = nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Properties, documents and sheets

void HtmlView::set_document(const Ref<HtmlDocument> &p_document) {
	if (document == p_document) {
		return;
	}
	if (document.is_valid()) {
		document->disconnect_changed(callable_mp(this, &HtmlView::_on_document_changed));
	}
	document = p_document;
	if (document.is_valid()) {
		document->connect_changed(callable_mp(this, &HtmlView::_on_document_changed));
		load_html_string(document->get_source(), document->get_path());
	} else {
		load_html_string(String(), String());
	}
}

String HtmlView::_document_path() const {
	// load_html_string() records the document's own path (or the caller's base_path): <link href> and url() resolve against it.
	return base_path;
}

void HtmlView::_on_document_changed() {
	// Hot reload: the file changed on disk (or the source was edited in the inspector).
	pool_dirty |= POOL_DOM_EDIT; // (a pooled view of the page that was loaded before is not the page now)
	if (document.is_valid()) {
		suppress_navigation_transition = true; // the same page, changed: not a navigation
		load_html_string(document->get_source(), document->get_path());
		suppress_navigation_transition = false;
	}
}

void HtmlView::_connect_sheet(const Ref<CssStyleSheet> &p_sheet) {
	if (p_sheet.is_valid() && !p_sheet->is_connected(CoreStringName(changed), callable_mp(this, &HtmlView::_on_sheet_changed))) {
		p_sheet->connect(CoreStringName(changed), callable_mp(this, &HtmlView::_on_sheet_changed));
	}
}

void HtmlView::_disconnect_sheet(const Ref<CssStyleSheet> &p_sheet) {
	if (p_sheet.is_valid() && p_sheet->is_connected(CoreStringName(changed), callable_mp(this, &HtmlView::_on_sheet_changed))) {
		p_sheet->disconnect(CoreStringName(changed), callable_mp(this, &HtmlView::_on_sheet_changed));
	}
}

void HtmlView::_on_sheet_changed() {
	sheets_dirty.note_edit();
	queue_update();
}

// A StyleBox edited in the inspector (or by script) emits changed: draw it again.
void HtmlView::_on_stylebox_changed() {
	html_ui_stylebox_touched();
	paint_forced = true;
	queue_update();
}

void HtmlView::_on_shader_changed() {
	paint_forced = true;
	queue_update();
}

void HtmlView::_watch_shaders() {
	if (display_list.chunks_valid && display_list.chunks_with_shaders == 0 && watched_shaders.is_empty()) {
		return;
	}
	if (display_list.chunks_valid && display_list.watch_serial == watched_shader_serial) {
		return; // no chunk with a shader or a stylebox came or went since the last look
	}
	watched_shader_serial = display_list.watch_serial;
	const Callable on_changed = callable_mp(this, &HtmlView::_on_shader_changed);
	Vector<Ref<Shader>> now;
	display_list.collect_shaders(now);
	for (const Ref<Shader> &old : watched_shaders) {
		if (old.is_valid() && !now.has(old) && old->is_connected(CoreStringName(changed), on_changed)) {
			old->disconnect(CoreStringName(changed), on_changed);
		}
	}
	for (const Ref<Shader> &sh : now) {
		if (sh.is_valid() && !sh->is_connected(CoreStringName(changed), on_changed)) {
			sh->connect(CoreStringName(changed), on_changed);
		}
	}
	watched_shaders = now;
}

void HtmlView::_watch_styleboxes() {
	if (display_list.chunks_valid && display_list.chunks_with_styleboxes == 0 && watched_styleboxes.is_empty()) {
		return;
	}
	if (display_list.chunks_valid && display_list.watch_serial == watched_stylebox_serial) {
		return; // no chunk with a shader or a stylebox came or went since the last look
	}
	watched_stylebox_serial = display_list.watch_serial;
	const Callable on_changed = callable_mp(this, &HtmlView::_on_stylebox_changed);
	Vector<Ref<StyleBox>> now;
	display_list.collect_styleboxes(now);
	for (const Ref<StyleBox> &old : watched_styleboxes) {
		if (old.is_valid() && !now.has(old) && old->is_connected(CoreStringName(changed), on_changed)) {
			old->disconnect(CoreStringName(changed), on_changed);
		}
	}
	for (const Ref<StyleBox> &sb : now) {
		if (sb.is_valid() && !sb->is_connected(CoreStringName(changed), on_changed)) {
			sb->connect(CoreStringName(changed), on_changed);
		}
	}
	watched_styleboxes = now;
}

void HtmlView::set_stylesheets(const TypedArray<CssStyleSheet> &p_sheets) {
	for (const Ref<CssStyleSheet> &s : stylesheets) {
		_disconnect_sheet(s);
	}
	stylesheets.clear();
	for (int i = 0; i < p_sheets.size(); i++) {
		Ref<CssStyleSheet> s = p_sheets[i];
		if (s.is_valid()) {
			_connect_sheet(s);
			stylesheets.push_back(s);
		}
	}
	sheets_dirty = true;
	queue_update();
}

TypedArray<CssStyleSheet> HtmlView::get_stylesheets() const {
	TypedArray<CssStyleSheet> result;
	for (const Ref<CssStyleSheet> &s : stylesheets) {
		result.push_back(s);
	}
	return result;
}

void HtmlView::set_user_agent_stylesheet(bool p_enabled) {
	user_agent_stylesheet = p_enabled;
	style_engine.set_user_agent_sheet_enabled(p_enabled);
	style_full = true;
	queue_update();
}

Ref<HtmlViewTransition> HtmlView::start_view_transition(const Callable &p_update, const PackedStringArray &p_types) {
	return view_transitions.start(*this, p_update, p_types);
}

Ref<HtmlViewTransition> HtmlView::get_view_transition() const {
	return view_transitions.get_current();
}

void HtmlView::add_stylesheet_string(const String &p_css) {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_limits(limits);
	sheet->set_source(p_css);
	_keep_sheet_apart(sheet);
	string_sheets.push_back(sheet);
	sheets_dirty = true;
	queue_update();
}

void HtmlView::add_mod_stylesheet(const String &p_css, const String &p_path, bool p_needs_sandbox, bool p_page_only, const String &p_confine_mod, const Vector<StringName> &p_confine_tags) {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_limits(limits);
	if (!p_path.is_empty()) {
		sheet->set_path_cache(p_path);
	}
	sheet->set_source(p_css);
	sheet->confine_mod = p_confine_mod;
	sheet->confine_tags = p_confine_tags;
	string_sheets.push_back(sheet);
	if (p_needs_sandbox) {
		sandbox_sheets.push_back(sheet);
	}
	if (p_page_only) {
		mod_page_sheets.push_back(sheet);
	}
	sheets_dirty = true;
	queue_update();
}

void HtmlView::_drop_sheets(Vector<Ref<CssStyleSheet>> &p_sheets) {
	if (p_sheets.is_empty()) {
		return;
	}
	for (const Ref<CssStyleSheet> &sheet : p_sheets) {
		string_sheets.erase(sheet);
	}
	p_sheets.clear();
	sheets_dirty = true;
	queue_update();
}

String HtmlView::register_property(const String &p_name, const String &p_syntax, bool p_inherits, const Variant &p_initial_value) {
	const bool has_initial = p_initial_value.get_type() != Variant::NIL;
	const String error = style_engine.register_property(p_name, p_syntax, p_inherits, has_initial, has_initial ? String(p_initial_value) : String());
	if (error.is_empty()) {
		sheets_dirty = true; // The registry is part of the style index: restyle everything.
		queue_update();
	}
	return error;
}

void HtmlView::clear_stylesheet_strings() {
	string_sheets.clear();
	mod_page_sheets.clear();
	sandbox_sheets.clear();
	sheets_dirty = true;
	queue_update();
}

static bool is_remote_or_special(const String &p_href) {
	return p_href.begins_with("http:") || p_href.begins_with("https:") || p_href.begins_with("data:") || p_href.begins_with("//");
}

// Two sheets of one view never read the same parse (CssStyleSheet::unshare()).
void HtmlView::_keep_sheet_apart(const Ref<CssStyleSheet> &p_sheet) {
	const CssStyleSheetData *shared = &p_sheet->get_data();
	for (const Vector<Ref<CssStyleSheet>> *list : { &string_sheets, &document_sheets }) {
		for (const Ref<CssStyleSheet> &other : *list) {
			if (&other->get_data() == shared) {
				p_sheet->unshare();
				return;
			}
		}
	}
}

void HtmlView::_collect_document_sheets() {
	for (const Ref<CssStyleSheet> &s : document_sheets) {
		_disconnect_sheet(s);
	}
	document_sheets.clear();
	sheet_origins.clear();
	static const StringName link_tag("link"), style_tag("style"), rel_attr("rel"), href_attr("href");
	const String doc_path = _document_path();
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		const HtmlUI::Node &node = dom.get(n);
		// (a `<style>` or `<link>` in a confined mod's markup would reach the whole page)
		if (node.type != NODE_ELEMENT || node.inert) {
			continue;
		}
		if (node.tag == link_tag) {
			const String *rel = dom.get_attribute(n, rel_attr);
			const String *href = dom.get_attribute(n, href_attr);
			if (!rel || !href || !(" " + rel->to_lower() + " ").contains(" stylesheet ") || is_remote_or_special(*href)) {
				continue;
			}
			String path = *href;
			if (!path.contains("://") && !path.begins_with("/") && !doc_path.is_empty()) {
				path = doc_path.get_base_dir().path_join(path).simplify_path();
			}
			int link_line = 0, link_column = 0;
			source_place(n, href_attr, link_line, link_column);
			const String link_subject = vformat("<link href=\"%s\">", *href);
			if (!gate.allows_path(path)) {
				report_problem(HtmlConsole::LEVEL_WARNING, String(), link_line, link_column, n, link_subject, vformat("'%s' is outside the folders this page may read (html_ui/security/allowed_roots).", path), "Move the file into an allowed folder, or add its folder to html_ui/security/allowed_roots.");
				continue;
			}
			if (!FileAccess::exists(path) && !ResourceLoader::exists(path)) {
				// The likeliest first mistake: say it here, with the page and the line, rather than the loader's own "Failed loading resource".
				report_problem(HtmlConsole::LEVEL_ERROR, String(), link_line, link_column, n, link_subject, vformat("the style sheet '%s' does not exist, so the page is drawn without it.", path), "Check the href: it is relative to this page's folder, and file names are case sensitive on Linux and in an export.");
				continue;
			}
			if (!limits.sandbox && HtmlMods::is_confined_path(path)) {
				report_problem(HtmlConsole::LEVEL_WARNING, String(), link_line, link_column, n, link_subject, vformat("'%s' belongs to a mod without the FULL policy, whose style sheets go only into a view with sandbox on.", path), "Turn the view's sandbox on, or use HtmlMod.add_style_sheets() on a sandboxed view.");
				continue;
			}
			Ref<CssStyleSheet> sheet = _load_sheet_file(path);
			if (sheet.is_null()) {
				report_problem(HtmlConsole::LEVEL_ERROR, String(), link_line, link_column, n, link_subject, vformat("the style sheet '%s' could not be loaded, so the page is drawn without it.", path), "Check that it is a plain .css file (a sandboxed page loads nothing else) and that Godot can read it.");
				continue;
			}
			HashMap<String, SheetOverride>::Iterator edited = rare.is_made() ? rare->sheet_overrides.find(path) : HashMap<String, SheetOverride>::Iterator();
			if (edited) {
				if (FileAccess::get_modified_time(path) == edited->value.modified) {
					if (sheet->get_source() != edited->value.text) {
						sheet->set_source(edited->value.text); // before it is connected: this is not a change to react to
					}
				} else {
					rare->sheet_overrides.remove(edited); // the file changed on disk since: its text wins
				}
			}
			_connect_sheet(sheet);
			document_sheets.push_back(sheet);
			SheetOrigin origin;
			origin.sheet = sheet;
			origin.file = path;
			sheet_origins.push_back(origin);
		} else if (node.tag == style_tag) {
			Ref<CssStyleSheet> sheet;
			sheet.instantiate();
			sheet->set_limits(limits);
			sheet->set_source(dom.get_text_content(n));
			_keep_sheet_apart(sheet);
			document_sheets.push_back(sheet);
			SheetOrigin origin;
			origin.sheet = sheet;
			origin.file = doc_path;
			origin.style_node = n;
			if (node.first_child != INVALID_NODE && dom.get(node.first_child).type == NODE_TEXT && dom.get_span(node.first_child).is_valid() && node.first_child == node.last_child) {
				origin.text_offset = dom.get_span(node.first_child).begin;
			}
			sheet_origins.push_back(origin);
		}
	}
}

void HtmlView::_rebuild_sheet_entries() {
	sheet_entries.clear();
	for (const Ref<CssStyleSheet> &s : import_sheets) {
		_disconnect_sheet(s);
	}
	import_sheets.clear();
	int order = 0;
	Vector<String> import_stack;
	// Components: scoped sheets come first, so the page wins ties. A confined mod's come before the game's components' too, so a
	// name both define (@keyframes, @font-face) is the game's. So do a confined mod's sheets from HtmlMod::add_style_sheets().
	for (const Ref<CssStyleSheet> &s : string_sheets) {
		if (!s->confine_mod.is_empty()) {
			// '#' is in no tag. A mod's own page is all the mod's, so nothing is confined there.
			s->confine_tag = s->confine_mod != mod_page ? StringName("#" + s->confine_mod) : StringName();
		}
	}
	for (const bool confined : { true, false }) {
		for (const Ref<CssStyleSheet> &s : components.get_sheets()) {
			if ((s->confine_tag != StringName()) == confined) {
				_add_sheet_entry(s, order, 0, false, String(), import_stack);
			}
		}
		for (const Ref<CssStyleSheet> &s : string_sheets) {
			if (confined && s->confine_tag != StringName()) {
				_add_sheet_entry(s, order, 0, false, String(), import_stack);
			}
		}
	}
	for (const Ref<CssStyleSheet> &s : stylesheets) {
		_add_sheet_entry(s, order, 0, false, String(), import_stack);
	}
	for (const Ref<CssStyleSheet> &s : document_sheets) {
		_add_sheet_entry(s, order, 0, false, String(), import_stack);
	}
	for (const Ref<CssStyleSheet> &s : string_sheets) {
		if (s->confine_tag == StringName()) {
			_add_sheet_entry(s, order, 0, false, String(), import_stack);
		}
	}
	_sync_theme_variables();
	if (CssStyleSheet *transition_sheet = view_transitions.get_sheet()) {
		// The user agent rules of a running view transition's pseudo-elements: below every author rule that styles them.
		StyleSheetEntry e;
		e.sheet = &transition_sheet->get_data();
		e.owner = transition_sheet->get_data_owner();
		e.origin = ORIGIN_USER_AGENT;
		e.order = order++;
		sheet_entries.push_back(e);
	}
	// A link to a face this page declares (StylesheetLinks) can be followed now.
	for (const StyleSheetEntry &e : sheet_entries) {
		if (e.sheet && e.sheet->source.contains("@font-face")) {
			StylesheetLinks::notify_variables_changed();
			break;
		}
	}
}

void HtmlView::load_html_string(const String &p_html, const String &p_base_path) {
	view_transitions.before_load(*this, p_html); // ends a running transition, before the DOM it added its elements to goes; or keeps the old page for one
	bindings.clear(*this); // binding
	components.clear(*this, true); // components
	_clear_interaction_state();
	epoch++;
	mod_page = mod_page_next;
	mod_page_confined = mod_page_next_confined;
	mod_page_next = String();
	mod_page_next_confined = false;
	_drop_sheets(mod_page_sheets); // the last mod page's sheets are not this page's
	image_waits.clear(); // the pictures the old page was waiting for are nothing to this one
	gate.reset();
	if (!suppress_navigation_transition && rare.is_made()) {
		rare->sheet_overrides.clear(); // another page: the edits were to this one
	}
	update_suspended = false;
	warned_budget = false;
	handlers_due = false;
	if (rare.is_made()) {
		rare->reported_handlers.clear(); // the page is another one, or the same one changed: its handlers are told again
	}
	// Everything that points into the old DOM goes first: the layout tree and display list hold pointers into the styles.
	media.clear(); // the players and frames of the old document
	video_controls.clear();
	painter.clear();
	layout_tree.reset_content_visibility();
	layout_tree.clear();
	cull_cache.invalidate();
	if (measure) {
		measure->tree.reset_content_visibility();
		measure->tree.clear();
	}
	cv_pinned = HtmlUI::INVALID_NODE;
	cv_signature = 0;
	display_list.clear();
	scrolled_boxes.clear();
	style_result.clear_styles();
	style_result.pseudo_styles.clear();
	dom.clear();
	listeners.clear();
	listener_counts.clear();
	HtmlConsole::detach_handlers(get_instance_id());
	on_handlers.clear();
	handles.clear();
	detached.clear();
	scroll_positions.clear();
	document_scroll = Vector2();
	if (rare.is_made()) {
		rare->touch = TouchScroll();
	}
	html_source = p_html;
	has_pending_fragment = false;
	pending_fragment = String();
	if (!p_base_path.is_empty()) {
		// A URL's fragment is not part of the document's path: `res://pages/help.html#install` loads help.html and navigates to #install
		// once it is laid out. (A path with a `#` in a folder name needs the fragment spelled out, `#`, to keep it.)
		const int hash = p_base_path.rfind("#");
		if (hash >= 0 && p_base_path.find("/", hash) < 0) {
			base_path = p_base_path.substr(0, hash);
			pending_fragment = p_base_path.substr(hash + 1);
			has_pending_fragment = true;
		} else {
			base_path = p_base_path;
		}
	} else if (document.is_valid()) {
		base_path = document->get_path();
	} else {
		base_path = String();
	}
	if (!p_html.is_empty()) {
		Vector<String> errors;
		const Error err = html_parse_document(p_html, dom, &errors);
		if (err != OK) {
			report_problem(HtmlConsole::LEVEL_ERROR, base_path, 0, 0, INVALID_NODE, String(), vformat("the document could not be parsed (error %d).", (int)err), "Check that the file is valid UTF-8 text.");
		}
		for (const String &e : errors) {
			// "line:column: message". A limit that cut the page short is a warning with its own fix; the rest is what a browser recovers from.
			const int c1 = e.find_char(':');
			const int c2 = c1 < 0 ? -1 : e.find_char(':', c1 + 1);
			const int line = c2 < 0 ? 0 : e.substr(0, c1).to_int();
			const int column = c2 < 0 ? 0 : e.substr(c1 + 1, c2 - c1 - 1).to_int();
			const String message = c2 < 0 ? e : e.substr(c2 + 1).strip_edges();
			if (message.contains("(html_ui/limits/")) {
				report_problem(HtmlConsole::LEVEL_WARNING, base_path, 0, 0, INVALID_NODE, String(), message, String());
			} else {
				print_verbose(html_author_message(base_path, line, column, String(), "HTML parse error: " + message, String()));
			}
		}
	}
	gate.set_page(base_path);
	style_engine.set_document_base_path(base_path);
	style_engine.set_quirks_mode(dom.is_quirks_mode());
	_collect_document_sheets();
	const uint32_t collected_changes = sheets_dirty.changes;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		_sync_form_state(n);
	}
	components.expand_all(*this); // components
	bindings.scan(*this, dom.get_document()); // binding
	Widgets::sync_document(*this); // tab lists and splitters in step with their markup
	schedule_handler_check();
	localization.reset(); // localisation
	tooltips.clear();
	localization.apply_root_attributes(dom);
	variant_attr_applied = false; // a new document: its own data-theme is the page's again
	(void)_sync_theme_variant_attribute();
	sheets_dirty = true;
	// Collected above, so the first update takes the sheets as they are and a sheet that is missing is told once. Not so when something
	// since (a component's _ready) added, changed or removed a <style> or <link>: it collects them again.
	sheets_dirty.collected = sheets_dirty.changes == collected_changes;
	font_faces_signature = 0; // another page: its faces are registered, whatever they say
	style_full = true;
	layout_forced = true;
	paint_forced = true;
	seen_version = UINT64_MAX;
	autofocus_pending = true;
	min_size_cache = Size2();
	queue_update();
	if (min_size_requested) {
		update_minimum_size();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The pipeline

// The size the page is laid out and styled for: the Control's size on a grid of 1/1024 px. A control that moves (translate_to() sets its
// position, and Control derives the size from the offsets again) changes its size by 1e-5 px a frame from float rounding, and that is
// not a resize: it restyled (100vh), laid out and painted the whole page every frame of a flight (task 534).
Size2 HtmlView::_layout_size() const {
	const Size2 s = measure_size_given ? measure_size : get_size();
	return Size2(Math::round(s.x * 1024.0f) / 1024.0f, Math::round(s.y * 1024.0f) / 1024.0f);
}

HtmlUI::MediaEnvironment HtmlView::_make_environment(const String &p_theme_variant) const {
	MediaEnvironment env;
	env.viewport_size = _layout_size();
	env.root_font_size = env_valid ? last_env.root_font_size : 16.0f;
	env.input_gamepad = gamepad_connected;
	const SystemEnvironment::Global &sys = SystemEnvironment::get_global();
	Window *in_window = is_inside_tree() ? get_window() : nullptr;
	const Transform2D to_screen = in_window ? get_viewport()->get_final_transform() * get_global_transform_with_canvas() : Transform2D(); // the window's stretch included
	const SystemEnvironment::WindowEnv &win = SystemEnvironment::get_window(in_window);
	system_scale = win.scale;
	system_env_serial = SystemEnvironment::get_serial();
	env.device_pixel_ratio = win.scale;
	env.prefers_dark = sys.prefers_dark;
	env.prefers_reduced_motion = sys.prefers_reduced_motion;
	env.prefers_contrast = sys.prefers_contrast;
	env.prefers_reduced_transparency = sys.prefers_reduced_transparency;
	if (sys.touch_only) {
		env.hover = false;
		env.pointer_fine = false;
	}
	if (env.device_pixel_ratio <= 0.0f) {
		env.device_pixel_ratio = 1.0f;
	}
	// Device pixels per CSS px: the display's scale, or what the canvas scale (content scale, a zoomed parent) makes it. image-set()
	// and (resolution) read it, and SVG is rasterised at it.
	env.device_pixel_ratio = _raster_scale(in_window ? &to_screen : nullptr);
	_apply_accessibility_environment(env, p_theme_variant);
	_fill_env_vars(env, in_window, to_screen);
	return env;
}

static bool env_equal(const MediaEnvironment &a, const MediaEnvironment &b) {
	return a.viewport_size == b.viewport_size && a.device_pixel_ratio == b.device_pixel_ratio && a.prefers_dark == b.prefers_dark && a.prefers_reduced_motion == b.prefers_reduced_motion && a.prefers_contrast == b.prefers_contrast && a.forced_colors == b.forced_colors && a.prefers_reduced_transparency == b.prefers_reduced_transparency && a.prefers_reduced_sound == b.prefers_reduced_sound && a.text_scale == b.text_scale && a.min_font_size == b.min_font_size && a.input_gamepad == b.input_gamepad && a.hover == b.hover && a.pointer_fine == b.pointer_fine && a.same_env_vars(b);
}

void HtmlView::queue_update() {
	queued_by_dom_only = false;
	update_queued = true; // (what is under the pointer is where the last update left it until the next one: the hit memo stays)
	_rouse();
}

void HtmlView::note_node_changed(NodeId p_node) {
	if (pool && !bindings.is_flushing()) {
		pool_dirty |= POOL_DOM_EDIT; // a script, a component or the page itself changed the page: the bindings are not the only ones to have written to it
	}
	_sync_form_state(p_node);
	media.node_changed(p_node);
	if (dom.is_alive(p_node)) {
		static const StringName style_tag("style"), link_tag("link");
		NodeId n = p_node;
		// A <style> element's text lives in a child node.
		const HtmlUI::Node &node = dom.get(n);
		if (node.tag == style_tag || node.tag == link_tag || (node.type == NODE_TEXT && node.parent != INVALID_NODE && dom.get(node.parent).tag == style_tag)) {
			sheets_dirty.note_edit(); // (the same <style> and <link> elements in the same order: only the text of one changed)
		}
		for (NodeId c = node.first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).tag == style_tag || dom.get(c).tag == link_tag) {
				sheets_dirty.note_edit();
			}
		}
	}
	queue_update_for_dom();
}

void HtmlView::note_sheets_inserted(NodeId p_root) {
	static const StringName style_tag("style"), link_tag("link");
	for (NodeId n = p_root; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_root)) {
		if (dom.get(n).tag == style_tag || dom.get(n).tag == link_tag) {
			sheets_dirty.note_edit(); // (an element that was not there: the update finds that and collects the sheets again)
			return;
		}
	}
}

// A write to the DOM asks for an update that nothing else is needed for: when it is all that asked, the writes a pass makes in its step 0
// (the view's own: glyph labels, data-theme, the device's state) are taken by that pass and queue nothing for the next frame.
void HtmlView::queue_update_for_dom() {
	if (!update_queued) {
		update_queued = true;
		queued_by_dom_only = true;
	}
	_rouse();
}

// The text that uses one of these families (lower case) is measured and drawn again: its elements are marked for layout and paint,
// and nothing else is (the rest of the page keeps its boxes).
void HtmlView::_note_face_list(uint64_t p_list) {
	if (p_list == face_list) {
		return;
	}
	FontResolver::retain_face_list(p_list);
	FontResolver::release_face_list(face_list);
	face_list = p_list;
}

void HtmlView::_use_font_faces() {
	if (face_list != 0 && !FontResolver::activate_face_list(face_list)) {
		fonts_dirty = true; // (the list was let go: the faces are registered again in the next update)
	}
}

bool HtmlView::_tick_fonts(double p_delta) {
	if (font_display.has_unfinished()) {
		_use_font_faces(); // (a face that arrives is registered into this view's list)
	}
	Vector<String> families;
	// Another view's block period hid this one's text too: what was drawn meanwhile is drawn again.
	if (font_release_seen != FontResolver::get_release_serial()) {
		FontResolver::get_families_released_since(font_release_seen, families);
	}
	// A face arrived, or a block period ended: the text set in it is measured and drawn again.
	const bool arrived = font_display.tick(p_delta, &families);
	if (arrived) {
		_note_face_list(FontResolver::get_face_list());
	}
	font_release_seen = FontResolver::get_release_serial();
	_console_font_failures();
	if (!arrived && families.is_empty()) {
		return false;
	}
	_fonts_arrived(families);
	return true;
}

void HtmlView::_fonts_arrived(const Vector<String> &p_families) {
	if (p_families.is_empty() || !dom.is_alive(dom.get_document())) {
		layout_forced = true;
		paint_forced = true;
		queue_update();
		return;
	}
	bool any = false;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		const ComputedStyle *cs = style_result.get(dom, n);
		if (!cs) {
			continue;
		}
		for (const String &f : cs->font_family) {
			if (p_families.has(f.strip_edges().to_lower())) {
				dom.mark_dirty(n, DIRTY_LAYOUT | DIRTY_LAYOUT_SELF | DIRTY_PAINT);
				any = true;
				break;
			}
		}
	}
	// A length in ch or ex is the font's own measure: the ones set in a family that arrived are worked out again (and only those).
	if (_restyle_font_readers(p_families, false)) {
		any = true;
	}
	if (any) {
		paint_forced = true;
		queue_update();
	}
}

bool HtmlView::_restyle_font_readers(const Vector<String> &p_families, bool p_all) {
	if (!style_engine.has_font_metric_readers() || dom.size() == 0 || !dom.is_alive(dom.get_document())) {
		return false;
	}
	bool any = false;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		const ComputedStyle *cs = style_result.get(dom, n);
		if (!cs || !cs->reads_font_metrics) {
			continue;
		}
		bool set_in_family = p_all;
		for (int i = 0; i < cs->font_family.size() && !set_in_family; i++) {
			set_in_family = p_families.has(cs->font_family[i].strip_edges().to_lower());
		}
		if (set_in_family) {
			dom.mark_dirty(n, DIRTY_STYLE);
			any = true;
		}
	}
	if (any) {
		style_engine.note_fonts_changed();
	}
	return any;
}

void HtmlView::update_now() {
	if (!image_waits.is_empty()) {
		_images_poll(true); // the pictures this page was waiting for are taken now, and what uses them is marked
	}
	_update(true);
	// A synchronous update is for a caller that wants the page as it will look: the fonts on their way are waited for.
	if (font_display.is_loading()) {
		font_display.wait_all();
		if (_tick_fonts(0.0)) {
			_update(true);
		}
	}
	view_transitions.navigation_commit(*this); // a page that replaced another: its first update
	_refresh_overflow_report(); // localisation
}

// What input needs before it hit-tests: the layout of whatever changed since the last frame. update_now() forces a pass even when
// nothing did (about 20 ms on a page of 5,000 rows, task 199), so a wheel notch asks only for a pass that is pending.
void HtmlView::_update_if_pending() {
	if (laid_out_size != _layout_size()) {
		update_now();
		return;
	}
	_update(false);
}

Dictionary HtmlView::get_update_timings() const {
	Dictionary d;
	d["sheets"] = (int64_t)update_timings.sheets;
	d["style"] = (int64_t)update_timings.style;
	d["layout"] = (int64_t)update_timings.layout;
	d["display_list"] = (int64_t)update_timings.display_list;
	d["paint"] = (int64_t)update_timings.paint;
	return d;
}

Dictionary HtmlView::get_paint_stats() const {
	const HtmlUI::CanvasPainter::Stats &st = painter.get_stats();
	Dictionary d;
	d["items"] = painter.count_items();
	d["created"] = st.created;
	d["kept"] = st.kept;
	d["freed"] = st.freed;
	d["recycled"] = st.recycled;
	d["rows_rewritten"] = st.rows_rewritten;
	d["hot_cuts"] = st.hot_cuts;
	d["rows"] = st.rows;
	d["full"] = st.full;
	d["updates"] = (int64_t)update_serial;
	int clip_groups = 0, layer_groups = 0, other_groups = 0, layer_viewports = 0, shader_clips = 0, folded_filters = 0;
	painter.count_groups(clip_groups, layer_groups, other_groups, layer_viewports, shader_clips, folded_filters);
	int scissor_clips = 0, idle_scissor_clips = 0;
	painter.count_scissors(scissor_clips, idle_scissor_clips);
	d["scissor_clips"] = scissor_clips;
	d["idle_scissor_clips"] = idle_scissor_clips;
	d["clip_groups"] = clip_groups;
	d["layer_groups"] = layer_groups;
	d["opacity_groups"] = other_groups;
	d["viewport_layers"] = layer_viewports;
	d["canvas_groups"] = clip_groups + layer_groups + other_groups;
	d["offscreen_passes"] = clip_groups + layer_groups + other_groups + layer_viewports;
	d["shader_clips"] = shader_clips;
	d["folded_filters"] = folded_filters;
	LocalVector<RID> viewports;
	painter.get_viewport_rids(viewports);
	Array rids;
	for (const RID &rid : viewports) {
		rids.push_back(rid);
	}
	d["viewports"] = rids;
	// Why a build started over instead of patching the last list (task 620), counted since the view was made: see HtmlUI::PaintRebuildReason.
	Dictionary reasons;
	for (int i = HtmlUI::PAINT_REBUILD_NONE + 1; i < HtmlUI::PAINT_REBUILD_COUNT; i++) {
		reasons[HtmlUI::paint_rebuild_reason_name((HtmlUI::PaintRebuildReason)i)] = paint_cache.rebuild_counts.is_empty() ? 0 : (int64_t)paint_cache.rebuild_counts[i];
	}
	d["rebuild_reasons"] = reasons;
	d["incremental_builds"] = paint_cache.rebuild_counts.is_empty() ? 0 : (int64_t)paint_cache.rebuild_counts[HtmlUI::PAINT_REBUILD_NONE];
	d["last_rebuild_reason"] = paint_cache.last_rebuild == HtmlUI::PAINT_REBUILD_NONE ? String() : String(HtmlUI::paint_rebuild_reason_name((HtmlUI::PaintRebuildReason)paint_cache.last_rebuild));
	// And how the painter turned each list into canvas items (HtmlUI::PaintReplayReason).
	const Vector<uint32_t> &replay_counts = painter.get_replay_counts();
	Dictionary replays;
	for (int i = 0; i < HtmlUI::PAINT_REPLAY_COUNT; i++) {
		replays[HtmlUI::paint_replay_reason_name((HtmlUI::PaintReplayReason)i)] = replay_counts.is_empty() ? 0 : (int64_t)replay_counts[i];
	}
	d["replay_reasons"] = replays;
	d["last_replay_reason"] = String(HtmlUI::paint_replay_reason_name(painter.get_last_replay()));
	return d;
}

int64_t HtmlView::get_malloc_memory_usage() {
#ifdef HTML_UI_HAVE_MALLINFO2
	struct mallinfo2 mi = mallinfo2();
	return (int64_t)(mi.uordblks + mi.hblkhd);
#else
	return -1;
#endif
}

void HtmlView::_scan_and_clear_dirty(uint8_t &r_flags, bool p_clear) {
	// Only the nodes the DOM listed when it set a dirty bit are looked at, not the whole document (Dom::get_dirty_nodes()).
	uint8_t flags = 0;
	for (const NodeId id : dom.get_dirty_nodes()) {
		HtmlUI::Node &n = dom.get_mut(id);
		if (n.type == NODE_FREE) {
			continue;
		}
		flags |= n.dirty;
		if (p_clear) {
			n.dirty &= ~(DIRTY_LAYOUT | DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST | DIRTY_PAINT);
			n.dirty_paint_self = false;
			n.paint_moved_only = false;
		}
	}
	if (p_clear) {
		dom.clear_moved_nodes();
		dom.compact_dirty_nodes();
		dom.note_dirty_cleared(); // (what the climbs recorded no longer says what the ancestors carry)
	}
	r_flags = flags;
}

void HtmlView::_layout_main(const Size2 &p_size) {
	const uint32_t viewport_reads = css_viewport_read_count();
	layout_engine.layout(dom, style_result, p_size, layout_tree);
	if (css_viewport_read_count() != viewport_reads) {
		images_read_viewport = true;
	}
}

void HtmlView::_update(bool p_force, bool p_measure_only) {
	_update_once(p_force, p_measure_only);
	if (p_measure_only) {
		return;
	}
	if (unlikely(!updating && bindings.after_layout(*this))) {
		// Rows that changed place are seen where they were first: never drawn where they are going.
		animating = true;
		anim_dirty = false;
		style_engine.animate(dom, style_result, anim_time);
		queue_update();
		_update_once(p_force);
	}
}

// Whether a forced update (update_now()) has nothing to do: it was asked for with nothing pending, and nothing it alone would pick up is
// waiting (pictures, fonts, an update that gave up, the size, an animation a script changed). A script that reads a rectangle or a
// computed style every frame (a marker that follows an element) asks for one each time; it is the same page, so it costs nothing.
bool HtmlView::_is_settled(bool p_measure_only) const {
	return !p_measure_only && update_serial != 0 && !update_suspended && !anim_dirty && image_waits.is_empty() && !font_display.is_loading() && laid_out_size == _layout_size() && !_sync_inputs_moved();
}

// Whether something the step-0 writers read has moved without telling the view: the input device (or a pad's family), a remapped action or
// another glyph set under a prompt, the theme variant a Theme above the page carries (a Control's theme change reaches the page at the end of
// the frame). A frame notices these itself (_frame() queues an update); a forced update has to look, now that a style change no longer keeps
// the next frame's pass alive (task 786).
bool HtmlView::_sync_inputs_moved() const {
	return HtmlInputDevice::get_serial() != device_serial_seen || _prompts_stale() || _get_effective_theme_variant() != seen_theme_variant;
}

void HtmlView::_update_once(bool p_force, bool p_measure_only) {
	if (updating) {
		return;
	}
	if (_update_blocked(p_force)) {
		return; // The last update ran over its time budget and nothing has changed since (view/html_view_limits.cpp).
	}
	if (!entered_tree_once) {
		localization_seen = localization.get_signature();
	}
	bindings.flush(*this); // binding: all model-to-DOM writes happen here, before style, so a frame runs style and layout once
	if (!update_queued && !animating && dom.get_version() == seen_version && !sheets_dirty && !_page_work_pending() && (!p_force || _is_settled(p_measure_only))) {
		return;
	}
	// The hit memo is keyed on the pointer, the content, the layouts, the styles and the document's scroll, so a pass that has none of those
	// to do (an animation's frame between two mouse moves) leaves it alone: the second look at the same pointer position is the memo's.
	// What moves content without any of them (a scrolled container) clears it where it happens (_apply_scroll_offsets()).
	const bool page_changed = update_queued || dom.get_version() != seen_version || sheets_dirty || layout_forced || paint_forced || !scrolled_boxes.is_empty() || style_full || p_force;
	if (page_changed) {
		_hit_changed(); // (the page may move under the pointer)
	}
	updating = true;
	update_queued = false;
	queued_by_dom_only = false;
	_use_font_faces();
	// A frame's update does not wait for pictures; a forced one (update_now()) is the synchronous update and decodes them in place.
	HtmlUI::ImageDecodeScope image_scope(async_image_decode && !p_force, &image_waits);
	UpdateBudget::begin(limits.update_budget_ms);
	const uint64_t restyled_before = style_engine.get_restyled_element_count();
	bool painted = false;
	bool painted_changed = false; // the painter touched a canvas item (the `painted` signal, which an in-world panel redraws on)
	const uint64_t t_start = OS::get_singleton()->get_ticks_usec();
	uint64_t t_sheets_done = t_start, t_style_done = t_start, t_layout_done = t_start, t_list_done = t_start;

	// 0. What the view adds to the DOM itself: scopes, the input device, glyph prompts, the virtual cursor.
	if (tooling.forced.id != INVALID_NODE) {
		_sync_forced_state(); // the pointer may have let go of what the inspector holds
	}
	const String variant_in_force = _sync_theme_variant_attribute();
	_sync_scopes();
	_sync_device();
	_sync_prompts();
	_sync_cursor_element();
	// What these wrote to the DOM (a glyph label, data-theme, the device's state) queued an update, as every write does; the style pass below
	// reads it all, so this pass is the one it asked for and the next frame has nothing to do for it. Anything else that asked (a handler of
	// a toggle event changing a model), and every write from here on (a placed popup, a handler of an event the layout fires), still queues
	// the next frame's pass (task 786).
	if (queued_by_dom_only) {
		update_queued = false;
	}
	// A scroll moves what anchored boxes are positioned against, and may flip them to another side: tell their @container anchored()
	// conditions before style runs. (A layout run reports it again at its end, below.)
	if (layout_tree.has_anchored && style_engine.has_container_queries()) {
		_sync_container_sizes();
	}

	// 1. Environment: media and container queries read it.
	MediaEnvironment env = _make_environment(variant_in_force);
	if (!env_valid || !env_equal(env, last_env)) {
		env.env_vars = env_vars_cache.vars;
		const bool first = !env_valid;
		const bool size_changed = env.viewport_size != last_env.viewport_size;
		const float old_dpr = last_env.device_pixel_ratio;
		last_env = env;
		env_valid = true;
		// A resize restyles nothing when nothing styled has read the viewport's size (StyleEngine::set_environment()).
		if (style_engine.set_environment(env) || first) {
			style_full = true;
		}
		// An <img>'s srcset is chosen for the viewport and the device pixel ratio: a resize lays out in full only for a page that chose.
		if (first || env.device_pixel_ratio != old_dpr || (size_changed && images_read_viewport)) {
			layout_forced = true;
		}
	}

	// 2. Sheets.
	if (sheets_dirty) {
		if (sheets_dirty.edits_only && _update_sheets_incrementally()) {
			sheets_dirty = false;
			sheet_edits++;
		} else {
			if (!sheets_dirty.collected) {
				_collect_document_sheets();
			}
			_rebuild_sheet_entries();
			_tooling_warn_css();
			for (StyleSheetEntry &e : sheet_entries) {
				e.revision = e.sheet ? e.sheet->revision : 0; // (what an edit of the sheet is told from)
			}
			style_engine.set_sheets(sheet_entries);
			sheets_dirty = false;
			sheet_rebuilds++;
			fonts_dirty = true;
			style_full = true;
		}
		t_sheets_done = OS::get_singleton()->get_ticks_usec(); // (not read when there were none: every view that changed would pay for it)
	}

	// Fonts, sheets, the viewport or the like changed what everything looks like: the painter keeps nothing of the last paint.
	const bool repaint_all = style_full || layout_forced;

	// 3. Style. The controls' own parts (the thumb of a range, a select's picker) are elements the style pass styles.
	if (dom.size() > 0 && dom.is_alive(dom.get_document())) {
		forms.sync_parts(*this, style_full); // forms
		video_controls.sync_parts(*this); // <video controls>
		const bool style_full_before = style_full;
		bool changed = style_engine.update(dom, style_result, style_full);
		if (changed || style_full_before || style_engine.get_restyled_element_count() != restyled_before) {
			cull_cache.invalidate(); // at once: an update that gives up before painting must not leave the next one a stale answer
		}
		style_full = false;
		if (style_engine.has_active_animations()) {
			animating = true; // transitions may have started (a new one shows its old value, so it changes nothing yet)
		}
		// The sheets were handed over again, but the @font-face rules say what they did (src, descriptors, the file they are relative to)
		// and nobody else registered faces since: the faces are the ones the page has, and nothing is measured again for them (task 688).
		const uint64_t faces_signature = fonts_dirty ? _font_faces_signature() : 0;
		if (fonts_dirty && sheet_edits_incremental && faces_signature == font_faces_signature && face_list == FontResolver::get_face_list() && !font_display.is_loading()) {
			fonts_dirty = false;
			font_faces_kept++;
		}
		if (fonts_dirty) {
			fonts_dirty = false;
			font_faces_signature = faces_signature;
			_register_font_faces();
			layout_forced = true;
			// The view's first layout waits for the faces too where that is free (no worker threads: the loads ran on this thread inside
			// _register_font_faces() already; not a delayed load that a test or the debug setting asks for), where a layout in the
			// fallback font measures and shapes the page for nothing, then does it again when the face arrives (task 514: 25 ms of
			// Tuckr's menu on the web).
			const bool first_layout = laid_out_size.x < 0.0f;
			if ((p_force || (first_layout && font_display.get_load_delay() <= 0.0f && FontDisplay::first_layout_waits())) && font_display.is_loading()) {
				// A synchronous update waits for the faces here, before the first layout, so the text is shaped once in its own
				// font, not once in the fallback and again when the face arrives (a page with web fonts used to shape twice).
				font_display.wait_all();
				font_display.tick(0.0, nullptr);
				_note_face_list(FontResolver::get_face_list());
				_console_font_failures();
				if (first_layout) {
					// The block periods this ended hid nothing of this view: it has not been laid out yet, so there is no text to draw again.
					font_release_seen = FontResolver::get_release_serial();
				}
			}
			// The styles above were worked out before these faces were registered, so a length of the font's own measure (ch, ex) in one of
			// them is the fallback's: the elements that read one are styled again now (the rest keep what they have), unless the face is
			// still on its way, in which case its arrival does it (_fonts_arrived()). Task 736.
			if (!font_display.is_loading() && _restyle_font_readers(Vector<String>(), true)) {
				changed = style_engine.update(dom, style_result, false) || changed;
				cull_cache.invalidate();
				animating = animating || style_engine.has_active_animations();
			}
		}
	}

	t_style_done = OS::get_singleton()->get_ticks_usec();
	if (UpdateBudget::was_tripped()) {
		_suspend_update("style");
		return;
	}
	if (p_measure_only) {
		// What a Control asked of a page that has not been laid out (get_minimum_size()) is the content's size: sheets, fonts and styles
		// are what that needs, and they stay, so the update of the frame does not make them again. The layout and the paint wait for
		// that update, which knows the size the view is given and whether it is in the tree at all (task 534).
		_measure_min_size_only();
		UpdateBudget::end();
		updating = false;
		update_queued = true;
		return;
	}

	// 4. Layout, if style or the tree marked it dirty.
	_popup_layer_prepare();
	layout_tree.sync_styles(dom, style_result); // the boxes of the elements whose style moved to another slot: what reads them from here on sees the new one
	uint8_t flags = 0;
	_scan_and_clear_dirty(flags, false);
	const Size2 size = _layout_size();
	bool laid_out = false;
	const NodeId root = _root_element();
	if (root != INVALID_NODE && !layout_forced && !(flags & DIRTY_LAYOUT) && laid_out_size == size && !dom.get_moved_nodes().is_empty()) {
		// Only transforms changed: nothing is laid out, but the page and the boxes that scroll may reach somewhere else now.
		LocalVector<BoxId> scrolls;
		if (layout_engine.refresh_moved_overflow(dom, style_result, size, layout_tree, scrolls)) {
			layout_tree.retained = false; // a scrollbar comes or goes, and takes or gives room
			flags |= DIRTY_LAYOUT;
		} else if (!scrolls.is_empty() || layout_tree.has_sticky) {
			_apply_scroll_offsets();
			for (const BoxId b : scrolls) {
				_mark_scrolled_box(b); // its scrollbar
			}
			timelines_dirty = timelines_dirty || !scrolls.is_empty();
		}
	}
	if (root != INVALID_NODE && (layout_forced || (flags & DIRTY_LAYOUT) || laid_out_size != size)) {
		if (layout_forced) {
			layout_tree.retained = false; // Fonts, sheets or the like changed: no partial layout may reuse the tree.
			if (measure) {
				measure->tree.retained = false;
			}
		}
		layout_tree.incremental_enabled = true;
		layout_engine.base_path = _document_path();
		_scroll_keep_arm(); // what each scrolled container keeps still while this layout moves things (overflow-anchor)
		_layout_main(size);
		laid_out_size = size;
		layout_forced = false;
		laid_out = true;
		// Container queries: style depends on the size of the containers, which only layout knows. Report the sizes; for the
		// containers whose answer changed, the style engine marked their descendants, so restyle those and lay out again,
		// until nothing changes. A container's queryable size never depends on what it contains, so this ends.
		if (style_engine.has_container_queries()) {
			int pass = 0;
			while (_sync_container_sizes()) {
				if (++pass > MAX_CONTAINER_QUERY_PASSES) {
					queue_update(); // Not settled: carry on next frame rather than loop here.
					break;
				}
				if (style_engine.update(dom, style_result, false)) {
					animating = animating || style_engine.has_active_animations();
				}
				_layout_main(size);
			}
		}
		// A select's picker goes where the select is, which only layout knows: place it, and lay out again for it.
		for (int pass = 0; pass < 3; pass++) {
			// Every one runs (no short circuit): each places its own part.
			bool placed = forms.place_popup(*this);
			placed |= forms.place_bubble(*this);
			placed |= forms.place_context_menu(*this);
			placed |= forms.place_resizers(*this);
			placed |= tooltips.sync_side(*this);
			const bool video_fit = video_controls.fit_parts(*this); // which controls fit the video's width is known once it is laid out
			if (!forms.fit_parts(*this) && !placed && !video_fit) {
				break;
			}
			if (style_engine.update(dom, style_result, false)) {
				animating = animating || style_engine.has_active_animations();
			}
			_layout_main(size);
		}
		_apply_scroll_offsets();
		_content_visibility_pass(size, true); // content-visibility: auto elements that became relevant (or stopped being) are laid out again
		if (layout_tree.has_anchored && style_engine.has_container_queries()) {
			// The scroll moved the anchors, which can put a tooltip on another side of its anchor than at scroll 0: report that too.
			int pass = 0;
			while (_sync_container_sizes()) {
				if (++pass > MAX_CONTAINER_QUERY_PASSES) {
					queue_update();
					break;
				}
				if (style_engine.update(dom, style_result, false)) {
					animating = animating || style_engine.has_active_animations();
				}
				_layout_main(size);
				_apply_scroll_offsets();
			}
		}
		scroller.after_layout(*this);
		timelines_dirty = true;
		_position_slots();
	} else if (root != INVALID_NODE && slots_dirty) {
		_position_slots();
	} else if (root == INVALID_NODE && layout_tree.boxes.size() > 0) {
		layout_tree.reset_content_visibility();
		layout_tree.clear();
		cull_cache.invalidate();
		paint_cache.invalidate();
		display_list.clear();
		scrolled_boxes.clear();
		painter.clear();
	}
	if (!laid_out && root != INVALID_NODE && _content_visibility_pass(size, false)) {
		// A scroll, a resize or a change of focus made another content-visibility: auto element relevant: it was laid out in place.
		laid_out = true;
		scroller.after_layout(*this);
		timelines_dirty = true;
		_position_slots();
	}
	if (!laid_out && root != INVALID_NODE && forms.popup_needs_placing()) {
		// The highlighted option of an open picker moved: scroll it into view (nothing else changed, so no layout ran).
		const bool placed = forms.place_popup(*this);
		(void)placed;
	}

	_popup_layer_sync();
	if (laid_out) {
		cull_cache.invalidate(); // boxes moved or changed
	}
	t_layout_done = OS::get_singleton()->get_ticks_usec();
	if (UpdateBudget::was_tripped()) {
		_suspend_update("layout");
		return;
	}

	// 5. Display list and canvas items.
	{
		const float rs = _raster_scale();
		if (rs != raster_scale) {
			raster_scale = rs; // moved to another screen or scaled: SVG is rasterised again for it
			paint_forced = true;
		}
	}
	if (root != INVALID_NODE && (laid_out || paint_forced || paint_soft || !scrolled_boxes.is_empty() || (flags & DIRTY_PAINT))) {
		DisplayListContext ctx;
		ctx.dom = &dom;
		ctx.base_path = _document_path();
		ctx.viewport_size = size;
		ctx.forms = &forms; // forms
		ctx.scrollbars = &scrollbar_support;
		ctx.text_rendering.mode = (HtmlUI::TextRenderingMode)text_rendering;
		ctx.text_rendering.msdf_min_size = msdf_min_size;
		TextServer *text_server = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
		if (!text_server || !text_server->has_feature(TextServer::FEATURE_FONT_MSDF)) {
			ctx.text_rendering.mode = HtmlUI::TEXT_RENDERING_BITMAP; // No MSDF glyphs to draw from.
		}
		HashSet<HtmlUI::NodeId> font_size_animating;
		if (animating) {
			style_engine.get_font_size_animating(font_size_animating);
		}
		ctx.font_size_animating = &font_size_animating;
		ctx.script_shader_params = &script_shader_params;
		ctx.element_draws = &element_draws;
		ctx.gate = &gate;
		ctx.styles = &style_result;
		ctx.media = &media;
		ctx.raster_scale = raster_scale;
		ctx.parent_viewport = painter.get_page_viewport(); // a picture the page draws is rendered before the page: before the view's own viewport, or the page's with a material
		if (!ctx.parent_viewport.is_valid() && get_viewport()) {
			ctx.parent_viewport = get_viewport()->get_viewport_rid();
		}
		ctx.picture_slot = (uint64_t)get_instance_id();
		ctx.pointer_valid = pointer_inside;
		ctx.pointer = last_mouse_pos;
		ctx.media_env = &last_env;
		forms.prepare(dom, style_result, layout_tree, _alive(focused) ? focused.id : INVALID_NODE, laid_out, style_engine.get_computed_stamp(), paint_forced); // forms
		if (rare.is_made() || style_result.may_have_text_fx) { // (a page with no effect and no typewriter has none to find, and the view never made the state)
			ctx.text_fx = rare.make().text_fx.sync(*this, laid_out, paint_forced || flags != 0); // the typewriter and text effects (view/html_view_text_fx.cpp)
		}
		if (find.active) {
			if (laid_out) {
				_find_rebuild(true); // the page changed under the matches: look again
			}
			ctx.find = &find.highlights;
		}
		if (rare.is_made()) {
			ctx.selection = rare->touch_selection.get_highlights(*this); // the text selected by touch
		}
		ctx.cull_cache = &cull_cache;
		if (repaint_all || paint_forced) {
			paint_cache.invalidate(); // fonts, sheets, a viewport or something else the keys cannot see: nothing of the last list is taken
		}
		ctx.paint_cache = &paint_cache;
		ctx.retain_chunks = true;
		if (!scrolled_boxes.is_empty()) {
			ctx.scrolled_boxes = &scrolled_boxes;
		}
		if (_alive(focused)) {
			ctx.focus_key = ((uint64_t)focused.id + 1) | ((uint64_t)(dom.get(focused.id).state & (STATE_FOCUS | STATE_FOCUS_VISIBLE | STATE_FOCUS_WITHIN)) << 32);
		}
		layout_tree.sync_styles(dom, style_result); // (a paint with no layout before it: the boxes of an element whose style moved)
		build_display_list(layout_tree, ctx, display_list);
		display_list_serial++;
		_watch_styleboxes();
		_watch_shaders();
		t_list_done = OS::get_singleton()->get_ticks_usec();
		if (UpdateBudget::was_tripped()) {
			_suspend_update("paint");
			return;
		}
		layout_tree.damage.clear();
		scrolled_boxes.clear();
		painter.set_environment(get_viewport() ? get_viewport()->get_viewport_rid() : RID(), Math::abs(get_global_transform_with_canvas().get_scale().x));
		painter.set_world(get_global_transform(), view_transitions.paint_parent(get_canvas_item()) == get_canvas_item());
		_sync_canvas_item_state();
		painter.replay(layout_tree, display_list, view_transitions.paint_parent(get_canvas_item()), repaint_all);
		paint_forced = false;
		paint_soft = false;
		painted = true;
		painted_changed = !painter.get_stats().untouched;
	}
	if (laid_out) {
		a11y_mark_dirty(); // boxes moved: the bounds in the accessibility tree are stale
	}
	const uint64_t t_paint_done = OS::get_singleton()->get_ticks_usec();
	if (t_list_done < t_layout_done) {
		t_list_done = t_layout_done; // Nothing to paint.
	}
	update_timings.sheets = t_sheets_done - t_start;
	update_timings.style = t_style_done - t_sheets_done;
	update_timings.layout = t_layout_done - t_style_done;
	update_timings.display_list = t_list_done - t_layout_done;
	// A stage that did not run took no time: a frame with no paint reports 0, not the microsecond tick that happened to fall between two
	// clock reads (get_ticks_usec() is whole microseconds, so a few nanoseconds apart can read 1 us apart, task 569).
	update_timings.paint = painted ? t_paint_done - t_list_done : 0;
	UpdateBudget::end();
	update_serial++;
	if (page_changed) {
		_hit_changed(); // (whatever asked where the pointer is while the pass ran saw it half way)
	}
	// The minimum size is measured in a tree of its own, laid out incrementally from the same dirty bits as the main one, so
	// it runs before they are cleared.
	if (laid_out && min_size_requested) {
		_update_min_size(true);
	}
	_scan_and_clear_dirty(flags, true);
	layout_tree.sync_styles(dom, style_result); // every tree that holds style pointers has seen the moves before they are dropped
	if (measure) {
		measure->tree.sync_styles(dom, style_result);
	}
	style_result.end_frame(); // the layout and paint have used the styles that moved: what was let go of this frame can be freed
	seen_version = dom.get_version();
	_tooling_after_update(restyled_before, laid_out, painted);
	updating = false;
	if (media.has_canvas_viewports()) {
		media.sync_canvas_viewports(); // a box that was laid out again resizes its SubViewport
	}
	_fire_layout_scrolls(); // `scroll` for the containers the layout moved (the anchor, the end that is followed)
	if (!ui_sound.deferred_close.is_empty()) {
		Vector<NodeRef> closed = ui_sound.deferred_close;
		ui_sound.deferred_close.clear();
		for (const NodeRef &c : closed) {
			if (_alive(c)) {
				_ui_sound(ComputedStyle::SOUND_CLOSE, c.id);
			}
		}
	}
	if (painted_changed) {
		emit_signal(SNAME("painted"));
	}
	if (autofocus_pending && root != INVALID_NODE) {
		_apply_autofocus();
	}
	if (has_pending_fragment && root != INVALID_NODE && laid_out_size.x > 0.0f) {
		has_pending_fragment = false;
		scroll_to_fragment(pending_fragment); // the URL's #fragment, once there is a layout to scroll in
	}
}

// Tells the style engine the content box of every query container the last layout produced. True when that restyled
// (marked for restyle) the descendants of some container.
bool HtmlView::_sync_container_sizes() {
	bool restyle = false;
	for (const NodeId n : style_engine.get_query_containers()) {
		NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(n);
		const bool anchored = style_engine.is_anchored_container(n);
		if (!it || it->value >= layout_tree.boxes.size() || layout_tree.boxes[it->value].node != n) {
			if (anchored && style_engine.set_anchored_state(dom, n, StyleEngine::AnchoredState())) {
				restyle = true; // no box, so no placement: an anchored() condition no longer matches
			}
			continue;
		}
		const BoxId id = it->value;
		const Box &bx = layout_tree.boxes[id];
		if (style_engine.set_container_size(dom, n, bx.content_rect().size)) {
			restyle = true;
		}
		if (anchored) {
			StyleEngine::AnchoredState state;
			const HashMap<BoxId, LayoutTree::AnchorPlacement>::ConstIterator pl = layout_tree.anchor_placement.find(id);
			if (pl) {
				state.placed = true;
				state.fallback_used = pl->value.fallback_used;
				state.fallback = pl->value.fallback;
				state.side = pl->value.side;
				state.corner = pl->value.corner;
				state.writing = pl->value.writing;
			}
			if (style_engine.set_anchored_state(dom, n, state)) {
				restyle = true;
			}
		}
	}
	return restyle;
}

void HtmlView::set_touch_text_selection(bool p_enabled) {
	if (touch_text_selection == p_enabled) {
		return;
	}
	touch_text_selection = p_enabled;
	if (!p_enabled && rare.is_made()) {
		rare->touch_selection.clear(*this);
	}
}

void HtmlView::set_mouse_text_selection(bool p_enabled) {
	if (mouse_text_selection == p_enabled) {
		return;
	}
	mouse_text_selection = p_enabled;
	if (!p_enabled && rare.is_made()) {
		rare->touch_selection.mouse_option_off(*this);
	}
}

String HtmlView::get_selected_text() {
	return rare.is_made() ? rare->touch_selection.get_text(*this) : String();
}

void HtmlView::clear_selection() {
	if (rare.is_made()) {
		rare->touch_selection.clear(*this);
	}
}

void HtmlView::select_all_text() {
	rare.make().touch_selection.select_all(*this);
}

void HtmlView::set_popups_leave_view(bool p_enabled) {
	if (popups_leave_view == p_enabled) {
		return;
	}
	popups_leave_view = p_enabled;
	layout_forced = true;
	queue_update();
}

void HtmlView::set_title_tooltips(bool p_enabled) {
	title_tooltips = p_enabled;
	if (!p_enabled) {
		tooltips.dismiss(*this);
		tooltips.clear();
	}
}

// The pictures belong to every view: they are looked at once a frame, whoever asks first, not by each view (a view that skips its
// frame still has to hear of one that arrived).
void HtmlView::_refresh_images_once() {
	static uint64_t refreshed_frame = UINT64_MAX;
	const uint64_t frame = Engine::get_singleton()->get_process_frames();
	if (frame != refreshed_frame) {
		refreshed_frame = frame;
		HtmlUI::html_ui_images_refresh();
		HtmlUI::ImageDecode::tick();
	}
}

bool HtmlView::_page_work_pending() const {
	// These are cleared by the style, layout and paint of a page, so with no root element (no page loaded) they stay set, and wait for
	// one: they are no reason to work. Loading a page, or taking the last one away, is seen by the DOM version and the queued update.
	return (layout_forced || paint_forced || paint_soft || style_full || !scrolled_boxes.is_empty()) && _root_element() != INVALID_NODE;
}

// Every condition here is something _frame() would act on. A new per-frame job of a view belongs in this list, or it does not run in a
// view that is otherwise idle. All of it is reads of the view's own state: nothing is walked.
bool HtmlView::_needs_frame() const {
	const bool hidden = is_inside_tree() && !is_visible_in_tree();
	// Something changed and an update is due (a hidden view's waits for it to be shown).
	if (!hidden && (update_queued || update_serial == 0 || dom.get_version() != seen_version || sheets_dirty || _page_work_pending() || (timelines_dirty && style_engine.has_timeline_animations()))) {
		return true;
	}
	// Clocks and timers.
	if (animating || media.needs_tick() || video_controls.needs_tick() || forms.needs_tick() || pointers.needs_tick() || tooltips.needs_tick() || scroller.needs_tick() || view_transitions.needs_tick() || bindings.needs_tick() || style_engine.has_pending_events()) {
		return true;
	}
	// Input that is held: focus (the caret, the stick, the IME), a pad's button or direction, a modal.
	if (_alive(focused) || has_focus() || !modals.is_empty() || nav_held || (hold.active && !hold.completed) || !player_focus.is_empty() || (virtual_cursor_enabled && !view_inert)) {
		return true;
	}
	if (rare.is_made()) {
		if ((rare->touch.inertia && !rare->touch.active) || rare->touch_selection.needs_tick() || rare->drag_drop.needs_tick() || rare->text_fx.needs_tick() || rare->context_menu.paste_field != INVALID_NODE) {
			return true;
		}
	}
	// What is shared by every view and moved without telling this one.
	if (HtmlInputDevice::get_serial() != device_serial_seen || !prompt_states.is_empty() || (env_valid && system_env_serial != SystemEnvironment::get_serial())) {
		return true;
	}
	if (!image_waits.is_empty() || image_changed_seen != HtmlUI::ImageDecode::invalidation_serial() || image_serial_seen != HtmlUI::ImageDecode::serial()) {
		return true;
	}
	if (font_release_seen != FontResolver::get_release_serial() || font_display.has_unfinished() || font_display.is_loading()) {
		return true;
	}
	// A popup layer follows the viewport; HDR output is polled; a screen reader and the debug overlays are kept up to date.
	if (layout_tree.layer_active || hdr_multiplier != 1.0f || hdr_test.active || (is_inside_tree() && get_viewport()->is_using_hdr_2d())) {
		return true;
	}
	if (tooling.redraw || !tooling.flashes.is_empty() || _alive(tooling.selected) || _alive(tooling.hover)) {
		return true;
	}
	if (report_text_overflow && overflow_version != dom.get_version() + (uint64_t)get_size().x * 7919u + (uint64_t)get_size().y) {
		return true;
	}
	return is_inside_tree() && get_tree()->is_accessibility_enabled() && !hidden;
}

// What a frame with nothing to do still does: the clocks that only count, and the memo of what is under a point (a parent may have
// moved what is drawn there).
void HtmlView::_skip_frame(double p_delta) {
	// Positions moved in the last update and no animation follows them: said once, not asked again every idle frame (task 998).
	if (timelines_dirty) {
		HtmlUI::FixedWork::timeline_checks++;
		if (!style_engine.has_timeline_animations()) {
			timelines_dirty = false;
		}
	}
	_hit_changed();
	ui_sound.clock += p_delta;
	ui_sound.wall_usec = 0; // (the clock is up to date: a sound asked for between frames adds no time to it)
	scroller.idle(p_delta);
}

LocalVector<HtmlView *> HtmlView::sleepers;
LocalVector<uint8_t> HtmlView::sleeper_turns;
uint8_t HtmlView::next_turn = 0;
LocalVector<ObjectID> HtmlView::roused;
uint32_t HtmlView::sweep_turn = 0;
double HtmlView::sleep_time = 0.0;
uint64_t HtmlView::shared_seen = 0;
uint64_t HtmlView::material_seen = 0;
int HtmlView::brisk_sweeps = 0;
uint64_t HtmlView::sweep_asked = 0;

// What _needs_frame() reads that is not a view's own: one of them moving may concern every view, so all of them are asked at once.
uint64_t HtmlView::_shared_serials() {
	uint64_t h = hash_murmur3_one_64(HtmlInputDevice::get_serial());
	h = h * 31 + SystemEnvironment::get_serial();
	h = h * 31 + HtmlUI::ImageDecode::invalidation_serial();
	h = h * 31 + HtmlUI::ImageDecode::serial();
	h = h * 31 + FontResolver::get_release_serial();
	return h * 31 + (SceneTree::get_singleton()->is_accessibility_enabled() ? 1 : 0);
}

// The frames a sleeping view was not asked in, as one: its clocks are right before anything reads them.
void HtmlView::_catch_up_to(double p_time) {
	if (sleep_index >= 0 && slept_to < p_time) {
		const double skipped = p_time - slept_to;
		slept_to = p_time;
		_skip_frame(skipped);
	}
}

double HtmlView::_frame_delta() const {
	// A hit-stop freezes the game, not its UI.
	const double hit_stop = Engine::get_singleton()->get_hit_stop_time_scale();
	return likely(hit_stop == 1.0) ? get_process_delta_time() : Engine::get_singleton()->get_process_step() * Engine::get_singleton()->get_time_scale();
}

void HtmlView::_process_tick() {
	_catch_up();
	_leave_sleepers();
	_sync_canvas_item_state();
	// The display's answers have no notification for some settings (high contrast): the first view to tick asks, every
	// view sees the serial move when an answer did.
	SystemEnvironment::tick(Engine::get_singleton()->get_process_frames());
	if (system_env_serial != SystemEnvironment::get_serial() && env_valid) {
		queue_update();
	}
	if (manual_clock) {
		media.poll();
		return;
	}
	const double delta = _frame_delta();
	_refresh_images_once();
	if (_needs_frame()) {
		idle_frames = 0;
		frames_worked++;
		media.poll();
		_frame(delta);
		return;
	}
	_skip_frame(delta);
	if (idle_frames < FRAMES_BEFORE_SLEEP) {
		idle_frames++;
	} else {
		_sleep();
	}
}

void HtmlView::_sleep() {
	// Only on the main thread (a view in a thread group of its own is processed as before), and unless the project turned it off.
	if (sleep_index >= 0 || !is_inside_tree() || !Thread::is_main_thread() || !bool(GLOBAL_GET_CACHED(bool, "html_ui/performance/idle_views_sleep"))) {
		return;
	}
	sleep_index = sleepers.size();
	slept_to = sleep_time + _frame_delta(); // (this frame is counted: the sweep at its end adds it)
	rejoin_at = painter.has_split_items() ? sleep_time + REJOIN_AFTER : Math::INF;
	sleepers.push_back(this);
	sleeper_turns.push_back(next_turn++ % MAX_SWEEP_PARTS);
	set_process_internal(false);
}

void HtmlView::_leave_sleepers() {
	if (sleep_index < 0) {
		return;
	}
	HtmlView *last = sleepers[sleepers.size() - 1];
	sleepers[sleep_index] = last;
	last->sleep_index = sleep_index;
	sleeper_turns[sleep_index] = sleeper_turns[sleepers.size() - 1];
	sleepers.resize(sleepers.size() - 1);
	sleeper_turns.resize(sleepers.size());
	sleep_index = -1;
}

void HtmlView::_rouse() {
	if (sleep_index >= 0 && !is_processing_internal() && Thread::is_main_thread()) {
		set_process_internal(true);
		roused.push_back(get_instance_id());
	}
}

// Runs after the nodes have processed, the timers and the tweens (an idle callback of the SceneTree).
void HtmlView::_sweep_sleepers() {
	if (sleepers.is_empty() || Engine::get_singleton()->is_in_physics_frame()) {
		return;
	}
	SystemEnvironment::tick(Engine::get_singleton()->get_process_frames());
	_refresh_images_once();
	// First only reading (a frame runs the page's handlers, which may free or add views): backwards, since a view that asks for an
	// update on the way only goes back on the process list and stays here.
	LocalVector<ObjectID> due;
	const double delta = sleepers[0]->_frame_delta(); // (the same for every view)
	sleep_time += delta;
	int rejoins = 0;
	const auto ask = [&](HtmlView *p_view) {
		sweep_asked++;
		if (!p_view->can_process()) {
			p_view->slept_to = sleep_time; // paused: its clocks stand still, and it looks again when the tree processes it again
			return;
		}
		p_view->_sync_canvas_item_state();
		if (p_view->_needs_frame()) {
			due.push_back(p_view->get_instance_id());
		} else {
			p_view->_catch_up();
			if (unlikely(sleep_time >= p_view->rejoin_at) && rejoins < REJOINS_A_FRAME && p_view->is_visible_in_tree()) {
				rejoins++;
				p_view->rejoin_at = Math::INF;
				p_view->painter.rejoin();
				p_view->paint_soft = true;
				p_view->queue_update();
			}
		}
	};
	const uint64_t shared = _shared_serials();
	const int many = shared != shared_seen ? 0 : sleepers.size() / SWEEP_ALL_UP_TO;
#ifdef HTML_UI_GDEXTENSION
	brisk_sweeps = BRISK_SWEEP_PARTS; // stock Godot does not count them
#else
	if (material_seen != CanvasItem::get_material_serial()) {
		material_seen = CanvasItem::get_material_serial();
		brisk_sweeps = BRISK_SWEEP_PARTS;
	}
#endif
	const int parts = many >= 4 ? (brisk_sweeps > 0 ? BRISK_SWEEP_PARTS : MAX_SWEEP_PARTS) : (many >= 2 ? 2 : 1);
	brisk_sweeps = MAX(brisk_sweeps - 1, 0);
	shared_seen = shared;
	if (parts > 1) {
		for (uint32_t i = 0; i < roused.size(); i++) {
			HtmlView *view = ObjectDB::get_instance<HtmlView>(roused[i]);
			if (view && view->sleep_index >= 0) {
				ask(view);
			}
		}
	}
	roused.clear();
	sweep_turn++;
	for (int i = (int)sleepers.size() - 1; i >= 0; i--) {
		if ((sweep_turn ^ sleeper_turns[i]) % parts == 0) {
			ask(sleepers[i]);
		}
	}
	for (const ObjectID &id : due) {
		HtmlView *view = ObjectDB::get_instance<HtmlView>(id);
		if (view && view->sleep_index >= 0 && view->is_inside_tree()) {
			view->_catch_up_to(sleep_time - delta); // (this frame's own time is given to the frame it runs)
			view->slept_to = sleep_time;
			view->set_process_internal(true);
			view->_process_tick();
		}
	}
}

void HtmlView::_frame(double p_delta) {
	_hit_changed(); // (animations, scrolling and transforms move content between frames)
	ui_sound.clock += p_delta;
	ui_sound.wall_usec = OS::get_singleton()->get_ticks_usec();
	tooltips.tick(*this, p_delta);
	_popup_layer_frame();
	_tick_fonts(p_delta);
	_images_poll(false, ui_sound.wall_usec);
	if (rare.is_made() && rare->touch.inertia && !rare->touch.active) {
		TouchScroll &touch = rare->touch;
		// Inertial scrolling: the release velocity decays exponentially.
		const Vector2 step = touch.velocity * (float)p_delta;
		const bool moved = _scroll_box_by(touch.box, -step);
		touch.velocity *= Math::exp(-4.0f * (float)p_delta);
		if (!moved || touch.velocity.length() < 12.0f) {
			touch.inertia = false;
			touch.velocity = Vector2();
		}
	}
	// A view in the tree that is not shown draws nothing: it keeps its clocks, but flushes no bindings and runs no style, layout or
	// paint until it is shown again (NOTIFICATION_VISIBILITY_CHANGED queues the update that catches up), and update_now() still
	// brings it up to date when a script asks (task 506). A view outside the tree is advanced by its caller, hidden or not.
	const bool hidden = is_inside_tree() && !is_visible_in_tree();
	if (animating) {
		anim_time += p_delta * animation_time_scale;
		if (!hidden) {
			animating = style_engine.animate(dom, style_result, anim_time);
			queue_update();
		}
		timelines_dirty = false;
	} else if (timelines_dirty && !hidden) {
		timelines_dirty = false;
		if (style_engine.has_timeline_animations()) {
			style_engine.animate(dom, style_result, anim_time); // the scroll positions moved: scroll-driven animations follow
			queue_update();
		}
	}
	media.tick(p_delta); // Lottie clocks and their frames
	_hdr_frame(p_delta); // HDR UI brightness (view/html_view_hdr.cpp)
	forms.tick(*this, p_delta); // forms: caret blink
	video_controls.tick(*this, p_delta); // <video controls>: time, timeline, auto-hide
	pointers.tick(*this, p_delta); // long press, trackpad gesture end, pointer capture
	if (rare.is_made()) {
		rare->touch_selection.tick(*this, p_delta); // the handles, the bar, scrolling while a handle is dragged near an edge
		rare->drag_drop.tick(*this, p_delta); // the drag image, auto-scroll, repeated dragover
	}
	_nav_repeat_tick(p_delta); // a pad's D-pad or stick held down: the step repeats
	_players_tick(p_delta); // the same for the pads of the other players
	if (HtmlInputDevice::get_serial() != device_serial_seen || _prompts_stale()) {
		queue_update(); // another view saw the player switch device, or an action a prompt shows was remapped
	}
	_hold_tick(p_delta);
	if (rare.is_made()) {
		rare->text_fx.tick(*this, p_delta); // the typewriter and -godot-text-effect (what it changes is painted by the update below)
	}
	_tick_scroll_comfort(p_delta);
	scroller.tick(*this, p_delta);
	_tick_virtual_cursor(p_delta);
	bindings.step_lists(*this, p_delta); // binding: rows on their way (bind:move, bind:leave)
	bindings.step_rolls(*this, p_delta); // binding: numbers on their way (bind:roll)
	if (!hidden) {
		bindings.tick(*this); // binding: poll mode compares every binding
		_update(false);
	}
	if (rare.is_made()) {
		rare->text_fx.flush_events(*this);
	}
	view_transitions.tick(*this);
	_tooling_tick(p_delta);
	_a11y_frame();
	_refresh_overflow_report(); // localisation
	for (const StyleEvent &ev : style_engine.take_animation_events()) {
		_deliver_animation_event(ev); // finish, cancel and remove belong to the Animation object, not to the document
	}
	for (const StyleEvent &ev : style_engine.take_events()) {
		if (dom.is_alive(ev.node) && _event_wanted(ev.type)) {
			Ref<HtmlEvent> e = _new_event(String(ev.type), ev.node, true, false);
			e->delta = Vector2((float)ev.elapsed_time, 0);
			e->key = String(ev.name);
			dispatch_event(e, ev.node);
		}
	}
}

bool HtmlView::covers_opaquely(const Rect2 &p_area) const {
	if (!get_rect().encloses(p_area) || get_modulate().a < 1.0f || get_self_modulate().a < 1.0f || get_rotation() != 0.0f || get_scale() != Vector2(1, 1)) {
		return false;
	}
	const NodeId root = _root_element();
	if (root == INVALID_NODE) {
		return false;
	}
	const ComputedStyle *root_style = _style_of(root);
	const ComputedStyle *page = style_result.viewport_style(dom); // the colour of the page: html's, or the body's passed up to it
	if (!root_style || !page || root_style->opacity < 1.0f || !root_style->effects().filter.is_empty() || root_style->has_transform()) {
		return false;
	}
	const NodeId body = dom.get_body();
	const ComputedStyle *body_style = body != INVALID_NODE ? _style_of(body) : nullptr;
	if (body_style && body_style->opacity < 1.0f) {
		return false;
	}
	return page->background_color.a >= 1.0f;
}

void HtmlView::_apply_scroll_offsets() {
	bool moved = false; // a scroll offset changed: the memo cannot see that (the document's own is in its key)
	if (layout_tree.boxes.is_empty()) {
		_hit_changed();
		return;
	}
	const Vector2 viewport = get_size();
	const Vector2 max_doc(MAX(0.0f, layout_tree.document_scroll_size.x - viewport.x), MAX(0.0f, layout_tree.document_scroll_size.y - viewport.y));
	if (layout_tree.boxes[0].scroll_min != last_document_scroll_min) {
		last_document_scroll_min = layout_tree.boxes[0].scroll_min;
		document_scroll = -last_document_scroll_min; // a document that grows leftwards starts at its right end
	}
	{
		// Scroll anchoring and following the end for the document (the root's or the body's style).
		const NodeId root = _root_element();
		const ComputedStyle *root_style = root != INVALID_NODE ? _style_of(root) : nullptr;
		const NodeId body = dom.get_body();
		const ComputedStyle *body_style = body != INVALID_NODE ? _style_of(body) : nullptr;
		const bool follow = (root_style && root_style->scroll_anchor().scroll_follow != 0) || (body_style && body_style->scroll_anchor().scroll_follow != 0);
		const ComputedStyle *viewport_st = style_result.viewport_style(dom);
		const bool anchor = !viewport_st || viewport_st->scroll_anchor().overflow_anchor == 0;
		Vector2 kept = document_scroll.clamp(Vector2(), max_doc);
		if ((follow || anchor || !scroll_anchors.is_empty()) && root != INVALID_NODE && _scroll_keep(0, dom.get_document(), follow, anchor, kept) && kept.clamp(Vector2(), max_doc) != document_scroll.clamp(Vector2(), max_doc)) {
			document_scroll = kept;
			ScrollMoved m;
			m.node = _ref(root);
			m.document = true;
			scroll_moved_by_layout.push_back(m);
		}
		if (!follow && rare.is_made() && !rare->scroll_follow.is_empty()) {
			rare->scroll_follow.erase(dom.get_document());
		}
	}
	document_scroll = document_scroll.clamp(Vector2(), max_doc);
	if (layout_tree.boxes[0].scroll_offset != document_scroll) {
		layout_tree.boxes[0].scroll_offset = document_scroll;
		_mark_scrolled_box(0);
		moved = true;
	}
	for (const BoxId i : layout_tree.scroll_containers) { // (the scroll containers the layout found, not every box)
		Box &b = layout_tree.boxes[i];
		if (b.node == INVALID_NODE || !b.style || !b.style->is_scroll_container()) {
			continue;
		}
		const Vector2 prev = b.scroll_offset;
		HashMap<NodeId, Vector2>::Iterator it = scroll_positions.find(b.node);
		const bool follow = b.style->scroll_anchor().scroll_follow != 0;
		const bool anchor = b.style->scroll_anchor().overflow_anchor == 0 && it && it->value.y > 0.5f && !(rare.is_made() && rare->virtual_lists.has(b.node)); // (a bind:virtual list is never anchored: it keeps its own offset exact)
		bool kept_moved = false;
		if (follow || (anchor && !scroll_anchors.is_empty())) {
			// Pinned to the end, or kept where its anchor is (view/html_view_scroll_keep.cpp).
			Vector2 kept = it ? it->value : (-b.scroll_min).clamp(Vector2(), _max_scroll(i));
			if (_scroll_keep(i, b.node, follow, anchor, kept)) {
				scroll_positions[b.node] = kept;
				it = scroll_positions.find(b.node);
				kept_moved = true;
			}
		} else if (rare.is_made() && !rare->scroll_follow.is_empty()) {
			rare->scroll_follow.erase(b.node); // it follows no more
		}
		if (it) {
			b.scroll_offset = it->value.clamp(Vector2(), _max_scroll(i));
			it->value = b.scroll_offset;
		} else if (b.scroll_min != Vector2()) {
			b.scroll_offset = (-b.scroll_min).clamp(Vector2(), _max_scroll(i)); // untouched: at the side the lines come from
		}
		if (b.scroll_offset != prev) {
			_mark_scrolled_box(i);
			moved = true;
			if (kept_moved) {
				ScrollMoved m;
				m.node = _ref(b.node);
				scroll_moved_by_layout.push_back(m);
			}
		}
	}
	layout_engine.apply_sticky_offsets(dom, style_result, layout_tree);
	if (moved) {
		_hit_changed();
	}
}

Vector2 HtmlView::_max_scroll(BoxId p_box) const {
	if (p_box >= layout_tree.boxes.size()) {
		return Vector2();
	}
	if (p_box == 0) {
		const Vector2 viewport = get_size() - Vector2(0.0f, vk_inset); // what the virtual keyboard leaves
		return Vector2(MAX(0.0f, layout_tree.document_scroll_size.x - viewport.x), MAX(0.0f, layout_tree.document_scroll_size.y - viewport.y));
	}
	const Box &b = layout_tree.boxes[p_box];
	const Vector2 client = b.scrollport_rect().size;
	return Vector2(MAX(0.0f, b.scroll_size.x - client.x), MAX(0.0f, b.scroll_size.y - client.y));
}

Vector2 HtmlView::_scrollport_size(BoxId p_box) const {
	if (p_box == 0 || p_box >= layout_tree.boxes.size()) {
		return get_size();
	}
	return layout_tree.boxes[p_box].scrollport_rect().size;
}

void HtmlView::_set_scroll_quiet(BoxId p_box, const Vector2 &p_offset) {
	if (p_box >= layout_tree.boxes.size()) {
		return;
	}
	if (p_box == 0) {
		document_scroll = p_offset;
	} else if (layout_tree.boxes[p_box].node != INVALID_NODE) {
		scroll_positions[layout_tree.boxes[p_box].node] = p_offset;
	}
	layout_tree.boxes[p_box].scroll_offset = p_offset;
	_hit_changed();
	layout_engine.apply_sticky_offsets(dom, style_result, layout_tree);
	_mark_scrolled_box(p_box);
}

Vector2 HtmlView::_scroll_of_ancestors(BoxId p_box) const {
	Vector2 total;
	if (p_box >= layout_tree.boxes.size()) {
		return total;
	}
	const bool fixed = layout_tree.boxes[p_box].style && layout_tree.boxes[p_box].style->position == POSITION_FIXED;
	for (BoxId p = layout_tree.boxes[p_box].parent; p != INVALID_BOX; p = layout_tree.boxes[p].parent) {
		if (p == 0 && fixed) {
			break;
		}
		total += layout_tree.boxes[p].scroll_position();
	}
	return total;
}

void HtmlView::_position_slots() {
	slots_dirty = false;
	HashSet<Control *> matched;
	media.begin_sync();
	// The slots and the elements that play or show media come from the Dom's registry (a page that never had one has nothing to look at:
	// most of them), not from a walk of the page on every change. A copy: syncing an element may change the page.
	LocalVector<NodeId> candidates;
	if (dom.has_seen_media_or_slot()) {
		candidates = dom.get_registry(Dom::REGISTRY_MEDIA_SLOT);
	}
	for (NodeId n : candidates) {
		if (!dom.is_alive(n)) {
			continue;
		}
		const HtmlUI::Node &node = dom.get(n);
		if (node.type == NODE_ELEMENT && media.wants_sync(n)) {
			media.sync_node(n);
			continue;
		}
		if (node.type != NODE_ELEMENT || node.tag != tag_slot()) {
			continue;
		}
		const String *name = dom.get_attribute(n, SNAME("name"));
		if (!name || name->is_empty()) {
			continue;
		}
		Control *c = nullptr;
		for (int i = 0; i < get_child_count(false); i++) {
			Control *candidate = Object::cast_to<Control>(get_child(i));
			if (candidate && String(candidate->get_name()) == *name) {
				c = candidate;
				break;
			}
		}
		if (!c) {
			continue;
		}
		matched.insert(c);
		NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(n);
		if (!it) {
			// display: none (or no box): the slot is not on screen.
			if (c->is_visible() && !hidden_children.has(c->get_instance_id())) {
				c->hide();
				hidden_children.insert(c->get_instance_id());
			}
			continue;
		}
		const Box &b = layout_tree.boxes[it->value];
		const Rect2 content = b.content_rect();
		c->set_position(content.position - _scroll_of_ancestors(it->value));
		c->set_size(content.size);
		if (hidden_children.has(c->get_instance_id())) {
			c->show();
			hidden_children.erase(c->get_instance_id());
		}
	}
	media.end_sync();
	slot_controls.clear();
	for (Control *c : matched) {
		slot_controls.push_back(c->get_instance_id());
	}
	_hdr_scale_slots();
	// A child Control that no slot names is not part of the layout: hide it, and bring it back when a slot appears.
	for (int i = 0; i < get_child_count(false); i++) {
		Control *c = Object::cast_to<Control>(get_child(i));
		if (!c || c == color_vision_rect || c->is_set_as_top_level() || matched.has(c)) {
			continue;
		}
		if (c->is_visible()) {
			c->hide();
			hidden_children.insert(c->get_instance_id());
		}
		if (!warned_children.has(c->get_instance_id())) {
			warned_children.insert(c->get_instance_id());
			report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, INVALID_NODE, "child Control", vformat("'%s' is not named by any <godot-slot>, so it is hidden.", String(c->get_name())), vformat("Add <godot-slot name=\"%s\"></godot-slot> where it should go, or move the Control out of the HtmlView.", String(c->get_name())));
		}
	}
}

namespace {

// The height the page's content needs: the lowest margin edge of the boxes under the initial containing block. The initial containing
// block itself is always as tall as the view, so measuring it made the minimum height follow the view's own height: a view could grow
// but never shrink back (an editor drag, Reset Size and undo all kept the larger height).
float content_height_of(const HtmlUI::LayoutTree &p_tree) {
	float bottom = 0.0f;
	for (HtmlUI::BoxId c = p_tree.boxes[p_tree.root()].first_child; c != HtmlUI::INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
		bottom = MAX(bottom, p_tree.boxes[c].margin_rect().get_end().y);
	}
	return bottom;
}

} // namespace

void HtmlView::_update_min_size(bool p_main_layout_current) {
	if (layout_tree.root() == INVALID_BOX) {
		return;
	}
	float min_w = 0.0f;
	if (layout_tree.has_flows) {
		// A box of another flow (a vertical block in a horizontal page) is measured by laying it out in its own frame, which leaves its subtree
		// there: the view's own tree must not be the one measured, or its boxes stay turned (an input in a vertical div 158 x 21 instead of 21 x 158).
		HtmlUI::LayoutEngine &measure_engine = _measure().engine;
		HtmlUI::LayoutTree &measure_tree = _measure().tree;
		measure_engine.base_path = _document_path();
		measure_tree.incremental_enabled = true;
		HtmlUI::layout_work().min_size_layouts++;
		measure_engine.layout(dom, style_result, _layout_size(), measure_tree);
		min_w = measure_tree.root() != INVALID_BOX ? measure_engine.min_content_width(measure_tree.root()) : 0.0f;
		measure_tree.retained = false;
	} else {
		min_w = layout_engine.min_content_width(layout_tree.root());
	}
	float min_h = 0.0f;
	// The minimum height is the content's height with no height to fill: nothing in it may follow the view's own height, or the minimum
	// would follow the view and the view would grow every frame (a 100% or 100vh tall page with a margin around it is always that much
	// taller than the view). A percentage height resolves against the initial containing block at layout, so the content is measured in
	// a layout 0 px tall; a vh unit or a media query on the height is resolved when the styles are computed, at the view's height, so a
	// page whose styles read the height has no content height of its own to give: its height is the view's.
	if (!style_engine.is_viewport_height_dependent()) {
		// (In quirks mode the root element and the body fill the viewport, block_layout.cpp: the same answer.)
		bool derive = !dom.is_quirks_mode() && p_main_layout_current && laid_out_size == Size2(min_w, _layout_size().y);
		for (uint32_t i = 0; derive && i < layout_tree.boxes.size(); i++) {
			// (The scratch engine has no scrollbars to make room for: a layout with bars is not the one it would make.)
			const HtmlUI::EdgeSizes &bars = layout_tree.boxes[i].scrollbar;
			derive = bars.left == 0.0f && bars.right == 0.0f && bars.top == 0.0f && bars.bottom == 0.0f;
		}
		if (derive) {
			// The view is as wide as its content needs: the layout that was just made is the one to measure (a layout at that width
			// gives that tree), unless its content reaches the view's bottom edge, where a height that follows the view's (a percentage
			// of it) cannot be told from one that does not: those are measured in the scratch layout below.
			min_h = content_height_of(layout_tree);
			// A page with no box that reads the height of its containing block (no percentage height, no positioned box, no table) lays
			// out the same at any height, so it has no height that follows the view's: its content height is exact even at the bottom edge.
			derive = min_h < _layout_size().y - 0.5f || layout_engine.layout_ignores_viewport_height(layout_tree);
		}
		if (derive) {
			// The scratch tree falls behind the document, and its next layout is a full one: there is nothing in it worth keeping.
			if (measure) {
				memdelete(measure);
				measure = nullptr;
			}
			min_size_derived++;
			HtmlUI::layout_work().min_size_answers++;
		} else {
			// The height at that width comes from a second layout in a scratch tree, so the real one keeps the view's own size.
			HtmlUI::LayoutEngine &measure_engine = _measure().engine;
			HtmlUI::LayoutTree &measure_tree = _measure().tree;
			measure_engine.base_path = _document_path();
			measure_tree.incremental_enabled = true; // The caller clears the dirty bits after this, as after the main layout.
			HtmlUI::layout_work().min_size_layouts++;
			measure_engine.layout(dom, style_result, Vector2(min_w, 0.0f), measure_tree);
			min_h = measure_tree.root() != INVALID_BOX ? content_height_of(measure_tree) : 0.0f;
		}
	}
	const Size2 s(Math::ceil(min_w), Math::ceil(min_h));
	if (s != min_size_cache) {
		min_size_cache = s;
		update_minimum_size();
	}
}

// The minimum size of a page that has no layout of its own yet, from the scratch engine and tree alone: the width the content needs,
// and the height it has at that width. (_update_min_size() answers the same from the main layout when there is one.)
void HtmlView::_measure_min_size_only() {
	if (!dom.is_alive(dom.get_document()) || _root_element() == INVALID_NODE) {
		return;
	}
	HtmlUI::LayoutEngine &measure_engine = _measure().engine;
	HtmlUI::LayoutTree &measure_tree = _measure().tree;
	measure_engine.base_path = _document_path();
	measure_tree.retained = false;
	measure_tree.incremental_enabled = true;
	// The width the content needs comes from the boxes: laying the page out at the view's size for it was a layout the next one repeats.
	float min_w = 0.0f;
	if (!measure_engine.measure_min_content_width(dom, style_result, _layout_size(), measure_tree, min_w)) {
		HtmlUI::layout_work().min_size_layouts++;
		measure_engine.layout(dom, style_result, _layout_size(), measure_tree);
		min_w = measure_tree.root() != INVALID_BOX ? measure_engine.min_content_width(measure_tree.root()) : 0.0f;
	}
	float min_h = 0.0f;
	if (!style_engine.is_viewport_height_dependent()) {
		measure_tree.retained = false;
		HtmlUI::layout_work().min_size_layouts++;
		measure_engine.layout(dom, style_result, Vector2(min_w, 0.0f), measure_tree);
		min_h = measure_tree.root() != INVALID_BOX ? content_height_of(measure_tree) : 0.0f;
	}
	measure_tree.retained = false; // it has not seen the dirty bits the main layout will: the next measurement is a full one
	min_size_cache = Size2(Math::ceil(min_w), Math::ceil(min_h));
}

void HtmlView::set_text_rendering(TextRendering p_mode) {
	ERR_FAIL_INDEX((int)p_mode, 3);
	if (text_rendering == p_mode) {
		return;
	}
	text_rendering = p_mode;
	paint_forced = true;
	queue_update();
}

void HtmlView::set_msdf_min_size(float p_size) {
	p_size = MAX(1.0f, p_size);
	if (msdf_min_size == p_size) {
		return;
	}
	msdf_min_size = p_size;
	paint_forced = true;
	queue_update();
}

void HtmlView::set_content_minimum_size(bool p_enabled) {
	if (content_minimum_size == p_enabled) {
		return;
	}
	content_minimum_size = p_enabled;
	min_size_cache = Size2();
	min_size_requested = false;
	update_minimum_size();
}

Size2 HtmlView::get_minimum_size() const {
	if (!content_minimum_size) {
		return Control::get_minimum_size();
	}
	HtmlView *self = const_cast<HtmlView *>(this);
	if (!min_size_requested) {
		self->min_size_requested = true;
		if ((layout_tree.root() == INVALID_BOX || pool_measure_due) && dom.get_document_element() != INVALID_NODE) {
			self->pool_measure_due = false;
			// Asked from inside set_size(): measured at the size the view is given, not the 0 x 0 it has until set_size() is through.
			Size2 given;
			self->measure_size_given = get_size() == Size2() && ControlPendingSize::get(this, given) && given != Size2();
			self->measure_size = given;
			self->_update(true, true);
			self->measure_size_given = false;
		}
		if (layout_tree.root() != INVALID_BOX) {
			self->_update_min_size();
		}
	}
	return min_size_cache.max(Control::get_minimum_size());
}

// ---------------------------------------------------------------------------------------------------------------------
// Notifications and cursor

// ---------------------------------------------------------------------------------------------------------------------
// Localisation

void HtmlView::set_auto_lang(bool p_enabled) {
	if (localization.auto_lang == p_enabled) {
		return;
	}
	localization.auto_lang = p_enabled;
	retranslate();
}

void HtmlView::set_auto_direction(bool p_enabled) {
	if (localization.auto_direction == p_enabled) {
		return;
	}
	localization.auto_direction = p_enabled;
	retranslate();
}

// Everything the page shows is asked again, and the root's lang and dir follow the locale, in one update.
void HtmlView::retranslate() {
	localization.invalidate_all(dom);
	localization.apply_root_attributes(dom);
	notify_changed(String()); // bindings that format with the locale (format_number ...) are evaluated again
	style_full = true;
	layout_forced = true;
	paint_forced = true;
	min_size_cache = Size2();
	queue_update();
	if (min_size_requested) {
		update_minimum_size();
	}
}

void HtmlView::set_fallback_fonts(const TypedArray<Font> &p_fonts, const String &p_language) {
	Vector<Ref<Font>> fonts;
	for (int i = 0; i < p_fonts.size(); i++) {
		fonts.push_back(p_fonts[i]);
	}
	FontResolver::set_fallback_fonts(fonts, p_language);
}

String HtmlView::format_number(double p_value, int p_decimals, const String &p_locale) {
	return LocaleFormat::format_number(p_value, p_decimals, p_locale);
}

String HtmlView::format_percent(double p_fraction, int p_decimals, const String &p_locale) {
	return LocaleFormat::format_percent(p_fraction, p_decimals, p_locale);
}

String HtmlView::format_date(double p_unix_time, const String &p_style, const String &p_locale) {
	return LocaleFormat::format_date(p_unix_time, p_style, p_locale, true);
}

String HtmlView::format_currency(double p_value, const String &p_currency, const String &p_style, const String &p_locale) {
	return LocaleFormat::format_currency(p_value, p_currency, p_style, p_locale);
}

String HtmlView::format_relative_time(double p_value, const String &p_unit, const String &p_style, const String &p_numeric, const String &p_locale) {
	return LocaleFormat::format_relative_time(p_value, p_unit, p_style, p_numeric, p_locale);
}

void HtmlView::set_hyphenation_dictionary(const String &p_language, const String &p_patterns) {
	Hyphenation::register_patterns(p_language, p_patterns);
}

void HtmlView::clear_hyphenation_dictionaries() {
	Hyphenation::clear_registered();
}

void HtmlView::clear_fallback_fonts() {
	FontResolver::clear_fallback_fonts();
}

void HtmlView::set_emoji_font(const Ref<Font> &p_font) {
	FontResolver::set_emoji_font(p_font);
}

void HtmlView::set_system_fonts_enabled(bool p_enabled) {
	FontResolver::set_system_fonts_enabled(p_enabled);
}

bool HtmlView::is_system_fonts_enabled() {
	return FontResolver::is_system_fonts_enabled();
}

void HtmlView::_on_joy_changed(int p_device, bool p_connected) {
	gamepad_connected = Input::get_singleton() && !Input::get_singleton()->get_connected_joypads().is_empty();
	style_full = true;
	queue_update();
}

void HtmlView::_update_self_texture_filter(RSE::CanvasItemTextureFilter p_texture_filter) {
	CanvasItem::_update_self_texture_filter(p_texture_filter);
	painter.set_texture_filter((int)p_texture_filter);
}

// The page is drawn into canvas items below the view's own, and the canvas renderer inherits only the visibility layer (an item that is
// not drawn hides everything below it) and the modulate. The light mask and the material are an item's own, so the painter is told
// the view's. They have no notification, so this is asked every frame and before the page is painted: two comparisons when nothing moved.
void HtmlView::_sync_canvas_item_state() {
	painter.set_light_mask(get_light_mask());
	painter.set_page_size(get_size());
	RID material_rid;
	const CanvasItem *owner = this;
	while (owner) {
		if (!owner->get_use_parent_material()) {
			if (owner->get_material().is_valid()) {
				material_rid = owner->get_material()->get_rid();
			}
			break;
		}
		owner = owner->get_parent_item(); // like the renderer: a parent with no material of its own and no parent to ask gives none
	}
	if (painter.set_page_material(material_rid)) {
		paint_forced = true;
		queue_update();
	}
}

#ifdef HTML_UI_GDEXTENSION
namespace HtmlUI {
void html_ui_alpha_viewport_add(::Node *p_view); // the extension's src/alpha_viewport.cpp
} // namespace HtmlUI
#endif

void HtmlView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_notify_transform(true); // a clip the painter draws by shader is placed by where the view is (CanvasPainter::set_world())
#ifdef HTML_UI_GDEXTENSION
			html_ui_alpha_viewport_add(this); // stock's Compatibility renderer: the back buffer needs an alpha channel
#endif
			_tooling_enter_tree();
			schedule_handler_check(); // the scene owner is known now
			env_vars_cache.valid = false;
			set_process_internal(true);
			ensure_input_actions();
			set_process_input(true); // the device the player uses (HtmlInputDevice) follows every input event, focused or not
			if (Input::get_singleton()) {
				gamepad_connected = !Input::get_singleton()->get_connected_joypads().is_empty();
				Input::get_singleton()->connect("joy_connection_changed", callable_mp(this, &HtmlView::_on_joy_changed));
			}
			if (Window *parent_window = get_window()) {
				if (!parent_window->is_connected("files_dropped", callable_mp(this, &HtmlView::_on_files_dropped))) {
					parent_window->connect("files_dropped", callable_mp(this, &HtmlView::_on_files_dropped));
				}
			}
			if (ThemeDB *db = ThemeDB::get_singleton()) {
				if (!db->is_connected("style_variable_changed", callable_mp(this, &HtmlView::_on_style_variable_changed))) {
					db->connect("style_variable_changed", callable_mp(this, &HtmlView::_on_style_variable_changed));
				}
				if (!db->is_connected("theme_variant_changed", callable_mp(this, &HtmlView::_on_theme_variant_changed))) {
					db->connect("theme_variant_changed", callable_mp(this, &HtmlView::_on_theme_variant_changed));
					db->connect("root_font_scale_changed", callable_mp(this, &HtmlView::_on_root_font_scale_changed));
				}
			}
			// The variant or the root font scale may have changed while the view was out of the tree.
			queue_update();
			if (theme_variables_pending) {
				sheets_dirty = true; // the --theme-* values are the ones of the theme it is styled by in the tree: they are asked for now
			} else if ((style_variables_pending || style_variables_used) && !sheets_dirty) {
				// What the themes say may have changed while the view was out of the tree, or was not in one when it was asked: a page
				// that spells out a custom property out of its own sheets is made again only when the themes' answer is not the one it
				// has (a view made while the game runs asks for nothing more of its sheets than it did, task 534).
				String defaults, overrides;
				_make_style_variable_sources(variable_mentions, defaults, overrides);
				if (defaults != variable_defaults_seen || overrides != variable_overrides_seen) {
					sheets_dirty = true;
				}
			}
			// A view that was styled before it first entered a tree (the minimum size set_size() asks for, update_now()) is styled again in
			// full only if what the tree gives it differs: the environment (the window's scale, the colour scheme and the text scale are
			// compared by the next update, and restyle when they moved), the theme's variables (sheets_dirty, above) and the variant (the
			// data-theme attribute) are each noticed on their own. It used to restyle every element a second time for it (task 575).
			if (entered_tree_once || !env_valid) {
				style_full = true;
			}
			first_enter_translation = !entered_tree_once;
			entered_tree_once = true;
			paint_forced = true;
			queue_update();
			_refresh_accessibility_settings();
			if (ProjectSettings::get_singleton() && !ProjectSettings::get_singleton()->is_connected("settings_changed", callable_mp(this, &HtmlView::_refresh_accessibility_settings))) {
				ProjectSettings::get_singleton()->connect("settings_changed", callable_mp(this, &HtmlView::_refresh_accessibility_settings));
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_leave_sleepers();
			idle_frames = 0;
			if (rare.is_made()) {
				rare->touch_selection.exit_tree(*this);
			}
			_tooling_exit_tree();
			if (ThemeDB *db = ThemeDB::get_singleton()) {
				if (db->is_connected("style_variable_changed", callable_mp(this, &HtmlView::_on_style_variable_changed))) {
					db->disconnect("style_variable_changed", callable_mp(this, &HtmlView::_on_style_variable_changed));
				}
				if (db->is_connected("theme_variant_changed", callable_mp(this, &HtmlView::_on_theme_variant_changed))) {
					db->disconnect("theme_variant_changed", callable_mp(this, &HtmlView::_on_theme_variant_changed));
					db->disconnect("root_font_scale_changed", callable_mp(this, &HtmlView::_on_root_font_scale_changed));
				}
			}
			if (Window *parent_window = get_window()) {
				if (parent_window->is_connected("files_dropped", callable_mp(this, &HtmlView::_on_files_dropped))) {
					parent_window->disconnect("files_dropped", callable_mp(this, &HtmlView::_on_files_dropped));
				}
			}
			if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->is_connected("settings_changed", callable_mp(this, &HtmlView::_refresh_accessibility_settings))) {
				ProjectSettings::get_singleton()->disconnect("settings_changed", callable_mp(this, &HtmlView::_refresh_accessibility_settings));
			}
			if (Input::get_singleton() && Input::get_singleton()->is_connected("joy_connection_changed", callable_mp(this, &HtmlView::_on_joy_changed))) {
				Input::get_singleton()->disconnect("joy_connection_changed", callable_mp(this, &HtmlView::_on_joy_changed));
			}
		} break;
		case NOTIFICATION_CHILD_ORDER_CHANGED: {
			_on_children_changed();
		} break;
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			_a11y_notification_update();
		} break;
		case NOTIFICATION_ACCESSIBILITY_INVALIDATE: {
			if (a11y_box.is_made()) {
				a11y_box->reset_sync();
			}
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			painter.set_world(get_global_transform(), view_transitions.paint_parent(get_canvas_item()) == get_canvas_item());
			_popup_layer_frame();
		} break;
		case NOTIFICATION_RESIZED: {
			layout_forced = true;
			queue_update();
		} break;
		case NOTIFICATION_WM_DPI_CHANGE: {
			SystemEnvironment::invalidate();
			queue_update();
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			// A page that reads --theme-* variables styles again with the theme's new values.
			if (theme_variables_used || theme_variables_pending) {
				sheets_dirty.note_edit();
				queue_update();
			}
			// A Theme above the page moved it to another variant (Theme.stylesheet_variant).
			const String variant = _get_effective_theme_variant();
			if (variant != seen_theme_variant) {
				seen_theme_variant = variant;
				queue_update();
			}
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				paint_forced = true;
				queue_update();
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_process_tick();
		} break;
		case NOTIFICATION_PAUSED:
		case NOTIFICATION_DISABLED: {
			_catch_up(); // (its clocks stand still from here)
		} break;
		case NOTIFICATION_UNPAUSED:
		case NOTIFICATION_ENABLED: {
			slept_to = sleep_time;
			_rouse(); // what changed meanwhile
		} break;
		case NOTIFICATION_FOCUS_ENTER: {
			_rouse();
			if (_alive(remembered_focus) && !_alive(focused) && !view_inert) {
				_set_focus(remembered_focus.id, keyboard_modality);
			} else if (!_alive(focused) && !view_inert) {
				_focus_on_entry();
			}
		} break;
		case NOTIFICATION_FOCUS_EXIT: {
			_nav_reset();
			if (_alive(focused)) {
				remembered_focus = focused;
				_set_focus(INVALID_NODE, false);
			}
		} break;
		case MainLoop::NOTIFICATION_OS_IME_UPDATE: {
			forms.ime_update(*this); // forms
		} break;
		case NOTIFICATION_TRANSLATION_CHANGED: {
			// Entering a tree for the first time sends it too. A page that was translated before (the minimum size set_size() asks for)
			// under the same locale, domain, translations and direction has nothing to ask again (task 575).
			const bool first_enter = first_enter_translation;
			first_enter_translation = false;
			if (first_enter && !localization_seen.is_empty() && localization.get_signature() == localization_seen) {
				break;
			}
			retranslate(); // localisation: the locale, the translations or the auto translate mode changed
		} break;
		case NOTIFICATION_LAYOUT_DIRECTION_CHANGED: {
			localization.apply_root_attributes(dom);
			style_full = true;
			queue_update();
		} break;
		case NOTIFICATION_MOUSE_EXIT: {
			if (pointer_inside) {
				pointer_inside = false;
				if (display_list.uses_pointer) { // html_pointer of a shader: it left
					paint_soft = true; // the chunks that read it are painted again (task 711)
					queue_update();
				}
			}
			_set_hover(INVALID_NODE, Ref<InputEventMouse>());
			video_controls.pointer_over(*this, INVALID_NODE);
			if (rare.is_made()) {
				rare->drag_drop.mouse_exit(*this);
			}
		} break;
		case NOTIFICATION_DRAG_END: {
			if (rare.is_made()) {
				rare->drag_drop.notification(*this, p_what);
			}
		} break;
		case NOTIFICATION_WM_GO_BACK_REQUEST: {
			if (!external_action_routing && (has_focus() || _alive(focused))) {
				request_cancel(); // the Android back button closes a modal dialog
			}
		} break;
	}
}

// The order of style/css_keyword_tables.h's kw_cursor, which is what ComputedStyle::cursor indexes.
static Control::CursorShape cursor_for_keyword(int p_index, bool p_over_link) {
	switch (p_index) {
		case 0: // auto
			return p_over_link ? Control::CURSOR_POINTING_HAND : Control::CURSOR_ARROW;
		case 4: // help
			return Control::CURSOR_HELP;
		case 5: // pointer
			return Control::CURSOR_POINTING_HAND;
		case 6: // progress
			return Control::CURSOR_BUSY;
		case 7: // wait
			return Control::CURSOR_WAIT;
		case 8: // cell
		case 9: // crosshair
		case 34: // zoom-in
		case 35: // zoom-out
			return Control::CURSOR_CROSS;
		case 10: // text
		case 11: // vertical-text
			return Control::CURSOR_IBEAM;
		case 12: // alias
		case 13: // copy
			return Control::CURSOR_CAN_DROP;
		case 14: // move
		case 33: // all-scroll
			return Control::CURSOR_MOVE;
		case 15: // no-drop
		case 16: // not-allowed
			return Control::CURSOR_FORBIDDEN;
		case 17: // grab
		case 18: // grabbing
			return Control::CURSOR_DRAG;
		case 31: // col-resize
			return Control::CURSOR_HSPLIT;
		case 32: // row-resize
			return Control::CURSOR_VSPLIT;
		case 20: // n-resize
		case 23: // s-resize
		case 28: // ns-resize
			return Control::CURSOR_VSIZE;
		case 19: // e-resize
		case 26: // w-resize
		case 27: // ew-resize
			return Control::CURSOR_HSIZE;
		case 21: // ne-resize
		case 25: // sw-resize
		case 29: // nesw-resize
			return Control::CURSOR_BDIAGSIZE;
		case 22: // nw-resize
		case 24: // se-resize
		case 30: // nwse-resize
			return Control::CURSOR_FDIAGSIZE;
		default:
			return Control::CURSOR_ARROW;
	}
}

Control::CursorShape HtmlView::get_cursor_shape(const Point2 &p_pos) const {
	if (rare.is_made() && rare->drag_drop.is_active() && !rare->drag_drop.is_foreign() && rare->drag_drop.get_kind() != HtmlUI::DragDrop::KIND_KEYBOARD) {
		return rare->drag_drop.cursor();
	}
	const NodeId node = _node_at(p_pos);
	if (node == INVALID_NODE) {
		return Control::get_cursor_shape(p_pos);
	}
	const ComputedStyle *st = style_result.get(dom, node);
	bool link = false;
	static const StringName a_tag("a"), href("href");
	for (NodeId n = node; n != INVALID_NODE && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		if (dom.get(n).tag == a_tag && dom.has_attribute(n, href)) {
			link = true;
			break;
		}
	}
	return cursor_for_keyword(st ? st->cursor : 0, link);
}

// ---------------------------------------------------------------------------------------------------------------------
// Script API: document access

Ref<HtmlElement> HtmlView::get_element_handle(NodeId p_node, uint32_t p_generation) {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return Ref<HtmlElement>();
	}
	const HtmlUI::Node &node = dom.get(p_node);
	if (node.type != NODE_ELEMENT && node.type != NODE_DOCUMENT) {
		return Ref<HtmlElement>();
	}
	if (p_generation != UINT32_MAX && node.generation != p_generation) {
		return Ref<HtmlElement>();
	}
	HashMap<NodeId, HtmlElement *>::Iterator it = handles.find(p_node);
	if (it && it->value->generation == node.generation && it->value->epoch == epoch) {
		return Ref<HtmlElement>(it->value);
	}
	Ref<HtmlElement> handle;
	handle.instantiate();
	handle->view_id = get_instance_id();
	handle->node = p_node;
	handle->generation = node.generation;
	handle->epoch = epoch;
	handles[p_node] = handle.ptr();
	return handle;
}

bool HtmlView::is_handle_valid(NodeId p_node, uint32_t p_generation, uint32_t p_epoch) const {
	return p_epoch == epoch && p_node != INVALID_NODE && dom.is_alive(p_node, p_generation);
}

Ref<HtmlElement> HtmlView::get_document_element() {
	return get_element_handle(dom.get_document_element());
}

Ref<HtmlElement> HtmlView::get_body() {
	return get_element_handle(dom.get_body());
}

Ref<HtmlElement> HtmlView::get_element_by_id(const String &p_id) {
	return get_element_handle(dom.get_game_element_by_id(StringName(p_id)));
}

Ref<HtmlElement> HtmlView::_query_first(const String &p_selectors, bool p_with_mods) {
	SelectorList list;
	ERR_FAIL_COND_V_MSG(!css_parse_selector_list_cached(p_selectors, list), Ref<HtmlElement>(), vformat("'%s' is not a valid selector.", p_selectors));
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && (p_with_mods || !dom.get(n).inert) && css_selector_list_matches(list, dom, n)) {
			return get_element_handle(n);
		}
	}
	return Ref<HtmlElement>();
}

TypedArray<HtmlElement> HtmlView::_query_all(const String &p_selectors, bool p_with_mods) {
	TypedArray<HtmlElement> result;
	SelectorList list;
	ERR_FAIL_COND_V_MSG(!css_parse_selector_list_cached(p_selectors, list), result, vformat("'%s' is not a valid selector.", p_selectors));
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && (p_with_mods || !dom.get(n).inert) && css_selector_list_matches(list, dom, n)) {
			result.push_back(get_element_handle(n));
		}
	}
	return result;
}

// The game's queries do not find a confined mod's markup (task 829): the game asks for it with a query from the mod's component
// element. The test tools, which act as the player, see everything.
Ref<HtmlElement> HtmlView::query_selector(const String &p_selectors) {
	return _query_first(p_selectors, false);
}

TypedArray<HtmlElement> HtmlView::query_selector_all(const String &p_selectors) {
	return _query_all(p_selectors, false);
}

Ref<HtmlElement> HtmlView::create_element(const String &p_tag) {
	ERR_FAIL_COND_V_MSG(p_tag.is_empty(), Ref<HtmlElement>(), "An element needs a tag name.");
	ERR_FAIL_COND_V_MSG(dom.is_full(), Ref<HtmlElement>(), vformat("The page has reached max_dom_nodes (%d).", dom.get_max_nodes()));
	const HtmlUI::NodeId node = dom.create_element(StringName(p_tag.to_lower()));
	if (node != HtmlUI::INVALID_NODE) {
		detached[node] = dom.get(node).generation;
	}
	return get_element_handle(node);
}

String HtmlView::get_computed_style(const Ref<HtmlElement> &p_element, const String &p_property) {
	ERR_FAIL_COND_V_MSG(p_element.is_null() || !p_element->is_valid(), String(), HTML_ELEMENT_NOT_VALID("get_computed_style"));
	update_now();
	if (anim_dirty) {
		anim_dirty = false;
		style_engine.animate(dom, style_result, anim_time); // an animation script just changed shows in what it reads
		update_now();
	}
	const StringName property(p_property.to_lower());
	// Width, height, margins, paddings and the offsets of a positioned box resolve to their used values once there is a box.
	const CssProp prop = css_property_from_name(property);
	if (prop != CSS_PROP_INVALID) {
		const ComputedStyle *style = style_result.get(dom, p_element->node);
		String used;
		if (style && layout_used_value_text(layout_tree, *style, p_element->node, prop, used)) {
			return used;
		}
	}
	return style_engine.get_computed_value_text(dom, style_result, p_element->node, property);
}

String HtmlView::get_part_computed_style(const Ref<HtmlElement> &p_element, const String &p_part, const String &p_property) {
	ERR_FAIL_COND_V_MSG(p_element.is_null() || !p_element->is_valid(), String(), HTML_ELEMENT_NOT_VALID("get_part_computed_style"));
	update_now();
	const Vector<String> pieces = p_part.to_lower().split(":", false);
	ERR_FAIL_COND_V_MSG(pieces.is_empty(), String(), "The part is empty.");
	PseudoElement part = PSEUDO_ELEMENT_NONE;
	const String name = pieces[0];
	if (name == "-webkit-scrollbar") {
		part = PSEUDO_ELEMENT_SCROLLBAR;
	} else if (name == "-webkit-scrollbar-thumb") {
		part = PSEUDO_ELEMENT_SCROLLBAR_THUMB;
	} else if (name == "-webkit-scrollbar-track" || name == "-webkit-scrollbar-track-piece") {
		part = PSEUDO_ELEMENT_SCROLLBAR_TRACK;
	} else if (name == "-webkit-scrollbar-button") {
		part = PSEUDO_ELEMENT_SCROLLBAR_BUTTON;
	} else if (name == "-webkit-scrollbar-corner") {
		part = PSEUDO_ELEMENT_SCROLLBAR_CORNER;
	}
	ERR_FAIL_COND_V_MSG(part == PSEUDO_ELEMENT_NONE, String(), "Unknown scrollbar part '" + p_part + "'.");
	uint32_t state = 0;
	for (int i = 1; i < pieces.size(); i++) {
		const String &s = pieces[i];
		if (s == "hover") {
			state |= SB_STATE_HOVER;
		} else if (s == "active") {
			state |= SB_STATE_ACTIVE;
		} else if (s == "vertical") {
			state |= SB_STATE_VERTICAL;
		} else if (s == "horizontal") {
			state |= SB_STATE_HORIZONTAL;
		} else if (s == "start" || s == "decrement") {
			state |= SB_STATE_START;
		} else if (s == "end" || s == "increment") {
			state |= SB_STATE_END;
		}
	}
	ComputedStyle st;
	if (!style_engine.compute_part_style(dom, style_result, p_element->node, part, state, st)) {
		return String();
	}
	const CssProp prop = css_property_from_name(StringName(p_property.to_lower()));
	return prop == CSS_PROP_INVALID ? String() : css_serialize_property(prop, st);
}

Dictionary HtmlView::dump_layout() {
	update_now();
	return layout_tree.dump(dom);
}

Ref<HtmlElement> HtmlView::get_focused_element() {
	return get_element_handle(get_focused_node());
}

void HtmlView::cancel_drag() {
	if (rare.is_made()) {
		rare->drag_drop.cancel(*this);
	}
}

bool HtmlView::pick_up(const Ref<HtmlElement> &p_element) {
	ERR_FAIL_COND_V_MSG(p_element.is_null() || !p_element->is_valid(), false, HTML_ELEMENT_NOT_VALID("pick_up"));
	return rare.make().drag_drop.pick_up(*this, p_element->get_node());
}

bool HtmlView::put_down() {
	return rare.is_made() && rare->drag_drop.put_down(*this);
}

// A drag from a Control (or one of this page's, handed to Godot's drag and drop when it left the view) is over the page.
bool HtmlView::can_drop_data(const Point2 &p_point, const Variant &p_data) const {
	HtmlView *self = const_cast<HtmlView *>(this);
	if (self->rare.make().drag_drop.can_drop(*self, p_point, p_data)) {
		return true;
	}
	return Control::can_drop_data(p_point, p_data);
}

void HtmlView::drop_data(const Point2 &p_point, const Variant &p_data) {
	if (rare.is_made() && rare->drag_drop.is_active() && rare->drag_drop.is_accepting()) {
		rare->drag_drop.drop(*this, p_point, p_data);
		return;
	}
	Control::drop_data(p_point, p_data);
}

static HtmlUI::ScrollController::Behavior to_scroll_behavior(HtmlView::ScrollBehavior p_behavior) {
	return p_behavior == HtmlView::SCROLL_BEHAVIOR_INSTANT ? HtmlUI::ScrollController::BEHAVIOR_INSTANT : (p_behavior == HtmlView::SCROLL_BEHAVIOR_SMOOTH ? HtmlUI::ScrollController::BEHAVIOR_SMOOTH : HtmlUI::ScrollController::BEHAVIOR_AUTO);
}

// <html> stands for the document, and so does <body> in quirks mode (document.scrollingElement), unless the body scrolls by itself.
// In standards mode the body that passed its overflow to the viewport is a box like any other: its scrollTop is 0.
NodeId HtmlView::_scroller_node(NodeId p_node) const {
	if (p_node == INVALID_NODE || p_node == _root_element()) {
		return INVALID_NODE;
	}
	if (p_node == dom.get_body() && dom.is_quirks_mode()) {
		const ComputedStyle *st = _style_of(p_node);
		const ComputedStyle *root = _style_of(_root_element());
		if (!st || !st->is_scroll_container() || (root && !root->is_scroll_container() && st->overflow_y == OVERFLOW_VISIBLE)) {
			return INVALID_NODE;
		}
	}
	return p_node;
}

void HtmlView::scroll_node_to(NodeId p_node, const Vector2 &p_position, ScrollBehavior p_behavior) {
	update_now();
	const BoxId box = scroller._box_of(*this, _scroller_node(p_node));
	if (box == INVALID_BOX || (box != 0 && !(layout_tree.boxes[box].style && layout_tree.boxes[box].style->is_scroll_container()))) {
		return;
	}
	scroller.scroll_to(*this, box, p_position - _scroll_origin(box), HtmlUI::ScrollController::SOURCE_PROGRAMMATIC, to_scroll_behavior(p_behavior));
}

void HtmlView::scroll_node_by(NodeId p_node, const Vector2 &p_delta, ScrollBehavior p_behavior) {
	update_now();
	const BoxId box = scroller._box_of(*this, _scroller_node(p_node));
	if (box == INVALID_BOX || (box != 0 && !(layout_tree.boxes[box].style && layout_tree.boxes[box].style->is_scroll_container()))) {
		return;
	}
	scroller.scroll_to(*this, box, scroller.destination(*this, box) + p_delta, HtmlUI::ScrollController::SOURCE_PROGRAMMATIC, to_scroll_behavior(p_behavior)); // (a delta needs no origin)
}

Vector2 HtmlView::get_node_scroll(NodeId p_node) {
	update_now();
	const BoxId box = scroller._box_of(*this, _scroller_node(p_node));
	return box == INVALID_BOX ? Vector2() : scroller._current(*this, box) + _scroll_origin(box);
}

// Offsets the page sees (scrollLeft, scrollTop) are counted from the scroll origin, which is where the scrollable overflow starts
// unless that reaches before the scrollport (a right-to-left box and a vertical-rl one start at their right edge): the layout's own offset
// is from the start of the overflow, so the two differ by Box::scroll_min.
Vector2 HtmlView::_scroll_origin(BoxId p_box) const {
	return p_box < layout_tree.boxes.size() ? layout_tree.boxes[p_box].scroll_min : Vector2();
}

Vector2 HtmlView::get_node_scroll_size(NodeId p_node) {
	update_now();
	const BoxId box = scroller._box_of(*this, _scroller_node(p_node));
	if (box == INVALID_BOX) {
		return Vector2();
	}
	return box == 0 ? layout_tree.document_scroll_size : layout_tree.boxes[box].scroll_size;
}

Vector2 HtmlView::get_node_client_size(NodeId p_node) {
	update_now();
	const BoxId box = scroller._box_of(*this, _scroller_node(p_node));
	return box == INVALID_BOX ? Vector2() : _scrollport_size(box);
}

void HtmlView::set_scrollbar_style(ScrollbarStyle p_style) {
	if (scrollbar_style == p_style) {
		return;
	}
	scrollbar_style = p_style;
	layout_engine.auto_bars.clear();
	scrollbar_support.clear_cache();
	layout_forced = true;
	queue_update();
}

void HtmlView::set_scroll_offset(const Vector2 &p_offset) {
	update_now();
	_hit_changed();
	document_scroll = (p_offset - _scroll_origin(0)).clamp(Vector2(), _max_scroll(0));
	if (!layout_tree.boxes.is_empty()) {
		layout_tree.boxes[0].scroll_offset = document_scroll;
	}
	layout_engine.apply_sticky_offsets(dom, style_result, layout_tree);
	_position_slots();
	_mark_scrolled_box(0);
	queue_update();
}

BoxId HtmlView::_hit_box(const Vector2 &p_pos) const {
	const uint32_t layouts = layout_tree.full_layouts + layout_tree.incremental_layouts;
	const uint32_t stamp = style_engine.get_computed_stamp();
	const Vector2 scroll = layout_tree.boxes.is_empty() ? Vector2() : layout_tree.boxes[0].scroll_position();
	if (sleep_index >= 0 && slept_to < sleep_time) {
		_hit_changed(); // frames went by that nobody asked this view in: a parent may have moved what is drawn here
	}
	HitMemo &m = hit_memo;
	if (m.filled && m.pos == p_pos && m.content_version == dom.get_content_version() && m.layouts == layouts && m.stamp == stamp && m.scroll == scroll) {
		return m.box;
	}
	const BoxId b = layout_tree.hit_test(p_pos, style_engine.get_hit_stamp()); // (the memo asks again with every frame of an animation; the pruning does not)
	m.filled = true;
	m.pos = p_pos;
	m.box = b;
	m.content_version = dom.get_content_version();
	m.layouts = layouts;
	m.stamp = stamp;
	m.scroll = scroll;
	return b;
}

NodeId HtmlView::_node_at(const Vector2 &p_pos) const {
	if (layout_tree.boxes.size() < 2) {
		return INVALID_NODE;
	}
	BoxId b = _hit_box(p_pos);
	while (b != INVALID_BOX && b < layout_tree.boxes.size()) {
		const NodeId n = layout_tree.boxes[b].node;
		if (n != INVALID_NODE && dom.is_alive(n)) {
			return _element_of(n);
		}
		b = layout_tree.boxes[b].parent;
	}
	return INVALID_NODE;
}

NodeId HtmlView::_element_of(NodeId p_node) const {
	while (p_node != INVALID_NODE && dom.is_alive(p_node) && dom.get(p_node).type != NODE_ELEMENT) {
		p_node = dom.get(p_node).parent;
	}
	return (p_node != INVALID_NODE && dom.is_alive(p_node) && dom.get(p_node).type == NODE_ELEMENT) ? p_node : INVALID_NODE;
}

HtmlView::NodeRef HtmlView::_ref(NodeId p_node) const {
	NodeRef r;
	if (p_node != INVALID_NODE && dom.is_alive(p_node)) {
		r.id = p_node;
		r.generation = dom.get(p_node).generation;
	}
	return r;
}

Rect2 HtmlView::get_node_rect(NodeId p_node, bool p_apply_scroll) {
	update_now();
	_force_geometry(p_node); // inside content-visibility skipped contents: laid out for this question, as Chrome does
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_node);
	if (!it) {
		return Rect2();
	}
	Rect2 r = layout_tree.boxes[it->value].border_rect;
	if (p_apply_scroll) {
		r.position -= _scroll_of_ancestors(it->value);
	}
	return r;
}

// The border box with the transforms of the element and of everything above it applied (getBoundingClientRect()): the box of the
// four corners where they end up. Layout-only changes do not move it; transforms and offset-path do.
Rect2 HtmlView::get_node_transformed_rect(NodeId p_node) {
	update_now();
	if (anim_dirty) {
		anim_dirty = false;
		style_engine.animate(dom, style_result, anim_time);
		update_now();
	}
	_force_geometry(p_node);
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_node);
	if (!it) {
		return Rect2();
	}
	// _visual_rect_of() takes the four corners up through every ancestor's matrix, projecting to the screen at each (which is the flattening
	// Chrome does at an element that is not preserve-3d), through the planes' own matrices inside a 3D rendering context, and moves them by the
	// scroll of the containers on the way.
	return _visual_rect_of(p_node, true);
}

bool HtmlView::has_point(const Point2 &p_point) const {
	if (layout_tree.layer_active && !Rect2(Vector2(), get_size()).has_point(p_point)) {
		// Past the view's edge only a popup in the viewport layer takes the mouse (the viewport sends the event here, in the view's own coordinates).
		return _hit_box(p_point) != INVALID_BOX;
	}
	if (!mouse_passthrough_empty || layout_tree.boxes.size() < 2) {
		return Control::has_point(p_point);
	}
	if (!Rect2(Vector2(), get_size()).has_point(p_point)) {
		return false;
	}
	// A HUD: only real content takes the mouse. The canvas, <html> and <body> with no background of their own let it through.
	const NodeId node = _node_at(p_point);
	if (node == INVALID_NODE) {
		return false;
	}
	if (node == dom.get_document_element() || node == dom.get_body()) {
		const ComputedStyle *st = style_result.get(dom, node);
		return st && (st->background_color.a > 0.0f || !st->background_layers.is_empty()) && st->pointer_events;
	}
	const ComputedStyle *st = style_result.get(dom, node);
	return !st || st->pointer_events;
}

Array HtmlView::get_matched_declarations(const Ref<HtmlElement> &p_element) {
	Array result;
	ERR_FAIL_COND_V_MSG(p_element.is_null() || !p_element->is_valid(), result, HTML_ELEMENT_NOT_VALID("get_matched_declarations"));
	update_now();
	// The engine lists one entry per longhand a declaration expands to (`gap: 8px` is row-gap and column-gap): one row per
	// declaration as written, overridden only when every longhand of it is.
	HashMap<String, int> by_declaration;
	const CssStyleSheetData *text_sheet = nullptr; // the sheet whose text is in `sheet_text` (a built-in sheet's is made when asked for: CssStyleSheetData::get_source())
	String sheet_text;
	for (const MatchedDeclaration &m : style_engine.get_matched_declarations(dom, p_element->node)) {
		if (m.declaration_index >= 0) {
			const String key = vformat("%s:%d:%d:%d", itos((int64_t)(intptr_t)m.sheet), m.rule_index, m.declaration_index, (int)m.origin);
			HashMap<String, int>::Iterator it = by_declaration.find(key);
			if (it) {
				Dictionary first = result[it->value];
				first["overridden"] = bool(first["overridden"]) && m.overridden;
				continue;
			}
			by_declaration[key] = result.size();
		}
		Dictionary d;
		String kind = "ua";
		String selector, sheet_path, property, value;
		Dictionary location;
		int style_index = -1;
		bool important = false;
		if (m.origin == ORIGIN_PRESENTATIONAL) {
			kind = "ua"; // Made from an attribute: not editable in a stylesheet.
		} else if (m.origin == ORIGIN_INLINE || !m.sheet) {
			kind = "inline";
		} else if (m.origin == ORIGIN_USER_AGENT) {
			kind = "ua";
		} else {
			sheet_path = m.sheet->source_path;
			kind = sheet_path.is_empty() ? "style" : "link";
			if (kind == "style") {
				style_index = _style_element_index(m.sheet);
			}
		}
		if (!m.sheet && m.origin == ORIGIN_INLINE && m.declaration_index >= 0) {
			// The style attribute: the engine keeps no sheet for it, so read the declaration from the attribute's text.
			const String *style_text = dom.get_attribute(p_element->node, SNAME("style"));
			if (style_text) {
				Vector<CssDeclaration> decls;
				css_parse_declaration_list(*style_text, decls);
				if (m.declaration_index < decls.size()) {
					const CssDeclaration &decl = decls[m.declaration_index];
					property = String(decl.name);
					important = decl.important;
					if (decl.value_span.is_valid()) {
						value = style_text->substr(decl.value_span.begin, decl.value_span.end - decl.value_span.begin).strip_edges();
					}
					selector = "element.style";
					location = _locate_inline(p_element->node, decl.span.begin);
				}
			}
		}
		if (m.sheet && m.rule_index >= 0 && m.rule_index < m.sheet->rules.size()) {
			const CssRule &rule = m.sheet->rules[m.rule_index];
			if (text_sheet != m.sheet) {
				text_sheet = m.sheet;
				sheet_text = m.sheet->get_source();
			}
			if (rule.prelude_span.is_valid()) {
				selector = sheet_text.substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin).strip_edges();
			}
			if (m.declaration_index >= 0 && m.declaration_index < rule.declarations.size()) {
				const CssDeclaration &decl = rule.declarations[m.declaration_index];
				property = String(decl.name);
				important = decl.important;
				location = _locate(m.sheet, decl.span.is_valid() ? decl.span.begin : rule.span.begin);
				if (decl.value_span.is_valid()) {
					value = sheet_text.substr(decl.value_span.begin, decl.value_span.end - decl.value_span.begin).strip_edges();
				}
			}
		}
		d["kind"] = kind;
		d["selector"] = selector;
		d["sheet_path"] = sheet_path;
		d["style_index"] = style_index;
		d["rule_index"] = m.rule_index;
		d["property"] = property;
		d["value"] = value;
		d["important"] = important;
		d["overridden"] = m.overridden;
		d["specificity"] = (int64_t)m.specificity;
		int sheet_index = -1;
		for (int i = 0; i < sheet_entries.size() && m.sheet; i++) {
			if (sheet_entries[i].sheet == m.sheet) {
				sheet_index = i;
				break;
			}
		}
		d["sheet_index"] = sheet_index;
		d["declaration_index"] = m.declaration_index;
		d["file"] = location.get("file", String());
		d["line"] = location.get("line", 0);
		d["column"] = location.get("column", 0);
		result.push_back(d);
	}
	// Declarations the cascade drops (an unknown property, a value that does not parse for it): listed after the working ones with
	// `invalid` true and `invalid_reason`, so the pane can show them struck out with a warning as Chrome does. A rule whose every
	// declaration is invalid has an entry for each of them and none of its own (below).
	HashSet<String> rules_with_invalid;
	for (const MatchedRule &r : style_engine.get_matched_rules(dom, p_element->node)) {
		if (!r.sheet || r.origin != ORIGIN_AUTHOR || r.rule_index < 0 || r.rule_index >= r.sheet->rules.size()) {
			continue;
		}
		const CssRule &rule = r.sheet->rules[r.rule_index];
		const String sheet_path = r.sheet->source_path;
		String selector;
		if (rule.prelude_span.is_valid()) {
			selector = r.sheet->source.substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin).strip_edges();
		}
		int sheet_index = -1;
		for (int i = 0; i < sheet_entries.size(); i++) {
			if (sheet_entries[i].sheet == r.sheet) {
				sheet_index = i;
				break;
			}
		}
		for (int i = 0; i < rule.declarations.size(); i++) {
			const CssDeclaration &decl = rule.declarations[i];
			const String reason = css_declaration_invalid_reason(decl.name, decl.value);
			if (reason.is_empty()) {
				continue;
			}
			rules_with_invalid.insert(vformat("%s:%d", itos((int64_t)(intptr_t)r.sheet), r.rule_index));
			const Dictionary location = _locate(r.sheet, decl.span.is_valid() ? decl.span.begin : rule.span.begin);
			Dictionary d;
			d["kind"] = sheet_path.is_empty() ? "style" : "link";
			d["selector"] = selector;
			d["sheet_path"] = sheet_path;
			d["style_index"] = sheet_path.is_empty() ? _style_element_index(r.sheet) : -1;
			d["rule_index"] = r.rule_index;
			d["property"] = String(decl.name);
			d["value"] = decl.value_span.is_valid() ? r.sheet->source.substr(decl.value_span.begin, decl.value_span.end - decl.value_span.begin).strip_edges() : String();
			d["important"] = decl.important;
			d["overridden"] = false;
			d["invalid"] = true;
			d["invalid_reason"] = reason;
			d["specificity"] = (int64_t)r.specificity;
			d["sheet_index"] = sheet_index;
			d["declaration_index"] = i;
			d["file"] = location.get("file", String());
			d["line"] = location.get("line", 0);
			d["column"] = location.get("column", 0);
			result.push_back(d);
		}
	}
	if (const String *style_text = dom.get_attribute(p_element->node, SNAME("style"))) {
		Vector<CssDeclaration> decls;
		css_parse_declaration_list(*style_text, decls);
		for (int i = 0; i < decls.size(); i++) {
			const String reason = css_declaration_invalid_reason(decls[i].name, decls[i].value);
			if (reason.is_empty()) {
				continue;
			}
			const Dictionary location = _locate_inline(p_element->node, decls[i].span.begin);
			Dictionary d;
			d["kind"] = "inline";
			d["selector"] = "element.style";
			d["sheet_path"] = String();
			d["style_index"] = -1;
			d["rule_index"] = -1;
			d["property"] = String(decls[i].name);
			d["value"] = decls[i].value_span.is_valid() ? style_text->substr(decls[i].value_span.begin, decls[i].value_span.end - decls[i].value_span.begin).strip_edges() : String();
			d["important"] = decls[i].important;
			d["overridden"] = false;
			d["invalid"] = true;
			d["invalid_reason"] = reason;
			d["specificity"] = (int64_t)0;
			d["sheet_index"] = -1;
			d["declaration_index"] = i;
			d["file"] = location.get("file", String());
			d["line"] = location.get("line", 0);
			d["column"] = location.get("column", 0);
			result.push_back(d);
		}
	}
	// A rule with no declaration (every one removed, or commented out) matches the element all the same: one entry for it,
	// `rule_only` true and no property, so the pane keeps the rule to add to or switch back on.
	for (const MatchedRule &r : style_engine.get_matched_rules(dom, p_element->node)) {
		if (r.declaration_count > 0 || !r.sheet || r.origin != ORIGIN_AUTHOR || r.rule_index < 0 || r.rule_index >= r.sheet->rules.size()) {
			continue;
		}
		if (rules_with_invalid.has(vformat("%s:%d", itos((int64_t)(intptr_t)r.sheet), r.rule_index))) {
			continue; // its invalid declarations keep the rule in the list
		}
		const CssRule &rule = r.sheet->rules[r.rule_index];
		Dictionary d;
		const String sheet_path = r.sheet->source_path;
		const bool is_style = sheet_path.is_empty();
		String selector;
		if (rule.prelude_span.is_valid()) {
			selector = r.sheet->source.substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin).strip_edges();
		}
		const Dictionary location = _locate(r.sheet, rule.prelude_span.is_valid() ? rule.prelude_span.begin : rule.span.begin);
		int sheet_index = -1;
		for (int i = 0; i < sheet_entries.size(); i++) {
			if (sheet_entries[i].sheet == r.sheet) {
				sheet_index = i;
				break;
			}
		}
		d["kind"] = is_style ? "style" : "link";
		d["selector"] = selector;
		d["sheet_path"] = sheet_path;
		d["style_index"] = is_style ? _style_element_index(r.sheet) : -1;
		d["rule_index"] = r.rule_index;
		d["property"] = String();
		d["value"] = String();
		d["important"] = false;
		d["overridden"] = false;
		d["specificity"] = (int64_t)r.specificity;
		d["sheet_index"] = sheet_index;
		d["declaration_index"] = -1;
		d["rule_only"] = true;
		d["file"] = location.get("file", String());
		d["line"] = location.get("line", 0);
		d["column"] = location.get("column", 0);
		result.push_back(d);
	}
	// The style attribute, when it holds no declaration: an empty list, or only what is commented out.
	bool has_inline = false;
	for (const Variant &v : result) {
		has_inline = has_inline || String(Dictionary(v).get("kind", String())) == "inline";
	}
	if (!has_inline && _has_style_text(p_element->node)) {
		result.push_back(_inline_rule_entry(p_element->node));
	}
	return result;
}

// Whether the element has a style attribute with something in it (a comment included).
bool HtmlView::_has_style_text(NodeId p_node) const {
	const String *style_text = dom.get_attribute(p_node, SNAME("style"));
	return style_text && !style_text->strip_edges().is_empty();
}

// The entry for an element's style attribute as a rule with no declaration (get_matched_declarations()'s rule_only entries).
Dictionary HtmlView::_inline_rule_entry(NodeId p_node) const {
	Dictionary d;
	d["kind"] = "inline";
	d["selector"] = "element.style";
	d["sheet_path"] = String();
	d["style_index"] = -1;
	d["rule_index"] = -1;
	d["property"] = String();
	d["value"] = String();
	d["important"] = false;
	d["overridden"] = false;
	d["specificity"] = (int64_t)0;
	d["sheet_index"] = -1;
	d["declaration_index"] = -1;
	d["rule_only"] = true;
	const Dictionary location = _locate_inline(p_node, 0);
	d["file"] = location.get("file", String());
	d["line"] = location.get("line", 0);
	d["column"] = location.get("column", 0);
	return d;
}

// The place of a <style> element's sheet among the document's <style> elements (get_matched_declarations() numbers them so).
int HtmlView::_style_element_index(const CssStyleSheetData *p_sheet) const {
	int n = 0;
	for (const Ref<CssStyleSheet> &sh : document_sheets) {
		if (&sh->get_data() == p_sheet) {
			return n;
		}
		if (sh->get_path().is_empty()) {
			n++;
		}
	}
	return -1;
}

// @font-face rules in effect: load each face's file (relative to the sheet that declared it) and hand it to the resolver
// layout and paint both use.
// The @font-face rules of the page as one number: each rule's descriptors, as written, and the file it is relative to.
uint64_t HtmlView::_font_faces_signature() {
	uint64_t signature = 1469598103934665603ull;
	const auto mix = [&](const String &p_text) {
		signature = (signature ^ uint64_t(p_text.hash())) * 1099511628211ull;
	};
	for (const CssRule *rule : style_engine.get_font_face_rules()) {
		String base = _document_path();
		for (const StyleSheetEntry &e : sheet_entries) {
			if (e.sheet && !e.sheet->rules.is_empty() && rule >= &e.sheet->rules[0] && rule < &e.sheet->rules[0] + e.sheet->rules.size() && !e.sheet->source_path.is_empty()) {
				base = e.sheet->source_path;
			}
		}
		mix(base);
		for (const CssDeclaration &decl : rule->declarations) {
			mix(String(decl.name));
			mix(css_serialize_tokens(decl.value));
		}
		mix(String("}"));
	}
	return signature == 0 ? 1 : signature; // (0 is "never")
}

void HtmlView::_register_font_faces() {
	FontResolver::clear_font_faces();
	font_display.begin();
	struct NoteFaceList { // (the faces are all registered, or on their way, when this function ends: whichever way it does)
		HtmlView &view;
		~NoteFaceList() { view._note_face_list(FontResolver::get_face_list()); }
	} note_face_list{ *this };
	for (const CssRule *rule : style_engine.get_font_face_rules()) {
		String family, url;
		FontDisplay::Display display = FontDisplay::AUTO;
		int weight = 400;
		FontStyle fstyle = FONT_STYLE_NORMAL;
		Vector<Vector2i> ranges;
		bool bad_range = false;
		const CssStyleSheetData *owner = nullptr; // the sheet that holds the rule
		for (const StyleSheetEntry &e : sheet_entries) {
			if (e.sheet && !e.sheet->rules.is_empty() && rule >= &e.sheet->rules[0] && rule < &e.sheet->rules[0] + e.sheet->rules.size()) {
				owner = e.sheet;
				break;
			}
		}
		for (const CssDeclaration &decl : rule->declarations) {
			if (decl.name == SNAME("unicode-range")) {
				// The tokenizer reads `U+0-7F` as an ident, a number and a dimension and loses the text on the way: take it from the
				// source.
				String text = owner && decl.value_span.is_valid() ? owner->source.substr(decl.value_span.begin, decl.value_span.end - decl.value_span.begin) : css_serialize_tokens(decl.value);
				text = text.replace(" ", "");
				ranges.clear();
				bad_range = !FontResolver::parse_unicode_range(text, ranges);
			} else if (decl.name == SNAME("font-display")) {
				display = FontDisplay::parse(decl.value); // the periods run when the font takes time to arrive (view/html_font_display.h)
			} else if (decl.name == SNAME("font-family")) {
				for (const CssToken &t : decl.value) {
					if (t.type == CSS_TOKEN_STRING || t.type == CSS_TOKEN_IDENT) {
						family = t.value;
						break;
					}
				}
			} else if (decl.name == SNAME("src")) {
				for (int i = 0; i < decl.value.size() && url.is_empty(); i++) {
					const CssToken &t = decl.value[i];
					if (t.type == CSS_TOKEN_URL) {
						url = t.value;
					} else if (t.type == CSS_TOKEN_FUNCTION && t.value.to_lower() == "url") {
						for (int j = i + 1; j < decl.value.size() && decl.value[j].type != CSS_TOKEN_CLOSE_PAREN; j++) {
							if (decl.value[j].type == CSS_TOKEN_STRING) {
								url = decl.value[j].value;
								break;
							}
						}
					}
				}
			} else if (decl.name == SNAME("font-weight")) {
				for (const CssToken &t : decl.value) {
					if (t.type == CSS_TOKEN_NUMBER) {
						weight = (int)t.number;
					} else if (t.type == CSS_TOKEN_IDENT && t.value == "bold") {
						weight = 700;
					}
				}
			} else if (decl.name == SNAME("font-style")) {
				for (const CssToken &t : decl.value) {
					if (t.type == CSS_TOKEN_IDENT && (t.value == "italic" || t.value == "oblique")) {
						fstyle = t.value == "italic" ? FONT_STYLE_ITALIC : FONT_STYLE_OBLIQUE;
					}
				}
			}
		}
		if (family.is_empty() || url.is_empty() || url.begins_with("data:") || HtmlUI::is_web_address(url) || bad_range) {
			continue;
		}
		// Relative to the stylesheet that holds the rule (or the document for a <style> block).
		String base = _document_path();
		for (const StyleSheetEntry &e : sheet_entries) {
			if (e.sheet && !e.sheet->rules.is_empty() && rule >= &e.sheet->rules[0] && rule < &e.sheet->rules[0] + e.sheet->rules.size() && !e.sheet->source_path.is_empty()) {
				base = e.sheet->source_path;
			}
		}
		String path = url;
		if (!path.contains("://") && !path.begins_with("/") && !base.is_empty()) {
			path = base.get_base_dir().path_join(path).simplify_path();
		}
		const Dictionary place = owner ? _locate(owner, rule->span.begin) : Dictionary();
		const String sheet_file = place.get("file", String());
		const int sheet_line = place.get("line", 0);
		if (!gate.allows_path(path)) {
			report_problem(HtmlConsole::LEVEL_WARNING, sheet_file, sheet_line, int(place.get("column", 0)), INVALID_NODE, vformat("@font-face '%s'", family), vformat("'%s' is outside the folders this page may read (html_ui/security/allowed_roots).", path), "Move the file into an allowed folder, or add its folder to that setting.");
			continue;
		}
		// The file loads off the main thread (view/html_font_display.h): through the resource loader when it knows the file (an exported
		// project holds the imported .fontdata, not the source .woff2/.ttf), else by reading it on a worker.
		if (!gate.allows_file_kind(ResourceGate::FILE_FONT, path)) {
			continue; // a sandboxed page loads font files only
		}
		font_display.add(family, weight, fstyle, path, ranges, display, sheet_file, sheet_line, gate.is_sandboxed());
	}
}

// Takes the pictures that have been decoded (the ones any view is waiting for are made into textures here, within a time budget a
// frame), and marks what this view lays out and paints from them. p_wait: this view's own pending pictures are waited for first.
void HtmlView::_images_poll(bool p_wait, uint64_t p_now_usec) {
	HtmlUI::html_ui_images_refresh(p_now_usec); // (throttled: a file that changed on disk is forgotten here, and every view hears of it below)
	if (p_wait) {
		for (const String &key : image_waits) {
			HtmlUI::ImageDecode::wait_for(key);
		}
	} else {
		HtmlUI::ImageDecode::tick();
	}
	const uint64_t changed = HtmlUI::ImageDecode::invalidation_serial();
	if (changed != image_changed_seen) {
		// Pictures dropped from the cache (a file that changed, reload_image()): whatever uses one is laid out and painted again, and
		// loads it afresh. A view that was not polled for long (hidden) may have missed more than the log holds: every picture then.
		Vector<String> dropped;
		const bool reaches = HtmlUI::ImageDecode::invalidations_since(image_changed_seen, dropped);
		image_changed_seen = changed;
		_images_arrived(dropped, !reaches);
	}
	const uint64_t serial = HtmlUI::ImageDecode::serial();
	if (serial == image_serial_seen) {
		return;
	}
	Vector<String> arrived;
	const bool complete = HtmlUI::ImageDecode::arrivals_since(image_serial_seen, arrived);
	image_serial_seen = serial;
	if (image_waits.is_empty()) {
		return;
	}
	if (!complete) {
		arrived.clear();
		for (const String &key : image_waits) {
			arrived.push_back(key); // the log no longer reaches back: every picture this view waits for may have arrived
		}
	}
	Vector<String> mine;
	for (const String &key : arrived) {
		if (image_waits.has(key)) {
			mine.push_back(key);
			image_waits.erase(key);
		}
	}
	if (!mine.is_empty()) {
		_images_arrived(mine);
	}
}

// Drops a picture from the image cache, so the next layout loads it again from its file: for a file the game rewrote in the same second and
// at the same length, which the cache's own look at the file cannot tell from the one it read. A relative url is taken against the page.
void HtmlView::reload_image(const String &p_url) {
	const String key = HtmlUI::ImageDecode::key_for(p_url, base_path);
	if (!key.is_empty()) {
		HtmlUI::html_ui_forget_image(key);
	}
}

void HtmlView::set_font_load_delay(double p_seconds) {
	font_display.set_load_delay(MAX(0.0, p_seconds));
	fonts_dirty = true;
	queue_update();
}

void HtmlView::_apply_autofocus() {
	autofocus_pending = false;
	static const StringName autofocus("autofocus");
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && dom.has_attribute(n, autofocus) && _is_focusable(n)) {
			_set_focus(n, keyboard_modality);
			if (is_inside_tree() && focus_on_click && !has_focus() && get_focus_mode() != FOCUS_NONE) {
				grab_focus();
			}
			return;
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Data binding (view/html_binding.cpp)

void HtmlView::set_model(const Variant &p_model) {
	bindings.set_model(*this, p_model);
}

void HtmlView::notify_changed(const String &p_path) {
	bindings.notify_changed(*this, p_path, INVALID_NODE, p_path.strip_edges().is_empty());
}

void HtmlView::notify_list_changed(const String &p_path) {
	bindings.notify_list_changed(*this, p_path, INVALID_NODE);
}

void HtmlView::bound_object_changed(uint64_t p_object) {
	bindings.object_changed(*this, ObjectID(p_object));
}

void HtmlView::bound_property_changed(const Variant &p_name, uint64_t p_object) {
	bindings.object_property_changed(*this, ObjectID(p_object), p_name);
}

void HtmlView::set_model_history(bool p_enabled) {
	bindings.get_history(true)->set_enabled(p_enabled, bindings.get_model());
}

bool HtmlView::is_model_history() const {
	return bindings.is_history_on();
}

void HtmlView::set_model_history_cap(int p_cap) {
	bindings.get_history(true)->set_cap(p_cap);
}

int HtmlView::get_model_history_cap() const {
	const ModelHistory *h = const_cast<ViewBindings &>(bindings).get_history();
	return h ? h->get_cap() : 500;
}

Array HtmlView::get_model_history(int64_t p_since) const {
	const ModelHistory *h = const_cast<ViewBindings &>(bindings).get_history();
	return h ? h->to_array(MAX(p_since, 0)) : Array();
}

Dictionary HtmlView::get_model_history_state() const {
	const ModelHistory *h = const_cast<ViewBindings &>(bindings).get_history();
	if (!h) {
		Dictionary d;
		d["enabled"] = false;
		d["count"] = 0;
		return d;
	}
	return h->get_state();
}

bool HtmlView::model_history_step_to(int64_t p_seq) {
	ModelHistory *h = bindings.get_history();
	if (!h || !h->step_to(MAX(p_seq, 0), bindings.get_model())) {
		return false;
	}
	bindings.notify_changed(*this, String(), INVALID_NODE, true); // the page shows what the model holds now (the writes made no entries)
	return true;
}

bool HtmlView::model_history_step(int p_delta) {
	ModelHistory *h = bindings.get_history();
	if (!h || !h->step(p_delta, bindings.get_model())) {
		return false;
	}
	bindings.notify_changed(*this, String(), INVALID_NODE, true);
	return true;
}

void HtmlView::clear_model_history() {
	if (ModelHistory *h = bindings.get_history()) {
		h->clear(bindings.get_model());
	}
}

Dictionary HtmlView::get_binding_stats() const {
	const ViewBindings::Stats &s = bindings.get_stats();
	Dictionary d;
	d["bindings"] = bindings.get_binding_count();
	d["evaluations"] = (int64_t)s.evaluations;
	d["key_evaluations"] = (int64_t)s.key_evaluations;
	d["dom_writes"] = (int64_t)s.dom_writes;
	d["rows_created"] = (int64_t)s.rows_created;
	d["rows_removed"] = (int64_t)s.rows_removed;
	d["rows_moved"] = (int64_t)s.rows_moved;
	d["rows_recycled"] = (int64_t)s.rows_recycled;
	d["write_backs"] = (int64_t)s.write_backs;
	d["errors"] = (int64_t)s.errors;
	d["flushes"] = (int64_t)s.flushes;
	const auto lc = bindings.get_list_counts();
	d["dep_tests"] = (int64_t)lc.dep_tests;
	d["candidates"] = (int64_t)lc.candidates;
	d["parses"] = (int64_t)lc.parses;
	d["reconcile_hashes"] = (int64_t)lc.reconcile_hashes;
	return d;
}

void HtmlView::detach_element(NodeId p_node) {
	drop_interaction(p_node);
	static const StringName style_tag("style"), link_tag("link");
	for (NodeId n = p_node; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_node)) {
		// An open dialog or popover closes as one that is destroyed does: its close sounds, with no event, and it leaves the top
		// layer and the view's lists here, so the next update does not find (and sound) it again.
		_sound_close_if_open(n);
		for (int i = popovers.size() - 1; i >= 0; i--) {
			if (_alive(popovers[i].node) && popovers[i].node.id == n) {
				dom.set_state(n, STATE_POPOVER_OPEN, false);
				dom.set_implicit_anchor(n, INVALID_NODE);
				popovers.remove_at(i);
			}
		}
		for (int i = modals.size() - 1; i >= 0; i--) {
			if (_alive(modals[i].dialog) && modals[i].dialog.id == n) {
				dom.set_state(n, STATE_MODAL, false);
				modals.remove_at(i);
			}
		}
		if (dom.is_in_top_layer(n)) {
			dom.top_layer_remove(n);
		}
		dialog_previous_focus.erase(n);
		prompt_states.erase(n);
		scroll_positions.erase(n);
		scroller.node_removed(n);
		if (rare.is_made()) {
			rare->group_memory.erase(n);
		}
		if (hold.active && _alive(hold.node) && hold.node.id == n) {
			_hold_cancel(false);
		}
		if (rare.is_made()) {
			rare->drag_drop.node_removed(*this, n);
		}
		pointers.node_removed(*this, n);
		ElementMotions::element_removed(this, n); // follow()
		if (dom.get(n).tag == style_tag || dom.get(n).tag == link_tag) {
			sheets_dirty.note_removed();
		}
	}
	components.subtree_detached(*this, p_node); // `_removed` now; a new script instance and `_ready` when it is put back
	if (!dom.is_alive(p_node)) {
		return;
	}
	dom.remove_child(p_node);
	detached[p_node] = dom.get(p_node).generation;
	queue_update();
}

void HtmlView::element_handle_released(NodeId p_node) {
	if (detached_sweep_queued || !dom.is_alive(p_node)) {
		return;
	}
	NodeId root = p_node;
	while (dom.get(root).parent != INVALID_NODE) {
		root = dom.get(root).parent;
	}
	if (detached.has(root)) {
		detached_sweep_queued = true;
		callable_mp(this, &HtmlView::free_detached_elements).call_deferred(); // not from inside a destructor
	}
}

void HtmlView::free_detached_elements() {
	detached_sweep_queued = false;
	LocalVector<NodeId> roots;
	for (const KeyValue<NodeId, uint32_t> &kv : detached) {
		roots.push_back(kv.key);
	}
	for (const NodeId root : roots) {
		HashMap<NodeId, uint32_t>::Iterator it = detached.find(root);
		if (!it) {
			continue;
		}
		if (!dom.is_alive(root, it->value) || dom.get(root).parent != INVALID_NODE) {
			detached.remove(it);
			continue;
		}
		bool held = false;
		for (NodeId n = root; n != INVALID_NODE && !held; n = dom.next_in_tree_order(n, root)) {
			held = handles.has(n);
		}
		if (!held) {
			detached.erase(root);
			notify_subtree_removed(root);
			if (dom.is_alive(root) && dom.get(root).parent == INVALID_NODE) {
				dom.destroy_subtree(root);
			}
		}
	}
}

void HtmlView::drop_interaction(NodeId p_root) {
	if (p_root == INVALID_NODE || !dom.is_alive(p_root)) {
		return;
	}
	for (NodeId n = p_root; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_root)) {
		if (!player_focus.is_empty()) {
			_players_node_removed(n);
		}
		if (_alive(focused) && focused.id == n) {
			_set_focus(INVALID_NODE, false);
		}
		if (_alive(hovered) && hovered.id == n) {
			hovered = NodeRef();
		}
		if (_alive(active_chain) && active_chain.id == n) {
			active_chain = NodeRef();
		}
		if (_alive(remembered_focus) && remembered_focus.id == n) {
			remembered_focus = NodeRef();
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Binding

void HtmlView::_set_text(const String &p_text, bool p_emit_signal) {
	forms.keyboard_text(*this, p_text, p_emit_signal);
}

void HtmlView::_ime_test_set(const String &p_text, int p_clause_start, int p_clause_length) {
	Rare &r = rare.make();
	r.ime_test_override = true;
	r.ime_test_text = p_text;
	r.ime_test_selection = Vector2i(p_clause_start, p_clause_length);
	notification(MainLoop::NOTIFICATION_OS_IME_UPDATE);
	update_now();
}

void HtmlView::_ime_test_end() {
	Rare &r = rare.make();
	r.ime_test_override = true; // the display server's answer stays played: nothing is being composed
	r.ime_test_text = String();
	r.ime_test_selection = Vector2i();
	notification(MainLoop::NOTIFICATION_OS_IME_UPDATE);
	update_now();
}

void HtmlView::_vk_test_set(int p_height) {
	vk_height_override = p_height;
	update_now();
	forms.tick(*this, 0.0);
	update_now();
}

void HtmlView::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_set_text", "text", "emit_signal"), &HtmlView::_set_text, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("_ime_test_set", "text", "clause_start", "clause_length"), &HtmlView::_ime_test_set, DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("_ime_test_end"), &HtmlView::_ime_test_end);
	ClassDB::bind_method(D_METHOD("_vk_test_set", "height"), &HtmlView::_vk_test_set);
	ClassDB::bind_method(D_METHOD("set_raster_scale", "scale"), &HtmlView::set_raster_scale);
	ClassDB::bind_method(D_METHOD("get_raster_scale"), &HtmlView::get_raster_scale);
	ClassDB::bind_method(D_METHOD("set_env_variable", "name", "value"), &HtmlView::set_env_variable);
	ClassDB::bind_method(D_METHOD("get_env_variable", "name"), &HtmlView::get_env_variable);
	ClassDB::bind_method(D_METHOD("set_document", "document"), &HtmlView::set_document);
	ClassDB::bind_method(D_METHOD("get_document"), &HtmlView::get_document);
	ClassDB::bind_method(D_METHOD("set_stylesheets", "stylesheets"), &HtmlView::set_stylesheets);
	ClassDB::bind_method(D_METHOD("get_stylesheets"), &HtmlView::get_stylesheets);
	ClassDB::bind_method(D_METHOD("set_user_agent_stylesheet", "enabled"), &HtmlView::set_user_agent_stylesheet);
	ClassDB::bind_method(D_METHOD("is_user_agent_stylesheet"), &HtmlView::get_user_agent_stylesheet);
	ClassDB::bind_method(D_METHOD("set_script_handlers_enabled", "enabled"), &HtmlView::set_script_handlers_enabled);
	ClassDB::bind_method(D_METHOD("is_script_handlers_enabled"), &HtmlView::get_script_handlers_enabled);
	ClassDB::bind_method(D_METHOD("set_focus_on_click", "enabled"), &HtmlView::set_focus_on_click);
	ClassDB::bind_method(D_METHOD("is_focus_on_click"), &HtmlView::get_focus_on_click);
	ClassDB::bind_method(D_METHOD("set_focus_visible_keys", "keys"), &HtmlView::set_focus_visible_keys);
	ClassDB::bind_method(D_METHOD("get_focus_visible_keys"), &HtmlView::get_focus_visible_keys);
	ClassDB::bind_method(D_METHOD("set_mouse_passthrough_empty", "enabled"), &HtmlView::set_mouse_passthrough_empty);
	ClassDB::bind_method(D_METHOD("is_mouse_passthrough_empty"), &HtmlView::get_mouse_passthrough_empty);
	ClassDB::bind_method(D_METHOD("set_fit_content", "enabled"), &HtmlView::set_content_minimum_size);
	ClassDB::bind_method(D_METHOD("is_fit_content"), &HtmlView::get_content_minimum_size);
	ClassDB::bind_method(D_METHOD("set_text_rendering", "mode"), &HtmlView::set_text_rendering);
	ClassDB::bind_method(D_METHOD("get_text_rendering"), &HtmlView::get_text_rendering);
	ClassDB::bind_method(D_METHOD("set_msdf_min_size", "size"), &HtmlView::set_msdf_min_size);
	ClassDB::bind_method(D_METHOD("get_msdf_min_size"), &HtmlView::get_msdf_min_size);
	ClassDB::bind_method(D_METHOD("set_picture_in_picture_enabled", "enabled"), &HtmlView::set_picture_in_picture_enabled);
	ClassDB::bind_method(D_METHOD("is_picture_in_picture_enabled"), &HtmlView::is_picture_in_picture_enabled);
	ClassDB::bind_method(D_METHOD("reload_image", "url"), &HtmlView::reload_image);
	ClassDB::bind_method(D_METHOD("set_async_image_decode", "enabled"), &HtmlView::set_async_image_decode);
	ClassDB::bind_method(D_METHOD("is_async_image_decode"), &HtmlView::get_async_image_decode);
	ClassDB::bind_method(D_METHOD("set_font_load_delay", "msec"), &HtmlView::set_font_load_delay_msec);
	ClassDB::bind_method(D_METHOD("get_font_load_delay"), &HtmlView::get_font_load_delay_msec);
	ClassDB::bind_method(D_METHOD("get_sheet_list"), &HtmlView::_get_sheet_list_typed);
	ClassDB::bind_method(D_METHOD("edit_sheet_source", "sheet_index", "text"), &HtmlView::edit_sheet_source);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "document", PROPERTY_HINT_RESOURCE_TYPE, "HtmlDocument"), "set_document", "get_document");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "stylesheets", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("CssStyleSheet")), "set_stylesheets", "get_stylesheets");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "user_agent_stylesheet"), "set_user_agent_stylesheet", "is_user_agent_stylesheet");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "focus_on_click"), "set_focus_on_click", "is_focus_on_click");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "focus_visible_keys", PROPERTY_HINT_ENUM, "Any,Navigation"), "set_focus_visible_keys", "get_focus_visible_keys");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "script_handlers_enabled"), "set_script_handlers_enabled", "is_script_handlers_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mouse_passthrough_empty"), "set_mouse_passthrough_empty", "is_mouse_passthrough_empty");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "fit_content"), "set_fit_content", "is_fit_content");
	ClassDB::bind_method(D_METHOD("set_auto_lang", "enabled"), &HtmlView::set_auto_lang);
	ClassDB::bind_method(D_METHOD("is_auto_lang"), &HtmlView::get_auto_lang);
	ClassDB::bind_method(D_METHOD("set_auto_direction", "enabled"), &HtmlView::set_auto_direction);
	ClassDB::bind_method(D_METHOD("is_auto_direction"), &HtmlView::get_auto_direction);
	ClassDB::bind_method(D_METHOD("retranslate"), &HtmlView::retranslate);
	ClassDB::bind_method(D_METHOD("set_title_tooltips", "enabled"), &HtmlView::set_title_tooltips);
	ClassDB::bind_method(D_METHOD("is_title_tooltips"), &HtmlView::get_title_tooltips);
	ClassDB::bind_method(D_METHOD("set_tooltip_delay", "msec"), &HtmlView::set_tooltip_delay_msec);
	ClassDB::bind_method(D_METHOD("get_tooltip_delay"), &HtmlView::get_tooltip_delay_msec);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "title_tooltips"), "set_title_tooltips", "is_title_tooltips");
	ClassDB::bind_method(D_METHOD("set_popups_leave_view", "enabled"), &HtmlView::set_popups_leave_view);
	ClassDB::bind_method(D_METHOD("is_popups_leave_view"), &HtmlView::get_popups_leave_view);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "popups_leave_view"), "set_popups_leave_view", "is_popups_leave_view");
	ClassDB::bind_method(D_METHOD("set_mouse_text_selection", "enabled"), &HtmlView::set_mouse_text_selection);
	ClassDB::bind_method(D_METHOD("is_mouse_text_selection"), &HtmlView::get_mouse_text_selection);
	ClassDB::bind_method(D_METHOD("set_touch_text_selection", "enabled"), &HtmlView::set_touch_text_selection);
	ClassDB::bind_method(D_METHOD("is_touch_text_selection"), &HtmlView::get_touch_text_selection);
	ClassDB::bind_method(D_METHOD("get_selected_text"), &HtmlView::get_selected_text);
	ClassDB::bind_method(D_METHOD("clear_selection"), &HtmlView::clear_selection);
	ClassDB::bind_method(D_METHOD("select_all_text"), &HtmlView::select_all_text);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "touch_text_selection"), "set_touch_text_selection", "is_touch_text_selection");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mouse_text_selection"), "set_mouse_text_selection", "is_mouse_text_selection");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tooltip_delay", PROPERTY_HINT_RANGE, "0,5000,1,or_greater,suffix:ms"), "set_tooltip_delay", "get_tooltip_delay");
	ClassDB::bind_method(D_METHOD("set_report_text_overflow", "enabled"), &HtmlView::set_report_text_overflow);
	ClassDB::bind_method(D_METHOD("is_report_text_overflow"), &HtmlView::get_report_text_overflow);
	ClassDB::bind_method(D_METHOD("find_text_overflows"), &HtmlView::_find_text_overflows_typed);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "report_text_overflow"), "set_report_text_overflow", "is_report_text_overflow");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_lang"), "set_auto_lang", "is_auto_lang");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_direction"), "set_auto_direction", "is_auto_direction");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "text_rendering", PROPERTY_HINT_ENUM, "Auto,Bitmap,MSDF"), "set_text_rendering", "get_text_rendering");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "msdf_min_size", PROPERTY_HINT_RANGE, "1,512,0.5,suffix:px"), "set_msdf_min_size", "get_msdf_min_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "picture_in_picture_enabled"), "set_picture_in_picture_enabled", "is_picture_in_picture_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "async_image_decode"), "set_async_image_decode", "is_async_image_decode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "font_load_delay", PROPERTY_HINT_RANGE, "0,60000,1,or_greater,suffix:ms"), "set_font_load_delay", "get_font_load_delay");

	ClassDB::bind_method(D_METHOD("set_model", "model"), &HtmlView::set_model);
	ClassDB::bind_method(D_METHOD("get_model"), &HtmlView::get_model);
	ClassDB::bind_method(D_METHOD("set_bind_poll", "enabled"), &HtmlView::set_bind_poll);
	ClassDB::bind_method(D_METHOD("is_bind_poll"), &HtmlView::get_bind_poll);
	ClassDB::bind_method(D_METHOD("set_bind_preview", "enabled"), &HtmlView::set_bind_preview);
	ClassDB::bind_method(D_METHOD("is_bind_preview"), &HtmlView::get_bind_preview);
	ClassDB::bind_method(D_METHOD("notify_changed", "path"), &HtmlView::notify_changed, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("notify_list_changed", "path"), &HtmlView::notify_list_changed);
	ClassDB::bind_method(D_METHOD("get_binding_stats"), &HtmlView::get_binding_stats);
	ClassDB::bind_method(D_METHOD("set_model_history", "enabled"), &HtmlView::set_model_history);
	ClassDB::bind_method(D_METHOD("is_model_history"), &HtmlView::is_model_history);
	ClassDB::bind_method(D_METHOD("set_model_history_cap", "cap"), &HtmlView::set_model_history_cap);
	ClassDB::bind_method(D_METHOD("get_model_history_cap"), &HtmlView::get_model_history_cap);
	ClassDB::bind_method(D_METHOD("get_model_history", "since"), &HtmlView::_get_model_history_typed, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_model_history_state"), &HtmlView::get_model_history_state);
	ClassDB::bind_method(D_METHOD("model_history_step_to", "seq"), &HtmlView::model_history_step_to);
	ClassDB::bind_method(D_METHOD("model_history_step", "delta"), &HtmlView::model_history_step);
	ClassDB::bind_method(D_METHOD("clear_model_history"), &HtmlView::clear_model_history);
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "model", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_model", "get_model");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "bind_poll"), "set_bind_poll", "is_bind_poll");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "bind_preview"), "set_bind_preview", "is_bind_preview");

	ClassDB::bind_method(D_METHOD("load_html_string", "html", "base_path"), &HtmlView::load_html_string, DEFVAL(""));
	ClassDB::bind_static_method("HtmlView", D_METHOD("register_component", "tag", "html_path", "script_path"), &HtmlView::register_component, DEFVAL(""));
	ClassDB::bind_static_method("HtmlView", D_METHOD("register_component_source", "tag", "html", "script"), &HtmlView::register_component_source, DEFVAL(Ref<Script>()));
	ClassDB::bind_static_method("HtmlView", D_METHOD("unregister_component", "tag"), &HtmlView::unregister_component);
	ClassDB::bind_static_method("HtmlView", D_METHOD("rescan_components"), &HtmlView::rescan_components);
	ClassDB::bind_static_method("HtmlView", D_METHOD("get_registered_components"), &HtmlView::get_registered_components);
	ClassDB::bind_method(D_METHOD("add_stylesheet_string", "css"), &HtmlView::add_stylesheet_string);
	ClassDB::bind_method(D_METHOD("start_view_transition", "update", "types"), &HtmlView::start_view_transition, DEFVAL(PackedStringArray()));
	ClassDB::bind_method(D_METHOD("get_view_transition"), &HtmlView::get_view_transition);
	ClassDB::bind_method(D_METHOD("clear_stylesheet_strings"), &HtmlView::clear_stylesheet_strings);
	ClassDB::bind_method(D_METHOD("register_property", "name", "syntax", "inherits", "initial_value"), &HtmlView::_register_property_bound, DEFVAL(Variant()));

	ClassDB::bind_method(D_METHOD("get_document_element"), &HtmlView::get_document_element);
	ClassDB::bind_method(D_METHOD("get_body"), &HtmlView::get_body);
	ClassDB::bind_method(D_METHOD("get_element_by_id", "id"), &HtmlView::get_element_by_id);
	ClassDB::bind_method(D_METHOD("query_selector", "selectors"), &HtmlView::query_selector);
	ClassDB::bind_method(D_METHOD("query_selector_all", "selectors"), &HtmlView::query_selector_all);
	ClassDB::bind_method(D_METHOD("create_element", "tag"), &HtmlView::create_element);
	ClassDB::bind_method(D_METHOD("get_animations"), &HtmlView::get_animations);
	ClassDB::bind_method(D_METHOD("get_timeline_time"), &HtmlView::get_timeline_time);
	ClassDB::bind_method(D_METHOD("_dump_layout"), &HtmlView::dump_layout);
	ClassDB::bind_method(D_METHOD("update_now"), &HtmlView::update_now);
	ClassDB::bind_method(D_METHOD("get_update_stats"), &HtmlView::get_update_stats);
	ClassDB::bind_method(D_METHOD("get_css_warnings"), &HtmlView::_get_css_warnings_typed);
	ClassDB::bind_method(D_METHOD("set_forced_state", "element", "hover", "active", "focus"), &HtmlView::set_forced_state);
	ClassDB::bind_method(D_METHOD("get_forced_state"), &HtmlView::get_forced_state);
	ClassDB::bind_method(D_METHOD("set_debug_draw", "mode"), &HtmlView::set_debug_draw);
	ClassDB::bind_method(D_METHOD("get_debug_draw"), &HtmlView::get_debug_draw);
	ClassDB::bind_method(D_METHOD("highlight_element", "element", "layer"), &HtmlView::highlight_element, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("clear_highlight"), &HtmlView::clear_highlight);
	ClassDB::bind_method(D_METHOD("get_element_at_point", "point"), &HtmlView::get_element_at_point);
	ClassDB::bind_method(D_METHOD("get_paint_stats"), &HtmlView::get_paint_stats);
	ClassDB::bind_static_method("HtmlView", D_METHOD("_get_malloc_memory_usage"), &HtmlView::get_malloc_memory_usage);
	ClassDB::bind_method(D_METHOD("get_focused_element", "player"), &HtmlView::get_focused_element_of, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("is_dragging"), &HtmlView::is_dragging);
	ClassDB::bind_method(D_METHOD("cancel_drag"), &HtmlView::cancel_drag);
	ClassDB::bind_method(D_METHOD("pick_up", "element"), &HtmlView::pick_up);
	ClassDB::bind_method(D_METHOD("put_down"), &HtmlView::put_down);
	ClassDB::bind_method(D_METHOD("set_drag_ghost_opacity", "opacity"), &HtmlView::set_drag_ghost_opacity);
	ClassDB::bind_method(D_METHOD("get_drag_ghost_opacity"), &HtmlView::get_drag_ghost_opacity);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "drag_ghost_opacity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_drag_ghost_opacity", "get_drag_ghost_opacity");
	ClassDB::bind_method(D_METHOD("set_drag_glide", "msec"), &HtmlView::set_drag_glide_msec);
	ClassDB::bind_method(D_METHOD("get_drag_glide"), &HtmlView::get_drag_glide_msec);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "drag_glide", PROPERTY_HINT_RANGE, "0,1000,1,or_greater,suffix:ms"), "set_drag_glide", "get_drag_glide");
	ClassDB::bind_method(D_METHOD("set_drag_weight", "weight"), &HtmlView::set_drag_weight);
	ClassDB::bind_method(D_METHOD("get_drag_weight"), &HtmlView::get_drag_weight);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "drag_weight", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_drag_weight", "get_drag_weight");
	ClassDB::bind_method(D_METHOD("set_drag_pull", "pull"), &HtmlView::set_drag_pull);
	ClassDB::bind_method(D_METHOD("get_drag_pull"), &HtmlView::get_drag_pull);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "drag_pull", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_drag_pull", "get_drag_pull");
	ClassDB::bind_method(D_METHOD("set_scroll_offset", "offset"), &HtmlView::set_scroll_offset);
	ClassDB::bind_method(D_METHOD("get_scroll_offset"), &HtmlView::get_scroll_offset);
	ClassDB::bind_method(D_METHOD("set_scrollbar_style", "style"), &HtmlView::set_scrollbar_style);
	ClassDB::bind_method(D_METHOD("get_scrollbar_style"), &HtmlView::get_scrollbar_style);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "scrollbar_style", PROPERTY_HINT_ENUM, "Auto,Overlay,Classic"), "set_scrollbar_style", "get_scrollbar_style");
	ClassDB::bind_method(D_METHOD("scroll_to_fragment", "fragment"), &HtmlView::scroll_to_fragment);
	ClassDB::bind_method(D_METHOD("find_text", "text", "case_sensitive"), &HtmlView::find_text, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("find_next"), &HtmlView::find_next);
	ClassDB::bind_method(D_METHOD("find_previous"), &HtmlView::find_previous);
	ClassDB::bind_method(D_METHOD("clear_find"), &HtmlView::clear_find);
	ClassDB::bind_method(D_METHOD("get_find_match_count"), &HtmlView::get_find_match_count);
	ClassDB::bind_method(D_METHOD("get_find_current_index"), &HtmlView::get_find_current_index);
	ClassDB::bind_method(D_METHOD("get_find_match_rects", "index"), &HtmlView::_get_find_match_rects);
	ClassDB::bind_method(D_METHOD("scroll_to", "position", "behavior"), &HtmlView::scroll_to, DEFVAL(SCROLL_BEHAVIOR_AUTO));
	ClassDB::bind_method(D_METHOD("scroll_by", "delta", "behavior"), &HtmlView::scroll_by, DEFVAL(SCROLL_BEHAVIOR_AUTO));
	ClassDB::bind_method(D_METHOD("focus_next_element", "backward", "player"), &HtmlView::focus_next_for_player, DEFVAL(false), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("move_focus", "direction", "player"), &HtmlView::move_focus_for_player, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("set_player_device", "player", "device"), &HtmlView::set_player_device);
	ClassDB::bind_method(D_METHOD("get_player_device", "player"), &HtmlView::get_player_device);
	ClassDB::bind_method(D_METHOD("get_device_player", "device"), &HtmlView::get_device_player);
	ClassDB::bind_method(D_METHOD("get_players"), &HtmlView::get_players);
	ClassDB::bind_method(D_METHOD("clear_players"), &HtmlView::clear_players);
	ClassDB::bind_method(D_METHOD("set_player_focus", "player", "element"), &HtmlView::set_player_focus);

	_bind_accessibility_methods();
	_bind_sound_methods();
	_bind_text_fx_methods();
	_bind_pool_methods();
	_bind_hdr_methods();
	// Scopes, actions, prompts and gamepad comforts (view/html_view_scopes.cpp).
	ClassDB::bind_method(D_METHOD("set_inert", "inert"), &HtmlView::set_inert);
	ClassDB::bind_method(D_METHOD("is_inert"), &HtmlView::is_inert);
	ClassDB::bind_method(D_METHOD("set_haptics_enabled", "enabled"), &HtmlView::set_haptics_enabled);
	ClassDB::bind_method(D_METHOD("is_haptics_enabled"), &HtmlView::get_haptics_enabled);
	ClassDB::bind_method(D_METHOD("set_stick_scroll_enabled", "enabled"), &HtmlView::set_stick_scroll_enabled);
	ClassDB::bind_method(D_METHOD("is_stick_scroll_enabled"), &HtmlView::get_stick_scroll_enabled);
	ClassDB::bind_method(D_METHOD("set_stick_scroll_speed", "speed"), &HtmlView::set_stick_scroll_speed);
	ClassDB::bind_method(D_METHOD("get_stick_scroll_speed"), &HtmlView::get_stick_scroll_speed);
	ClassDB::bind_method(D_METHOD("set_virtual_cursor_enabled", "enabled"), &HtmlView::set_virtual_cursor_enabled);
	ClassDB::bind_method(D_METHOD("is_virtual_cursor_enabled"), &HtmlView::get_virtual_cursor_enabled);
	ClassDB::bind_method(D_METHOD("set_virtual_cursor_speed", "speed"), &HtmlView::set_virtual_cursor_speed);
	ClassDB::bind_method(D_METHOD("get_virtual_cursor_speed"), &HtmlView::get_virtual_cursor_speed);
	ClassDB::bind_method(D_METHOD("set_virtual_cursor_position", "position"), &HtmlView::set_virtual_cursor_position);
	ClassDB::bind_method(D_METHOD("get_virtual_cursor_position"), &HtmlView::get_virtual_cursor_position);
	ClassDB::bind_method(D_METHOD("route_action", "action", "pressed", "strength", "echo", "player"), &HtmlView::route_action, DEFVAL(true), DEFVAL(1.0f), DEFVAL(false), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("request_cancel"), &HtmlView::request_cancel);
	ClassDB::bind_method(D_METHOD("haptic", "preset", "device"), &HtmlView::haptic, DEFVAL(-1));
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "inert"), "set_inert", "is_inert");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "haptics_enabled"), "set_haptics_enabled", "is_haptics_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "stick_scroll_enabled"), "set_stick_scroll_enabled", "is_stick_scroll_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stick_scroll_speed", PROPERTY_HINT_RANGE, "0,4000,1,or_greater,suffix:px/s"), "set_stick_scroll_speed", "get_stick_scroll_speed");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "virtual_cursor_enabled"), "set_virtual_cursor_enabled", "is_virtual_cursor_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "virtual_cursor_speed", PROPERTY_HINT_RANGE, "0,4000,1,or_greater,suffix:px/s"), "set_virtual_cursor_speed", "get_virtual_cursor_speed");

	ADD_SIGNAL(MethodInfo("view_transition_started", PropertyInfo(Variant::OBJECT, "transition", PROPERTY_HINT_RESOURCE_TYPE, "HtmlViewTransition")));
	ADD_SIGNAL(MethodInfo("find_changed", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::INT, "count")));
	ADD_SIGNAL(MethodInfo("link_clicked", PropertyInfo(Variant::STRING, "href"), PropertyInfo(Variant::OBJECT, "element", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement")));
	ADD_SIGNAL(MethodInfo("html_event", PropertyInfo(Variant::OBJECT, "event", PROPERTY_HINT_RESOURCE_TYPE, "HtmlEvent")));
	ADD_SIGNAL(MethodInfo("file_dialog_requested", PropertyInfo(Variant::OBJECT, "element", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), PropertyInfo(Variant::BOOL, "multiple"), PropertyInfo(Variant::STRING, "accept")));
	ADD_SIGNAL(MethodInfo("haptic_requested", PropertyInfo(Variant::STRING, "preset"), PropertyInfo(Variant::INT, "device")));
	ADD_SIGNAL(MethodInfo("input_device_changed", PropertyInfo(Variant::STRING, "device"), PropertyInfo(Variant::STRING, "gamepad_family")));

	BIND_ENUM_CONSTANT(SCROLLBAR_STYLE_AUTO);
	BIND_ENUM_CONSTANT(SCROLLBAR_STYLE_OVERLAY);
	BIND_ENUM_CONSTANT(SCROLLBAR_STYLE_CLASSIC);
	BIND_ENUM_CONSTANT(FOCUS_VISIBLE_KEYS_ANY);
	BIND_ENUM_CONSTANT(FOCUS_VISIBLE_KEYS_NAVIGATION);
	BIND_ENUM_CONSTANT(SCROLL_BEHAVIOR_AUTO);
	BIND_ENUM_CONSTANT(SCROLL_BEHAVIOR_INSTANT);
	BIND_ENUM_CONSTANT(SCROLL_BEHAVIOR_SMOOTH);
	BIND_ENUM_CONSTANT(TEXT_RENDERING_AUTO);
	BIND_ENUM_CONSTANT(TEXT_RENDERING_BITMAP);
	BIND_ENUM_CONSTANT(TEXT_RENDERING_MSDF);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_NONE);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_OVERDRAW);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_PAINT_FLASH);
	BIND_ENUM_CONSTANT(DIR_UP);
	BIND_ENUM_CONSTANT(DIR_DOWN);
	BIND_ENUM_CONSTANT(DIR_LEFT);
	BIND_ENUM_CONSTANT(DIR_RIGHT);
	_bind_limits_methods();
	_bind_test_methods();

	// Deprecated names (html_deprecation.h).
	ClassDB::bind_method(D_METHOD("get_user_agent_stylesheet"), &HtmlView::_deprecated_get_user_agent_stylesheet);
	ClassDB::bind_method(D_METHOD("get_script_handlers_enabled"), &HtmlView::_deprecated_get_script_handlers_enabled);
	ClassDB::bind_method(D_METHOD("get_focus_on_click"), &HtmlView::_deprecated_get_focus_on_click);
	ClassDB::bind_method(D_METHOD("get_mouse_passthrough_empty"), &HtmlView::_deprecated_get_mouse_passthrough_empty);
	ClassDB::bind_method(D_METHOD("get_title_tooltips"), &HtmlView::_deprecated_get_title_tooltips);
	ClassDB::bind_method(D_METHOD("get_popups_leave_view"), &HtmlView::_deprecated_get_popups_leave_view);
	ClassDB::bind_method(D_METHOD("get_touch_text_selection"), &HtmlView::_deprecated_get_touch_text_selection);
	ClassDB::bind_method(D_METHOD("get_mouse_text_selection"), &HtmlView::_deprecated_get_mouse_text_selection);
	ClassDB::bind_method(D_METHOD("get_report_text_overflow"), &HtmlView::_deprecated_get_report_text_overflow);
	ClassDB::bind_method(D_METHOD("get_auto_lang"), &HtmlView::_deprecated_get_auto_lang);
	ClassDB::bind_method(D_METHOD("get_auto_direction"), &HtmlView::_deprecated_get_auto_direction);
	ClassDB::bind_method(D_METHOD("get_async_image_decode"), &HtmlView::_deprecated_get_async_image_decode);
	ClassDB::bind_method(D_METHOD("get_bind_poll"), &HtmlView::_deprecated_get_bind_poll);
	ClassDB::bind_method(D_METHOD("get_bind_preview"), &HtmlView::_deprecated_get_bind_preview);
	ClassDB::bind_method(D_METHOD("get_haptics_enabled"), &HtmlView::_deprecated_get_haptics_enabled);
	ClassDB::bind_method(D_METHOD("get_stick_scroll_enabled"), &HtmlView::_deprecated_get_stick_scroll_enabled);
	ClassDB::bind_method(D_METHOD("get_virtual_cursor_enabled"), &HtmlView::_deprecated_get_virtual_cursor_enabled);
	ClassDB::bind_method(D_METHOD("get_sandbox"), &HtmlView::_deprecated_get_sandbox);
	ClassDB::bind_method(D_METHOD("get_color_vision_correction"), &HtmlView::_deprecated_get_color_vision_correction);
	ClassDB::bind_method(D_METHOD("get_sounds_enabled"), &HtmlView::_deprecated_get_sounds_enabled);
	ClassDB::bind_method(D_METHOD("get_typewriter_accept"), &HtmlView::_deprecated_get_typewriter_accept);
	ClassDB::bind_method(D_METHOD("set_content_minimum_size", "enabled"), &HtmlView::_deprecated_set_content_minimum_size);
	ClassDB::bind_method(D_METHOD("get_content_minimum_size"), &HtmlView::_deprecated_get_content_minimum_size);
	ClassDB::bind_method(D_METHOD("process_frame_for_test", "msec"), &HtmlView::_deprecated_process_frame_for_test);
	ClassDB::bind_method(D_METHOD("set_manual_clock", "enabled"), &HtmlView::_deprecated_set_manual_clock);
	ClassDB::bind_method(D_METHOD("is_manual_clock"), &HtmlView::_deprecated_is_manual_clock);
	ClassDB::bind_method(D_METHOD("dump_layout"), &HtmlView::_deprecated_dump_layout);
	ClassDB::bind_static_method("HtmlView", D_METHOD("get_malloc_memory_usage"), &HtmlView::_deprecated_get_malloc_memory_usage);
	ClassDB::bind_static_method("HtmlView", D_METHOD("compute_hdr_multiplier", "paper_white_nits", "reference_nits", "hdr_output"), &HtmlView::_deprecated_compute_hdr_multiplier);
	ClassDB::bind_method(D_METHOD("get_update_timings"), &HtmlView::_deprecated_get_update_timings);
	ClassDB::bind_method(D_METHOD("get_element_at", "point"), &HtmlView::_deprecated_get_element_at);
	ClassDB::bind_method(D_METHOD("get_player_focused_element", "player"), &HtmlView::_deprecated_get_player_focused_element);

	// Deprecated names (html_deprecation.h).
	ClassDB::bind_method(D_METHOD("get_computed_styles", "element"), &HtmlView::_deprecated_get_computed_styles);
	ClassDB::bind_method(D_METHOD("get_part_computed_style", "element", "part", "property"), &HtmlView::_deprecated_get_part_computed_style);
	ClassDB::bind_method(D_METHOD("get_matched_declarations", "element"), &HtmlView::_deprecated_get_matched_declarations);
	ClassDB::bind_method(D_METHOD("get_inherited_declarations", "element"), &HtmlView::_deprecated_get_inherited_declarations);
	ClassDB::bind_method(D_METHOD("get_default_computed_properties", "element"), &HtmlView::_deprecated_get_default_computed_properties);
	ClassDB::bind_method(D_METHOD("get_computed_style", "element", "property"), &HtmlView::_deprecated_get_computed_style);

	// Deprecated names (html_deprecation.h).
	ClassDB::bind_static_method("HtmlView", D_METHOD("set_fallback_fonts", "fonts", "language"), &HtmlView::_deprecated_set_fallback_fonts, DEFVAL(String()));
	ClassDB::bind_static_method("HtmlView", D_METHOD("clear_fallback_fonts"), &HtmlView::_deprecated_clear_fallback_fonts);
	ClassDB::bind_static_method("HtmlView", D_METHOD("set_emoji_font", "font"), &HtmlView::_deprecated_set_emoji_font);
	ClassDB::bind_static_method("HtmlView", D_METHOD("set_system_fonts_enabled", "enabled"), &HtmlView::_deprecated_set_system_fonts_enabled);
	ClassDB::bind_static_method("HtmlView", D_METHOD("is_system_fonts_enabled"), &HtmlView::_deprecated_is_system_fonts_enabled);
	ClassDB::bind_static_method("HtmlView", D_METHOD("set_hyphenation_dictionary", "language", "patterns"), &HtmlView::_deprecated_set_hyphenation_dictionary);
	ClassDB::bind_static_method("HtmlView", D_METHOD("clear_hyphenation_dictionaries"), &HtmlView::_deprecated_clear_hyphenation_dictionaries);
	ClassDB::bind_static_method("HtmlView", D_METHOD("format_number", "value", "decimals", "locale"), &HtmlView::_deprecated_format_number, DEFVAL(-1), DEFVAL(String()));
	ClassDB::bind_static_method("HtmlView", D_METHOD("format_percent", "fraction", "decimals", "locale"), &HtmlView::_deprecated_format_percent, DEFVAL(0), DEFVAL(String()));
	ClassDB::bind_static_method("HtmlView", D_METHOD("format_date", "unix_time", "style", "locale"), &HtmlView::_deprecated_format_date, DEFVAL("medium"), DEFVAL(String()));
	ClassDB::bind_static_method("HtmlView", D_METHOD("format_currency", "value", "currency", "style", "locale"), &HtmlView::_deprecated_format_currency, DEFVAL("symbol"), DEFVAL(String()));
	ClassDB::bind_static_method("HtmlView", D_METHOD("format_relative_time", "value", "unit", "style", "numeric", "locale"), &HtmlView::_deprecated_format_relative_time, DEFVAL("long"), DEFVAL("always"), DEFVAL(String()));
	ClassDB::bind_static_method("HtmlView", D_METHOD("ensure_input_actions"), &HtmlView::_deprecated_ensure_input_actions);
	ClassDB::bind_static_method("HtmlView", D_METHOD("get_input_device"), &HtmlView::_deprecated_get_input_device);
	ClassDB::bind_static_method("HtmlView", D_METHOD("get_gamepad_family"), &HtmlView::_deprecated_get_gamepad_family);
	ClassDB::bind_static_method("HtmlView", D_METHOD("set_input_device", "device", "gamepad_family"), &HtmlView::_deprecated_set_input_device, DEFVAL("generic"));
	ClassDB::bind_static_method("HtmlView", D_METHOD("set_input_device_locked", "locked"), &HtmlView::_deprecated_set_input_device_locked);
	ClassDB::bind_static_method("HtmlView", D_METHOD("is_input_device_locked"), &HtmlView::_deprecated_is_input_device_locked);

	// Properties whose setters are bound above, some by a deprecated name: a property needs its methods first.
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "model_history_enabled", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_model_history", "is_model_history");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "model_history_cap", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_model_history_cap", "get_model_history_cap");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "debug_draw", PROPERTY_HINT_ENUM, "None,Overdraw,Paint Flash", PROPERTY_USAGE_NONE), "set_debug_draw", "get_debug_draw");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "raster_scale", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_raster_scale", "get_raster_scale");
}
