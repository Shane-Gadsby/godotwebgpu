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

#include "cdp_view_page.h"

#include "core/templates/hash_map.h"

namespace HtmlUI {
struct DesignerWrite;
class CdpGameDebugger;
class CdpDeviceLink;
} //namespace HtmlUI

class HtmlUIEditor;

// The UI main screen's end of Chrome DevTools (DESIGN.md, "Chrome DevTools"): owns the listener, answers for the page the screen has
// open, and tells the clients what changed on the screen. Off unless the editor setting network/html_ui_devtools/enable is on; while
// off it holds no socket and the screen does not poll it.
//
// The screen calls document_reloaded(), selection_changed() and pick_toggled() where those happen, poll() once a frame while
// is_listening(), and settings_changed() when the editor settings change.
class HtmlUICdp : public HtmlUI::CdpViewPage, public HtmlUI::CdpRelay {
	HtmlUIEditor *editor = nullptr;
	int failed_port = 0; // The port the listener could not take, so it is not retried until the setting changes.
	// A release export has no remote debugger: it connects to this instead (html_ui_cdp_link.h). Made while the editor setting asks for it.
	HtmlUI::CdpDeviceLink *device_link = nullptr;
	String failed_link; // "address:port" the link could not take, so it is not retried until a setting changes.
	void _link_settings_changed(bool p_listener_enabled);
	String _link_key; // "address:port" the device link listens on, "" when it does not.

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

	uint32_t edit_origin = 0; // The connection whose edit is being written: it is not told its own change again.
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
	String emulation_path; // The page the emulation was asked for.
	uint32_t overlay_reloads = 0; // editor->stats.reloads when the ids the overlays name were last made to follow the page.
	virtual HtmlView *_emulated_view() override;
	virtual void _set_emulated_size(bool p_on, int p_width, int p_height) override;
	virtual void _emulation_asked() override;
	virtual void _emulation_applied() override { _refresh_layout_overlays(); }
	void _refresh_layout_overlays();
	void _prune_overlays();
	void _drop_client(uint32_t p_connection);

	// The games that run with the debugger attached (html_ui_cdp_games.cpp): a game answers for its own pages, and this listener lists them and
	// carries the messages over the debugger's connection.
	struct GameView {
		int session = 0;
		String path; // The HtmlView's node path in the game.
		String document;
	};
	struct GameConnection {
		int session = 0;
		String path;
		String partial; // A long message the game sends in pieces, so far.
	};
	// Which games are believed (view/html_devtools_pairing.h): one that has not proved it holds a token this editor knows has its pages
	// unlisted and its messages dropped, and writes no file. A game the editor ran has the editor's own token in its environment; an export
	// made with the export option html_ui/devtools/enable carries its own, which the editor of the project remembers.
	struct GameTrust {
		enum State {
			ASKED, // cdp_hello is sent.
			CHALLENGED, // cdp_pair is sent.
			PAIRED,
			REFUSED,
		};
		State state = ASKED;
		String token;
		String nonce;
	};
	HashMap<int, GameTrust> game_trust;
	void *game_sink_user = nullptr;
	void (*game_sink)(void *p_user, int p_session, const String &p_message, const Array &p_args) = nullptr;
	void _game_pairing(int p_session, const String &p_message, const Array &p_args);
	void _game_refused(int p_session, const String &p_reason, bool p_warn);

	ObjectID game_debugger; // The debugger plugin that reaches the games.
	Vector<GameView> game_views;
	HashMap<uint32_t, GameConnection> game_connections;
	HtmlUI::CdpGameDebugger *game_sources = nullptr; // Sources debugging of a game's scripts (cdp_debugger.h), made when a client first needs it.
	String _game_target_id(int p_session, const String &p_path) const;
	void _game_send(int p_session, const String &p_message, const Array &p_args);
	void _game_write(const Array &p_args);

public:
	// CdpRelay: the listener's clients of a game's page.
	virtual void get_relay_targets(Vector<Target> &r_targets) override;
	virtual bool relay_open(uint32_t p_connection, const String &p_target) override;
	virtual void relay_receive(uint32_t p_connection, const String &p_text) override;
	virtual void relay_closed(uint32_t p_connection) override;

