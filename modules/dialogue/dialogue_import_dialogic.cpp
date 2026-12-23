/**************************************************************************/
/*  dialogue_import_dialogic.cpp                                          */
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

#include "dialogue_import_internal.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/variant/variant_utility.h"

// Dialogic 2 timelines (.dtl) to .talk. A timeline is a list of events, one to a line, with labels, `jump`, `if`/`elif`/`else`, `- choices`
// and indented bodies. Each `label` becomes a node, so a jump becomes `-> node`; a timeline's text before its first label is node `start`.
// A label that is not ended by a jump falls into the next label in Dialogic, so with `fall_through` (the default) the node ends with a
// jump to the next one.
//
// Two things the Unleashed jam's game does on top of the format are read as well, because its files are the test corpus: an `if` that
// holds a whole event on its line (`if {grade}==great character_narrator: Text`), and labels of several words (`label use shovel great,
// fine if {mood}==full`: an action, an item and the grades it works for), which become a node with a `when`. The option `label_words`
// (default: on when a file has such a label) switches the second one, and `fall_through` follows it.

namespace DialogueImportImpl {

namespace {

struct DLine {
	int no = 0;
	int indent = 0;
	String text;
};

struct Param {
	String key;
	String value;
};

struct Code {
	String name;
	Vector<Param> params;
	bool ok = false;
};

struct LabelInfo {
	String node;
	String when;
};

struct Dialogic {
	Out &o;
	Vector<DLine> lines;
	bool label_words = false;
	bool fall_through = true;
	bool random_values = false;
	String strip_prefix = "character_";
	String grade_variable = "grade";
	String scope;
	String folder;
	HashMap<String, String> speaker_ids;
	HashMap<String, String> label_nodes; // label name to the node it ends up in
	HashSet<String> reported;
	int cur_node = 0;
	String last_node_name;
	int node_count = 0;
	bool saw_pause = false;

	Dialogic(Out &p_out) :
			o(p_out) {}

	// ----- Reading

	static int indent_of(const String &p_raw) {
		int w = 0;
		for (int i = 0; i < p_raw.length(); i++) {
			if (p_raw[i] == '\t') {
				w += 4;
			} else if (p_raw[i] == ' ') {
				w++;
			} else {
				break;
			}
		}
		return w;
	}

	void read(const String &p_source) {
		const Vector<String> raw = read_lines(p_source);
		DLine pending;
		bool joining = false;
		for (int i = 0; i < raw.size(); i++) {
			const String stripped = raw[i].strip_edges();
			if (joining) {
				if (stripped.ends_with("\\")) {
					pending.text += "[br]" + stripped.trim_suffix("\\").strip_edges();
				} else {
					pending.text += "[br]" + stripped;
					lines.push_back(pending);
					joining = false;
				}
				continue;
			}
			if (stripped.is_empty()) {
				continue;
			}
			DLine l;
			l.no = i + 1;
			l.indent = indent_of(raw[i]);
			if (stripped.ends_with("\\") && !stripped.begins_with("#")) {
				l.text = stripped.trim_suffix("\\").strip_edges();
				pending = l;
				joining = true;
			} else {
				l.text = stripped;
				lines.push_back(l);
			}
		}
		if (joining) {
			lines.push_back(pending);
		}
	}

	// ----- Names and expressions

	String scoped(const String &p_name) const {
		if (scope.is_empty() || p_name.contains_char('.') || p_name.contains_char('(')) {
			return p_name;
		}
		return scope + "." + p_name;
	}

