/**************************************************************************/
/*  lang_server.cpp                                                       */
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

#include "lang_server.h"

#include "../style/css_values.h"
#include "lang_catalog.h"
#include "lang_completion.h"
#include "lang_dialect.h"
#include "lang_docs.h"
#include "lang_expression.h"
#include "lang_format.h"
#include "lang_hover.h"
#include "lang_ide_files.h"
#include "lang_navigation.h"
#include "lang_problems.h"
#include "lang_structure.h"

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/logger.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/semaphore.h"
#include "core/os/thread.h"

#include <cstdio>
#include <cstdlib>
#ifdef WINDOWS_ENABLED
#include <fcntl.h>
#include <io.h>
#endif

namespace HtmlUI {

// ---- Helpers ----

namespace {

// Folders the scan does not enter, besides every folder that starts with a dot and every folder that holds a .gdignore.
bool _is_skipped_folder(const String &p_name) {
	return p_name == "node_modules";
}

// A file bigger than this is not indexed: nobody writes a stylesheet of 4 MiB by hand, and one minified bundle should not stall the scan.
const int64_t MAX_INDEXED_FILE_SIZE = 4 * 1024 * 1024;
const int MAX_INDEXED_FILES = 20000;

Dictionary _dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

Array _array(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
}

String _string(const Variant &p_value) {
	return p_value.get_type() == Variant::STRING ? String(p_value) : String();
}

bool _is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

// A JSON number is a float once it has been parsed; an id goes back out as the integer it came in as.
Variant _normalise_id(const Variant &p_id) {
	if (p_id.get_type() == Variant::FLOAT) {
		const double d = p_id;
		if (d == Math::floor(d) && Math::abs(d) < 9007199254740992.0) {
			return (int64_t)d;
		}
	}
	return p_id;
}

String _kind_name(LangSymbolKind p_kind) {
	switch (p_kind) {
		case SYMBOL_CLASS:
			return "class";
		case SYMBOL_ID:
			return "id";
		case SYMBOL_CUSTOM_PROPERTY:
			return "custom property";
		case SYMBOL_KEYFRAMES:
			return "keyframes";
		case SYMBOL_FONT_FAMILY:
			return "font family";
		case SYMBOL_COMPONENT:
			return "component";
		case SYMBOL_HANDLER:
			return "handler";
		case SYMBOL_MODEL:
			return "model path";
		case SYMBOL_MEMBER:
			return "script member";
		case SYMBOL_SLOT:
			return "slot";
		case SYMBOL_PATH:
			return "file";
		default:
			return "symbol";
	}
}

String _kind_code(LangSymbolKind p_kind) {
	return _kind_name(p_kind).replace(" ", "-");
}

int _lsp_severity(LangSeverity p_severity) {
	switch (p_severity) {
		case SEVERITY_ERROR:
			return 1;
		case SEVERITY_WARNING:
			return 2;
		case SEVERITY_INFORMATION:
			return 3;
		default:
			return 4;
	}
}

// LSP SymbolKind numbers.
int _lsp_symbol_kind(LangOutlineKind p_kind) {
	switch (p_kind) {
		case OUTLINE_ELEMENT:
			return 8; // Field
		case OUTLINE_COMPONENT:
			return 5; // Class
		case OUTLINE_STYLE_RULE:
			return 23; // Struct
		case OUTLINE_AT_RULE:
			return 3; // Namespace
		case OUTLINE_KEYFRAMES:
			return 24; // Event
		case OUTLINE_FONT_FACE:
			return 11; // Interface
		case OUTLINE_PROPERTY:
			return 7; // Property
		case OUTLINE_CUSTOM_PROPERTY:
			return 13; // Variable
		case OUTLINE_SCRIPT_FUNCTION:
			return 12; // Function
		default:
			return 7;
	}
}

String _strip_markdown(const String &p_text) {
	return p_text.replace("**", "").replace("`", "");
}

} // namespace

// ---- URIs ----

String LangServer::uri_to_path(const String &p_uri) {
	if (!p_uri.begins_with("file://")) {
		return p_uri;
	}
	String path = p_uri.substr(7);
	const int slash = path.find_char('/');
	if (slash > 0) {
		path = path.substr(slash); // file://localhost/x
	} else if (slash < 0) {
		return String();
	}
	path = path.uri_decode();
	if (path.length() >= 3 && path[0] == '/' && path[2] == ':') {
		path = path.substr(1); // /C:/dir on Windows.
	}
	return path.simplify_path();
}

String LangServer::path_to_uri(const String &p_path) {
	const bool is_file = p_path.begins_with("/") || (p_path.length() >= 3 && p_path[1] == ':' && p_path[2] == '/');
	if (!is_file) {
		return p_path; // A URI of another scheme was the key.
	}
	String encoded;
	const CharString utf8 = p_path.utf8();
	for (int i = 0; i < utf8.length(); i++) {
		const uint8_t c = utf8[i];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~' || c == '/' || c == ':') {
			encoded += String::chr(c);
		} else {
			encoded += vformat("%%%02X", c);
		}
	}
	return p_path.begins_with("/") ? "file://" + encoded : "file:///" + encoded;
}

// ---- Construction and plumbing ----

void LangServer::_register(const String &p_method, RequestHandler p_handler) {
	requests[p_method] = p_handler;
}

void LangServer::_register_notification(const String &p_method, NotificationHandler p_handler) {
	notifications[p_method] = p_handler;
}

LangServer::LangServer() {
	index.instantiate();

	_register("initialize", &LangServer::_initialize);
	_register("shutdown", &LangServer::_shutdown);
	_register("textDocument/documentSymbol", &LangServer::_document_symbol);
	_register("textDocument/definition", &LangServer::_definition);
	_register("textDocument/declaration", &LangServer::_definition);
	_register("textDocument/references", &LangServer::_references);
	_register("textDocument/documentHighlight", &LangServer::_document_highlight);
	_register("textDocument/prepareRename", &LangServer::_prepare_rename);
	_register("textDocument/rename", &LangServer::_rename);
	_register("textDocument/hover", &LangServer::_hover);
	_register("textDocument/completion", &LangServer::_completion);
	_register("textDocument/formatting", &LangServer::_formatting);
	_register("textDocument/codeAction", &LangServer::_code_action);
	_register("textDocument/semanticTokens/full", &LangServer::_semantic_tokens);
	_register("textDocument/semanticTokens/range", &LangServer::_semantic_tokens);
	_register("workspace/symbol", &LangServer::_workspace_symbol);
	_register("textDocument/rangeFormatting", &LangServer::_formatting);
	_register("godotHtml/status", &LangServer::_status);

	_register_notification("initialized", &LangServer::_initialized);
	_register_notification("exit", &LangServer::_exit);
	_register_notification("textDocument/didOpen", &LangServer::_did_open);
	_register_notification("textDocument/didChange", &LangServer::_did_change);
	_register_notification("textDocument/didClose", &LangServer::_did_close);
	_register_notification("textDocument/didSave", &LangServer::_did_save);
	_register_notification("workspace/didChangeWatchedFiles", &LangServer::_did_change_watched_files);
	_register_notification("workspace/didChangeWorkspaceFolders", &LangServer::_did_change_workspace_folders);
}

void LangServer::_send(const Variant &p_message) {
	outbox.push_back(p_message);
}

void LangServer::_send_response(const Variant &p_id, const LangServerReply &p_reply) {
	Dictionary message;
	message["jsonrpc"] = "2.0";
	message["id"] = p_id;
	if (p_reply.error_code != 0) {
		Dictionary error;
		error["code"] = p_reply.error_code;
		error["message"] = p_reply.error_message;
		message["error"] = error;
	} else {
		message["result"] = p_reply.result;
	}
	_send(message);
}

void LangServer::_notify(const String &p_method, const Dictionary &p_params) {
	Dictionary message;
	message["jsonrpc"] = "2.0";
	message["method"] = p_method;
	message["params"] = p_params;
	_send(message);
}

// p_type: 1 error, 2 warning, 3 info, 4 log.
void LangServer::_log(int p_type, const String &p_message) {
	Dictionary params;
	params["type"] = p_type;
	params["message"] = p_message;
	_notify("window/logMessage", params);
}

Vector<Variant> LangServer::take_output() {
	Vector<Variant> out = outbox;
	outbox.clear();
	return out;
}

void LangServer::handle_parse_error(const String &p_message) {
	LangServerReply reply = LangServerReply::fail(ERROR_PARSE, p_message);
	_send_response(Variant(), reply);
}

