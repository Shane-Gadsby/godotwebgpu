/**************************************************************************/
/*  game_devtools.cpp                                                     */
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

#include "game_devtools.h"

#include "../../dom/html_parser.h"
#include "../../style/style_engine.h"
#include "../../view/html_view.h"
#include "../html_source_tree.h"
#ifdef TOOLS_ENABLED
#include "../html_ui_layout_pane.h" // The layout overlays are the editor's drawing: an export draws none (a client's request for them is accepted and shows nothing).
#endif
#include "../../view/html_devtools_pairing.h"
#include "../style_model.h"
#include "cdp_css_model.h"
#include "cdp_domains.h"
#include "cdp_evaluate.h"
#include "cdp_output.h"
#include "cdp_session.h"

#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"

namespace HtmlUI {

// A style attribute is edited as the text of a file of its own, named by the element's protocol id.
static const char *INLINE_FILE = "inline:";
static constexpr int MAX_STEPS = 200;
static constexpr int PIECE_CHARACTERS = 1 << 20; // A piece of a message to the editor: its peer takes 8 MiB at a time.

// The text the Styles pane reads a file's rules from: what the page has of it.
class GameTextSource : public StyleTextSource {
	GamePage *page = nullptr;

public:
	explicit GameTextSource(GamePage *p_page) { page = p_page; }
	virtual String get_text(const String &p_file) const override { return page->get_file_text(p_file); }
};

GamePage::GamePage(const String &p_path, const String &p_target_id, Output *p_output) {
	path = p_path;
	output = p_output;
	server.start_remote(this, p_target_id, &GamePage::_server_output, this);
}

GamePage::~GamePage() {
	server.stop(); // While the page can still hear of the sessions that end.
	if (::Node *layer = Object::cast_to<::Node>(ObjectDB::get_instance(overlay_layer))) {
		layer->queue_free();
	}
}

void GamePage::_server_output(void *p_userdata, uint32_t p_connection, const String &p_text) {
	GamePage *page = static_cast<GamePage *>(p_userdata);
	page->output->message(p_connection, p_text);
}

// ---- The page ----

HtmlView *GamePage::get_view() {
	HtmlView *view = ObjectDB::get_instance<HtmlView>(view_id);
	if (view && view->is_inside_tree()) {
		return view;
	}
	SceneTree *tree = SceneTree::get_singleton();
	view = tree && tree->get_root() ? Object::cast_to<HtmlView>(tree->get_root()->get_node_or_null(NodePath(path))) : nullptr;
	view_id = view ? view->get_instance_id() : ObjectID();
	return view;
}

String GamePage::get_page_url() const {
	HtmlView *view = ObjectDB::get_instance<HtmlView>(view_id);
	const String file = view ? view->get_base_path() : String();
	return file.is_empty() ? String("about:blank") : "file://" + ProjectSettings::get_singleton()->globalize_path(file);
}

String GamePage::get_page_title() const {
	HtmlView *view = ObjectDB::get_instance<HtmlView>(view_id);
	const String file = view ? view->get_base_path().get_file() : String();
	return vformat("Game: %s (%s)", file.is_empty() ? String("no file") : file, path);
}

String GamePage::get_console_notice() {
	return "This is the page of the running game: its scripts run, and what fails in a handler is listed here. A change to a rule of a style sheet is also written to its file (the editor's undo takes it back there). A change to elements, attributes, text or element.style is made in the game only and is gone when the page is loaded again. Type an expression to read the game: model.gold * 2, view.get_element_by_id('gold').text_content, an autoload's name, $0 (the selected element), $_ (the last result) and $('selector'). Statements change it: model.gold = 500, or var x = 3 to keep a variable. Double-click a value in an opened object to edit it. What the game prints is listed here too.";
}

CdpOutputLog *GamePage::get_output_log() {
	return cdp_output_game_log();
}

void GamePage::open(uint32_t p_connection) {
	sync();
	server.open_remote_session(p_connection);
	HtmlView *view = get_view();
	if (!snapshot_valid && view) {
		_take_snapshot(snapshot);
		snapshot_valid = true;
		told_view = view->get_instance_id();
		told_view_epoch = view->get_epoch();
		told_version = view->get_dom().get_content_version();
	}
}

bool GamePage::receive(uint32_t p_connection, const String &p_text) {
	if (HtmlView *view = get_view()) {
		view->update_now();
	}
	// The ids in the message are of the page the client was told of: it is told of the page as it is, and an id of what is gone is no id.
	sync();
	return server.receive_remote(p_connection, p_text);
}

void GamePage::close(uint32_t p_connection) {
	server.close_remote_session(p_connection);
}

void GamePage::session_closed(uint32_t p_connection, int p_sessions_left) {
	_drop_emulation(p_connection);
	clear_overlays(p_connection);
	screencaster.session_closed(p_connection, get_view());
	if (p_sessions_left > 0) {
		return;
	}
	screencaster.clients_gone();
	cdp_animation_reset(*this);
	cdp_performance_reset(*this);
	picking = false;
	hide_highlight();
	if (HtmlView *view = get_view()) {
		view->set_forced_state(Ref<HtmlElement>(), false, false, false);
	}
	snapshot.clear();
	snapshot_valid = false;
	done.clear();
	undone.clear();
}

void GamePage::_ids_stale() {
	if (!syncing) {
		sync();
	}
}

void GamePage::_new_document() {
	HtmlView *view = get_view();
	epoch++;
	_forget_ids();
	texts.clear();
	done.clear();
	undone.clear();
	selected = INVALID_NODE;
	for (ClientOverlays &c : overlays) {
		c.grids.clear();
		c.flexes.clear();
	}
	_update_overlays(true);
	const ObjectID now = view ? view->get_instance_id() : ObjectID();
	if (now != told_view) {
		// Another node: what was emulated on the last one is asked of this one, whose own settings are what there is to put back.
		for (bool &a : applied) {
			a = false;
		}
	}
	told_view = now;
	told_view_epoch = view ? view->get_epoch() : 0;
	told_version = view ? view->get_dom().get_content_version() : 0;
	_take_snapshot(snapshot);
	snapshot_valid = true;
	server.for_each_session([&](CdpSession *p_session) {
		p_session->reset_document_state();
		p_session->set_document_epoch(epoch);
	});
	server.broadcast_event("DOM.documentUpdated", Dictionary());
	if (!emulations.is_empty()) {
		_apply_emulation();
	}
	server.get_css().sync(server, *this, 0);
	cdp_accessibility_document_reloaded(server, *this);
}

void GamePage::sync() {
	if (syncing || server.get_session_count() == 0) {
		return;
	}
	syncing = true;
	HtmlView *view = get_view();
	const ObjectID now = view ? view->get_instance_id() : ObjectID();
	if (now != told_view || (view && view->get_epoch() != told_view_epoch)) {
		_new_document();
	} else if (view && snapshot_valid && view->get_dom().get_content_version() != told_version) {
		const uint64_t begin = OS::get_singleton()->get_ticks_usec();
		told_version = view->get_dom().get_content_version();
		Vector<NodeSnapshot> fresh;
		_take_snapshot(fresh);
		CdpTreeDiff diff;
		diff.compute_same_document(snapshot, fresh);
		if (diff.ok) {
			_send_structure(snapshot, fresh, diff);
			snapshot = fresh;
		} else {
			_new_document();
		}
		// A page the game changes every frame is read a few times a second, and less often when reading it is slow.
		const uint64_t end = OS::get_singleton()->get_ticks_usec();
		next_sync_usec = end + MAX<uint64_t>(100000, (end - begin) * 20);
	}
	syncing = false;
}

void GamePage::poll() {
	if (server.get_session_count() == 0) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (now >= next_sync_usec || get_view() == nullptr) {
		sync();
	}
	if (now >= next_css_usec && get_view()) {
		server.get_css().sync(server, *this, 0);
		const uint64_t end = OS::get_singleton()->get_ticks_usec();
		next_css_usec = end + MAX<uint64_t>(500000, (end - now) * 50);
	}
	cdp_console_deliver(server, *this);
	cdp_animation_deliver(server, *this);
	cdp_performance_deliver(server, *this);
	screencaster.deliver(server, *this);
	_update_overlays(false);
}

// ---- Selection, highlight, pick ----

NodeId GamePage::get_selected_node() {
	HtmlView *view = get_view();
	return view && selected != INVALID_NODE && view->get_dom().is_alive(selected, selected_generation) ? selected : INVALID_NODE;
}

void GamePage::select_node(NodeId p_node) {
	HtmlView *view = get_view();
	if (view && view->get_dom().is_alive(p_node)) {
		selected = p_node;
		selected_generation = view->get_dom().get(p_node).generation;
	}
}

void GamePage::highlight_node(NodeId p_node, const CdpHighlightStyle &p_style) {
	HtmlView *view = get_view();
	if (!view) {
		return;
	}
	const Dom &dom = view->get_dom();
	while (p_node != INVALID_NODE && dom.is_alive(p_node) && dom.get(p_node).type != NODE_ELEMENT) {
		p_node = dom.get(p_node).parent; // A text node is shown as the element it is in.
	}
	view->highlight_node(p_node, true);
}

void GamePage::hide_highlight() {
	if (HtmlView *view = get_view()) {
		view->highlight_node(INVALID_NODE, true);
	}
}

void GamePage::set_inspect_mode(bool p_on) {
	picking = p_on;
	if (!p_on) {
		hide_highlight();
	}
}

static NodeId _node_under(HtmlView *p_view, const Point2 &p_window_point) {
	if (!p_view || !p_view->is_visible_in_tree()) {
		return INVALID_NODE;
	}
	const Point2 local = p_view->get_global_transform_with_canvas().affine_inverse().xform(p_window_point);
	if (!Rect2(Point2(), p_view->get_size()).has_point(local)) {
		return INVALID_NODE;
	}
	p_view->update_now();
	return p_view->get_node_at(local);
}

void GamePage::pick_hover(const Point2 &p_window_point) {
	if (HtmlView *view = get_view()) {
		view->highlight_node(_node_under(view, p_window_point), true);
	}
}

bool GamePage::pick(const Point2 &p_window_point) {
	const NodeId node = _node_under(get_view(), p_window_point);
	if (node == INVALID_NODE) {
		return false;
	}
	set_inspect_mode(false);
	sync();
	Dictionary params;
	params["backendNodeId"] = node_to_id(node);
	server.broadcast_event("Overlay.inspectNodeRequested", params);
	return true;
}

void GamePage::pick_cancel() {
	set_inspect_mode(false);
	server.broadcast_event("Overlay.inspectModeCanceled", Dictionary());
}

void GamePage::force_pseudo_state(NodeId p_node, bool p_hover, bool p_active, bool p_focus) {
	HtmlView *view = get_view();
	if (view && view->get_dom().is_alive(p_node)) {
		view->set_forced_state(view->get_element_handle(p_node), p_hover, p_active, p_focus);
	}
}

// ---- Styles ----

void GamePage::_get_style_ranges(const String &p_text, Vector<StyleRange> &r_ranges) {
	const HtmlSourceTree tree = HtmlSourceTree::scan(p_text);
	Vector<int> elements;
	tree.get_elements(elements);
	for (int e : elements) {
		const HtmlSourceNode &node = tree.get(e);
		if (node.tag != "style" || !node.start_tag_span.is_valid()) {
			continue;
		}
		StyleRange range;
		range.begin = range.end = node.start_tag_span.end;
		if (!node.children.is_empty() && tree.get(node.children[0]).span.is_valid()) {
			range.begin = tree.get(node.children[0]).span.begin;
			range.end = tree.get(node.children[0]).span.end;
		}
		r_ranges.push_back(range);
	}
}

// Which <style> element of the file a sheet of the page is: the one in the same place when it has the same text, else any that has it. A
// sheet a script changed or made is none of them.
int GamePage::_find_style(const String &p_text, const Vector<StyleRange> &p_ranges, const String &p_sheet_text, int p_expected) {
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < p_ranges.size(); i++) {
			if (pass == 0 && i != p_expected) {
				continue;
			}
			if (p_ranges[i].end - p_ranges[i].begin == p_sheet_text.length() && p_text.substr(p_ranges[i].begin, p_sheet_text.length()) == p_sheet_text) {
				return i;
			}
		}
	}
	return -1;
}

