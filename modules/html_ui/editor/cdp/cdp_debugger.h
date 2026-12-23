/**************************************************************************/
/*  cdp_debugger.h                                                        */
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

#include "core/object/object.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

class HtmlUICdp;

namespace HtmlUI {

class CdpServer;

// Sources debugging of a running game (board task 671): what the Debugger domain of Chrome DevTools asks of a game's page is answered here
// in the editor, from the editor's own script debugger (EditorDebuggerNode and its ScriptEditorDebugger, the ones Godot's Debugger panel and
// the debug adapter use), so a stop, a step and a breakpoint are the same ones in both tools. The game's GDScript files are the scripts of
// the Sources panel; a stop is a Debugger.paused with the stack and the scopes of each frame.
//
// The values of a frame are read in the game, which is stopped in its debug loop and answers its page's DevTools messages there: the
// scopes are objects the game's console lists (cdp_evaluate.h, "godot-scope:<frame>:<scope>"), `this` of a frame is an object it holds
// for the client, an expression of the Console or a Watch is evaluated there with `godotFrame`, and a member written from the Scope pane
// is set there. This class only knows the stack (the stop's frames) and keeps the editor's debugger and Chrome's in step.
//
// A message that is not for the debugger is not taken (handle() answers false) and goes on to the game as before.
class CdpGameDebugger : public Object {
	GDCLASS(CdpGameDebugger, Object);

public:
	// Tells every game the conditions and logpoints of the breakpoints (a game that starts later gets them with p_session).
	void send_table(int p_session = -1);
	// The lines (1-based) where the engine stops at a breakpoint: the first line of each statement the compiler gives a line marker to (the body of
	// each function, the initial value of a member, the branches of a match). False when the script does not parse or the GDScript module is not built.
	static bool statement_lines(const String &p_source, const String &p_path, HashSet<int> &r_lines);

private:
	struct Client {
		int session = -1; // The game (the debugger panel's tab) its page is in.
		bool enabled = false; // Debugger.enable was sent.
		bool waiting = false; // Page.waitForDebugger came and Runtime.runIfWaitingForDebugger has not: the Debugger.pause of that time is not a pause.
		bool paused = false; // Told Debugger.paused.
		HashSet<String> told; // The scripts (res:// paths) it was told of.
		int64_t this_request = 0; // The id of the question to the game for `this` of each frame, 0 when none is open.
		LocalVector<String> breakpoints; // The ids of the breakpoints it set: Godot takes them back when it leaves.
		bool exceptions_seen = false; // Debugger.setPauseOnExceptions came (the frontend sends its setting when it attaches, which is no change).
		bool exceptions_changed = false; // It changed whether the game stops at an error.
	};
	// What the Debugger panel's "ignore errors" switch of a game was before a client changed it, to give it back when the last of them leaves.
	HashMap<int, bool> ignore_errors_before;
	void _restore_error_breaks(int p_session);

	// What the game's private questions (ids from GAME_ID_BASE up) are for.
	struct Question {
		uint32_t connection = 0;
		uint32_t serial = 0; // The stop it was asked in.
		bool is_this = false; // The `this` of each frame, to finish a Debugger.paused; false: a release whose answer is dropped.
	};

	// A game's stop: the frames of the stack dump and the reason. The variables of a frame stay in the game.
	struct Stop {
		ObjectID debugger; // The ScriptEditorDebugger of the game that the signals below were connected to.
		bool stopped = false;
		bool has_frames = false;
		uint32_t serial = 0;
		String reason;
		Array frames;
	};

	// A breakpoint a client set from DevTools.
	struct Breakpoint {
		String path;
		int line = 0; // 1-based, as Godot's.
		uint32_t connection = 0;
		String condition; // The expression that must be true to stop there, or the message of a logpoint, empty for a plain breakpoint.
		bool log = false; // A logpoint: the condition is the message, and the game never stops there.
	};
	// What the games are told of the conditions: the lines that have no plain breakpoint and so stop only when their conditions say so.
	Array _breakpoint_table() const;