	// A condition or a value: `{name}` is the variable `name`, and (with p_barewords) a bare word after a comparison is a string.
	String expr(const String &p_in, int p_line, bool p_barewords) {
		const String s = p_in.strip_edges().replace("Dialogic.VAR.", "");
		Vector<String> vars;
		String t;
		bool in_quote = false;
		for (int i = 0; i < s.length(); i++) {
			const char32_t c = s[i];
			if (c == '"') {
				in_quote = !in_quote;
			}
			if (!in_quote && c == '{') {
				const int close = s.find_char('}', i);
				if (close > i) {
					vars.push_back(scoped(s.substr(i + 1, close - i - 1).strip_edges()));
					t += "__v" + itos(vars.size() - 1) + "__";
					i = close;
					continue;
				}
			}
			t += String::chr(c);
		}
		Vector<Tok> toks = tokenize(t);
		for (int i = 0; i < toks.size(); i++) {
			Tok &k = toks.write[i];
			if (k.kind == Tok::OP && (k.text == "==" || k.text == "!=" || k.text == "<=" || k.text == ">=" || k.text == "<" || k.text == ">")) {
				k.space = " ";
				if (i + 1 < toks.size()) {
					toks.write[i + 1].space = " ";
				}
			}
			if (p_barewords && k.kind == Tok::IDENT && !k.text.begins_with("__v") && i > 0 && toks[i - 1].kind == Tok::OP) {
				const String &pv = toks[i - 1].text;
				const bool cmp = pv == "==" || pv == "!=" || pv == "<" || pv == ">" || pv == "<=" || pv == ">=";
				const bool word = k.text != "true" && k.text != "false" && k.text != "null" && k.text != "and" && k.text != "or" && k.text != "not" && k.text != "in";
				const bool call = i + 1 < toks.size() && toks[i + 1].kind == Tok::OP && (toks[i + 1].text == "(" || toks[i + 1].text == ".");
				if (cmp && word && !call) {
					if (!reported.has("bare:" + k.text)) {
						reported.insert("bare:" + k.text);
						o.info(p_line, "dialogic.bare_word", "The word `" + k.text + "` after a comparison is read as the string \"" + k.text + "\" (a file that writes `{grade}==great` means a string).", "Nothing, unless `" + k.text + "` is a variable: then write it in braces.");
					}
					k.text = "\"" + k.text + "\"";
				}
			}
		}
		String r = join_tokens(toks);
		for (int i = 0; i < vars.size(); i++) {
			r = r.replace("__v" + itos(i) + "__", vars[i]);
		}
		return r.strip_edges();
	}

	String convert_text(const String &p_text, int p_line) {
		Vector<DialogueTalk::Interpolation> found;
		DialogueTalk::find_interpolations(p_text, found);
		String r = p_text;
		for (int i = found.size() - 1; i >= 0; i--) {
			const DialogueTalk::Interpolation &ip = found[i];
			r = r.substr(0, ip.start) + "{" + expr(ip.expr, p_line, false) + "}" + r.substr(ip.end);
		}
		// Dialogic's `[pause=1.5]` waits seconds; the runner's `[pause=500]` milliseconds.
		int at = 0;
		while ((at = r.find("[pause=", at)) >= 0) {
			const int close = r.find_char(']', at);
			if (close < 0) {
				break;
			}
			const String num = r.substr(at + 7, close - at - 7);
			if (num.is_valid_float()) {
				const String ms = itos(int(Math::round(num.to_float() * 1000.0)));
				r = r.substr(0, at + 7) + ms + r.substr(close);
				if (!saw_pause) {
					saw_pause = true;
					o.info(p_line, "dialogic.pause", "`[pause=" + num + "]` waits seconds in Dialogic and milliseconds here: converted to `[pause=" + ms + "]`.", "Check the other `[pause]` tags in this file if you edit them by hand.");
				}
				at = at + 7 + ms.length();
			} else {
				at = close;
			}
		}
		return r;
	}

	String speaker_for(const String &p_name, int p_line) {
		if (speaker_ids.has(p_name)) {
			return speaker_ids[p_name];
		}
		String base = p_name;
		if (!strip_prefix.is_empty() && base.begins_with(strip_prefix) && base.length() > strip_prefix.length()) {
			base = base.substr(strip_prefix.length());
		}
		const String id = sanitize_name(base);
		String display = base.replace("_", " ").capitalize();
		Dictionary props;
		// A Dialogic character is a `.dch` file beside the timelines (or in a `characters` folder): its name and colour.
		if (!folder.is_empty()) {
			Vector<String> dirs;
			dirs.push_back(folder);
			dirs.push_back(folder.path_join("characters"));
			dirs.push_back(folder.get_base_dir().path_join("characters"));
			for (const String &dir : dirs) {
				const String path = dir.path_join(p_name + ".dch");
				if (!FileAccess::exists(path)) {
					continue;
				}
				const Variant v = VariantUtilityFunctions::str_to_var(FileAccess::get_file_as_string(path));
				if (v.get_type() == Variant::DICTIONARY) {
					const Dictionary d = v;
					const Array keys = d.keys();
					for (int i = 0; i < keys.size(); i++) {
						const String key = String(keys[i]);
						if (key == "display_name" && d[keys[i]].get_type() == Variant::STRING && !String(d[keys[i]]).is_empty()) {
							display = d[keys[i]];
						} else if (key == "color" && d[keys[i]].get_type() == Variant::COLOR) {
							const Color c = d[keys[i]];
							if (c != Color(1, 1, 1, 1)) {
								props["color"] = "#" + c.to_html(false);
							}
						}
					}
				} else {
					o.info(p_line, "dialogic.character_file", "The character file " + path + " could not be read, so the speaker `" + id + "` has a name made from its id.", "Set its name on the `speaker` line.");
				}
				break;
			}
		}
		speaker_ids[p_name] = id;
		o.speaker(id, display, props);
		return id;
	}

