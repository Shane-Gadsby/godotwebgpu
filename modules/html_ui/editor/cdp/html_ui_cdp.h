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

#include "core/templates/hash_map.h"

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

	bool applying_remote_selection = false;
	bool selection_pending = false; // The screen's selection changed since the clients were told.
	int told_source_node = -1;
	uint32_t told_epoch = 0;
	bool remote_pick = false; // A client has the preview's pick mode on.
	bool pick_answered = false; // The click that ends pick mode has already been reported as a node.

	void _send_selection();

	// What the clients know of the document, to tell a reload that changed attributes and text from one that changed the tree: ids stay
	// good across the first, so a client's selection and open nodes survive an edit.
	struct NodeSnapshot {
		bool alive = false;
		bool listed = false; // The node is in the tree the clients are sent.
		uint8_t type = 0;
		bool internal = false;
		StringName tag;
		HtmlUI::NodeId parent = HtmlUI::INVALID_NODE;
		HtmlUI::NodeId next = HtmlUI::INVALID_NODE;
		uint32_t text_hash = 0;
		Vector<String> attributes; // name, value, name, value ... without the editor's mark.
	};
	Vector<NodeSnapshot> snapshot;
	bool snapshot_valid = false;
	uint32_t edit_origin = 0; // The connection whose edit is being written: it is not told its own change again.
	void _take_snapshot(Vector<NodeSnapshot> &r_snapshot);
	bool _same_tree(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new);
	void _send_changes(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new);

	// The CSS half (html_ui_cdp_css.cpp).
	int _own_source_node(HtmlUI::NodeId p_node); // The source element an element of the page is, by its own mark; -1 for one the parser made.
	String _file_text(const String &p_file);

public:
	// CdpPage.
	virtual HtmlView *get_view() override;
	virtual uint32_t get_document_epoch() const override { return epoch; }
	virtual String get_page_url() const override;
	virtual String get_page_title() const override;
	virtual String get_source_outer_html(HtmlUI::NodeId p_node) override;
	virtual HtmlUI::NodeId get_selected_node() override;
	virtual void select_node(HtmlUI::NodeId p_node) override;
	virtual void highlight_node(HtmlUI::NodeId p_node) override;
	virtual void hide_highlight() override;
	virtual void set_inspect_mode(bool p_on) override;
	virtual void session_closed(int p_sessions_left) override;
	virtual void get_sheets(Vector<HtmlUI::CdpSheet> &r_sheets) override;
	virtual Array get_style_sections(HtmlUI::NodeId p_node) override;
	virtual bool get_inline_style(HtmlUI::NodeId p_node, String &r_value, bool &r_has) override;
	virtual bool make_inline_style_edit(HtmlUI::NodeId p_node, const String &p_value, HtmlUI::CdpFileEdit &r_edit, String &r_error) override;
	virtual String apply_file_edits(const Vector<HtmlUI::CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin) override;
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