void LangServer::handle_message(const Variant &p_message) {
	if (p_message.get_type() != Variant::DICTIONARY) {
		_send_response(Variant(), LangServerReply::fail(ERROR_INVALID_REQUEST, "A message must be a JSON object (batches are not supported)."));
		return;
	}
	const Dictionary message = p_message;
	if (!message.has("method")) {
		return; // A response to a request the server made (registerCapability): nothing to do with it.
	}
	if (message["method"].get_type() != Variant::STRING) {
		_send_response(_normalise_id(message.get("id", Variant())), LangServerReply::fail(ERROR_INVALID_REQUEST, "The method must be a string."));
		return;
	}
	const String method = message["method"];
	const bool is_request = message.has("id") && message["id"].get_type() != Variant::NIL;
	const Variant id = _normalise_id(message.get("id", Variant()));
	if (is_request && id.get_type() != Variant::INT && id.get_type() != Variant::STRING) {
		_send_response(Variant(), LangServerReply::fail(ERROR_INVALID_REQUEST, "The id must be a number or a string."));
		return;
	}
	const Variant raw_params = message.get("params", Variant());
	if (raw_params.get_type() != Variant::NIL && raw_params.get_type() != Variant::DICTIONARY && raw_params.get_type() != Variant::ARRAY) {
		if (is_request) {
			_send_response(id, LangServerReply::fail(ERROR_INVALID_PARAMS, "The params must be an object."));
		}
		return;
	}
	const Dictionary params = _dict(raw_params);

	if (!is_request) {
		if (method == "exit") {
			_exit(params);
			return;
		}
		if (!initialized || shutdown_requested) {
			return;
		}
		const NotificationHandler *handler = notifications.getptr(method);
		if (handler) {
			(this->**handler)(params);
		}
		// Anything else is ignored: $/cancelRequest, $/setTrace, notifications of features the server does not have.
		return;
	}

	if (method != "initialize" && !initialized) {
		_send_response(id, LangServerReply::fail(ERROR_SERVER_NOT_INITIALIZED, "The server is not initialised: send initialize first."));
		return;
	}
	if (shutdown_requested) {
		_send_response(id, LangServerReply::fail(ERROR_INVALID_REQUEST, "The server is shutting down."));
		return;
	}
	const RequestHandler *handler = requests.getptr(method);
	if (!handler) {
		_send_response(id, LangServerReply::fail(ERROR_METHOD_NOT_FOUND, vformat("Method not found: %s", method)));
		return;
	}
	_send_response(id, (this->**handler)(params));
}

// ---- Files and the index ----

String LangServer::_folder_of(const String &p_path) const {
	return p_path.get_base_dir();
}

void LangServer::_scan_folder(const String &p_folder, Vector<Ref<LangDocument>> &r_documents, int &r_count) {
	Ref<DirAccess> dir = DirAccess::open(p_folder);
	if (dir.is_null() || dir->file_exists(".gdignore")) {
		return;
	}
	Vector<String> folders;
	Vector<String> files;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".")) {
			continue;
		}
		if (dir->current_is_dir()) {
			if (!_is_skipped_folder(name)) {
				folders.push_back(name);
			}
		} else if (ProjectIndex::is_indexed_path(name)) {
			files.push_back(name);
		}
	}
	dir->list_dir_end();
	folders.sort();
	files.sort();
	for (const String &file : files) {
		if (r_count >= MAX_INDEXED_FILES) {
			return;
		}
		const String path = p_folder.path_join(file);
		if (buffers.has(path)) {
			continue; // The open buffer's text is the file's text.
		}
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		if (f.is_null() || (int64_t)f->get_length() > MAX_INDEXED_FILE_SIZE) {
			continue;
		}
		r_documents.push_back(LangDocument::analyse(path, f->get_as_text()));
		r_count++;
	}
	for (const String &folder : folders) {
		_scan_folder(p_folder.path_join(folder), r_documents, r_count);
	}
}

void LangServer::_scan_root(const String &p_root, int &r_count) {
	Vector<Ref<LangDocument>> documents;
	_scan_folder(p_root, documents, r_count);
	index->update_documents(documents);
}

// The .uid files beside the project's scripts and scenes: uid:// -> res:// path, for autoloads written as a uid.
static void collect_uids(const String &p_root, const String &p_folder, HashMap<String, String> &r_uids, int p_depth) {
	if (p_depth > 24) {
		return;
	}
	Ref<DirAccess> dir = DirAccess::open(p_folder);
	if (dir.is_null()) {
		return;
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name == "." || name == ".." || name.begins_with(".")) {
			continue; // .godot, .git and other hidden folders
		}
		const String path = p_folder.path_join(name);
		if (dir->current_is_dir()) {
			if (name != "node_modules" && !FileAccess::exists(path.path_join(".gdignore"))) {
				collect_uids(p_root, path, r_uids, p_depth + 1);
			}
		} else if (name.ends_with(".uid")) {
			const String uid = FileAccess::get_file_as_string(path).strip_edges();
			if (uid.begins_with("uid://")) {
				r_uids[uid] = "res://" + path.trim_suffix(".uid").trim_prefix(p_root).trim_prefix("/");
			}
		}
	}
	dir->list_dir_end();
}

// The first folder at most three levels below p_folder holding a project.godot, breadth first; hidden folders are skipped.
static String find_project_folder(const String &p_folder, int p_depth) {
	Vector<String> folders;
	folders.push_back(p_folder);
	for (int depth = 0; depth <= 3 && !folders.is_empty(); depth++) {
		Vector<String> next;
		for (const String &folder : folders) {
			if (depth > 0 && FileAccess::exists(folder.path_join("project.godot"))) {
				return folder;
			}
			Ref<DirAccess> dir = DirAccess::open(folder);
			if (dir.is_null()) {
				continue;
			}
			dir->list_dir_begin();
			for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
				if (dir->current_is_dir() && !name.begins_with(".") && name != "node_modules") {
					next.push_back(folder.path_join(name));
				}
			}
			dir->list_dir_end();
		}
		folders = next;
	}
	return String();
}

String LangServer::_autoload_file_at(const LangDocument &p_doc, int p_offset) const {
	bool in_expression = false;
	for (const LangRegion &region : p_doc.get_regions()) {
		if ((region.kind == REGION_HANDLER || region.kind == REGION_BINDING || region.kind == REGION_INTERPOLATION) && region.range.begin <= p_offset && p_offset <= region.range.end) {
			in_expression = true;
			break;
		}
	}
	if (!in_expression) {
		return String();
	}
	const String &text = p_doc.get_text();
	const auto is_word = [](char32_t c) { return is_unicode_identifier_continue(c); };
	int begin = p_offset;
	while (begin > 0 && is_word(text[begin - 1])) {
		begin--;
	}
	int end = p_offset;
	while (end < text.length() && is_word(text[end])) {
		end++;
	}
	if (begin == end || (begin > 0 && (text[begin - 1] == '.' || text[begin - 1] == '$' || text[begin - 1] == '%'))) {
		return String(); // a member of something, or a `$`/`%` name
	}
	const String path = LangExpression::get_autoload_path(text.substr(begin, end - begin));
	if (!path.begins_with("res://")) {
		return String();
	}
	const String file = index->get_snapshot()->resolve_res(path);
	return FileAccess::exists(file) ? file : String();
}

void LangServer::_read_autoloads(const Ref<ConfigFile> &p_project, const String &p_root) {
	HashMap<String, String> autoloads;
	HashMap<String, String> uids;
	bool uids_read = false;
	if (p_project->has_section("autoload")) {
		for (const String &name : p_project->get_section_keys("autoload")) {
			String path = String(p_project->get_value("autoload", name, String())).trim_prefix("*");
			if (path.begins_with("uid://")) {
				if (!uids_read) {
					collect_uids(p_root, p_root, uids, 0);
					uids_read = true;
				}
				if (const String *resolved = uids.getptr(path)) {
					path = *resolved;
				}
			}
			autoloads[name] = path;
		}
	}
	LangExpression::set_project_autoloads(autoloads);
}

void LangServer::_read_project_config() {
	ProjectIndexConfig config;
	config.components_folder = roots.is_empty() ? String() : roots[0] + "/components/";
	config.res_root = roots.is_empty() ? String() : roots[0];
	// The project.godot of a workspace folder, else of the first folder below one that has it (a repository whose game is in code/).
	Vector<String> project_folders;
	for (const String &root : roots) {
		if (FileAccess::exists(root.path_join("project.godot"))) {
			project_folders.push_back(root);
		}
	}
	if (project_folders.is_empty()) {
		for (const String &root : roots) {
			const String found = find_project_folder(root, 0);
			if (!found.is_empty()) {
				project_folders.push_back(found);
				break;
			}
		}
	}
	if (project_folders.is_empty()) {
		LangExpression::set_project_autoloads(HashMap<String, String>());
	}
	for (const String &root : project_folders) {
		Ref<ConfigFile> project;
		project.instantiate();
		if (project->load(root.path_join("project.godot")) == OK) {
			String folder = project->get_value("html_ui", "components/folder", "res://components/");
			if (folder.begins_with("res://")) {
				folder = root.path_join(folder.substr(6));
			}
			config.components_folder = folder.simplify_path();
			if (!config.components_folder.ends_with("/")) {
				config.components_folder += "/";
			}
			config.res_root = root; // The folder of the project.godot that was read: where res:// is.
			_read_autoloads(project, root);
			break;
		}
	}
	index->set_config(config);
	components_folder = config.components_folder;
}

Ref<LangDocument> LangServer::_document_for(const String &p_path) {
	_analyse_dirty();
	Ref<LangDocument> doc = index->get_snapshot()->get_document(p_path);
	if (doc.is_null() && !buffers.has(p_path) && p_path.is_absolute_path() && ProjectIndex::is_indexed_path(p_path)) {
		doc = index->update_file_from_disk(p_path);
	}
	return doc;
}

// Analyses every buffer whose text changed since the last time. Cheap when none did.
void LangServer::_analyse_dirty() {
	for (KeyValue<String, Buffer> &kv : buffers) {
		Buffer &buffer = kv.value;
		if (buffer.dirty) {
			index->update_file(buffer.path, buffer.text, (uint64_t)buffer.version);
			buffer.dirty = false;
		}
	}
}