	CdpServer *server = nullptr;
	HtmlUICdp *cdp = nullptr;
	HashMap<uint32_t, Client> clients;
	HashMap<int64_t, Question> questions;
	int64_t question_serial = 0;
	HashMap<int, Stop> stops; // By game: the debugger panel's tab, the session number of html_ui_debugger.h.
	uint32_t stop_counter = 0; // The serial of the next stop of any game: a stop's ids are never those of another.

	HashMap<String, Breakpoint> breakpoints; // By id.
	HashSet<String> godot_had; // "path:line" of the breakpoints Godot had before a client set them: a client does not take those back.
	int breakpoint_serial = 0;

	void _connect(int p_session);
	void _breaked(bool p_really, bool p_can_debug, const String &p_reason, bool p_has_stackdump, int p_session);
	void _end_stop(int p_session, bool p_game_runs);
	void _stack_dump(const Array &p_frames, int p_session);
	void _remove_breakpoint(const String &p_id);
	void _forget_questions(int p_session);
	// Godot's script editor shows a breakpoint in the gutter of its script (and keeps it for a script that is not open), as for one set in the gutter.
	void _show_in_script_editor(const String &p_path, int p_line, bool p_on);

	void _send(uint32_t p_connection, const Dictionary &p_message);
	void _result(uint32_t p_connection, int64_t p_id, const Dictionary &p_result = Dictionary());
	void _error(uint32_t p_connection, int64_t p_id, const String &p_message);
	void _event(uint32_t p_connection, const String &p_method, const Dictionary &p_params);

	static String _url_of(const String &p_path);
	static String _path_of(const String &p_url);
	static String _script_id(const String &p_path) { return "gd:" + p_path; }
	static String _remote_text(const String &p_path);
	static void _list_scripts(const String &p_dir, Vector<String> &r_paths);
	static bool _is_executable_line(const String &p_line);
	// Whether a breakpoint can stop on the line (0-based) of a script: the lines of its statements when the parser reads it, the text's guess when not.
	bool _is_statement_line(const String &p_path, const String &p_text, const Vector<String> &p_lines, int p_line);
	struct Statements {
		String hash; // md5 of the text the lines were found for.
		bool parsed = false;
		HashSet<int> lines; // 1-based.
	};
	HashMap<String, Statements> statements;
	Dictionary _script_parsed(const String &p_path) const;
	void _tell_script(uint32_t p_connection, Client &r_client, const String &p_path);
	Dictionary _paused_params(uint32_t p_connection, Client &r_client, const Stop &p_stop, const Array &p_this);
	void _ask_this(uint32_t p_connection);
	void _send_paused(uint32_t p_connection, const Array &p_this);
	// The frame of a call frame id or scope object id of the client's game's stop ("godot:<serial>:<frame>"), -1 when it is of another stop.
	int _frame_of(const Client &p_client, const String &p_id) const;
	void _to_game(uint32_t p_connection, const Dictionary &p_message);

public:
	// The ids of the private questions to the game: far above what a client counts.
	static constexpr int64_t GAME_ID_BASE = int64_t(1) << 40;

	// Takes a message of a client of a game's page. True: answered here, or nothing to send on. r_forward is the text to send to the game when it
	// is not empty (a message the game answers, rewritten or not).
	bool handle(uint32_t p_connection, int p_session, const Dictionary &p_message, String &r_forward);
	// A text the game sent for a client: true when it is the answer to a question this class asked (and so is not for the client).
	bool take_game_reply(uint32_t p_connection, const String &p_text);
	void client_closed(uint32_t p_connection);
	void game_stopped(int p_session);

	CdpGameDebugger(CdpServer *p_server, HtmlUICdp *p_cdp);
};

} // namespace HtmlUI