	String narrator() {
		o.speaker(o.narrator, String());
		return o.narrator;
	}

	// ----- Labels and nodes

	static String action_name(const String &p_word) {
		return sanitize_name(p_word.trim_prefix("@"));
	}

	// `use box_of_chips great, fine if {mood}==full`: the node's name and its `when`.
	LabelInfo read_label(const String &p_text, int p_line, bool p_report) {
		LabelInfo info;
		const String rest = p_text.substr(5).strip_edges();
		const bool words = label_words && rest.contains_char(' ');
		if (!words) {
			info.node = sanitize_name(rest);
			if (p_report && info.node != rest) {
				o.info(p_line, "dialogic.label_renamed", "The label `" + rest + "` became the node `" + info.node + "`.", "Jumps to it were renamed too.");
			}
			return info;
		}
		const Vector<String> w = rest.split(" ", false);
		const String action = w[0];
		String target;
		String tail = rest.substr(action.length()).strip_edges();
		if (action == "use" && w.size() > 1) {
			target = w[1];
			tail = tail.substr(target.length()).strip_edges();
		}
		info.node = action_name(action);
		if (!target.is_empty()) {
			info.node += "_" + action_name(target);
		}
		if (!p_report) {
			return info;
		}
		if (target.begins_with("@") && target != "@any") {
			o.info(p_line, "dialogic.item_tag", "The label targets the item tag `" + target + "`: it is the node `" + info.node + "`.", "The game picked the node for an item by its tag; make `when` say so if the tag is a variable.");
		}
		Vector<String> parts;
		Vector<String> plain;
		bool conditional = false;
		for (const String &part : tail.split(",", false)) {
			const String p = part.strip_edges();
			if (p.is_empty()) {
				continue;
			}
			const int sp = p.find_char(' ');
			const String grade = sp < 0 ? p : p.left(sp);
			const String cond_text = p.contains(" if ") ? p.substr(p.find(" if ") + 4).strip_edges() : String();
			const String test = grade_variable + " == \"" + grade + "\"";
			if (cond_text.is_empty()) {
				parts.push_back(test);
				plain.push_back("\"" + grade + "\"");
			} else {
				conditional = true;
				parts.push_back("(" + test + " and " + expr(cond_text, p_line, true) + ")");
			}
		}
		if (parts.size() == 1) {
			info.when = parts[0].trim_prefix("(").trim_suffix(")");
		} else if (!conditional && parts.size() > 1) {
			info.when = grade_variable + " in [" + String(", ").join(plain) + "]";
		} else if (parts.size() > 1) {
			info.when = String(" or ").join(parts);
		}
		return info;
	}

	void prepass() {
		bool multi = false;
		for (const DLine &l : lines) {
			if (l.text.begins_with("label ") && l.text.substr(5).strip_edges().contains_char(' ')) {
				multi = true;
			}
		}
		label_words = o.options.has("label_words") ? bool(o.options["label_words"]) : multi;
		fall_through = o.get_bool("fall_through", !label_words);
		random_values = label_words;
		String top = "start";
		for (const DLine &l : lines) {
			if (l.text.begins_with("label ")) {
				const String name = l.text.substr(5).strip_edges();
				const LabelInfo info = read_label(l.text, l.no, false);
				if (l.indent == 0) {
					top = info.node;
				}
				label_nodes[name] = l.indent == 0 ? info.node : top;
			}
		}
	}

	void begin_node(const String &p_name, const String &p_when, int p_line) {
		if (cur_node > 0 && fall_through && !o.ends_in_jump(Out::At{ cur_node, 0 })) {
			o.cur_line = p_line;
			o.jump(Out::At{ cur_node, 0 }, p_name);
		}
		o.cur_line = p_line;
		cur_node = o.node(p_name, p_when);
		last_node_name = p_name;
		node_count++;
	}