	// What the debugger plugin hears from a game.
	void set_game_debugger(ObjectID p_debugger) { game_debugger = p_debugger; }
	// Where this editor's messages to the games go instead of the debugger's connection: the tests' stand-in for a device.
	void set_game_sink(void (*p_sink)(void *p_user, int p_session, const String &p_message, const Array &p_args), void *p_user) {
		game_sink = p_sink;
		game_sink_user = p_user;
	}
	// Whether the game of a debugger session has proved it holds one of this editor's tokens.
	bool is_game_paired(int p_session) const;
	// The device link: listens for release exports on p_address (an IP address or "*") and p_port, until stop_device_link(). The editor settings
	// do both (settings_changed()); the tests call them.
	Error start_device_link(const String &p_address, int p_port);
	void stop_device_link();
	HtmlUI::CdpDeviceLink *get_device_link() const { return device_link; }
	// Whether the pairing turned the game of a debugger session away (it holds a token this editor does not know, or did not prove it).
	bool is_game_refused(int p_session) const;
	// The device link (html_ui_cdp_link.h): a release export connected, and went. The link's sessions are numbered from CdpDeviceLink::SESSION_BASE.
	void link_opened(int p_session);
	void link_closed(int p_session, const String &p_why);
	// This editor's own token, which every game it runs has in its environment (GODOT_HTML_UI_DEVTOOLS_TOKEN).
	static String get_editor_token();
	// A token an export carries (the export plugin makes one per debug export with html_ui/devtools/enable), kept for the project.
	static void remember_device_token(const String &p_token);
	// The token whose key id (what a game says of it) this is; "" when this editor holds none.
	static String find_token(const String &p_key_id);
	// A message for a client's page in its game (what relay_receive sends on), for the editor's own questions to the game.
	void game_relay(uint32_t p_connection, const String &p_text);
	void game_views_changed(int p_session, const Array &p_views);
	// The conditions and logpoints of the breakpoints (cdp_debugger.h) to the game of p_session, or to every game with a page.
	void game_table(const Array &p_table, int p_session = -1);
	void game_stopped(int p_session);
	// The "cdp_" messages of a game (game_devtools.h lists them). False: not one of them.
	bool game_message(int p_session, const String &p_message, const Array &p_args);
	// The UI main screen's, or nullptr when there is none.
	static HtmlUICdp *get_singleton();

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
	virtual String apply_dom_edit(const HtmlUI::CdpDomEdit &p_edit, HtmlUI::NodeId &r_result) override;
	virtual String undo_dom_edit(bool p_redo) override;
	virtual HtmlView *get_view() override;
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
	virtual void get_sheets(Vector<HtmlUI::CdpSheet> &r_sheets) override;
	virtual Array get_style_sections(HtmlUI::NodeId p_node) override;
	virtual bool get_inline_style(HtmlUI::NodeId p_node, String &r_value, bool &r_has) override;
	virtual bool make_inline_style_edit(HtmlUI::NodeId p_node, const String &p_value, HtmlUI::CdpFileEdit &r_edit, String &r_error) override;
	virtual String apply_file_edits(const Vector<HtmlUI::CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin) override;
	virtual String edit_node_properties(HtmlUI::NodeId p_node, const Vector<Pair<String, String>> &p_properties, const String &p_action, uint32_t p_origin) override;
	virtual bool get_new_rule_sheet(String &r_key) override;
	virtual void force_pseudo_state(HtmlUI::NodeId p_node, bool p_hover, bool p_active, bool p_focus) override;

	// False in a one-shot command-line run (--import, --export-* ...): nobody can attach to it, so it opens no listener.
	static bool listener_allowed();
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
	virtual ~HtmlUICdp();
};
