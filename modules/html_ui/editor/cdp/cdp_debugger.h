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

namespace HtmlUI {

class CdpServer;

// Sources debugging of a running game (board task 671, the spike): what the Debugger domain of Chrome DevTools asks of a game's page is
// answered here in the editor, from the editor's own script debugger (EditorDebuggerNode and its ScriptEditorDebugger, the ones Godot's
// Debugger panel and the debug adapter use), so a stop, a step and a breakpoint are the same ones in both tools. The game's GDScript
// files are the scripts of the Sources panel; a stop is a Debugger.paused with the stack and the scopes of each frame.
//
// A message that is not for the debugger is not taken (handle() answers false) and goes on to the game as before.
class CdpGameDebugger : public Object {
	GDCLASS(CdpGameDebugger, Object);

	struct Client {
		bool enabled = false; // Debugger.enable was sent.
		bool waiting = false; // Page.waitForDebugger came and Runtime.runIfWaitingForDebugger has not: the Debugger.pause of that time is not a pause.
		bool paused = false; // Told Debugger.paused.
		HashSet<String> told; // The scripts (res:// paths) it was told of.
	};
	struct VarRequest {
		uint32_t connection = 0;
		int64_t id = 0;
		int frame = 0;
		int scope = 0;
	};

	CdpServer *server = nullptr;
	HashMap<uint32_t, Client> clients;
	bool connected = false;

	// The stop: the frames of the stack dump, the reason, and the variables of the frames asked for so far (by frame, each a list of
	// [name, scope, value]).
	bool stopped = false;
	bool has_frames = false;
	uint32_t stop_serial = 0;
	String stop_reason;
	Array frames;
	HashMap<int, Array> frame_vars;
	LocalVector<VarRequest> var_requests;
	LocalVector<int> expected_frames; // The frames whose variables were asked for, in the order the answers come.
	int vars_frame = -1; // The frame whose variables are coming now.
	int vars_remaining = 0;
	Array vars_received;

	// The breakpoints the clients set: id to [path, line].
	HashMap<String, Array> breakpoints;
	int breakpoint_serial = 0;

	void _connect();
	void _breaked(bool p_really, bool p_can_debug, const String &p_reason, bool p_has_stackdump);
	void _stack_dump(const Array &p_frames);
	void _stack_frame_vars(int p_count);
	void _stack_frame_var(const Array &p_data);

	void _send(uint32_t p_connection, const Dictionary &p_message);
	void _result(uint32_t p_connection, int64_t p_id, const Dictionary &p_result = Dictionary());
	void _error(uint32_t p_connection, int64_t p_id, const String &p_message);
	void _event(uint32_t p_connection, const String &p_method, const Dictionary &p_params);
	void _event_all(const String &p_method, const Dictionary &p_params);

	static String _url_of(const String &p_path);
	static String _path_of(const String &p_url);
	static String _script_id(const String &p_path) { return "gd:" + p_path; }
	static String _remote_text(const String &p_path);
	static void _list_scripts(const String &p_dir, Vector<String> &r_paths);
	static bool _is_executable_line(const String &p_line);
	Dictionary _script_parsed(const String &p_path) const;
	void _tell_script(uint32_t p_connection, Client &r_client, const String &p_path);
	Dictionary _paused_params(uint32_t p_connection, Client &r_client);
	void _send_paused(uint32_t p_connection);
	void _ensure_vars(int p_frame);
	void _vars_done();
	void _answer_vars(const VarRequest &p_request);
	static Dictionary _remote_object(const Variant &p_value);

public:
	// Takes a message of a client of a game's page. True: answered here, or nothing to send on. r_forward is the text to send to the game when it
	// is not empty (a message the game answers, rewritten or not).
	bool handle(uint32_t p_connection, const Dictionary &p_message, String &r_forward);
	void client_closed(uint32_t p_connection);
	void game_stopped();

	explicit CdpGameDebugger(CdpServer *p_server);
};

} // namespace HtmlUI
