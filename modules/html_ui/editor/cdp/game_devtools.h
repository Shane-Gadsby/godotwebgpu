/**************************************************************************/
/*  game_devtools.h                                                       */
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

#include "core/object/object_id.h"
#include "scene/main/node.h"

class CanvasLayer;
class HtmlElement;
class HtmlUILayoutOverlay;

// Chrome DevTools on a running game (DESIGN.md, "Chrome DevTools on a running game"): the half that runs in the game. The editor's listener
// lists the game's HtmlViews beside the page of the UI main screen and carries each client's messages here over the debugger's connection, so
// the game opens no socket, and every domain answers from the page itself, in the process it is in.
//
// Messages of the editor (the "html_ui" capture, after "html_ui:"):
//   cdp_hello []                                                the editor asks to pair (view/html_devtools_pairing.h)
//   cdp_pair [proof]                                            its answer to the game's challenge
//   cdp_open [connection, target id, node path of the view]     a client attached
//   cdp_in [connection, text]                                   one protocol message of it
//   cdp_close [connection]                                      it left
// and of the game:
//   cdp_challenge [key id, nonce], cdp_paired [ok, proof or reason], cdp_unavailable [reason]   the pairing
//   cdp_out [[connection, text, flags], ...]                    OUT_* below; a long message comes in pieces
//   cdp_write [connection, file, old text, new text, action]    a style sheet edit, to be written to the file when it still says the old text
//
// Nothing but the pairing is answered until the editor has proved it holds the game's token, and the game never writes a file: an edit goes
// to the editor, which owns the project's files.
//
// Needs this code in the game: the binary Run Project starts (the editor's) has it, and so has a debug export template built with
// html_ui_device_devtools (the default); a release template has none of it. An export has it switched on by the export option
// html_ui/devtools/enable, which puts the token in its pack.

namespace HtmlUI {

// One HtmlView of the game, by its node path: a view that comes back at the same path (the scene was loaded again) is the same page, and the
// clients get its new document.
class GamePage : public CdpViewPage {
public:
	static constexpr int OUT_MORE = 1; // The message goes on in the next piece.
	static constexpr int OUT_CLOSE = 2; // Not a message: the client is to be dropped.
	// Takes a message the page has for a client (text, flags), and an edit of a file for the editor.
	class Output {
	public:
		virtual ~Output() {}
		virtual void message(uint32_t p_connection, const String &p_text) = 0;
		virtual void write_file(uint32_t p_connection, const String &p_file, const String &p_old_text, const String &p_new_text, const String &p_action) = 0;
	};

private:
	String path;
	Output *output = nullptr;
	ObjectID view_id;
	NodeId selected = INVALID_NODE;
	uint32_t selected_generation = 0;

	// The document the clients were told of.
	ObjectID told_view;
	uint32_t told_view_epoch = 0;
	uint64_t told_version = 0;
	bool syncing = false;
	uint64_t next_sync_usec = 0;
	uint64_t next_css_usec = 0;
	void _new_document();

	// The text of the files a <style> element's sheet is in, as the edits made so far leave them.
	HashMap<String, String> texts;
	struct StyleRange { // The text of the nth <style> element of a file.
		int begin = 0;
		int end = 0;
	};
	static void _get_style_ranges(const String &p_text, Vector<StyleRange> &r_ranges);
	static int _find_style(const String &p_text, const Vector<StyleRange> &p_ranges, const String &p_sheet_text, int p_expected);
	// Gives every view of the game the new text of a style sheet file, or of the <style> elements of a page.
	String _apply_text(const String &p_file, const String &p_old, const String &p_new);

	// What the clients did, for Ctrl+Z in DevTools.
	struct Done {
		enum Kind {
			TEXT, // A file's text.
			ATTRIBUTE,
			LEAF, // The value of a text or comment node.
			MARKUP, // Nodes in one place replaced with markup.
			MOVE,
		};
		Kind kind = TEXT;
		String file; // TEXT. ATTRIBUTE: the name.
		String old_text, new_text;
		bool had = true, has = true; // ATTRIBUTE.
		int64_t node = 0; // ATTRIBUTE, LEAF, MOVE.
		int64_t parent = 0, before = 0; // MARKUP: where. MOVE: where the node was.
		Vector<int64_t> nodes; // MARKUP: what is there now; old_text is what was.
	};
	Vector<Vector<Done>> done, undone; // Steps, last last.
	void _note(const Vector<Done> &p_step);
	String _set_attribute(NodeId p_node, const String &p_name, bool p_has, const String &p_value, Vector<Done> &r_step);
	String _replace(NodeId p_parent, NodeId p_before, const Vector<NodeId> &p_nodes, const String &p_markup, Vector<NodeId> &r_nodes, String &r_removed);
	void _place(NodeId p_node, NodeId p_parent, NodeId p_before);
	String _swap(Done &r_done); // Undoes it, and turns it into what undoes that.

	// Layout overlays.
	struct ClientOverlays {
		uint32_t connection = 0;
		Vector<CdpGridOverlay> grids;
		Vector<CdpFlexOverlay> flexes;
	};
	Vector<ClientOverlays> overlays;
	ObjectID overlay_layer;
	ObjectID overlay_control;
#ifdef TOOLS_ENABLED
	uint64_t next_overlay_usec = 0; // Overlays are drawn only in tool builds (_update_overlays).
#endif
	ClientOverlays &_client_overlays(uint32_t p_connection);
	void _update_overlays(bool p_force);