	Out::At current() {
		if (cur_node == 0) {
			o.cur_line = lines.is_empty() ? 0 : lines[0].no;
			cur_node = o.node("start");
			last_node_name = "start";
			node_count++;
		}
		return Out::At{ cur_node, 0 };
	}

	// ----- Pieces of an event

	// `#id:abc` at the end of the text: the ID, taken off.
	static String take_id(String &r_text) {
		const int at = r_text.rfind(" #id:");
		if (at < 0) {
			if (r_text.begins_with("#id:") && !r_text.contains_char(' ')) {
				const String id = r_text.substr(4);
				r_text = String();
				return id;
			}
			return String();
		}
		const String tail = r_text.substr(at + 5);
		if (tail.contains_char(' ')) {
			return String();
		}
		r_text = r_text.substr(0, at).strip_edges();
		return tail;
	}

	// The end of a quoted value that may hold quotes of its own (the jam's `arg="{"event_name":"x"}"`): the quote that is followed by the
	// end, or by the next `key=`.
	static int value_end(const String &p_s, int p_open) {
		const int n = p_s.length();
		for (int j = p_open + 1; j < n; j++) {
			if (p_s[j] != '"') {
				continue;
			}
			int k = j + 1;
			while (k < n && p_s[k] == ' ') {
				k++;
			}
			if (k >= n) {
				return j;
			}
			int e = k;
			while (e < n && (((p_s[e] >= 'a' && p_s[e] <= 'z') || (p_s[e] >= 'A' && p_s[e] <= 'Z') || p_s[e] == '_' || (p_s[e] >= '0' && p_s[e] <= '9')))) {
				e++;
			}
			if (e > k && e < n && p_s[e] == '=') {
				return j;
			}
		}
		return -1;
	}

	static Code parse_code(const String &p_text) {
		Code c;
		if (!p_text.begins_with("[") || !p_text.ends_with("]")) {
			return c;
		}
		const String body = p_text.substr(1, p_text.length() - 2).strip_edges();
		int i = 0;
		while (i < body.length() && body[i] != ' ' && body[i] != '\t' && body[i] != '=') {
			i++;
		}
		c.name = body.substr(0, i);
		if (c.name.is_empty()) {
			return c;
		}
		if (i < body.length() && body[i] == '=') {
			Param p;
			p.value = body.substr(i + 1).strip_edges().trim_prefix("\"").trim_suffix("\"");
			c.params.push_back(p);
			c.ok = true;
			return c;
		}
		while (i < body.length()) {
			while (i < body.length() && (body[i] == ' ' || body[i] == '\t')) {
				i++;
			}
			if (i >= body.length()) {
				break;
			}
			int s = i;
			while (i < body.length() && body[i] != '=' && body[i] != ' ') {
				i++;
			}
			Param p;
			p.key = body.substr(s, i - s);
			if (i < body.length() && body[i] == '=') {
				i++;
				if (i < body.length() && body[i] == '"') {
					const int end = value_end(body, i);
					if (end < 0) {
						p.value = body.substr(i + 1);
						i = body.length();
					} else {
						p.value = body.substr(i + 1, end - i - 1);
						i = end + 1;
					}
				} else {
					s = i;
					while (i < body.length() && body[i] != ' ') {
						i++;
					}
					p.value = body.substr(s, i - s);
				}
			}
			c.params.push_back(p);
		}
		c.ok = true;
		return c;
	}

	static String param(const Code &p_code, const String &p_key) {
		for (const Param &p : p_code.params) {
			if (p.key == p_key) {
				return p.value;
			}
		}
		return String();
	}

	static bool is_event_code(const Code &p_code) {
		static const char *KNOWN[] = { "signal", "voice", "background", "music", "sound", "wait", "wait_input", "end_timeline", "call_node", "text_input", "camera", "style", "anchor", "clear", "portrait", "position", "history", "save", "glossary", "scene", "return", "jump", nullptr };
		for (int i = 0; KNOWN[i]; i++) {
			if (p_code.name == KNOWN[i]) {
				return true;
			}
		}
		return false;
	}