bool LangServer::_resolve_document(const Dictionary &p_params, String &r_path, Ref<LangDocument> &r_document, LangServerReply &r_error) {
	const Dictionary text_document = _dict(p_params.get("textDocument", Variant()));
	const String uri = _string(text_document.get("uri", Variant()));
	if (uri.is_empty()) {
		r_error = LangServerReply::fail(ERROR_INVALID_PARAMS, "textDocument.uri is missing.");
		return false;
	}
	r_path = uri_to_path(uri);
	r_document = _document_for(r_path);
	if (r_document.is_null()) {
		r_error = LangServerReply::fail(ERROR_REQUEST_FAILED, vformat("The file is not open and cannot be read: %s", uri));
		return false;
	}
	return true;
}

bool LangServer::_resolve_position(const Dictionary &p_params, String &r_path, Ref<LangDocument> &r_document, int &r_offset, LangServerReply &r_error) {
	if (!_resolve_document(p_params, r_path, r_document, r_error)) {
		return false;
	}
	const Variant raw = p_params.get("position", Variant());
	if (raw.get_type() != Variant::DICTIONARY) {
		r_error = LangServerReply::fail(ERROR_INVALID_PARAMS, "position is missing.");
		return false;
	}
	const Dictionary position = raw;
	if (!_is_number(position.get("line", Variant())) || !_is_number(position.get("character", Variant()))) {
		r_error = LangServerReply::fail(ERROR_INVALID_PARAMS, "position needs a line and a character.");
		return false;
	}
	r_offset = r_document->get_lines().offset_from_utf16(r_document->get_text(), (int)position["line"], (int)position["character"]);
	return true;
}

// The legend of the semantic tokens this server sends: the LSP's own names, in this order (the first number of a token's type).
static const char *const SEMANTIC_TYPES[] = { "comment", "keyword", "string", "number", "operator", "type", "class", "property", "variable", "function", "enumMember", "event", "macro" };
enum {
	SEMANTIC_COMMENT,
	SEMANTIC_KEYWORD,
	SEMANTIC_STRING,
	SEMANTIC_NUMBER,
	SEMANTIC_OPERATOR,
	SEMANTIC_TYPE,
	SEMANTIC_CLASS,
	SEMANTIC_PROPERTY,
	SEMANTIC_VARIABLE,
	SEMANTIC_FUNCTION,
	SEMANTIC_ENUM_MEMBER,
	SEMANTIC_EVENT,
	SEMANTIC_MACRO,
};

// ---- Conversions ----

Dictionary LangServer::_position(const Ref<LangDocument> &p_document, int p_offset) {
	const LineIndex &lines = p_document->get_lines();
	p_offset = CLAMP(p_offset, 0, p_document->get_text().length());
	const LangPosition position = lines.position_at(p_offset);
	Dictionary out;
	out["line"] = position.line;
	out["character"] = LineIndex::utf16_column(p_document->get_text(), lines.get_line_start(position.line), p_offset);
	return out;
}

Dictionary LangServer::_range(const Ref<LangDocument> &p_document, const LangRange &p_range) {
	Dictionary out;
	const LangRange range = p_range.is_valid() ? p_range : LangRange(0, 0);
	out["start"] = _position(p_document, range.begin);
	out["end"] = _position(p_document, range.end);
	return out;
}

Dictionary LangServer::_location(const String &p_file, const LangRange &p_range) {
	Dictionary out;
	out["uri"] = path_to_uri(p_file);
	Ref<LangDocument> doc = index->get_snapshot()->get_document(p_file);
	if (doc.is_valid()) {
		out["range"] = _range(doc, p_range);
	} else {
		Dictionary zero;
		zero["line"] = 0;
		zero["character"] = 0;
		Dictionary range;
		range["start"] = zero;
		range["end"] = zero;
		out["range"] = range;
	}
	return out;
}

// ---- Diagnostics ----

Array LangServer::_diagnostics_for(const String &p_path) {
	Array out;
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	Ref<LangDocument> doc = snapshot->get_document(p_path);
	if (doc.is_null()) {
		return out;
	}
	const int length = doc->get_text().length();
	// A range that is empty or at the end of the text is widened by one character, so a client has something to underline.
	auto widened = [&](LangRange r) {
		if (!r.is_valid()) {
			return LangRange(0, MIN(1, length));
		}
		if (r.begin == r.end) {
			if (r.end < length) {
				r.end++;
			} else if (r.begin > 0) {
				r.begin--;
			}
		}
		return r;
	};
	for (const LangDiagnostic &d : doc->get_diagnostics()) {
		Dictionary item;
		item["range"] = _range(doc, widened(d.range));
		item["severity"] = _lsp_severity(d.severity);
		item["code"] = d.code;
		item["source"] = "godot-html-ui";
		item["message"] = d.message;
		Dictionary data;
		if (!d.property.is_empty()) {
			data["property"] = d.property;
		}
		if (!d.value.is_empty()) {
			data["value"] = d.value;
		}
		if (!d.selector.is_empty()) {
			data["selector"] = d.selector;
		}
		if (!data.is_empty()) {
			item["data"] = data;
		}
		out.push_back(item);
	}
	if (unresolved_severity >= 0) {
		for (const LangSymbol &s : snapshot->get_unresolved_usages(p_path)) {
			Dictionary item;
			item["range"] = _range(doc, widened(s.range));
			item["severity"] = _lsp_severity((LangSeverity)unresolved_severity);
			item["code"] = "index.unresolved-" + _kind_code(s.kind);
			item["source"] = "godot-html-ui";
			item["message"] = vformat("Unknown %s \"%s\": nothing in the project declares it.", _kind_name(s.kind), s.name);
			out.push_back(item);
		}
	}
	return out;
}

void LangServer::_publish(Buffer &r_buffer, bool p_force) {
	const Array diagnostics = _diagnostics_for(r_buffer.path);
	const String json = JSON::stringify(diagnostics);
	r_buffer.publish_pending = false;
	if (!p_force && r_buffer.published && json == r_buffer.published_diagnostics) {
		return;
	}
	r_buffer.published = true;
	r_buffer.published_diagnostics = json;
	Dictionary params;
	params["uri"] = r_buffer.uri;
	params["version"] = r_buffer.version;
	params["diagnostics"] = diagnostics;
	_notify("textDocument/publishDiagnostics", params);
}

void LangServer::flush() {
	Vector<String> changed;
	for (const KeyValue<String, Buffer> &kv : buffers) {
		if (kv.value.dirty || kv.value.publish_pending) {
			changed.push_back(kv.key);
		}
	}
	const bool others = index_changed_elsewhere;
	index_changed_elsewhere = false;
	if (changed.is_empty() && !others) {
		return;
	}
	_analyse_dirty();
	for (KeyValue<String, Buffer> &kv : buffers) {
		// An open file's unresolved usages depend on every other file, so with that switched on all of them are looked at again.
		if (changed.has(kv.key) || unresolved_severity >= 0) {
			_publish(kv.value, false);
		}
	}
}

// ---- Notifications ----

void LangServer::_exit(const Dictionary &p_params) {
	exit_requested = true;
	exit_code = shutdown_requested ? 0 : 1;
}

void LangServer::_initialized(const Dictionary &p_params) {
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	_read_project_config();
	int count = 0;
	for (const String &root : roots) {
		_scan_root(root, count);
	}
	_analyse_dirty(); // Buffers opened before the scan finished.
	_log(3, vformat("Indexed %d files in %d ms (components folder %s).", count, (int)(OS::get_singleton()->get_ticks_msec() - start), components_folder));
	if (count >= MAX_INDEXED_FILES) {
		_log(2, vformat("Stopped indexing at %d files.", MAX_INDEXED_FILES));
	}
	for (KeyValue<String, Buffer> &kv : buffers) {
		_publish(kv.value, true);
	}
	if (client_watch_files) {
		Dictionary watcher;
		watcher["globPattern"] = "**/*.{html,htm,css,gd,gdb}";
		Array watchers;
		watchers.push_back(watcher);
		Dictionary project_watcher;
		project_watcher["globPattern"] = "**/project.godot";
		watchers.push_back(project_watcher);
		Dictionary options;
		options["watchers"] = watchers;
		Dictionary registration;
		registration["id"] = "godot-html-ui-watch";
		registration["method"] = "workspace/didChangeWatchedFiles";
		registration["registerOptions"] = options;
		Array registrations;
		registrations.push_back(registration);
		Dictionary params;
		params["registrations"] = registrations;
		Dictionary request;
		request["jsonrpc"] = "2.0";
		request["id"] = String("godot-html-ui-") + itos(next_server_request_id++);
		request["method"] = "client/registerCapability";
		request["params"] = params;
		_send(request);
	}
}

void LangServer::_did_open(const Dictionary &p_params) {
	const Dictionary document = _dict(p_params.get("textDocument", Variant()));
	const String uri = _string(document.get("uri", Variant()));
	if (uri.is_empty()) {
		return;
	}
	Buffer buffer;
	buffer.uri = uri;
	buffer.path = uri_to_path(uri);
	buffer.text = _string(document.get("text", Variant()));
	buffer.version = _is_number(document.get("version", Variant())) ? (int)document["version"] : 0;
	buffers[buffer.path] = buffer;
}