String GamePage::get_file_text(const String &p_file) {
	HtmlView *view = get_view();
	if (view) {
		for (const Variant &v : view->get_sheet_list()) {
			const Dictionary d = v;
			if (String(d.get("kind", String())) == "link" && String(d.get("file", String())) == p_file && d.has("text")) {
				return d["text"];
			}
		}
	}
	if (texts.has(p_file)) {
		return texts[p_file];
	}
	if (view && p_file == view->get_base_path()) {
		return view->get_parsed_source();
	}
	return FileAccess::exists(p_file) ? FileAccess::get_file_as_string(p_file) : String();
}

void GamePage::get_sheets(Vector<CdpSheet> &r_sheets) {
	HtmlView *view = get_view();
	if (!view) {
		return;
	}
	Vector<NodeId> style_elements;
	const Dom &dom = view->get_dom();
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == StringName("style") && !dom.get(n).internal) {
			style_elements.push_back(n);
		}
	}
	struct Source {
		String text;
		Vector<StyleRange> ranges;
	};
	HashMap<String, Source> sources;
	HashSet<String> seen;
	for (const Variant &v : view->get_sheet_list()) {
		const Dictionary d = v;
		const String kind = d.get("kind", String());
		CdpSheet s;
		s.file = d.get("file", String());
		if (kind == "link") {
			if (s.file.is_empty()) {
				continue;
			}
			s.kind = CdpSheet::SHEET_FILE;
			s.key = "file:" + s.file;
			s.text = d.has("text") ? String(d["text"]) : get_file_text(s.file);
		} else if (kind == "style") {
			s.kind = CdpSheet::SHEET_STYLE;
			s.style_index = d.get("style_index", -1);
			s.key = vformat("style:%s:%d", s.file, s.style_index);
			s.text = d.get("text", String());
			if (!sources.has(s.file)) {
				Source source;
				source.text = get_file_text(s.file);
				_get_style_ranges(source.text, source.ranges);
				sources[s.file] = source;
			}
			const Source &source = sources[s.file];
			const int at = _find_style(source.text, source.ranges, s.text, s.style_index);
			if (at >= 0) {
				s.base = source.ranges[at].begin;
				CdpTextIndex(source.text).position(s.base, s.start_line, s.start_column);
			} else {
				s.editable = false; // A script changed it: the text is not in the file, so an edit has no place there.
			}
			if (s.style_index >= 0 && s.style_index < style_elements.size()) {
				s.owner = style_elements[s.style_index];
			}
		} else {
			continue;
		}
		if (seen.has(s.key)) {
			continue;
		}
		seen.insert(s.key);
		r_sheets.push_back(s);
	}
	CdpSheet ua;
	ua.kind = CdpSheet::SHEET_USER_AGENT;
	ua.key = "ua";
	ua.text = css_get_ua_stylesheet_text();
	ua.editable = false;
	r_sheets.push_back(ua);
}