	bool picking = false;

	static void _server_output(void *p_userdata, uint32_t p_connection, const String &p_text);

protected:
	virtual bool _ids_have_generations() const override { return true; }
	virtual void _ids_stale() override;

public:
	GamePage(const String &p_path, const String &p_target_id, Output *p_output);
	virtual ~GamePage();

	const String &get_path() const { return path; }
	int get_session_count() const { return server.get_session_count(); }
	void open(uint32_t p_connection);
	// False: the client is to be dropped.
	bool receive(uint32_t p_connection, const String &p_text);
	void close(uint32_t p_connection);
	// Once a frame while a client is attached.
	void poll();
	// Tells the clients what the game did to the page since they were told last.
	void sync();

	// The pick mode: the pointer over the game chooses an element of this page.
	bool is_picking() const { return picking; }
	void pick_hover(const Point2 &p_window_point);
	bool pick(const Point2 &p_window_point); // False: no element of this page is there.
	void pick_cancel();

	// CdpPage.
	virtual HtmlView *get_view() override;
	virtual String get_page_url() const override;
	virtual String get_page_title() const override;
	virtual String get_source_outer_html(NodeId p_node) override { return String(); } // What is in the page now, which its file may not say.
	virtual String get_file_text(const String &p_file) override;
	virtual NodeId get_selected_node() override;
	virtual void select_node(NodeId p_node) override;
	virtual void highlight_node(NodeId p_node, const CdpHighlightStyle &p_style) override;
	virtual void hide_highlight() override;
	virtual void set_inspect_mode(bool p_on) override;
	virtual void get_sheets(Vector<CdpSheet> &r_sheets) override;
	virtual Array get_style_sections(NodeId p_node) override;
	virtual bool get_inline_style(NodeId p_node, String &r_value, bool &r_has) override;
	virtual bool make_inline_style_edit(NodeId p_node, const String &p_value, CdpFileEdit &r_edit, String &r_error) override;
	virtual String apply_file_edits(const Vector<CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin) override;
	virtual String edit_node_properties(NodeId p_node, const Vector<Pair<String, String>> &p_properties, const String &p_action, uint32_t p_origin) override;
	virtual String apply_dom_edit(const CdpDomEdit &p_edit, NodeId &r_result) override;
	virtual String undo_dom_edit(bool p_redo) override;
	virtual bool get_new_rule_sheet(String &r_key) override;
	virtual void force_pseudo_state(NodeId p_node, bool p_hover, bool p_active, bool p_focus) override;
	virtual void set_grid_overlays(uint32_t p_connection, const Vector<CdpGridOverlay> &p_overlays) override;
	virtual void set_flex_overlays(uint32_t p_connection, const Vector<CdpFlexOverlay> &p_overlays) override;
	virtual void clear_overlays(uint32_t p_connection) override;
	virtual String get_console_notice() override;
	virtual uint32_t get_reload_count() const override { return epoch; }
	virtual bool console_runs_expressions() const override { return true; }
	virtual CdpOutputLog *get_output_log() override;
	virtual void session_closed(uint32_t p_connection, int p_sessions_left) override;
};

// Lives in the game's root window while a client is attached: the pages, the pointer for the pick mode, and the messages to the editor.
class GameDevTools : public ::Node, public GamePage::Output {
	GDCLASS(GameDevTools, ::Node);

	static ObjectID singleton;
	HashMap<String, GamePage *> pages;
	HashMap<uint32_t, String> connections; // The page each client is on.
	Array queue; // Pieces for the next cdp_out.
	int queued_characters = 0;
	bool swallow_release = false;
	typedef void (*EditorSink)(const String &p_message, const Array &p_args);
	static EditorSink editor_sink;
	static void _send_to_editor(const String &p_message, const Array &p_args);
	// The pairing messages. True: the message is for the pages, which only a paired editor's is.
	static bool _admit(const String &p_message, const Array &p_args);
	static void _drop_clients(); // The editor asks to pair again: whoever was attached is let go.

	GamePage *_page_of(uint32_t p_connection);
	void _close(uint32_t p_connection);
	void _queue(uint32_t p_connection, const String &p_text, int p_flags);
	void _flush();

protected:
	void _notification(int p_what);

public:
	virtual void message(uint32_t p_connection, const String &p_text) override;
	virtual void write_file(uint32_t p_connection, const String &p_file, const String &p_old_text, const String &p_new_text, const String &p_action) override;
	virtual void input(const Ref<InputEvent> &p_event) override;

	// A message of the editor that begins with "cdp_".
	static void capture(const String &p_message, const Array &p_args);

	// Where the game's messages to the editor go: the remote debugger, or p_sink when there is one (the tests' stand-in for the editor, and the
	// device link of a release export, view/html_devtools_link.h).
	static void set_editor_sink(EditorSink p_sink);
	// The device link's connection to the editor ended: whoever was attached is let go, the pairing starts again, and the messages stop.
	static void editor_gone();
	virtual ~GameDevTools();
};

} // namespace HtmlUI
