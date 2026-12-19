/**************************************************************************/
/*  html_ui_cdp.h                                                         */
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

#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_tree_diff.h"

#include "core/templates/hash_map.h"

namespace HtmlUI {
struct DesignerWrite;
}

class HtmlUIEditor;

// The UI main screen's end of Chrome DevTools (DESIGN.md, "Chrome DevTools"): owns the listener, answers for the page the screen has
// open, and tells the clients what changed on the screen. Off unless the editor setting network/html_ui_devtools/enable is on; while
// off it holds no socket and the screen does not poll it.
//
// The screen calls document_reloaded(), selection_changed() and pick_toggled() where those happen, poll() once a frame while
// is_listening(), and settings_changed() when the editor settings change.
class HtmlUICdp : public HtmlUI::CdpPage {
	HtmlUIEditor *editor = nullptr;
	HtmlUI::CdpServer server;
	uint32_t epoch = 1;
	int failed_port = 0; // The port the listener could not take, so it is not retried until the setting changes.

	// Which node of the page is which element of the source (the data-hu-n attribute), for the current document.
	HashMap<int, HtmlUI::NodeId> dom_by_source;
	bool map_valid = false;
	void _rebuild_map();
	HtmlUI::NodeId _dom_node_for_source(int p_source_node);
	int _source_node_for(HtmlUI::NodeId p_node);

	// What the preview was loaded from: an edit is a patch of the source the page has now, so the source and the tree the marks index must be
	// the ones the preview shows. And the text and comment nodes of the page by where they begin in the source (the preview's text has the
	// marks in it, which shift every offset after them).
	String loaded_source;
	Vector<int> mark_at; // Where each mark was put in the source, and how long it is, in document order.
	Vector<int> mark_length;
	HashMap<int, int> leaf_by_begin; // The source tree's text and comment nodes by the offset they begin at.
	void _rebuild_marks();
	int _source_offset(int p_marked_offset);

	bool applying_remote_selection = false;
	bool selection_pending = false; // The screen's selection changed since the clients were told.
	int64_t told_node_id = 0; // The node of the selection the clients were last told.
	uint32_t told_epoch = 0;
	bool remote_pick = false; // A client has the preview's pick mode on.
	bool pick_answered = false; // The click that ends pick mode has already been reported as a node.

	void _send_selection();

	// The numbers the protocol names nodes by (CdpPage::node_to_id): one per node a client has been told of, kept through every reload that
	// can match the old tree to the new one.
	Vector<int64_t> id_by_node;
	HashMap<int64_t, HtmlUI::NodeId> node_by_id;
	int64_t next_id = 1;
	void _forget_ids();

	// What the clients know of the document, to tell a reload that changed attributes and text from one that changed the tree: ids stay
	// good across the first, so a client's selection and open nodes survive an edit.
	typedef HtmlUI::CdpNodeSnapshot NodeSnapshot;
	Vector<NodeSnapshot> snapshot;
	bool snapshot_valid = false;
	uint32_t edit_origin = 0; // The connection whose edit is being written: it is not told its own change again.
	void _take_snapshot(Vector<NodeSnapshot> &r_snapshot);
	void _send_changes(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new, const HtmlUI::CdpTreeDiff *p_diff);
	void _send_structure(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new, const HtmlUI::CdpTreeDiff &p_diff);

	// The CSS half (html_ui_cdp_css.cpp).
	int _own_source_node(HtmlUI::NodeId p_node); // The source element an element of the page is, by its own mark; -1 for one the parser made.
	String _file_text(const String &p_file);
	String _commit_writes(const Vector<HtmlUI::DesignerWrite> &p_writes, const String &p_action, uint32_t p_origin, int p_select_offset);
	String _apply_edits(const Vector<HtmlUI::CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin, int p_select_offset);

	// The DOM half (html_ui_cdp_dom.cpp): the changes of the Elements panel as patches of the source, and the undo of them.
	struct DoneAction {
		int history = 0;
		double timestamp = 0;
		String name;
		int stack_size = 0;
		uint64_t version = 0;
	};
	Vector<DoneAction> done_actions; // What clients changed and the editor's history still has on top, last last.
	Vector<DoneAction> undone_actions;
	void _note_commit();
	void _keep_caret_on_selection();
	String _check_editable();
	int _source_leaf_for(HtmlUI::NodeId p_node);
	String _edit_attributes(const HtmlUI::CdpDomEdit &p_edit, Vector<HtmlUI::SourceEdit> &r_edits);
	String _edit_text(const HtmlUI::CdpDomEdit &p_edit, Vector<HtmlUI::SourceEdit> &r_edits);
	String _edit_rename(const HtmlUI::CdpDomEdit &p_edit, Vector<HtmlUI::SourceEdit> &r_edits, int &r_select);
	String _edit_outer_html(const HtmlUI::CdpDomEdit &p_edit, Vector<HtmlUI::SourceEdit> &r_edits, int &r_select);
	String _edit_remove(const HtmlUI::CdpDomEdit &p_edit, Vector<HtmlUI::SourceEdit> &r_edits);
	String _edit_move(const HtmlUI::CdpDomEdit &p_edit, Vector<HtmlUI::SourceEdit> &r_edits, int &r_select);
	HtmlUI::NodeId _dom_node_at_start_tag(int p_offset);