Array GamePage::get_style_sections(NodeId p_node) {
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_node) || view->get_dom().get(p_node).type != NODE_ELEMENT) {
		return Array();
	}
	const Ref<HtmlElement> element = view->get_element_handle(p_node);
	if (element.is_null() || !element->is_valid()) {
		return Array();
	}
	String value;
	bool has = false;
	get_inline_style(p_node, value, has);
	Dictionary context;
	context["html_file"] = view->get_base_path();
	context["inline_value"] = value;
	return StyleModel::build_sections(view->get_matched_declarations(element), view->get_inherited_declarations(element), context, GameTextSource(this));
}

bool GamePage::get_inline_style(NodeId p_node, String &r_value, bool &r_has) {
	r_value = String();
	r_has = false;
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_node) || view->get_dom().get(p_node).type != NODE_ELEMENT) {
		return false;
	}
	const String *value = view->get_dom().get_attribute(p_node, SNAME("style"));
	r_has = value != nullptr;
	if (value) {
		r_value = *value;
	}
	return true;
}

bool GamePage::make_inline_style_edit(NodeId p_node, const String &p_value, CdpFileEdit &r_edit, String &r_error) {
	String value;
	bool has = false;
	if (!get_inline_style(p_node, value, has)) {
		r_error = "The element is gone.";
		return false;
	}
	r_edit.file = INLINE_FILE + itos(node_to_id(p_node));
	r_edit.edits.clear();
	SourceEdit edit;
	edit.begin = 0;
	edit.end = value.length();
	edit.replacement = p_value;
	r_edit.edits.push_back(edit);
	return true;
}

String GamePage::_apply_text(const String &p_file, const String &p_old, const String &p_new) {
	Vector<StyleRange> old_ranges, new_ranges;
	bool ranges_read = false;
	bool found = false;
	String error;
	// The same file may style several views (a HUD and a menu): the game shows one text of it.
	for (HtmlView *view : HtmlView::get_live_views()) {
		struct SheetText {
			int index = -1;
			String text;
		};
		LocalVector<SheetText> changes;
		for (const Variant &v : view->get_sheet_list()) {
			const Dictionary d = v;
			if (String(d.get("file", String())) != p_file) {
				continue;
			}
			SheetText change;
			change.index = d.get("sheet_index", -1);
			if (String(d.get("kind", String())) == "link") {
				change.text = p_new;
			} else {
				if (!ranges_read) {
					ranges_read = true;
					_get_style_ranges(p_old, old_ranges);
					_get_style_ranges(p_new, new_ranges);
				}
				if (old_ranges.size() != new_ranges.size()) {
					return "The edit does not fit the page's source.";
				}
				const String text = d.get("text", String());
				const int at = _find_style(p_old, old_ranges, text, d.get("style_index", -1));
				if (at < 0) {
					continue;
				}
				change.text = p_new.substr(new_ranges[at].begin, new_ranges[at].end - new_ranges[at].begin);
				if (change.text == text) {
					found = true;
					continue;
				}
			}
			changes.push_back(change);
		}
		for (const SheetText &change : changes) {
			const String e = view->edit_sheet_source(change.index, change.text);
			if (e.is_empty()) {
				found = true;
			} else {
				error = e;
			}
		}
		if (!changes.is_empty()) {
			view->set_css_warnings_quiet(true);
			view->update_now();
			view->set_css_warnings_quiet(false);
		}
	}
	if (!found) {
		return error.is_empty() ? String("The style sheet is not in the page any more.") : error;
	}
	texts[p_file] = p_new;
	return String();
}