	// `Name (mood): text`: false when the line is plain text.
	static bool split_speaker(const String &p_text, String &r_name, String &r_mood, String &r_rest) {
		int p = -1;
		int depth = 0;
		for (int i = 0; i < p_text.length(); i++) {
			const char32_t c = p_text[i];
			if (c == '(') {
				depth++;
			} else if (c == ')') {
				depth--;
			} else if (c == ':' && depth == 0) {
				p = i;
				break;
			}
		}
		if (p <= 0 || (p + 1 < p_text.length() && p_text[p + 1] != ' ' && p_text[p + 1] != '\t')) {
			return false;
		}
		String name = p_text.left(p).strip_edges();
		String mood;
		if (name.ends_with(")")) {
			const int open = name.rfind_char('(');
			if (open > 0) {
				mood = name.substr(open + 1, name.length() - open - 2).strip_edges();
				name = name.left(open).strip_edges();
			}
		}
		if (name.begins_with("\"") && name.ends_with("\"") && name.length() > 1) {
			name = name.substr(1, name.length() - 2);
		}
		if (name.is_empty() || name.length() > 60 || mood.contains_char(':')) {
			return false;
		}
		for (int i = 0; i < name.length(); i++) {
			const char32_t c = name[i];
			const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == ' ' || c == '-' || c == '\'' || c > 127;
			if (!ok) {
				return false;
			}
		}
		r_name = name;
		r_mood = mood;
		r_rest = p_text.substr(p + 1).strip_edges();
		return true;
	}

	static int find_close(const String &p_s, int p_open) {
		int depth = 0;
		for (int i = p_open; i < p_s.length(); i++) {
			if (p_s[i] == '[') {
				depth++;
			} else if (p_s[i] == ']') {
				depth--;
				if (depth == 0) {
					return i;
				}
			}
		}
		return -1;
	}

	static bool starts_with_word(const String &p_text, const String &p_word) {
		return p_text.begins_with(p_word) && (p_text.length() == p_word.length() || p_text[p_word.length()] == ' ' || p_text[p_word.length()] == '\t');
	}

	// ----- Events

	void text_event(String p_text, const Out::At &p_at, const String &p_cond, int p_line) {
		const String id = take_id(p_text);
		String name;
		String mood;
		String rest = p_text;
		const bool has_speaker = !p_text.begins_with("[") && split_speaker(p_text, name, mood, rest);
		Dictionary tags;
		if (!id.is_empty()) {
			tags["id"] = id;
		}
		const String spk = has_speaker ? speaker_for(name, p_line) : narrator();
		o.cur_line = p_line;
		o.line(p_at, spk, convert_text(rest, p_line), mood, p_cond, tags);
	}

	void cue_event(const Out::At &p_at, const String &p_name, const Vector<String> &p_args, int p_line, bool p_report, const String &p_todo = String()) {
		o.cur_line = p_line;
		o.cue(p_at, p_name, p_args);
		if (p_report) {
			o.info(p_line, "dialogic.cue", "`" + p_name + "` became `cue " + p_name + "`.", p_todo.is_empty() ? "The game needs a handler for the cue `" + p_name + "` (DialogueRunner.cue)." : p_todo);
		}
	}

	void shortcode_event(const Code &p_code, const Out::At &p_at, int p_line) {
		o.cur_line = p_line;
		const String &n = p_code.name;
		if (n == "end_timeline") {
			o.jump(p_at, "END");
			return;
		}
		if (n == "signal") {
			const String arg = param(p_code, "arg");
			const int ev = arg.find("\"event_name\":\"");
			Vector<String> args;
			if (ev >= 0) {
				const String tail = arg.substr(ev + 14);
				const String event = tail.get_slice("\"", 0);
				cue_event(p_at, sanitize_name(event.to_lower()), args, p_line, false);
				return;
			}
			args.push_back(arg);
			cue_event(p_at, "signal", args, p_line, false);
			return;
		}
		Vector<String> args;
		for (const Param &p : p_code.params) {
			args.push_back(p.key.is_empty() ? p.value : (p.value.is_empty() ? p.key : p.key + "=" + p.value));
		}
		if (n == "voice") {
			cue_event(p_at, "voice", args, p_line, false);
			o.warn(p_line, "dialogic.voice", "`[voice path=...]` is kept as `cue voice`: voice-over here is found by the line's ID, not named in the file.", "Copy the recording to the voice folder under the line's ID (see DialogueVoiceBank), then delete the cue.");
			return;
		}
		if (n == "call_node" || n == "text_input") {
			cue_event(p_at, n, args, p_line, false);
			o.warn(p_line, "dialogic." + n, "`[" + n + "]` runs game code or asks the player a question, and is kept as `cue " + n + "`.", n == "call_node" ? "Write what it calls as `do Autoload.method(args)`, or handle the cue in the game." : "Ask the question in the game when it gets the cue, and `set` the variable from its answer.");
			return;
		}
		cue_event(p_at, n, args, p_line, true);
	}