void LangServer::_did_change(const Dictionary &p_params) {
	const Dictionary document = _dict(p_params.get("textDocument", Variant()));
	const String uri = _string(document.get("uri", Variant()));
	Buffer *buffer = buffers.getptr(uri_to_path(uri));
	if (!buffer) {
		_log(2, vformat("didChange for a file that is not open: %s", uri));
		return;
	}
	for (const Variant &raw : _array(p_params.get("contentChanges", Variant()))) {
		const Dictionary change = _dict(raw);
		const String new_text = _string(change.get("text", Variant()));
		const Variant range = change.get("range", Variant());
		if (range.get_type() != Variant::DICTIONARY) {
			buffer->text = new_text; // The whole text.
			continue;
		}
		const Dictionary start = _dict(Dictionary(range).get("start", Variant()));
		const Dictionary end = _dict(Dictionary(range).get("end", Variant()));
		const LineIndex lines(buffer->text);
		int begin = lines.offset_from_utf16(buffer->text, (int)start.get("line", 0), (int)start.get("character", 0));
		int finish = lines.offset_from_utf16(buffer->text, (int)end.get("line", 0), (int)end.get("character", 0));
		if (finish < begin) {
			SWAP(begin, finish);
		}
		buffer->text = buffer->text.substr(0, begin) + new_text + buffer->text.substr(finish);
	}
	if (_is_number(document.get("version", Variant()))) {
		buffer->version = (int)document["version"];
	}
	buffer->dirty = true;
	buffer->publish_pending = true;
}

void LangServer::_did_close(const Dictionary &p_params) {
	const Dictionary document = _dict(p_params.get("textDocument", Variant()));
	const String uri = _string(document.get("uri", Variant()));
	const String path = uri_to_path(uri);
	if (!buffers.has(path)) {
		return;
	}
	buffers.erase(path);
	// The file on disk is the truth again.
	if (path.is_absolute_path()) {
		index->update_file_from_disk(path);
	} else {
		index->remove_file(path);
	}
	Dictionary params;
	params["uri"] = uri;
	params["diagnostics"] = Array();
	_notify("textDocument/publishDiagnostics", params);
	index_changed_elsewhere = true;
}

void LangServer::_did_save(const Dictionary &p_params) {
	// The buffer's text is already what was saved.
}

void LangServer::_did_change_watched_files(const Dictionary &p_params) {
	Vector<String> removed;
	for (const Variant &raw : _array(p_params.get("changes", Variant()))) {
		const Dictionary change = _dict(raw);
		const String path = uri_to_path(_string(change.get("uri", Variant())));
		if (path.get_file() == "project.godot") {
			_read_project_config(); // its [autoload] section names what a page's expressions may call
			index_changed_elsewhere = true;
			continue;
		}
		if (path.is_empty() || !ProjectIndex::is_indexed_path(path) || buffers.has(path)) {
			continue; // An open buffer's text wins over the disk's.
		}
		if ((int)change.get("type", 2) == 3) {
			removed.push_back(path);
		} else {
			index->update_file_from_disk(path);
		}
		index_changed_elsewhere = true;
	}
	if (!removed.is_empty()) {
		index->remove_files(removed);
	}
}

void LangServer::_did_change_workspace_folders(const Dictionary &p_params) {
	const Dictionary event = _dict(p_params.get("event", Variant()));
	for (const Variant &raw : _array(event.get("removed", Variant()))) {
		const String root = uri_to_path(_string(_dict(raw).get("uri", Variant())));
		roots.erase(root);
		Vector<String> gone;
		for (const String &path : index->get_snapshot()->get_paths()) {
			if (path.begins_with(root + "/") && !buffers.has(path)) {
				gone.push_back(path);
			}
		}
		index->remove_files(gone);
	}
	int count = 0;
	for (const Variant &raw : _array(event.get("added", Variant()))) {
		const String root = uri_to_path(_string(_dict(raw).get("uri", Variant())));
		if (!root.is_empty() && !roots.has(root)) {
			roots.push_back(root);
			_scan_root(root, count);
		}
	}
	index_changed_elsewhere = true;
}

// ---- Requests: lifecycle ----

LangServerReply LangServer::_initialize(const Dictionary &p_params) {
	if (initialized) {
		return LangServerReply::fail(ERROR_INVALID_REQUEST, "initialize was already sent.");
	}
	initialized = true;

	roots.clear();
	for (const Variant &raw : _array(p_params.get("workspaceFolders", Variant()))) {
		const String root = uri_to_path(_string(_dict(raw).get("uri", Variant())));
		if (!root.is_empty() && !roots.has(root)) {
			roots.push_back(root);
		}
	}
	if (roots.is_empty()) {
		String root = uri_to_path(_string(p_params.get("rootUri", Variant())));
		if (root.is_empty()) {
			root = _string(p_params.get("rootPath", Variant())).simplify_path();
		}
		if (!root.is_empty()) {
			roots.push_back(root);
		}
	}
	for (int i = 0; i < roots.size(); i++) {
		while (roots[i].length() > 1 && roots[i].ends_with("/")) {
			roots.write[i] = roots[i].substr(0, roots[i].length() - 1);
		}
	}

	const Dictionary capabilities = _dict(p_params.get("capabilities", Variant()));
	const Dictionary text_document = _dict(capabilities.get("textDocument", Variant()));
	const Dictionary workspace = _dict(capabilities.get("workspace", Variant()));
	client_prepare_rename = (bool)_dict(text_document.get("rename", Variant())).get("prepareSupport", false);
	const Dictionary workspace_edit = _dict(workspace.get("workspaceEdit", Variant()));
	client_rename_files = (bool)workspace_edit.get("documentChanges", false) && _array(workspace_edit.get("resourceOperations", Variant())).has("rename");
	client_watch_files = (bool)_dict(workspace.get("didChangeWatchedFiles", Variant())).get("dynamicRegistration", false);
	const Array hover_formats = _array(_dict(text_document.get("hover", Variant())).get("contentFormat", Variant()));
	client_markdown_hover = hover_formats.is_empty() || hover_formats.has("markdown");

	const Dictionary options = _dict(p_params.get("initializationOptions", Variant()));
	const String unresolved = _string(options.get("unresolvedUsages", Variant()));
	if (unresolved == "error") {
		unresolved_severity = SEVERITY_ERROR;
	} else if (unresolved == "warning") {
		unresolved_severity = SEVERITY_WARNING;
	} else if (unresolved == "information") {
		unresolved_severity = SEVERITY_INFORMATION;
	} else if (unresolved == "hint") {
		unresolved_severity = SEVERITY_HINT;
	}

	Dictionary sync;
	sync["openClose"] = true;
	sync["change"] = 2; // Incremental.
	Dictionary save;
	save["includeText"] = false;
	sync["save"] = save;

	Array triggers;
	for (const char *c : { "<", " ", ":", "-", ".", "\"", "'", "#", "@", "(", "{", "=" }) {
		triggers.push_back(c);
	}
	Dictionary completion;
	completion["triggerCharacters"] = triggers;
	completion["resolveProvider"] = false;

	Dictionary folders;
	folders["supported"] = true;
	folders["changeNotifications"] = true;
	Dictionary workspace_caps;
	workspace_caps["workspaceFolders"] = folders;

	Dictionary caps;
	caps["positionEncoding"] = "utf-16";
	caps["textDocumentSync"] = sync;
	caps["hoverProvider"] = true;
	caps["definitionProvider"] = true;
	caps["declarationProvider"] = true;
	caps["referencesProvider"] = true;
	caps["documentHighlightProvider"] = true;
	caps["documentSymbolProvider"] = true;
	if (client_prepare_rename) {
		Dictionary rename;
		rename["prepareProvider"] = true;
		caps["renameProvider"] = rename;
	} else {
		caps["renameProvider"] = true;
	}
	caps["completionProvider"] = completion;
	caps["documentFormattingProvider"] = true;
	caps["documentRangeFormattingProvider"] = true;
	Dictionary code_actions;
	Array code_action_kinds;
	code_action_kinds.push_back("quickfix");
	code_actions["codeActionKinds"] = code_action_kinds;
	caps["codeActionProvider"] = code_actions;
	Dictionary semantic;
	Dictionary legend;
	Array legend_types, legend_modifiers;
	for (const char *t : SEMANTIC_TYPES) {
		legend_types.push_back(t);
	}
	legend_modifiers.push_back("declaration");
	legend["tokenTypes"] = legend_types;
	legend["tokenModifiers"] = legend_modifiers;
	semantic["legend"] = legend;
	semantic["full"] = true;
	semantic["range"] = true;
	caps["semanticTokensProvider"] = semantic;
	caps["workspaceSymbolProvider"] = true;
	caps["workspace"] = workspace_caps;

	Dictionary info;
	info["name"] = "godot-html-ui";
	info["version"] = LangIdeFiles::get_engine_version();

	Dictionary result;
	result["capabilities"] = caps;
	result["serverInfo"] = info;
	return LangServerReply::ok(result);
}

LangServerReply LangServer::_shutdown(const Dictionary &p_params) {
	shutdown_requested = true;
	return LangServerReply::ok();
}

LangServerReply LangServer::_status(const Dictionary &p_params) {
	_analyse_dirty();
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	Dictionary out;
	Array root_list;
	for (const String &root : roots) {
		root_list.push_back(root);
	}
	out["roots"] = root_list;
	out["documents"] = snapshot->get_document_count();
	out["openBuffers"] = buffers.size();
	out["generation"] = (int64_t)snapshot->get_generation();
	out["components"] = snapshot->get_components().size();
	out["componentsFolder"] = components_folder;
	return LangServerReply::ok(out);
}

// ---- Requests: structure and navigation ----