String GamePage::apply_file_edits(const Vector<CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin) {
	HtmlView *view = get_view();
	if (!view) {
		return "The page is gone.";
	}
	struct FileText {
		String file;
		String old_text;
		String new_text;
		NodeId node = INVALID_NODE;
	};
	LocalVector<FileText> changes;
	for (const CdpFileEdit &fe : p_edits) {
		FileText change;
		change.file = fe.file;
		if (fe.file.begins_with(INLINE_FILE)) {
			bool has = false;
			if (!id_to_node(fe.file.trim_prefix(INLINE_FILE).to_int(), change.node) || !get_inline_style(change.node, change.old_text, has)) {
				return "The element is gone.";
			}
		} else {
			change.old_text = get_file_text(fe.file);
		}
		Vector<SourceEdit> sorted = fe.edits;
		struct EditLess {
			bool operator()(const SourceEdit &p_a, const SourceEdit &p_b) const { return p_a.begin < p_b.begin; }
		};
		sorted.sort_custom<EditLess>();
		int cursor = 0;
		for (const SourceEdit &e : sorted) {
			if (e.begin < cursor || e.end < e.begin || e.end > change.old_text.length()) {
				return "The edit does not fit the text as it is now.";
			}
			cursor = e.end;
		}
		change.new_text = SourceText::apply_edits(change.old_text, fe.edits);
		if (change.new_text != change.old_text) {
			changes.push_back(change);
		}
	}
	Vector<Done> step;
	String error;
	for (const FileText &change : changes) {
		if (change.node != INVALID_NODE) {
			error = _set_attribute(change.node, "style", !change.new_text.strip_edges().is_empty(), change.new_text, step);
		} else {
			error = _apply_text(change.file, change.old_text, change.new_text);
			if (error.is_empty()) {
				Done d;
				d.file = change.file;
				d.old_text = change.old_text;
				d.new_text = change.new_text;
				step.push_back(d);
				output->write_file(p_origin, change.file, change.old_text, change.new_text, p_action);
			}
		}
		if (!error.is_empty()) {
			break;
		}
	}
	_note(step);
	view->update_now();
	sync();
	server.get_css().sync(server, *this, p_origin);
	return error;
}

String GamePage::edit_node_properties(NodeId p_node, const Vector<Pair<String, String>> &p_properties, const String &p_action, uint32_t p_origin) {
	HtmlView *view = get_view();
	String old_value;
	bool had = false;
	if (!get_inline_style(p_node, old_value, had)) {
		return "The element is gone.";
	}
	const Ref<HtmlElement> element = view->get_element_handle(p_node);
	for (const Pair<String, String> &p : p_properties) {
		element->set_style(p.first, p.second);
	}
	Done d;
	d.kind = Done::ATTRIBUTE;
	d.file = "style";
	d.node = node_to_id(p_node);
	d.old_text = old_value;
	d.had = had;
	get_inline_style(p_node, d.new_text, d.has);
	_note(Vector<Done>({ d }));
	view->update_now();
	sync();
	return String();
}

bool GamePage::get_new_rule_sheet(String &r_key) {
	HtmlView *view = get_view();
	if (!view) {
		return false;
	}
	const NodeId node = get_selected_node();
	Array matched;
	if (node != INVALID_NODE && view->get_dom().get(node).type == NODE_ELEMENT) {
		matched = view->get_matched_declarations(view->get_element_handle(node));
	}
	const Dictionary sheet = StyleModel::pick_new_rule_sheet(matched, view->get_sheet_list(), view->get_base_path());
	const String file = sheet.get("file", String());
	if (file.is_empty()) {
		return false;
	}
	r_key = String(sheet.get("kind", String())) == "style" ? vformat("style:%s:%d", file, int(sheet.get("style_index", -1))) : "file:" + file;
	return true;
}

// ---- The DOM ----

void GamePage::_note(const Vector<Done> &p_step) {
	if (p_step.is_empty()) {
		return;
	}
	done.push_back(p_step);
	if (done.size() > MAX_STEPS) {
		done.remove_at(0);
	}
	undone.clear();
}

String GamePage::_set_attribute(NodeId p_node, const String &p_name, bool p_has, const String &p_value, Vector<Done> &r_step) {
	HtmlView *view = get_view();
	const Ref<HtmlElement> element = view ? view->get_element_handle(p_node) : Ref<HtmlElement>();
	if (element.is_null() || !element->is_valid()) {
		return "The element is gone.";
	}
	const String *old_value = view->get_dom().get_attribute(p_node, StringName(p_name));
	Done d;
	d.kind = Done::ATTRIBUTE;
	d.file = p_name;
	d.node = node_to_id(p_node);
	d.had = old_value != nullptr;
	d.old_text = old_value ? *old_value : String();
	d.has = p_has;
	d.new_text = p_value;
	if (d.had == d.has && d.old_text == d.new_text) {
		return String();
	}
	if (p_has) {
		element->set_attribute(p_name, p_value);
	} else {
		element->remove_attribute(p_name);
	}
	r_step.push_back(d);
	return String();
}

void GamePage::_place(NodeId p_node, NodeId p_parent, NodeId p_before) {
	HtmlView *view = get_view();
	Dom &dom = view->get_dom();
	if (dom.get(p_node).parent != INVALID_NODE) {
		dom.remove_child(p_node);
	}
	if (p_before == INVALID_NODE) {
		dom.append_child(p_parent, p_node);
	} else {
		dom.insert_before(p_parent, p_node, p_before);
	}
	view->note_node_changed(p_node);
	view->get_components().expand_subtree(*view, p_node);
	view->get_bindings().scan(*view, p_node);
}