	// join / leave / update: stage events, which are data for the game.
	void stage_event(const String &p_text, const Out::At &p_at, int p_line) {
		String t = p_text;
		Vector<String> args;
		Vector<Param> params;
		const int open = t.find_char('[');
		if (open >= 0 && t.ends_with("]")) {
			// `[animation="Fade In Up" length=0.5]`: parameters, though the first one has the shape of a name.
			const Code c = parse_code("[_ " + t.substr(open + 1, t.length() - open - 2) + "]");
			params = c.params;
			t = t.left(open).strip_edges();
		}
		const String verb = t.get_slice(" ", 0);
		const String rest = t.substr(verb.length()).strip_edges();
		String who = rest;
		String portrait;
		String where;
		const int paren = rest.find_char('(');
		if (paren >= 0) {
			who = rest.left(paren).strip_edges();
			const int close = rest.find_char(')', paren);
			portrait = rest.substr(paren + 1, (close < 0 ? rest.length() : close) - paren - 1).strip_edges();
			where = close < 0 ? String() : rest.substr(close + 1).strip_edges();
		} else {
			const int sp = rest.find_char(' ');
			if (sp > 0 && rest.substr(sp + 1).strip_edges().is_valid_int()) {
				who = rest.left(sp);
				where = rest.substr(sp + 1).strip_edges();
			}
		}
		args.push_back(who.is_empty() ? String("all") : speaker_for(who, p_line));
		if (!portrait.is_empty()) {
			args.push_back(portrait);
		}
		if (!where.is_empty()) {
			args.push_back(where);
		}
		for (const Param &p : params) {
			args.push_back(p.value.is_empty() ? p.key : p.key + "=" + p.value);
		}
		cue_event(p_at, verb, args, p_line, true, "Characters on stage are the game's: handle the cue `" + verb + "` (DialogueRunner.cue) to show or move them.");
	}

	void set_event(const String &p_text, const Out::At &p_at, int p_line) {
		String t = p_text.substr(4).strip_edges();
		String name;
		if (t.begins_with("{")) {
			const int close = t.find_char('}');
			if (close > 0) {
				name = t.substr(1, close - 1).strip_edges();
				t = t.substr(close + 1).strip_edges();
			}
		} else {
			int e = 0;
			while (e < t.length() && t[e] != ' ' && t[e] != '=' && t[e] != '+' && t[e] != '-' && t[e] != '*' && t[e] != '/') {
				e++;
			}
			name = t.left(e);
			t = t.substr(e).strip_edges();
		}
		name = name.replace("Dialogic.VAR.", "");
		String op;
		for (const char *c : { "+=", "-=", "*=", "/=", "=" }) {
			if (t.begins_with(c)) {
				op = c;
				break;
			}
		}
		if (name.is_empty() || op.is_empty()) {
			o.cur_line = p_line;
			o.comment(p_at, p_text);
			o.warn(p_line, "dialogic.set", "The `set` line `" + p_text + "` could not be read.", "Write it as `set name = value` in the converted file.");
			return;
		}
		String value = t.substr(op.length()).strip_edges();
		if (random_values && op == "=" && value.begins_with("\"") && value.ends_with("\"") && value.contains_char('|')) {
			// The jam's game picks one of "a|b" at random.
			Vector<String> alts;
			for (const String &a : value.trim_prefix("\"").trim_suffix("\"").split("|", false)) {
				alts.push_back("\"" + a + "\"");
			}
			value = "[" + String(", ").join(alts) + "].pick_random()";
			o.info(p_line, "dialogic.random_value", "`" + p_text + "` is read as a random pick, as the game does.", "Nothing, unless the `|` is part of the text.");
		} else {
			value = expr(value, p_line, false);
		}
		o.cur_line = p_line;
		o.set(p_at, scoped(name), op, value);
	}