LangServerReply LangServer::_document_symbol(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	LangServerReply error;
	if (!_resolve_document(p_params, path, doc, error)) {
		return error;
	}
	const Vector<LangOutlineItem> &outline = doc->get_outline();
	Vector<Dictionary> items;
	Vector<Array> children;
	for (int i = 0; i < outline.size(); i++) {
		const LangOutlineItem &item = outline[i];
		LangRange range = item.range.is_valid() ? item.range : LangRange(0, 0);
		LangRange selection = item.selection;
		if (!range.contains_range(selection)) {
			selection = range; // LSP: the selection range must lie inside the range.
		}
		Dictionary d;
		d["name"] = item.name.is_empty() ? String("(unnamed)") : item.name;
		if (!item.detail.is_empty()) {
			d["detail"] = item.detail;
		}
		d["kind"] = _lsp_symbol_kind(item.kind);
		d["range"] = _range(doc, range);
		d["selectionRange"] = _range(doc, selection);
		Array kids;
		d["children"] = kids;
		items.push_back(d);
		children.push_back(kids); // Arrays are shared, so filling this fills the dictionary's.
	}
	Array roots_out;
	for (int i = 0; i < outline.size(); i++) {
		const int parent = outline[i].parent;
		if (parent >= 0 && parent < i) {
			children.write[parent].push_back(items[i]);
		} else {
			roots_out.push_back(items[i]);
		}
	}
	return LangServerReply::ok(roots_out);
}

// What a name means in the other direction: a model path in a page is declared by the member of a script.
Vector<LangSymbolKind> LangServer::_kinds_for(LangSymbolKind p_kind) {
	Vector<LangSymbolKind> kinds;
	kinds.push_back(p_kind);
	if (p_kind == SYMBOL_MODEL) {
		kinds.push_back(SYMBOL_MEMBER);
	} else if (p_kind == SYMBOL_MEMBER) {
		kinds.push_back(SYMBOL_MODEL);
	}
	return kinds;
}

bool LangServer::_is_renamable(LangSymbolKind p_kind) {
	// What the index can rename: a handler or script variable with the uses in its script (task 315) and a component with its file (which
	// needs a client that can rename files, see _rename). A path is a file.
	switch (p_kind) {
		case SYMBOL_CLASS:
		case SYMBOL_ID:
		case SYMBOL_CUSTOM_PROPERTY:
		case SYMBOL_KEYFRAMES:
		case SYMBOL_FONT_FAMILY:
		case SYMBOL_SLOT:
		case SYMBOL_COMPONENT:
		case SYMBOL_HANDLER:
		case SYMBOL_MODEL:
		case SYMBOL_MEMBER:
			return true;
		default:
			return false;
	}
}

LangServerReply LangServer::_definition(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	int offset = 0;
	LangServerReply error;
	if (!_resolve_position(p_params, path, doc, offset, error)) {
		return error;
	}
	const LangSymbol *symbol = doc->get_symbol_at(offset);
	if (!symbol) {
		// `gm` in `gm.load_scene('x')`: an autoload's name goes to its script or scene.
		const String file = _autoload_file_at(**doc, offset);
		if (file.is_empty()) {
			return LangServerReply::ok();
		}
		Array located;
		located.push_back(_location(file, LangRange(0, 0)));
		return LangServerReply::ok(located);
	}
	Array out;
	if (symbol->kind == SYMBOL_PATH) {
		// href="other.html", src="res://a.png", url(a.png), @import "x.css": the file, when there is one.
		String target = symbol->name;
		const int cut = target.find_char('#') >= 0 ? target.find_char('#') : target.length();
		target = target.substr(0, cut);
		const int query = target.find_char('?');
		if (query >= 0) {
			target = target.substr(0, query);
		}
		if (!target.is_empty()) {
			String file;
			if (target.begins_with("res://")) {
				file = roots.is_empty() ? String() : roots[0].path_join(target.substr(6));
			} else if (target.begins_with("/")) {
				file = roots.is_empty() ? target : roots[0].path_join(target.substr(1));
			} else if (!target.contains("://")) {
				file = _folder_of(path).path_join(target);
			}
			file = file.simplify_path();
			if (!file.is_empty() && FileAccess::exists(file)) {
				Dictionary location;
				location["uri"] = path_to_uri(file);
				Dictionary zero;
				zero["line"] = 0;
				zero["character"] = 0;
				Dictionary range;
				range["start"] = zero;
				range["end"] = zero;
				location["range"] = range;
				out.push_back(location);
			}
		}
		return LangServerReply::ok(out.is_empty() ? Variant() : Variant(out));
	}
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	for (LangSymbolKind kind : _kinds_for(symbol->kind)) {
		for (const LangSymbolLocation &loc : snapshot->find_declarations(kind, symbol->name)) {
			out.push_back(_location(loc.file, loc.symbol.range));
		}
	}
	return LangServerReply::ok(out.is_empty() ? Variant() : Variant(out));
}

LangServerReply LangServer::_references(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	int offset = 0;
	LangServerReply error;
	if (!_resolve_position(p_params, path, doc, offset, error)) {
		return error;
	}
	Array out;
	const LangSymbol *symbol = doc->get_symbol_at(offset);
	if (!symbol) {
		return LangServerReply::ok(out);
	}
	const bool include_declaration = (bool)_dict(p_params.get("context", Variant())).get("includeDeclaration", true);
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	for (LangSymbolKind kind : _kinds_for(symbol->kind)) {
		for (const LangSymbolLocation &loc : snapshot->find_all(kind, symbol->name)) {
			if (loc.symbol.role == ROLE_DECLARATION && !include_declaration) {
				continue;
			}
			out.push_back(_location(loc.file, loc.symbol.range));
		}
	}
	return LangServerReply::ok(out);
}

LangServerReply LangServer::_document_highlight(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	int offset = 0;
	LangServerReply error;
	if (!_resolve_position(p_params, path, doc, offset, error)) {
		return error;
	}
	Array out;
	const LangSymbol *symbol = doc->get_symbol_at(offset);
	if (!symbol || symbol->kind == SYMBOL_PATH) {
		return LangServerReply::ok(out);
	}
	for (LangSymbolKind kind : _kinds_for(symbol->kind)) {
		for (const LangSymbolLocation &loc : index->get_snapshot()->find_all(kind, symbol->name)) {
			if (loc.file != path || !loc.symbol.range.is_valid() || loc.symbol.range.length() == 0) {
				continue;
			}
			Dictionary d;
			d["range"] = _range(doc, loc.symbol.range);
			d["kind"] = loc.symbol.role == ROLE_DECLARATION ? 3 : 2; // Write, Read.
			out.push_back(d);
		}
	}
	return LangServerReply::ok(out);
}

LangServerReply LangServer::_prepare_rename(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	int offset = 0;
	LangServerReply error;
	if (!_resolve_position(p_params, path, doc, offset, error)) {
		return error;
	}
	const LangSymbol *symbol = doc->get_symbol_at(offset);
	if (!symbol || symbol->range.length() == 0) {
		return LangServerReply::ok();
	}
	if (!_is_renamable(symbol->kind)) {
		switch (symbol->kind) {
			case SYMBOL_PATH:
				return LangServerReply::fail(ERROR_REQUEST_FAILED, "A file path is renamed by moving the file.");
			default:
				return LangServerReply::fail(ERROR_REQUEST_FAILED, vformat("A %s is also used inside scripts, which the HTML/CSS server does not rename yet.", _kind_name(symbol->kind)));
		}
	}
	if (symbol->kind == SYMBOL_COMPONENT && !client_rename_files) {
		return LangServerReply::fail(ERROR_REQUEST_FAILED, "A component's file is renamed with its tag, and this client cannot rename files: rename components/<tag>.html instead.");
	}
	Dictionary out;
	out["range"] = _range(doc, symbol->range);
	out["placeholder"] = doc->get_text_in(symbol->range);
	return LangServerReply::ok(out);
}

LangServerReply LangServer::_rename(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	int offset = 0;
	LangServerReply error;
	if (!_resolve_position(p_params, path, doc, offset, error)) {
		return error;
	}
	if (p_params.get("newName", Variant()).get_type() != Variant::STRING) {
		return LangServerReply::fail(ERROR_INVALID_PARAMS, "newName is missing.");
	}
	String new_name = p_params["newName"];
	const LangSymbol *symbol = doc->get_symbol_at(offset);
	if (!symbol || symbol->range.length() == 0) {
		return LangServerReply::fail(ERROR_REQUEST_FAILED, "There is nothing to rename here.");
	}
	if (!_is_renamable(symbol->kind)) {
		return _prepare_rename(p_params);
	}
	if (symbol->kind == SYMBOL_COMPONENT && !client_rename_files) {
		return _prepare_rename(p_params);
	}
	// The plan is the editor's own (lang_plan_rename): the sites, and the file a component's rename moves.
	const LangRenamePlan plan = lang_plan_rename(**index->get_snapshot(), symbol->kind, symbol->name, new_name);
	if (!plan.ok) {
		return LangServerReply::fail(ERROR_REQUEST_FAILED, plan.error.is_empty() ? String("Nothing to rename.") : plan.error);
	}
	HashMap<String, Array> by_file;
	Vector<String> order;
	for (const LangRenameSite &site : plan.sites) {
		const LangEdit &edit = site.edit;
		Ref<LangDocument> target = index->get_snapshot()->get_document(edit.file);
		if (target.is_null()) {
			continue;
		}
		if (!by_file.has(edit.file)) {
			order.push_back(edit.file);
		}
		Dictionary text_edit;
		text_edit["range"] = _range(target, edit.range);
		text_edit["newText"] = edit.new_text;
		by_file[edit.file].push_back(text_edit);
	}
	Dictionary out;
	if (plan.file_renames.is_empty()) {
		Dictionary changes;
		for (const String &file : order) {
			changes[path_to_uri(file)] = by_file[file];
		}
		out["changes"] = changes;
		return LangServerReply::ok(out);
	}
	// A component: the edits first (at the old paths), then the file moves.
	Array document_changes;
	for (const String &file : order) {
		Dictionary identifier;
		identifier["uri"] = path_to_uri(file);
		identifier["version"] = Variant();
		Dictionary text_document_edit;
		text_document_edit["textDocument"] = identifier;
		text_document_edit["edits"] = by_file[file];
		document_changes.push_back(text_document_edit);
	}
	for (const LangFileRename &move : plan.file_renames) {
		Dictionary rename;
		rename["kind"] = "rename";
		rename["oldUri"] = path_to_uri(move.from);
		rename["newUri"] = path_to_uri(move.to);
		document_changes.push_back(rename);
	}
	out["documentChanges"] = document_changes;
	return LangServerReply::ok(out);
}