// Puts markup where nodes of one parent are, before a child of it that stays (none: last).
String GamePage::_replace(NodeId p_parent, NodeId p_before, const Vector<NodeId> &p_nodes, const String &p_markup, Vector<NodeId> &r_nodes, String &r_removed) {
	HtmlView *view = get_view();
	Dom &dom = view->get_dom();
	if (!p_markup.is_empty() && html_parse_fragment(p_markup, dom, p_parent, r_nodes) != OK) {
		return "The text could not be read as HTML.";
	}
	for (NodeId n : p_nodes) {
		r_removed += dom.serialize(n);
		view->notify_subtree_removed(n);
		dom.destroy_subtree(n);
	}
	for (NodeId n : r_nodes) {
		_place(n, p_parent, p_before);
	}
	view->queue_update();
	return String();
}

String GamePage::apply_dom_edit(const CdpDomEdit &p_edit, NodeId &r_result) {
	r_result = INVALID_NODE;
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_edit.node)) {
		return "The element is gone.";
	}
	Dom &dom = view->get_dom();
	const HtmlUI::Node &node = dom.get(p_edit.node);
	const NodeId parent = node.parent;
	const NodeId next = node.next_sibling;
	const String tag = node.tag;
	const bool structural = p_edit.kind != CdpDomEdit::SET_ATTRIBUTES && p_edit.kind != CdpDomEdit::SET_TEXT;
	if (structural && (parent == INVALID_NODE || dom.get(parent).type != NODE_ELEMENT || tag == "html" || tag == "head" || tag == "body")) {
		return "The page's root elements cannot be replaced, moved or removed while the game runs.";
	}
	Vector<Done> step;
	String error;
	switch (p_edit.kind) {
		case CdpDomEdit::SET_ATTRIBUTES: {
			bool kept = p_edit.name.is_empty();
			for (const CdpAttributeChange &c : p_edit.attributes) {
				kept = kept || (c.name == p_edit.name && !c.remove);
			}
			if (!kept) {
				error = _set_attribute(p_edit.node, p_edit.name, false, String(), step);
			}
			for (const CdpAttributeChange &c : p_edit.attributes) {
				if (error.is_empty()) {
					error = _set_attribute(p_edit.node, c.name, !c.remove, c.value, step);
				}
			}
		} break;
		case CdpDomEdit::SET_TEXT: {
			Done d;
			d.kind = Done::LEAF;
			d.node = node_to_id(p_edit.node);
			d.old_text = node.text;
			d.new_text = p_edit.text;
			dom.set_text(p_edit.node, p_edit.text);
			view->note_node_changed(p_edit.node);
			step.push_back(d);
		} break;
		case CdpDomEdit::RENAME:
		case CdpDomEdit::SET_OUTER_HTML:
		case CdpDomEdit::REMOVE:
		case CdpDomEdit::COPY: {
			Done d;
			d.kind = Done::MARKUP;
			Vector<NodeId> removed, made;
			String markup;
			NodeId into = parent, before = next;
			if (p_edit.kind == CdpDomEdit::COPY) {
				into = p_edit.target;
				before = p_edit.before;
				markup = dom.serialize(p_edit.node);
			} else {
				removed.push_back(p_edit.node);
				if (p_edit.kind == CdpDomEdit::SET_OUTER_HTML) {
					markup = p_edit.text;
				} else if (p_edit.kind == CdpDomEdit::RENAME) {
					// The same attributes and content under the other name.
					const String outer = dom.serialize(p_edit.node);
					const HtmlSourceTree tree = HtmlSourceTree::scan(outer);
					const int at = tree.find_element_by_tag(tag);
					if (at < 0 || !tree.get(at).name_span.is_valid()) {
						return "The element cannot be renamed.";
					}
					const HtmlSourceNode &source = tree.get(at);
					const int content_end = source.end_tag_span.is_valid() ? source.end_tag_span.begin : outer.length();
					markup = "<" + p_edit.name + outer.substr(source.name_span.end, content_end - source.name_span.end) + "</" + p_edit.name + ">";
				}
			}
			d.parent = node_to_id(into);
			d.before = before == INVALID_NODE ? 0 : node_to_id(before);
			error = _replace(into, before, removed, markup, made, d.old_text);
			if (!error.is_empty()) {
				return error;
			}
			sync(); // The ids of what was made are asked for once the clients know the place.
			for (NodeId n : made) {
				d.nodes.push_back(node_to_id(n));
			}
			step.push_back(d);
			for (NodeId n : made) {
				if (r_result == INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT) {
					r_result = n;
				}
			}
		} break;
		case CdpDomEdit::MOVE: {
			Done d;
			d.kind = Done::MOVE;
			const uint32_t generation = node.generation;
			const int64_t parent_id = node_to_id(parent);
			const int64_t next_id_before = next == INVALID_NODE ? 0 : node_to_id(next);
			if (p_edit.before != p_edit.node) {
				_place(p_edit.node, p_edit.target, p_edit.before);
			}
			sync();
			if (!dom.is_alive(p_edit.node, generation)) {
				return "The element is gone.";
			}
			d.node = node_to_id(p_edit.node); // A node in another place has another id.
			d.parent = parent_id;
			d.before = next_id_before;
			step.push_back(d);
			r_result = p_edit.node;
		} break;
	}
	_note(step);
	view->update_now();
	sync();
	return error;
}

