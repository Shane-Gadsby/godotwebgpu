/**************************************************************************/
/*  lang_server.h                                                         */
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

#include "project_index.h"

#include "core/io/config_file.h"
#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"

namespace HtmlUI {

// The answer to one request: a result, or an error with a JSON-RPC code.
struct LangServerReply {
	Variant result;
	int error_code = 0; // 0: no error.
	String error_message;

	static LangServerReply ok(const Variant &p_result = Variant()) {
		LangServerReply r;
		r.result = p_result;
		return r;
	}
	static LangServerReply fail(int p_code, const String &p_message) {
		LangServerReply r;
		r.error_code = p_code;
		r.error_message = p_message;
		return r;
	}
};

// A Language Server Protocol 3.17 server for the HTML/CSS dialect (task 286), on top of the language service and the project index
// (DESIGN.md, "Language service and project index"). `godot --headless --html-language-server` speaks it over standard input and output
// with Content-Length framing, the way `--gdscript-format-server` speaks its own much smaller protocol, so Rider, VS Code or any other
// client can use it for .html and .css files.
//
// The class does no input or output: handle_message() takes one decoded JSON-RPC message, flush() finishes a batch of them, and
// take_output() returns what the server wants to send (responses, then notifications). run_stdio() is the transport. That keeps every
// method testable without a process (tests/test_html_ui_language_server.h) and the protocol script drives the real one.
//
// The project is the folder the client names (rootUri or workspaceFolders). The index holds every .html, .htm, .css, .gd and .gdb
// file under it, read from disk, and the text of every buffer the client has open instead of that file's text on disk. It never opens a
// window, loads a scene or reads the editor's settings: the only things read are those files and the root's project.godot, for
// html_ui/components/folder.
//
// Features, and the one function that serves each, so a feature that is built later is one function to fill in:
//   initialize, shutdown, exit                      _initialize(), _shutdown(), handle_message()
//   text sync (incremental)                         _did_open(), _did_change(), _did_close()
//   textDocument/publishDiagnostics                 _diagnostics_for(), flush()
//   textDocument/documentSymbol                     _document_symbol()
//   textDocument/definition, references             _definition(), _references(), _document_highlight()
//   textDocument/prepareRename, rename              _prepare_rename(), _rename()
//   textDocument/hover                              _hover(): the hover card of lang_hover.h (task 280), property facts and symbol counts as the fallback
//   textDocument/completion                         _completion(): context-aware completion of lang_completion.h (task 275)
//   textDocument/formatting, rangeFormatting        _formatting(): the formatter of lang_format.h for .html and .css (task 283)
class LangServer {
public:
	// JSON-RPC and LSP error codes.
	enum ErrorCode {
		ERROR_PARSE = -32700,
		ERROR_INVALID_REQUEST = -32600,
		ERROR_METHOD_NOT_FOUND = -32601,
		ERROR_INVALID_PARAMS = -32602,
		ERROR_INTERNAL = -32603,
		ERROR_SERVER_NOT_INITIALIZED = -32002,
		ERROR_REQUEST_FAILED = -32803,
	};

	// A request is answered with a LangServerReply, a notification gets no answer.
	typedef LangServerReply (LangServer::*RequestHandler)(const Dictionary &p_params);
	typedef void (LangServer::*NotificationHandler)(const Dictionary &p_params);

	struct Buffer {
		String uri;
		String path; // The key in the index: the file's absolute path, or the URI itself for a scheme that is not file:.
		String text;
		int version = 0;
		bool dirty = true; // The text changed since the index last analysed it.
		bool publish_pending = true; // The client has not been sent the diagnostics of this text yet (a request may have analysed it first).
		bool published = false;
		String published_diagnostics; // What the client holds, as JSON, so an unchanged list is not sent again.
	};

private:
	HashMap<String, RequestHandler> requests;
	HashMap<String, NotificationHandler> notifications;

	bool initialized = false;
	bool shutdown_requested = false;
	bool exit_requested = false;
	int exit_code = 0;
	int next_server_request_id = 1;

	// What the client told us.
	bool client_prepare_rename = false;
	bool client_watch_files = false;
	bool client_markdown_hover = true;
	bool client_rename_files = false; // workspace.workspaceEdit: documentChanges with the rename resource operation (a component's file).
	int unresolved_severity = -1; // initializationOptions.unresolvedUsages: -1 off, else a LangSeverity.

	Vector<String> roots; // Absolute folders.
	String components_folder; // Absolute, with the slash.
	Ref<ProjectIndex> index;
	HashMap<String, Buffer> buffers; // By path.
	bool index_changed_elsewhere = false; // A watched file changed: open buffers' unresolved usages may have changed.