	void jump_event(const String &p_text, const Out::At &p_at, int p_line) {
		const String target = p_text.substr(5).strip_edges();
		o.cur_line = p_line;
		const int slash = target.rfind_char('/');
		if (slash >= 0) {
			const String file = target.left(slash).get_file().get_basename();
			const String label = target.substr(slash + 1).strip_edges();
			o.jump(p_at, sanitize_name(file) + ":" + (label.is_empty() ? String("start") : sanitize_name(label)));
			o.info(p_line, "dialogic.jump_file", "The jump into the timeline `" + file + "` is `-> " + sanitize_name(file) + ":" + (label.is_empty() ? String("start") : sanitize_name(label)) + "`.", "Convert that timeline too, to a file called " + sanitize_name(file) + ".talk beside this one.");
			return;
		}
		String node = label_nodes.has(target) ? label_nodes[target] : sanitize_name(target);
		o.jump(p_at, node);
	}

	void choice_event(int &r_i, const Out::At &p_at, int p_indent) {
		const DLine &l = lines[r_i];
		o.cur_line = l.no;
		String text = l.text.substr(1).strip_edges();
		String cond_part;
		const int bar = text.rfind(" | [");
		if (bar >= 0) {
			cond_part = text.substr(bar + 3).strip_edges();
			text = text.left(bar).strip_edges();
		}
		String id = take_id(text);
		if (id.is_empty()) {
			id = take_id(cond_part);
		}
		String cond;
		bool locked = false;
		String reason;
		// `[if {x} == 1] [else="disable" alt_text="Not yet"]`
		int at = 0;
		while (at < cond_part.length()) {
			const int open = cond_part.find_char('[', at);
			if (open < 0) {
				break;
			}
			const int close = find_close(cond_part, open);
			if (close < 0) {
				break;
			}
			const String group = cond_part.substr(open + 1, close - open - 1).strip_edges();
			if (group.begins_with("if ")) {
				cond = expr(group.substr(3), l.no, false);
			} else if (group.begins_with("else") || group.begins_with("alt")) {
				const Code c = parse_code("[_ " + group + "]");
				if (param(c, "else") == "disable" || param(c, "else") == "default") {
					locked = true;
				}
				if (!param(c, "alt_text").is_empty()) {
					reason = param(c, "alt_text");
					locked = true;
				}
			} else {
				o.warn(l.no, "dialogic.choice_option", "The choice option `[" + group + "]` is not one the importer knows, and was left out.", "Add it by hand if it matters.");
			}
			at = close + 1;
		}
		Dictionary tags;
		if (!id.is_empty()) {
			tags["id"] = id;
		}
		const int choice = o.choice(p_at, convert_text(text, l.no), cond, false, false, reason, locked, tags);
		r_i++;
		parse_block(r_i, p_indent, Out::At{ choice, 0 });
	}

	void parse_block(int &r_i, int p_parent_indent, const Out::At &p_at) {
		int pending_if = 0;
		while (r_i < lines.size() && lines[r_i].indent > p_parent_indent) {
			parse_stmt(r_i, p_at, pending_if);
		}
	}