String GamePage::_swap(Done &r_done) {
	HtmlView *view = get_view();
	Dom &dom = view->get_dom();
	NodeId node = INVALID_NODE;
	static const char *GONE = "The element the change was made to is gone.";
	switch (r_done.kind) {
		case Done::TEXT: {
			const String now = get_file_text(r_done.file);
			if (now != r_done.new_text) {
				return "The style sheet changed since.";
			}
			const String error = _apply_text(r_done.file, r_done.new_text, r_done.old_text);
			if (!error.is_empty()) {
				return error;
			}
			output->write_file(0, r_done.file, r_done.new_text, r_done.old_text, "Undo in DevTools");
			SWAP(r_done.old_text, r_done.new_text);
		} break;
		case Done::ATTRIBUTE: {
			Vector<Done> ignored;
			if (!id_to_node(r_done.node, node)) {
				return GONE;
			}
			const String error = _set_attribute(node, r_done.file, r_done.had, r_done.old_text, ignored);
			if (!error.is_empty()) {
				return error;
			}
			SWAP(r_done.old_text, r_done.new_text);
			SWAP(r_done.had, r_done.has);
		} break;
		case Done::LEAF: {
			if (!id_to_node(r_done.node, node)) {
				return GONE;
			}
			dom.set_text(node, r_done.old_text);
			view->note_node_changed(node);
			SWAP(r_done.old_text, r_done.new_text);
		} break;
		case Done::MARKUP: {
			NodeId parent = INVALID_NODE, before = INVALID_NODE;
			Vector<NodeId> nodes, made;
			if (!id_to_node(r_done.parent, parent) || (r_done.before != 0 && (!id_to_node(r_done.before, before) || dom.get(before).parent != parent))) {
				return GONE;
			}
			for (int64_t id : r_done.nodes) {
				if (!id_to_node(id, node) || dom.get(node).parent != parent) {
					return GONE;
				}
				nodes.push_back(node);
			}
			String removed;
			const String error = _replace(parent, before, nodes, r_done.old_text, made, removed);
			if (!error.is_empty()) {
				return error;
			}
			sync();
			r_done.old_text = removed;
			r_done.nodes.clear();
			for (NodeId n : made) {
				r_done.nodes.push_back(node_to_id(n));
			}
		} break;
		case Done::MOVE: {
			NodeId parent = INVALID_NODE, before = INVALID_NODE;
			if (!id_to_node(r_done.node, node) || !id_to_node(r_done.parent, parent) || (r_done.before != 0 && (!id_to_node(r_done.before, before) || dom.get(before).parent != parent))) {
				return GONE;
			}
			if (dom.is_inclusive_ancestor(node, parent)) {
				return GONE;
			}
			const NodeId old_next = dom.get(node).next_sibling;
			const int64_t old_parent = node_to_id(dom.get(node).parent);
			const int64_t old_before = old_next == INVALID_NODE ? 0 : node_to_id(old_next);
			_place(node, parent, before);
			sync();
			r_done.node = node_to_id(node);
			r_done.parent = old_parent;
			r_done.before = old_before;
		} break;
	}
	return String();
}

String GamePage::undo_dom_edit(bool p_redo) {
	Vector<Vector<Done>> &from = p_redo ? undone : done;
	Vector<Vector<Done>> &to = p_redo ? done : undone;
	if (from.is_empty() || !get_view()) {
		return p_redo ? "Nothing to redo." : "Nothing to undo.";
	}
	Vector<Done> step = from[from.size() - 1];
	from.remove_at(from.size() - 1);
	step.reverse();
	for (Done &d : step) {
		const String error = _swap(d);
		if (!error.is_empty()) {
			sync();
			return error;
		}
	}
	to.push_back(step);
	get_view()->update_now();
	sync();
	server.get_css().sync(server, *this, 0);
	return String();
}

// ---- Layout overlays ----

GamePage::ClientOverlays &GamePage::_client_overlays(uint32_t p_connection) {
	for (int i = 0; i < overlays.size(); i++) {
		if (overlays[i].connection == p_connection) {
			return overlays.write[i];
		}
	}
	ClientOverlays c;
	c.connection = p_connection;
	overlays.push_back(c);
	return overlays.write[overlays.size() - 1];
}

void GamePage::set_grid_overlays(uint32_t p_connection, const Vector<CdpGridOverlay> &p_overlays) {
	_client_overlays(p_connection).grids = p_overlays;
	_update_overlays(true);
}

void GamePage::set_flex_overlays(uint32_t p_connection, const Vector<CdpFlexOverlay> &p_overlays) {
	_client_overlays(p_connection).flexes = p_overlays;
	_update_overlays(true);
}

void GamePage::clear_overlays(uint32_t p_connection) {
	for (int i = overlays.size() - 1; i >= 0; i--) {
		if (overlays[i].connection == p_connection) {
			overlays.remove_at(i);
		}
	}
	_update_overlays(true);
}