// ---- Requests: hover, completion, formatting ----

String LangServer::_hover_property(const LangPositionInfo &p_info) const {
	const String name = p_info.property;
	if (name.is_empty() || name.begins_with("--")) {
		return String();
	}
	String text = vformat("**`%s`**", name);
	const CssProp prop = css_property_from_name(StringName(name));
	if (prop == CSS_PROP_INVALID) {
		const LangNameDoc doc = LangCatalog::get_css_doc(LANG_CSS_PROPERTY, name);
		if (name.begins_with("-godot-") && !doc.description.is_empty()) {
			return text + "\n\n" + doc.description;
		}
		return text + "\n\nNot a property of this engine's CSS: the declaration is ignored (support: none).";
	}
	const CssPropertyInfo &info = css_property_info(prop);
	const LangNameDoc doc = LangCatalog::get_css_doc(LANG_CSS_PROPERTY, name);
	if (!doc.description.is_empty()) {
		text += "\n\n" + doc.description;
	}
	if (String(info.name) != name) {
		text += vformat("\n\nAlias of `%s`.", info.name);
	}
	if (css_is_shorthand(prop)) {
		text += "\n\nShorthand property: it sets several longhands at once.";
	}
	const String facts = LangDialect::describe_property_facts(name);
	if (!facts.is_empty()) {
		text += "\n\n" + facts;
	}
	text += "\n\nSupport: implemented by the HTML UI engine.";
	return text;
}

String LangServer::_hover_symbol(const LangSymbol &p_symbol) const {
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	int declarations = 0;
	int usages = 0;
	String detail;
	for (LangSymbolKind kind : _kinds_for(p_symbol.kind)) {
		for (const LangSymbolLocation &loc : snapshot->find_all(kind, p_symbol.name)) {
			if (loc.symbol.role == ROLE_DECLARATION) {
				declarations++;
				if (detail.is_empty()) {
					detail = loc.symbol.detail;
				}
			} else {
				usages++;
			}
		}
	}
	if (p_symbol.kind == SYMBOL_PATH) {
		return vformat("**file** `%s`", p_symbol.name);
	}
	String text = vformat("**%s** `%s`\n\n%d declaration%s, %d usage%s in the project.", _kind_name(p_symbol.kind), p_symbol.name, declarations, declarations == 1 ? "" : "s", usages, usages == 1 ? "" : "s");
	if (!detail.is_empty() && detail.length() < 200) {
		text += vformat("\n\nDeclared as `%s`.", detail.replace("\n", " "));
	}
	return text;
}

String LangServer::_hover_attribute(const LangPositionInfo &p_info) const {
	if (p_info.context != CONTEXT_HTML_ATTRIBUTE_NAME) {
		return String();
	}
	const String name = p_info.attribute;
	if (name.begins_with("bind:")) {
		const String rest = name.substr(5);
		const String head = rest.get_slicec('.', 0);
		for (const LangBindingKind &kind : LangCatalog::get_binding_kinds()) {
			if (kind.name.get_slicec('.', 0) == head) {
				return vformat("**`%s`**\n\n%s", kind.syntax, kind.description);
			}
		}
	} else if (name.begins_with("on:")) {
		const String event = name.substr(3).get_slicec('.', 0);
		return vformat("**`on:%s`**\n\n%s", event, LangCatalog::get_event_description(event));
	}
	return String();
}

LangServerReply LangServer::_hover(const Dictionary &p_params) {
	// Minimal: what is known without a feature of its own. TODO(task 280): replace with MDN-style hover docs for properties, values,
	// selectors and elements; keep the signature, the rest of the server does not depend on it.
	String path;
	Ref<LangDocument> doc;
	int offset = 0;
	LangServerReply error;
	if (!_resolve_position(p_params, path, doc, offset, error)) {
		return error;
	}
	// The hover card of the editor (task 280): the same words, as Markdown. What it has nothing on falls back to the pieces below.
	{
		LangHoverContext context;
		context.snapshot = index->get_snapshot();
		const LangHoverCard card = LangHover::at_character(doc, offset, context);
		if (!card.is_empty()) {
			String markdown = vformat("**`%s`**", card.title.is_empty() ? card.kind_label : card.title);
			if (!card.kind_label.is_empty() && !card.title.is_empty()) {
				markdown += vformat(" (%s)", card.kind_label);
			}
			if (!card.syntax.is_empty()) {
				markdown += "\n\n```css\n" + card.syntax + "\n```";
			}
			if (!card.description.is_empty()) {
				markdown += "\n\n" + card.description;
			}
			for (const LangHoverFact &fact : card.facts) {
				markdown += vformat("\n\n%s: %s", fact.label, fact.value);
			}
			if (card.has_support) {
				markdown += "\n\nSupport: " + LangDocs::support_label(card.support) + (card.support_note.is_empty() ? String() : " " + card.support_note);
			}
			if (!card.problem.is_empty()) {
				markdown += "\n\n" + card.problem;
			}
			for (const String &place : card.places) {
				markdown += "\n\n" + place;
			}
			if (!card.doc_url.is_empty()) {
				markdown += vformat("\n\n[Documentation](%s)", card.doc_url);
			}
			Dictionary contents;
			contents["kind"] = client_markdown_hover ? "markdown" : "plaintext";
			contents["value"] = client_markdown_hover ? markdown : _strip_markdown(markdown);
			Dictionary result;
			result["contents"] = contents;
			if (card.range.is_valid()) {
				result["range"] = _range(doc, card.range);
			}
			return LangServerReply::ok(result);
		}
	}
	const LangPositionInfo info = doc->query_position(offset);
	String text;
	LangRange range;
	if (info.context == CONTEXT_CSS_PROPERTY_NAME && !info.property.begins_with("--")) {
		text = _hover_property(info);
		range = info.property_range;
	}
	if (text.is_empty() && info.has_symbol) {
		text = _hover_symbol(info.symbol);
		range = info.symbol.range;
	}
	if (text.is_empty()) {
		text = _hover_attribute(info);
		range = info.attribute_name_range;
	}
	if (text.is_empty()) {
		return LangServerReply::ok();
	}
	Dictionary contents;
	contents["kind"] = client_markdown_hover ? "markdown" : "plaintext";
	contents["value"] = client_markdown_hover ? text : _strip_markdown(text);
	Dictionary out;
	out["contents"] = contents;
	if (range.is_valid()) {
		out["range"] = _range(doc, range);
	}
	return LangServerReply::ok(out);
}

namespace {

int _lsp_completion_kind(LangCompletionKind p_kind) {
	switch (p_kind) {
		case COMPLETION_PROPERTY:
		case COMPLETION_ATTRIBUTE:
		case COMPLETION_BINDING:
		case COMPLETION_MEDIA_FEATURE:
			return 10; // Property
		case COMPLETION_VALUE:
			return 12; // Value
		case COMPLETION_UNIT:
			return 11; // Unit
		case COMPLETION_FUNCTION:
			return 3; // Function
		case COMPLETION_COLOR:
			return 16; // Color
		case COMPLETION_CLASS:
		case COMPLETION_TAG:
		case COMPLETION_DIALECT_TAG:
		case COMPLETION_COMPONENT:
			return 7; // Class
		case COMPLETION_HANDLER:
		case COMPLETION_METHOD:
			return 2; // Method
		case COMPLETION_MEMBER:
			return 5; // Field
		case COMPLETION_EVENT:
			return 23; // Event
		case COMPLETION_KEYWORD:
		case COMPLETION_AT_RULE:
			return 14; // Keyword
		case COMPLETION_PSEUDO_CLASS:
		case COMPLETION_PSEUDO_ELEMENT:
			return 20; // EnumMember
		case COMPLETION_PATH:
			return 17; // File
		case COMPLETION_ACTION:
			return 21; // Constant
		case COMPLETION_EMMET:
		case COMPLETION_TEMPLATE:
			return 15; // Snippet
		default:
			return 6; // Variable
	}
}

// A snippet as the LSP writes one: `${1:default}` for a field's own range, `$1` for its mirrors, `$0` where the caret ends.
String _snippet_to_lsp(const LangSnippet &p_snippet) {
	struct Mark {
		LangRange range;
		String text;
	};
	Vector<Mark> marks;
	for (int i = 0; i < p_snippet.fields.size(); i++) {
		const LangSnippetField &field = p_snippet.fields[i];
		for (int r = 0; r < field.ranges.size(); r++) {
			Mark m;
			m.range = field.ranges[r];
			if (r == 0) {
				m.text = vformat("${%d:%s}", i + 1, p_snippet.text.substr(m.range.begin, m.range.length()).replace("\\", "\\\\").replace("}", "\\}").replace("$", "\\$"));
			} else {
				m.text = vformat("$%d", i + 1);
			}
			marks.push_back(m);
		}
	}
	Mark exit;
	exit.range = LangRange(p_snippet.get_exit(), p_snippet.get_exit());
	exit.text = "$0";
	marks.push_back(exit);
	struct MarkLess {
		bool operator()(const Mark &a, const Mark &b) const { return a.range.begin < b.range.begin; }
	};
	marks.sort_custom<MarkLess>();
	const auto escape = [](const String &p_text) { return p_text.replace("\\", "\\\\").replace("$", "\\$").replace("}", "\\}"); };
	String out;
	int at = 0;
	for (const Mark &m : marks) {
		if (m.range.begin < at) {
			continue; // Overlapping: the first wins.
		}
		out += escape(p_snippet.text.substr(at, m.range.begin - at)) + m.text;
		at = m.range.end;
	}
	return out + escape(p_snippet.text.substr(at));
}

} // namespace