	// One statement (and what is indented under it).
	void parse_stmt(int &r_i, const Out::At &p_at, int &r_pending_if) {
		const DLine l = lines[r_i];
		String t = l.text;
		o.cur_line = l.no;
		const bool is_if = starts_with_word(t, "if");
		const bool is_elif = starts_with_word(t, "elif");
		const bool is_else = t == "else:" || t == "else";
		if (!is_if && !is_elif && !is_else) {
			// Falls out of any chain below.
		}
		int pending = r_pending_if;
		r_pending_if = 0;

		if (t.begins_with("#")) {
			o.comment(p_at, t.substr(1));
			r_i++;
			return;
		}
		if (starts_with_word(t, "label")) {
			o.comment(p_at, "label " + t.substr(5).strip_edges());
			o.warn(l.no, "dialogic.nested_label", "The label `" + t.substr(5).strip_edges() + "` is inside a block, and a node cannot be.", "Jumps to it go to the start of the node it is in; move the label's events to a node of their own.");
			r_i++;
			return;
		}
		if (is_if || is_elif) {
			String rest = t.substr(is_if ? 2 : 4).strip_edges();
			// The jam's form: the whole event on the line, `if {grade}==great speaker: text`.
			String first;
			String tail;
			{
				int depth = 0;
				bool in_quote = false;
				int e = 0;
				for (; e < rest.length(); e++) {
					const char32_t c = rest[e];
					if (c == '"') {
						in_quote = !in_quote;
					} else if (!in_quote && c == '{') {
						depth++;
					} else if (!in_quote && c == '}') {
						depth--;
					} else if (!in_quote && depth == 0 && (c == ' ' || c == '\t')) {
						break;
					}
				}
				first = rest.left(e);
				tail = rest.substr(e).strip_edges();
			}
			const bool inline_form = is_if && !tail.is_empty() && (!rest.ends_with(":") || tail.left(tail.length() - 1).contains_char(':'));
			if (inline_form) {
				const String cond = expr(first, l.no, true);
				event_line(tail, p_at, cond, l.no);
				r_i++;
				return;
			}
			const String cond = expr(rest.trim_suffix(":").strip_edges(), l.no, false);
			int id = 0;
			if (is_elif && pending > 0) {
				id = o.if_stmt(Out::At{ pending, 1 }, cond, true);
			} else {
				if (is_elif) {
					o.warn(l.no, "dialogic.elif", "An `elif` with no `if` before it is read as an `if`.", "Check the converted file.");
				}
				id = o.if_stmt(p_at, cond);
			}
			r_i++;
			parse_block(r_i, l.indent, Out::At{ id, 0 });
			r_pending_if = id;
			return;
		}
		if (is_else) {
			r_i++;
			if (pending > 0) {
				parse_block(r_i, l.indent, Out::At{ pending, 1 });
			} else {
				o.warn(l.no, "dialogic.else", "An `else` with no `if` before it was left out.", "Check the converted file.");
				o.comment(p_at, "else:");
				int dummy = 0;
				while (r_i < lines.size() && lines[r_i].indent > l.indent) {
					parse_stmt(r_i, p_at, dummy);
				}
			}
			return;
		}
		if (t.begins_with("- ") || t == "-") {
			choice_event(r_i, p_at, l.indent);
			return;
		}
		event_line(t, p_at, String(), l.no);
		r_i++;
	}

	// A one-line event, with a condition from an inline `if`.
	void event_line(const String &p_text, const Out::At &p_at, const String &p_cond, int p_line) {
		o.cur_line = p_line;
		const String t = p_text.strip_edges();
		Out::At at = p_at;
		const Code code = t.begins_with("[") && t.ends_with("]") && find_close(t, 0) == t.length() - 1 ? parse_code(t) : Code();
		const bool event_code = code.ok && is_event_code(code);
		const bool is_text = !event_code && !starts_with_word(t, "set") && !starts_with_word(t, "jump") && t != "return" && !starts_with_word(t, "join") && !starts_with_word(t, "leave") && !starts_with_word(t, "update");
		if (is_text) {
			text_event(t, p_at, p_cond, p_line);
			return;
		}
		if (!p_cond.is_empty()) {
			at = Out::At{ o.if_stmt(p_at, p_cond), 0 };
		}
		if (event_code) {
			shortcode_event(code, at, p_line);
		} else if (starts_with_word(t, "set")) {
			set_event(t, at, p_line);
		} else if (starts_with_word(t, "jump")) {
			jump_event(t, at, p_line);
		} else if (t == "return") {
			o.jump(at, "END");
			o.warn(p_line, "dialogic.return", "`return` became `-> END`, which ends the whole conversation.", "If this timeline is run with `call` from another, let the node end instead of jumping to END.");
		} else {
			stage_event(t, at, p_line);
		}
	}

	void run() {
		int i = 0;
		int pending_if = 0;
		while (i < lines.size()) {
			const DLine &l = lines[i];
			if (l.indent == 0 && starts_with_word(l.text, "label")) {
				o.cur_line = l.no;
				const LabelInfo info = read_label(l.text, l.no, true);
				begin_node(info.node, info.when, l.no);
				pending_if = 0;
				i++;
				continue;
			}
			parse_stmt(i, current(), pending_if);
		}
	}
};

} // namespace

Error import_dialogic(const String &p_source, Out &p_out) {
	Dialogic d(p_out);
	d.strip_prefix = p_out.get_string("strip_prefix", "character_");
	d.grade_variable = p_out.get_string("grade_variable", "grade");
	d.scope = p_out.get_string("variable_scope", String());
	d.folder = p_out.get_string("folder", String());
	d.read(p_source);
	d.prepass();
	d.run();
	if (d.node_count == 0) {
		p_out.warn(0, "dialogic.empty", "The timeline has no events.", "Check that it is a Dialogic 2 timeline (.dtl).");
	}
	return OK;
}

} // namespace DialogueImportImpl