// The overlays are drawn over the whole window, on a layer of their own, so the game's scene has no node it did not make.
void GamePage::_update_overlays(bool p_force) {
#ifdef TOOLS_ENABLED
	bool any = false;
	for (const ClientOverlays &c : overlays) {
		any = any || !c.grids.is_empty() || !c.flexes.is_empty();
	}
	HtmlView *view = get_view();
	CanvasLayer *layer = ObjectDB::get_instance<CanvasLayer>(overlay_layer);
	HtmlUILayoutOverlay *control = ObjectDB::get_instance<HtmlUILayoutOverlay>(overlay_control);
	if (!any || !view) {
		if (layer) {
			layer->queue_free();
			overlay_layer = ObjectID();
			overlay_control = ObjectID();
		}
		return;
	}
	if (!layer || !control) {
		SceneTree *tree = SceneTree::get_singleton();
		if (!tree || !tree->get_root()) {
			return;
		}
		layer = memnew(CanvasLayer);
		layer->set_layer(1000);
		control = memnew(HtmlUILayoutOverlay);
		control->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		layer->add_child(control);
		overlay_layer = layer->get_instance_id();
		overlay_control = control->get_instance_id();
		callable_mp((::Node *)tree->get_root(), &::Node::add_child).call_deferred(layer, false, ::Node::INTERNAL_MODE_BACK);
	}
	layer->set_visible(view->is_visible_in_tree());
	layer->set_transform(view->get_global_transform_with_canvas());
	control->set_size(view->get_size());
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (!p_force && now < next_overlay_usec) {
		return;
	}
	view->update_now();
	HtmlUILayoutOverlay::Settings settings;
	Vector<HtmlUILayoutOverlay::Grid> grids;
	Vector<HtmlUILayoutOverlay::Flex> flexes;
	HashSet<int64_t> seen;
	for (const ClientOverlays &c : overlays) {
		for (const CdpGridOverlay &g : c.grids) {
			NodeId node = INVALID_NODE;
			if (seen.has(g.id) || !id_to_node(g.id, node)) {
				continue;
			}
			const Ref<HtmlElement> element = view->get_element_handle(node);
			if (element.is_null() || !element->get_computed_style("display").contains("grid")) {
				continue;
			}
			seen.insert(g.id);
			HtmlUILayoutOverlay::Grid grid;
			grid.node = (int)node;
			grid.color = g.has_color ? g.color : HtmlUILayoutPane::color_for_node((int)node);
			grid.geometry = HtmlUILayoutOverlay::read_grid(view, element.ptr());
			settings.line_labels = g.line_labels;
			settings.track_sizes = g.track_sizes;
			settings.area_names = g.area_names;
			settings.extend_lines = g.extend_lines;
			if (grid.geometry.valid) {
				grids.push_back(grid);
			}
		}
		for (const CdpFlexOverlay &f : c.flexes) {
			NodeId node = INVALID_NODE;
			if (seen.has(f.id) || !id_to_node(f.id, node)) {
				continue;
			}
			const Ref<HtmlElement> element = view->get_element_handle(node);
			if (element.is_null() || !element->get_computed_style("display").contains("flex")) {
				continue;
			}
			seen.insert(f.id);
			HtmlUILayoutOverlay::Flex flex;
			flex.node = (int)node;
			flex.color = f.has_color ? f.color : HtmlUILayoutPane::color_for_node((int)node);
			flex.geometry = HtmlUILayoutOverlay::read_flex(element.ptr());
			if (flex.geometry.valid) {
				flexes.push_back(flex);
			}
		}
	}
	control->set_settings(settings);
	control->set_overlays(grids, flexes);
	const uint64_t end = OS::get_singleton()->get_ticks_usec();
	next_overlay_usec = end + MAX<uint64_t>(50000, (end - now) * 20);
#else
	(void)p_force;
#endif
}

// ---- The node in the game ----

ObjectID GameDevTools::singleton;
GameDevTools::EditorSink GameDevTools::editor_sink = nullptr;

void GameDevTools::set_editor_sink(EditorSink p_sink) {
	editor_sink = p_sink;
}

void GameDevTools::editor_gone() {
	_drop_clients();
	DevToolsPairing::get_singleton().unpair();
	editor_sink = nullptr;
}

void GameDevTools::_send_to_editor(const String &p_message, const Array &p_args) {
	if (editor_sink) {
		editor_sink(p_message, p_args);
	} else if (EngineDebugger::get_singleton()) {
		EngineDebugger::get_singleton()->send_message("html_ui:" + p_message, p_args);
	}
}

bool GameDevTools::_admit(const String &p_message, const Array &p_args) {
	DevToolsPairing &pairing = DevToolsPairing::get_singleton();
	if (p_message == "cdp_hello") {
		_drop_clients();
		const String nonce = pairing.begin_challenge();
		Array reply;
		if (nonce.is_empty()) {
			reply.push_back(pairing.is_enabled() ? "DevTools is locked in this game: too many wrong proofs. Start the game again." : "DevTools is not turned on for this game: it holds no pairing token (the export option html_ui/devtools/enable, on a debug export, puts one in).");
			_send_to_editor("cdp_unavailable", reply);
		} else {
			reply.push_back(pairing.get_key_id());
			reply.push_back(nonce);
			_send_to_editor("cdp_challenge", reply);
		}
		return false;
	}
	if (p_message == "cdp_pair") {
		const DevToolsPairing::Result result = pairing.answer(p_args.is_empty() ? String() : String(p_args[0]));
		Array reply;
		reply.push_back(result == DevToolsPairing::RESULT_PAIRED);
		switch (result) {
			case DevToolsPairing::RESULT_PAIRED: {
				reply.push_back(pairing.get_game_proof());
#ifndef TOOLS_ENABLED
				cdp_output_install(); // What the game prints from here on is what DevTools' console shows.
#endif
			} break;
			case DevToolsPairing::RESULT_LOCKED:
				reply.push_back("locked: too many wrong proofs");
				break;
			case DevToolsPairing::RESULT_NO_CHALLENGE:
				reply.push_back("no challenge is open");
				break;
			case DevToolsPairing::RESULT_NOT_ENABLED:
				reply.push_back("DevTools is not turned on for this game");
				break;
			default:
				reply.push_back("the proof is wrong");
				break;
		}
		_send_to_editor("cdp_paired", reply);
		return false;
	}
	return pairing.is_paired();
}

void GameDevTools::_drop_clients() {
	GameDevTools *self = ObjectDB::get_instance<GameDevTools>(singleton);
	if (!self) {
		return;
	}
	LocalVector<uint32_t> gone;
	for (const KeyValue<uint32_t, String> &kv : self->connections) {
		gone.push_back(kv.key);
	}
	for (uint32_t connection : gone) {
		self->_queue(connection, String(), GamePage::OUT_CLOSE);
		self->_close(connection);
	}
	self->_flush();
}

GameDevTools::~GameDevTools() {
	for (const KeyValue<String, GamePage *> &kv : pages) {
		memdelete(kv.value);
	}
	if (singleton == get_instance_id()) {
		singleton = ObjectID();
	}
}

GamePage *GameDevTools::_page_of(uint32_t p_connection) {
	HashMap<uint32_t, String>::ConstIterator it = connections.find(p_connection);
	if (!it) {
		return nullptr;
	}
	HashMap<String, GamePage *>::Iterator page = pages.find(it->value);
	return page ? page->value : nullptr;
}

void GameDevTools::_close(uint32_t p_connection) {
	GamePage *page = _page_of(p_connection);
	connections.erase(p_connection);
	if (!page) {
		return;
	}
	page->close(p_connection);
	if (page->get_session_count() == 0) {
		pages.erase(page->get_path());
		memdelete(page);
	}
}