	// Layout overlays and emulation (html_ui_cdp_emulation.cpp).
	struct ClientOverlays {
		uint32_t connection = 0;
		Vector<HtmlUI::CdpGridOverlay> grids;
		Vector<HtmlUI::CdpFlexOverlay> flexes;
	};
	Vector<ClientOverlays> client_overlays; // In the order the clients last asked, last last.
	struct ClientEmulation {
		uint32_t connection = 0;
		uint64_t serials[7] = {}; // When the client last changed each setting (EMULATED_*): the later one has a setting both ask for.
		HtmlUI::CdpEmulation state;
	};
	Vector<ClientEmulation> emulations;
	uint64_t emulation_serial = 0;
	String emulation_path; // The page the emulation was asked for.
	// What the preview had before a client touched a setting, to put back: the view's own preferences and its device pixel ratio.
	bool applied[7] = {};
	int baseline[7] = {};
	float baseline_ratio = 0;
	uint32_t overlay_reloads = 0; // editor->stats.reloads when the ids the overlays name were last made to follow the page.
	enum { EMULATED_SCHEME,
		EMULATED_MOTION,
		EMULATED_CONTRAST,
		EMULATED_FORCED,
		EMULATED_VISION,
		EMULATED_RATIO,
		EMULATED_SIZE,
		EMULATED_COUNT };
	static int64_t _emulated_value(const HtmlUI::CdpEmulation &p_state, int p_setting);
	void _apply_emulation();
	void _refresh_layout_overlays();
	void _prune_overlays();
	void _drop_client(uint32_t p_connection);

public:
	// What the screen draws for the clients' grid and flex overlays: the elements as source tree nodes (the Layout pane's own numbers),
	// and the settings of the client that asked last.
	struct LayoutItem {
		int node = -1;
		bool has_color = false;
		Color color;
	};
	struct LayoutRequest {
		Vector<LayoutItem> grids;
		Vector<LayoutItem> flexes;
		bool has_settings = false;
		int line_labels = 1;
		bool track_sizes = false;
		bool area_names = false;
		bool extend_lines = false;
	};
	void get_layout_request(LayoutRequest &r_request);

	// CdpPage.
	virtual int64_t node_to_id(HtmlUI::NodeId p_node) override;
	virtual bool id_to_node(int64_t p_id, HtmlUI::NodeId &r_node) override;
	virtual String apply_dom_edit(const HtmlUI::CdpDomEdit &p_edit, HtmlUI::NodeId &r_result) override;
	virtual String undo_dom_edit(bool p_redo) override;
	virtual HtmlView *get_view() override;
	virtual uint32_t get_document_epoch() const override { return epoch; }
	virtual String get_page_url() const override;
	virtual String get_page_title() const override;
	virtual String get_source_outer_html(HtmlUI::NodeId p_node) override;
	virtual String get_file_text(const String &p_file) override { return _file_text(p_file); }
	virtual HtmlUI::NodeId get_selected_node() override;
	virtual void select_node(HtmlUI::NodeId p_node) override;
	virtual void highlight_node(HtmlUI::NodeId p_node, const HtmlUI::CdpHighlightStyle &p_style) override;
	virtual void hide_highlight() override;
	virtual void set_inspect_mode(bool p_on) override;
	virtual void session_closed(uint32_t p_connection, int p_sessions_left) override;
	virtual String get_console_notice() override;
	virtual uint32_t get_reload_count() const override;
	virtual void set_grid_overlays(uint32_t p_connection, const Vector<HtmlUI::CdpGridOverlay> &p_overlays) override;
	virtual void set_flex_overlays(uint32_t p_connection, const Vector<HtmlUI::CdpFlexOverlay> &p_overlays) override;
	virtual void clear_overlays(uint32_t p_connection) override;
	virtual HtmlUI::CdpEmulation get_emulation(uint32_t p_connection) override;
	virtual void set_emulation(uint32_t p_connection, const HtmlUI::CdpEmulation &p_emulation) override;
	virtual void get_sheets(Vector<HtmlUI::CdpSheet> &r_sheets) override;
	virtual Array get_style_sections(HtmlUI::NodeId p_node) override;
	virtual bool get_inline_style(HtmlUI::NodeId p_node, String &r_value, bool &r_has) override;
	virtual bool make_inline_style_edit(HtmlUI::NodeId p_node, const String &p_value, HtmlUI::CdpFileEdit &r_edit, String &r_error) override;
	virtual String apply_file_edits(const Vector<HtmlUI::CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin) override;
	virtual String edit_node_properties(HtmlUI::NodeId p_node, const Vector<Pair<String, String>> &p_properties, const String &p_action, uint32_t p_origin) override;
	virtual bool get_new_rule_sheet(String &r_key) override;
	virtual void force_pseudo_state(HtmlUI::NodeId p_node, bool p_hover, bool p_active, bool p_focus) override;

	// Starts, restarts or stops the listener to match the editor settings.
	void settings_changed();
	bool is_listening() const { return server.is_listening(); }
	void poll();

	// What happened on the screen.
	void document_reloaded();
	void selection_changed();
	void pick_toggled(bool p_on);

	// For the tests: {listening, port, sessions, connections, target_id}.
	Dictionary get_state() const;

	explicit HtmlUICdp(HtmlUIEditor *p_editor);
};