LangServerReply LangServer::_completion(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	int offset = 0;
	LangServerReply error;
	if (!_resolve_position(p_params, path, doc, offset, error)) {
		return error;
	}
	// A trigger by Ctrl+Space (invoked, 1) lists everything the place allows; a typed character only where the word is being typed.
	const Dictionary context = _dict(p_params.get("context", Variant()));
	const bool forced = !context.has("triggerKind") || (int)context["triggerKind"] == 1;
	const LangCompletionEnvironment environment;
	const LangCompletionResult result = lang_complete(**doc, offset, index->get_snapshot(), environment, forced);
	Array items;
	Dictionary replace = _range(doc, LangRange(result.replace.is_valid() ? result.replace.begin : offset, offset));
	int sort = 0;
	for (const LangCompletionItem &item : result.items) {
		Dictionary entry;
		entry["label"] = item.label;
		entry["kind"] = _lsp_completion_kind(item.kind);
		if (!item.detail.is_empty()) {
			entry["detail"] = item.detail;
		}
		if (!item.documentation.is_empty()) {
			Dictionary documentation;
			documentation["kind"] = client_markdown_hover ? "markdown" : "plaintext";
			documentation["value"] = item.documentation;
			entry["documentation"] = documentation;
		}
		entry["sortText"] = vformat("%04d_%05d", item.rank, sort++);
		Dictionary edit;
		edit["range"] = replace;
		if (item.is_snippet) {
			edit["newText"] = _snippet_to_lsp(item.snippet);
			entry["insertTextFormat"] = 2;
		} else {
			edit["newText"] = item.insert.is_empty() ? item.label : item.insert;
		}
		entry["textEdit"] = edit;
		entry["filterText"] = item.label;
		items.push_back(entry);
	}
	Dictionary out;
	out["isIncomplete"] = false;
	out["items"] = items;
	return LangServerReply::ok(out);
}

LangServerReply LangServer::_formatting(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	LangServerReply error;
	if (!_resolve_document(p_params, path, doc, error)) {
		return error;
	}
	Vector<Vector2i> line_ranges;
	const Dictionary range = _dict(p_params.get("range", Variant()));
	if (!range.is_empty()) {
		const Dictionary start = _dict(range.get("start", Variant()));
		const Dictionary end = _dict(range.get("end", Variant()));
		if (_is_number(start.get("line", Variant())) && _is_number(end.get("line", Variant()))) {
			int last = (int)end["line"];
			if (_is_number(end.get("character", Variant())) && (int)end["character"] == 0 && last > (int)start["line"]) {
				last--; // A selection that ends at the start of a line does not take that line.
			}
			line_ranges.push_back(Vector2i((int)start["line"] + 1, last + 1));
		}
	}
	const LangFormatResult result = lang_format(**doc, lang_format_options_for_path(path), line_ranges);
	if (result.error != OK) {
		return LangServerReply::fail(ERROR_REQUEST_FAILED, result.line > 0 ? vformat("%s (line %d)", result.message, result.line) : result.message);
	}
	Array edits;
	if (!result.changed) {
		return LangServerReply::ok(edits);
	}
	if (result.pieces.is_empty()) {
		Dictionary edit;
		edit["range"] = _range(doc, LangRange(0, doc->get_text().length()));
		edit["newText"] = result.text;
		edits.push_back(edit);
		return LangServerReply::ok(edits);
	}
	// A ranged format: one edit for each piece that was laid out again, in the original's offsets (they do not overlap).
	for (const LangFormatPiece &piece : result.pieces) {
		Dictionary edit;
		edit["range"] = _range(doc, LangRange(piece.src_begin, piece.src_end));
		edit["newText"] = piece.text;
		edits.push_back(edit);
	}
	return LangServerReply::ok(edits);
}

LangServerReply LangServer::_code_action(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	LangServerReply error;
	if (!_resolve_document(p_params, path, doc, error)) {
		return error;
	}
	const Dictionary range = _dict(p_params.get("range", Variant()));
	const Dictionary start = _dict(range.get("start", Variant()));
	const Dictionary end = _dict(range.get("end", Variant()));
	if (!_is_number(start.get("line", Variant())) || !_is_number(start.get("character", Variant())) || !_is_number(end.get("line", Variant())) || !_is_number(end.get("character", Variant()))) {
		return LangServerReply::fail(ERROR_INVALID_PARAMS, "range needs a start and an end.");
	}
	const int begin = doc->get_lines().offset_from_utf16(doc->get_text(), (int)start["line"], (int)start["character"]);
	const int finish = doc->get_lines().offset_from_utf16(doc->get_text(), (int)end["line"], (int)end["character"]);
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	Array actions;
	for (const LangDiagnostic &problem : lang_find_problems(**doc, snapshot.ptr())) {
		if (!problem.range.is_valid() || problem.range.end < begin || problem.range.begin > finish) {
			continue;
		}
		for (const LangQuickFix &fix : lang_quick_fixes(**doc, snapshot.ptr(), problem)) {
			Dictionary changes;
			Array own;
			for (const SourceEdit &e : fix.edits) {
				Dictionary text_edit;
				text_edit["range"] = _range(doc, LangRange(e.begin, e.end));
				text_edit["newText"] = e.replacement;
				own.push_back(text_edit);
			}
			if (!own.is_empty()) {
				changes[path_to_uri(path)] = own;
			}
			for (const LangFileEdit &fe : fix.file_edits) {
				const Ref<LangDocument> other = snapshot->get_document(fe.file);
				if (other.is_null()) {
					continue;
				}
				Dictionary text_edit;
				text_edit["range"] = _range(other, LangRange(fe.edit.begin, fe.edit.end));
				text_edit["newText"] = fe.edit.replacement;
				const String uri = path_to_uri(fe.file);
				Array list = changes.has(uri) ? Array(changes[uri]) : Array();
				list.push_back(text_edit);
				changes[uri] = list;
			}
			if (changes.is_empty()) {
				continue;
			}
			Dictionary workspace_edit;
			workspace_edit["changes"] = changes;
			Dictionary action;
			action["title"] = fix.title;
			action["kind"] = "quickfix";
			action["edit"] = workspace_edit;
			action["isPreferred"] = actions.is_empty();
			Array covers;
			Dictionary diagnostic;
			diagnostic["range"] = _range(doc, problem.range);
			diagnostic["code"] = problem.code;
			diagnostic["source"] = "godot-html-ui";
			diagnostic["message"] = problem.message;
			covers.push_back(diagnostic);
			action["diagnostics"] = covers;
			actions.push_back(action);
		}
	}
	return LangServerReply::ok(actions);
}

// ---- Semantic tokens ----

// What a token of the document is, in the LSP's vocabulary. -1 for the kinds a client leaves to its own colours (text, punctuation).
static int _semantic_type(LangTokenKind p_kind, bool &r_declaration) {
	r_declaration = false;
	switch (p_kind) {
		case TOKEN_HTML_COMMENT:
		case TOKEN_SCRIPT_COMMENT:
		case TOKEN_CSS_COMMENT:
			return SEMANTIC_COMMENT;
		case TOKEN_HTML_DIRECTIVE:
		case TOKEN_CSS_SELECTOR_PSEUDO:
			return SEMANTIC_MACRO;
		case TOKEN_HTML_TAG_NAME:
		case TOKEN_CSS_SELECTOR_TAG:
			return SEMANTIC_TYPE;
		case TOKEN_HTML_ATTRIBUTE_NAME:
		case TOKEN_HTML_BIND_NAME:
		case TOKEN_CSS_SELECTOR_ATTRIBUTE:
		case TOKEN_CSS_PROPERTY:
			return SEMANTIC_PROPERTY;
		case TOKEN_HTML_ON_NAME:
			return SEMANTIC_EVENT;
		case TOKEN_HTML_ATTRIBUTE_VALUE:
		case TOKEN_SCRIPT_STRING:
		case TOKEN_CSS_VALUE_STRING:
		case TOKEN_CSS_VALUE_URL:
		case TOKEN_EXPR_STRING:
			return SEMANTIC_STRING;
		case TOKEN_HTML_CLASS_NAME:
		case TOKEN_CSS_SELECTOR_CLASS:
			return SEMANTIC_CLASS;
		case TOKEN_SCRIPT_KEYWORD:
		case TOKEN_CSS_AT_KEYWORD:
		case TOKEN_CSS_IMPORTANT:
		case TOKEN_EXPR_KEYWORD:
			return SEMANTIC_KEYWORD;
		case TOKEN_SCRIPT_NUMBER:
		case TOKEN_CSS_KEYFRAME_SELECTOR:
		case TOKEN_CSS_VALUE_NUMBER:
		case TOKEN_CSS_VALUE_COLOR:
		case TOKEN_EXPR_NUMBER:
			return SEMANTIC_NUMBER;
		case TOKEN_CSS_AT_NAME:
			r_declaration = true;
			return SEMANTIC_FUNCTION;
		case TOKEN_CSS_SELECTOR_ID:
		case TOKEN_CSS_VAR_NAME:
		case TOKEN_EXPR_IDENT:
			return SEMANTIC_VARIABLE;
		case TOKEN_CSS_CUSTOM_PROPERTY:
			r_declaration = true;
			return SEMANTIC_VARIABLE;
		case TOKEN_CSS_VALUE_KEYWORD:
			return SEMANTIC_ENUM_MEMBER;
		case TOKEN_CSS_VALUE_FUNCTION:
			return SEMANTIC_FUNCTION;
		case TOKEN_CSS_OPERATOR:
		case TOKEN_EXPR_OPERATOR:
		case TOKEN_CSS_SELECTOR_COMBINATOR:
		case TOKEN_CSS_SELECTOR_NESTING:
			return SEMANTIC_OPERATOR;
		default:
			return -1;
	}
}