void GameDevTools::_queue(uint32_t p_connection, const String &p_text, int p_flags) {
	Array piece;
	piece.push_back((int64_t)p_connection);
	piece.push_back(p_text);
	piece.push_back(p_flags);
	queue.push_back(piece);
	queued_characters += p_text.length();
	if (queued_characters >= PIECE_CHARACTERS) {
		_flush();
	}
}

void GameDevTools::_flush() {
	if (queue.is_empty()) {
		return;
	}
	Array args;
	args.push_back(queue);
	queue = Array();
	queued_characters = 0;
	_send_to_editor("cdp_out", args);
}

void GameDevTools::message(uint32_t p_connection, const String &p_text) {
	int at = 0;
	for (; p_text.length() - at > PIECE_CHARACTERS; at += PIECE_CHARACTERS) {
		_queue(p_connection, p_text.substr(at, PIECE_CHARACTERS), GamePage::OUT_MORE);
	}
	_queue(p_connection, at == 0 ? p_text : p_text.substr(at), 0);
}

void GameDevTools::write_file(uint32_t p_connection, const String &p_file, const String &p_old_text, const String &p_new_text, const String &p_action) {
	Array args;
	args.push_back((int64_t)p_connection);
	args.push_back(p_file);
	args.push_back(p_old_text);
	args.push_back(p_new_text);
	args.push_back(p_action);
	_send_to_editor("cdp_write", args);
}

void GameDevTools::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			set_process(true);
			set_process_input(true);
			set_process_mode(PROCESS_MODE_ALWAYS); // A paused game is when one looks.
		} break;
		case NOTIFICATION_PROCESS: {
			if (!EngineDebugger::is_active() && !editor_sink) {
				// The editor is gone, and every client with it (the debugger's connection, or the device link's, ended).
				LocalVector<uint32_t> gone;
				for (const KeyValue<uint32_t, String> &kv : connections) {
					gone.push_back(kv.key);
				}
				for (uint32_t connection : gone) {
					_close(connection);
				}
				return;
			}
			for (const KeyValue<String, GamePage *> &kv : pages) {
				kv.value->poll();
			}
			_flush();
		} break;
	}
}

void GameDevTools::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (swallow_release && button.is_valid() && !button->is_pressed()) {
		swallow_release = false;
		get_viewport()->set_input_as_handled();
		return;
	}
	LocalVector<GamePage *> picking;
	for (const KeyValue<String, GamePage *> &kv : pages) {
		if (kv.value->is_picking()) {
			picking.push_back(kv.value);
		}
	}
	if (picking.is_empty()) {
		return;
	}
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && key->get_keycode() == Key::ESCAPE) {
		for (GamePage *page : picking) {
			page->pick_cancel();
		}
		get_viewport()->set_input_as_handled();
		return;
	}
	const Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null()) {
		return;
	}
	if (button.is_valid() && button->is_pressed()) {
		for (GamePage *page : picking) {
			if (button->get_button_index() == MouseButton::RIGHT) {
				page->pick_cancel();
			} else if (button->get_button_index() == MouseButton::LEFT && page->pick(mouse->get_position())) {
				break;
			}
		}
		swallow_release = true;
	} else {
		for (GamePage *page : picking) {
			page->pick_hover(mouse->get_position());
		}
	}
	get_viewport()->set_input_as_handled(); // The game does not see the pointer while DevTools is picking.
}

void GameDevTools::capture(const String &p_message, const Array &p_args) {
	if (!_admit(p_message, p_args)) {
		return; // The pairing, or a message of an editor that has not proved who it is.
	}
	if (p_message == "cdp_breakpoints") {
		// The conditions of the editor's breakpoints (cdp_evaluate.h), for a game with or without a page open.
		if (!p_args.is_empty() && p_args[0].get_type() == Variant::ARRAY) {
			cdp_set_breakpoint_conditions(p_args[0]);
		}
		return;
	}
	GameDevTools *self = ObjectDB::get_instance<GameDevTools>(singleton);
	if (!self) {
		SceneTree *tree = SceneTree::get_singleton();
		if (p_message != "cdp_open" || !tree || !tree->get_root()) {
			return;
		}
		self = memnew(GameDevTools);
		self->set_name("HtmlUIDevTools");
		singleton = self->get_instance_id();
		// The message arrives while the main loop polls the debugger: the tree is changed afterwards.
		callable_mp((::Node *)tree->get_root(), &::Node::add_child).call_deferred(self, false, ::Node::INTERNAL_MODE_FRONT);
	}
	ERR_FAIL_COND(p_args.is_empty() || p_args[0].get_type() != Variant::INT);
	const uint32_t connection = (uint32_t)(int64_t)p_args[0];
	if (p_message == "cdp_open" && p_args.size() >= 3) {
		self->_close(connection);
		// An export holds one client at a time: a phone's game is not a place to be shared.
#ifdef TOOLS_ENABLED
		const bool single_client = DevToolsPairing::get_singleton().get_source() == DevToolsPairing::SOURCE_PACK;
#else
		const bool single_client = true;
#endif
		if (single_client && !self->connections.is_empty()) {
			self->_queue(connection, String(), GamePage::OUT_CLOSE);
			self->_flush();
			return;
		}
		const String path = p_args[2];
		if (!self->pages.has(path)) {
			self->pages[path] = memnew(GamePage(path, p_args[1], self));
		}
		self->connections[connection] = path;
		self->pages[path]->open(connection);
	} else if (p_message == "cdp_in" && p_args.size() >= 2) {
		GamePage *page = self->_page_of(connection);
		if (page && !page->receive(connection, p_args[1])) {
			self->_queue(connection, String(), GamePage::OUT_CLOSE);
			self->_close(connection);
		}
	} else if (p_message == "cdp_close") {
		self->_close(connection);
	}
	self->_flush(); // Answered now and not with the next frame: a game stopped at a breakpoint draws none.
}

} // namespace HtmlUI