	Vector<Variant> outbox;

	void _register(const String &p_method, RequestHandler p_handler);
	void _register_notification(const String &p_method, NotificationHandler p_handler);

	void _send(const Variant &p_message);
	void _send_response(const Variant &p_id, const LangServerReply &p_reply);
	void _notify(const String &p_method, const Dictionary &p_params);
	void _log(int p_type, const String &p_message);

	// Files.
	void _scan_root(const String &p_root, int &r_count);
	void _scan_folder(const String &p_folder, Vector<Ref<LangDocument>> &r_documents, int &r_count);
	void _read_project_config();
	// The [autoload] section of the project.godot that was read, for the names a page's expressions may use (LangExpression).
	String _autoload_file_at(const LangDocument &p_doc, int p_offset) const; // The file of the autoload named at an offset, empty if none.
	void _read_autoloads(const Ref<ConfigFile> &p_project, const String &p_root);
	Ref<LangDocument> _document_for(const String &p_path);
	bool _resolve_document(const Dictionary &p_params, String &r_path, Ref<LangDocument> &r_document, LangServerReply &r_error);
	bool _resolve_position(const Dictionary &p_params, String &r_path, Ref<LangDocument> &r_document, int &r_offset, LangServerReply &r_error);
	void _analyse_dirty();
	String _folder_of(const String &p_path) const;

	// Conversions.
	static Dictionary _position(const Ref<LangDocument> &p_document, int p_offset);
	static Dictionary _range(const Ref<LangDocument> &p_document, const LangRange &p_range);
	Dictionary _location(const String &p_file, const LangRange &p_range);
	String _word(const LangSymbol &p_symbol) const;

	// Diagnostics.
	Array _diagnostics_for(const String &p_path);
	void _publish(Buffer &r_buffer, bool p_force);

	// Notifications.
	void _initialized(const Dictionary &p_params);
	void _exit(const Dictionary &p_params);
	void _did_open(const Dictionary &p_params);
	void _did_change(const Dictionary &p_params);
	void _did_close(const Dictionary &p_params);
	void _did_save(const Dictionary &p_params);
	void _did_change_watched_files(const Dictionary &p_params);
	void _did_change_workspace_folders(const Dictionary &p_params);

	// Requests.
	LangServerReply _initialize(const Dictionary &p_params);
	LangServerReply _shutdown(const Dictionary &p_params);
	LangServerReply _document_symbol(const Dictionary &p_params);
	LangServerReply _definition(const Dictionary &p_params);
	LangServerReply _references(const Dictionary &p_params);
	LangServerReply _document_highlight(const Dictionary &p_params);
	LangServerReply _prepare_rename(const Dictionary &p_params);
	LangServerReply _rename(const Dictionary &p_params);
	LangServerReply _hover(const Dictionary &p_params);
	LangServerReply _completion(const Dictionary &p_params);
	LangServerReply _formatting(const Dictionary &p_params);
	LangServerReply _code_action(const Dictionary &p_params);
	LangServerReply _semantic_tokens(const Dictionary &p_params);
	LangServerReply _workspace_symbol(const Dictionary &p_params);
	LangServerReply _status(const Dictionary &p_params);

	// Hover pieces.
	String _hover_property(const LangPositionInfo &p_info) const;
	String _hover_symbol(const LangSymbol &p_symbol) const;
	String _hover_attribute(const LangPositionInfo &p_info) const;

	static bool _is_renamable(LangSymbolKind p_kind);
	static Vector<LangSymbolKind> _kinds_for(LangSymbolKind p_kind);

public:
	// The location of a file in a URI and the other way: percent decoding, the drive letter of a Windows path, anything that is not a
	// file: URI is kept as it is.
	static String uri_to_path(const String &p_uri);
	static String path_to_uri(const String &p_path);

	// One decoded message from the client (an object; anything else is answered as an invalid request).
	void handle_message(const Variant &p_message);
	// Text that was not JSON.
	void handle_parse_error(const String &p_message);
	// The end of a batch of messages: analyses what changed and publishes diagnostics for it. Cheap when nothing changed.
	void flush();
	// What the server wants to send, in order. Clears the list.
	Vector<Variant> take_output();
	bool is_exit_requested() const { return exit_requested; }
	int get_exit_code() const { return exit_code; }
	Ref<ProjectIndex> get_index() const { return index; }

	// The whole server on standard input and output, until `exit` or the end of the input. The return value is the process exit code
	// LSP asks for: 0 after shutdown then exit, 1 otherwise.
	static int run_stdio();
	static const char *get_help();

	LangServer();
};

} // namespace HtmlUI
