/**************************************************************************/
/*  cdp_evaluate.h                                                        */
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

#include "cdp_protocol.h"

#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "core/variant/variant.h"

// The console's evaluator and object model (DESIGN.md, "Values in the console"): what Runtime.evaluate does with an expression that is
// not one of the five queries, the remote objects it answers with, and what Runtime.getProperties lists under them. The language is
// Godot's own Expression, with the names of CdpScope in scope; an input that is not one Expression is statements (cdp_snippet.h), with
// console variables kept per client. A held object knows where it was read from (Held::owner and Held::key, or Held::parent and key), which
// is the write behind an edit of a value in an opened object (Runtime.callFunctionOn).

namespace HtmlUI {

class CdpSession;
class CdpPage;
class CdpScope;

// What one client holds of the game's values: bounded, per client, gone with the session.
struct CdpEvalState {
	static constexpr int MAX_HELD = 512; // Objects a client can hold; the oldest is forgotten first.
	static constexpr int MAX_LISTED = 2000; // Entries of an Array or a Dictionary Runtime.getProperties lists.
	static constexpr int MAX_SELECTED = 5; // $0 to $4.
	static constexpr int MAX_VARS = 100; // Console variables.
	static constexpr int MAX_AWAITS = 8; // Inputs waiting at once.
	static constexpr double AWAIT_SECONDS = 10.0; // How long an input waits for its signal.

	struct Held {
		Variant value;
		String group; // The objectGroup it was made in ("console", "completion", "live-expression" or none).
		// Where it was read from, for the edit of a value in place: the object and the property name, or the held list or object and the
		// name of the row. A value of a built-in type (a Vector2) is written back there after one of its parts is changed.
		ObjectID owner;
		String parent; // The id of the held value this was a row of.
		String key;
	};
	HashMap<String, Held> held; // "obj:N"
	Vector<String> order; // Oldest first.
	int next_object = 1;
	Variant last_result; // $_
	Vector<int64_t> selected; // The protocol ids of the elements selected in Elements before the current one, most recent first: $1 to $4.
	ObjectID scope; // The CdpScope that is the base of every expression, made when first needed.
	Dictionary vars; // The console's variables (`var x = 5` at the top of an input): name -> value, bounded.
	Vector<ObjectID> awaits; // The inputs that wait for a signal (CdpAwait).
	double await_seconds = AWAIT_SECONDS; // A test makes it short.
	int frame_level = 0; // The stack frame of a stopped game an input reads its names from (Debugger.evaluateOnCallFrame sends it as godotFrame), 0 the top.

	~CdpEvalState();
};

// Runtime.evaluate, for the text that is not one of the queries of cdp_console.cpp. p_params are the command's parameters.
void cdp_evaluate_expression(CdpSession &p_session, const Dictionary &p_params, const String &p_text, CdpResponse &r_response);
// Runtime.getProperties for an id this file made ("obj:N"); false when the id is not one the client holds.
bool cdp_evaluate_properties(CdpSession &p_session, const Dictionary &p_params, const String &p_object_id, Array &r_result, Array &r_internal);
bool cdp_evaluate_holds(CdpSession &p_session, const String &p_object_id);
// Runtime.releaseObject and releaseObjectGroup.
void cdp_evaluate_release(CdpSession &p_session, const String &p_object_id);
void cdp_evaluate_release_group(CdpSession &p_session, const String &p_group);
// The Elements panel selected an element (DOM.setInspectedNode): $1 to $4 remember what was selected before.
void cdp_evaluate_note_selection(CdpSession &p_session, int64_t p_node_id);
// A value as the protocol's remote object. p_group: the objectGroup to hold it in. p_preview: with a preview of its first members.
Dictionary cdp_remote_object(CdpSession &p_session, const Variant &p_value, const String &p_group, bool p_preview);
// The error answer of an evaluation: the result is the error, and exceptionDetails says it was thrown.
void cdp_evaluate_throws(CdpResponse &r_response, const String &p_class, const String &p_message, int p_line = 0, int p_column = 0);
// Once a frame while a client is listening: the inputs that wait for a signal and have waited too long are answered.
void cdp_evaluate_tick(CdpSession &p_session);

// A scope of a frame of a game stopped at a breakpoint (board task 671), as Runtime.getProperties lists it: scope 0 the locals, 1 the members of
// the frame's object, 2 the globals. False when the game is not stopped or has no such frame. The values are held for the client, in the
// group "godot-scope": an object, a list or a Vector2 in it is opened as in the console, and a member can be edited.
bool cdp_evaluate_frame_scope(CdpSession &p_session, int p_frame, int p_scope, Array &r_result);

// The conditions and logpoints of the editor's breakpoints (cdp_debugger.h tells them with "cdp_breakpoints"): rows of {path, line, entries:
// [{log, text}]}. A line that has a row stops only when an entry's condition is true, a logpoint writes to the console and never stops, and a
// line that has none stops as before. An empty table takes the check off the game's script debugger.
void cdp_set_breakpoint_conditions(const Array &p_table);

// Runtime.compileScript, Runtime.globalLexicalScopeNames, Runtime.callFunctionOn, and the two methods of the editor's debugger bridge:
// Godot.frameThis {frames} (the `this` of each of the first frames of a stopped game as remote objects) and Godot.setFrameVariable {frame,
// scopeNumber, variableName, newValue} (what Debugger.setVariableValue becomes: a member is written, a local or a global is refused).
void cdp_register_evaluate(CdpMethodTable &r_methods);

} // namespace HtmlUI