// textDocument/semanticTokens/full and /range: the document's tokens (the same kinds the code editor colours) as the LSP's delta
// encoding. A token that spans lines (a comment, a string) is split at the line ends, since clients do not all take those.
LangServerReply LangServer::_semantic_tokens(const Dictionary &p_params) {
	String path;
	Ref<LangDocument> doc;
	LangServerReply error;
	if (!_resolve_document(p_params, path, doc, error)) {
		return error;
	}
	const String &text = doc->get_text();
	const LineIndex &lines = doc->get_lines();
	int from = 0, to = text.length();
	if (p_params.has("range")) {
		const Dictionary range = _dict(p_params.get("range", Variant()));
		const Dictionary start = _dict(range.get("start", Variant()));
		const Dictionary end = _dict(range.get("end", Variant()));
		if (!_is_number(start.get("line", Variant())) || !_is_number(start.get("character", Variant())) || !_is_number(end.get("line", Variant())) || !_is_number(end.get("character", Variant()))) {
			return LangServerReply::fail(ERROR_INVALID_PARAMS, "range needs a start and an end.");
		}
		from = lines.offset_from_utf16(text, (int)start["line"], (int)start["character"]);
		to = lines.offset_from_utf16(text, (int)end["line"], (int)end["character"]);
	}
	Array data;
	int previous_line = 0, previous_column = 0;
	for (const LangToken &token : doc->get_tokens()) {
		bool declaration = false;
		const int type = _semantic_type(token.kind, declaration);
		if (type < 0 || token.end <= from || token.begin >= to) {
			continue;
		}
		int at = MAX(token.begin, from);
		const int stop = MIN(token.end, to);
		while (at < stop) {
			int line_end = text.find_char('\n', at);
			if (line_end < 0 || line_end > stop) {
				line_end = stop;
			}
			int end = line_end;
			if (end > at && text[end - 1] == '\r') {
				end--; // A line terminator is not part of the token.
			}
			if (end > at) {
				const LangPosition position = lines.position_at(at);
				const int column = LineIndex::utf16_column(text, lines.get_line_start(position.line), at);
				const int length = LineIndex::utf16_column(text, at, end);
				data.push_back(position.line - previous_line);
				data.push_back(position.line == previous_line ? column - previous_column : column);
				data.push_back(length);
				data.push_back(type);
				data.push_back(declaration ? 1 : 0);
				previous_line = position.line;
				previous_column = column;
			}
			at = line_end + 1;
		}
	}
	Dictionary result;
	result["data"] = data;
	return LangServerReply::ok(result);
}

LangServerReply LangServer::_workspace_symbol(const Dictionary &p_params) {
	const String query = _string(p_params.get("query", Variant()));
	_analyse_dirty();
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	const Vector<LangGotoEntry> entries = lang_collect_goto_entries(**snapshot);
	const Vector<int> found = lang_goto_search(entries, query, 200);
	Array out;
	for (int i : found) {
		const LangGotoEntry &entry = entries[i];
		int kind = 13;
		switch (entry.kind) {
			case GOTO_CLASS:
			case GOTO_COMPONENT:
				kind = 5;
				break;
			case GOTO_CUSTOM_PROPERTY:
				kind = 14;
				break;
			case GOTO_KEYFRAMES:
			case GOTO_HANDLER:
				kind = 12;
				break;
			case GOTO_MEMBER:
				kind = 7;
				break;
			case GOTO_FONT_FAMILY:
				kind = 23;
				break;
			default:
				break;
		}
		Dictionary symbol;
		symbol["name"] = entry.display;
		symbol["kind"] = kind;
		symbol["containerName"] = String(lang_goto_kind_name(entry.kind));
		symbol["location"] = _location(entry.file, entry.range);
		out.push_back(symbol);
	}
	return LangServerReply::ok(out);
}

// ---- Standard input and output ----

namespace {

// What the reader thread hands the main one.
struct Incoming {
	enum Kind { MESSAGE,
		PARSE_ERROR,
		END } kind = MESSAGE;
	Variant message;
	String error;
};

struct ReaderState {
	Mutex mutex;
	Semaphore wake;
	Vector<Incoming> queue;

	void push(const Incoming &p_item) {
		{
			MutexLock lock(mutex);
			queue.push_back(p_item);
		}
		wake.post();
	}
};

// Reads one header block, ending at the empty line; the length the Content-Length header gives, -1 at the end of the input, -2 for
// a block with no usable length.
int64_t _read_header() {
	String header;
	for (;;) {
		const PackedByteArray byte = OS::get_singleton()->get_stdin_buffer(1);
		if (byte.is_empty()) {
			return -1;
		}
		header += String::chr(byte[0]);
		if (header.ends_with("\r\n\r\n") || header.ends_with("\n\n")) {
			break;
		}
		if (header.length() > 8192) {
			return -2;
		}
	}
	for (const String &raw : header.split("\n", false)) {
		const String line = raw.strip_edges();
		const int colon = line.find_char(':');
		if (colon > 0 && line.substr(0, colon).strip_edges().to_lower() == "content-length") {
			const String value = line.substr(colon + 1).strip_edges();
			if (value.is_valid_int()) {
				return value.to_int();
			}
		}
	}
	return -2;
}

void _reader_thread(void *p_state) {
	ReaderState *state = static_cast<ReaderState *>(p_state);
	for (;;) {
		const int64_t length = _read_header();
		Incoming item;
		if (length == -1) {
			item.kind = Incoming::END;
			state->push(item);
			return;
		}
		if (length < 0 || length > 256 * 1024 * 1024) {
			item.kind = Incoming::PARSE_ERROR;
			item.error = "The message has no valid Content-Length header.";
			state->push(item);
			continue;
		}
		PackedByteArray body;
		while (body.size() < length) {
			const PackedByteArray chunk = OS::get_singleton()->get_stdin_buffer(MIN((int64_t)65536, length - body.size()));
			if (chunk.is_empty()) {
				item.kind = Incoming::END;
				state->push(item);
				return;
			}
			body.append_array(chunk);
		}
		JSON json;
		if (json.parse(String::utf8(reinterpret_cast<const char *>(body.ptr()), body.size())) != OK) {
			item.kind = Incoming::PARSE_ERROR;
			item.error = vformat("Invalid JSON at line %d: %s", json.get_error_line(), json.get_error_message());
		} else {
			item.kind = Incoming::MESSAGE;
			item.message = json.get_data();
		}
		state->push(item);
	}
}

void _write_message(const Variant &p_message) {
	const CharString body = JSON::stringify(p_message, "", false).utf8();
	OS::get_singleton()->print("Content-Length: %d\r\n\r\n%s", (int)body.length(), body.get_data());
}

} // namespace

int LangServer::run_stdio() {
	Logger::set_flush_stdout_on_print(true);
#ifdef WINDOWS_ENABLED
	_setmode(_fileno(stdin), _O_BINARY);
	_setmode(_fileno(stdout), _O_BINARY);
#endif
	LangServer server;
	ReaderState state;
	Thread reader;
	reader.start(&_reader_thread, &state);

	bool ended = false;
	while (!ended && !server.is_exit_requested()) {
		state.wake.wait();
		Vector<Incoming> batch;
		{
			MutexLock lock(state.mutex);
			batch = state.queue;
			state.queue.clear();
		}
		for (int i = 1; i < batch.size(); i++) {
			state.wake.try_wait(); // One post per item, one wait per batch.
		}
		// Every message of the batch is applied before anything is analysed or published, so a burst of keystrokes costs one analysis.
		for (const Incoming &item : batch) {
			if (item.kind == Incoming::END) {
				ended = true;
				break;
			}
			if (item.kind == Incoming::PARSE_ERROR) {
				server.handle_parse_error(item.error);
			} else {
				server.handle_message(item.message);
			}
			if (server.is_exit_requested()) {
				break;
			}
		}
		if (!server.is_exit_requested()) {
			server.flush();
		}
		for (const Variant &message : server.take_output()) {
			_write_message(message);
		}
	}
	const int code = server.is_exit_requested() ? server.get_exit_code() : 1;
	if (ended) {
		reader.wait_to_finish();
		return code;
	}
	// The reader is blocked in a read of an input that may stay open for ever: leave without waiting for it.
	fflush(stdout);
	std::_Exit(code);
}

const char *LangServer::get_help() {
	return "Run the HTML/CSS language server: Language Server Protocol 3.17 over standard input and output with Content-Length framing, for Rider, VS Code and other editors. Reads the project from the client's root folder, keeps open buffers' text over the files on disk, and publishes diagnostics, document symbols, definitions, references, renames and a small hover. Add --headless. Nothing is written to standard output but protocol messages.\n";
}

} // namespace HtmlUI
