/**************************************************************************/
/*  dialogue_import_yarn.cpp                                              */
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

// Yarn Spinner scripts (.yarn) to .talk. A file holds nodes: headers (`title: Name`, `position: 10,20`, `when: ...`), a `---` line, the body and
// a `===` line. A node becomes a node of its title; a `-> option` becomes a choice with the indented lines under it as its body; `<<if>>`,
// `<<set>>`, `<<jump>>`, `<<detour>>` and `<<stop>>` become `if`, `set`, `->`, `call` and `-> END`; any other command becomes a cue.
// `#line:abc` is the line's ID and is kept as `#id:abc`; `$variable` is `variable`. The expression functions Yarn has become the runner's
// (`visited("N")` is `seen("N") > 0`).

namespace DialogueImportImpl {

namespace {

struct YLine {
	int no = 0;
	int indent = 0;
	String text;
};

struct YPair {
	String key;
	String value;
};

struct YNode {
	String title;
	int line = 0;
	Vector<YPair> headers;
	Vector<YLine> body;
};

struct Cmd {
	bool ok = false;
	String name;
	String rest;
};

struct Yarn {
	Out &o;
	Vector<YNode> nodes;
	Vector<YLine> *body = nullptr;
	String scope;
	HashSet<String> reported;
	int cur_node = 0;
	String cur_title;

	Yarn(Out &p_out) :
			o(p_out) {}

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
		int i = 0;
		while (i < raw.size()) {
			// Headers up to `---`.
			YNode n;
			bool any = false;
			while (i < raw.size() && raw[i].strip_edges() != "---") {
				const String t = raw[i].strip_edges();
				if (!t.is_empty() && !t.begins_with("//") && t != "===") {
					const int colon = t.find_char(':');
					if (colon > 0) {
						YPair p;
						p.key = t.left(colon).strip_edges();
						p.value = t.substr(colon + 1).strip_edges();
						if (!any) {
							n.line = i + 1;
						}
						any = true;
						n.headers.push_back(p);
						if (p.key == "title") {
							n.title = p.value;
						}
					} else {
						o.warn(i + 1, "yarn.header", "The line `" + t + "` between nodes is not a header, and was left out.", "Check the file: a node is headers, `---`, the body and `===`.");
					}
				}
				i++;
			}
			if (i >= raw.size()) {
				if (any) {
					o.warn(n.line, "yarn.unfinished", "The headers at the end of the file have no `---` after them, and were left out.", "Add `---`, the body and `===`.");
				}
				break;
			}
			i++; // the `---`
			while (i < raw.size() && raw[i].strip_edges() != "===") {
				const String t = raw[i].strip_edges();
				if (!t.is_empty()) {
					YLine l;
					l.no = i + 1;
					l.indent = indent_of(raw[i]);
					l.text = t;
					n.body.push_back(l);
				}
				i++;
			}
			i++; // the `===`
			nodes.push_back(n);
		}
	}

	String var(const String &p_name) const {
		const String n = p_name.trim_prefix("$");
		if (scope.is_empty()) {
			return n;
		}
		return scope + "." + n;
	}

	// ----- Expressions

	String expr(const String &p_in, int p_line) {
		Vector<Tok> toks = tokenize(p_in);
		for (int i = 0; i < toks.size(); i++) {
			Tok &k = toks.write[i];
			if (k.kind != Tok::IDENT) {
				continue;
			}
			const bool call = i + 1 < toks.size() && toks[i + 1].kind == Tok::OP && toks[i + 1].text == "(";
			const String t = k.text;
			if (t.begins_with("$")) {
				k.text = var(t);
			} else if (!call && (t == "eq" || t == "is")) {
				k.text = "==";
			} else if (!call && t == "neq") {
				k.text = "!=";
			} else if (!call && t == "lt") {
				k.text = "<";
			} else if (!call && t == "gt") {
				k.text = ">";
			} else if (!call && t == "lte") {
				k.text = "<=";
			} else if (!call && t == "gte") {
				k.text = ">=";
			} else if (!call && t == "xor") {
				k.text = "!=";
			} else if (call) {
				const int close = find_close(toks, i + 1);
				if (t == "visited" || t == "visited_count") {
					k.text = t == "visited" ? "(seen" : "seen";
					if (t == "visited" && close > 0) {
						toks.write[close].text = ") > 0)";
					}
				} else if (t == "random") {
					k.text = "randf";
				} else if (t == "random_range") {
					k.text = "randi_range";
				} else if (t == "dice") {
					k.text = "randi_range";
					toks.write[i + 1].text = "(1,";
				} else if (t == "string") {
					k.text = "str";
				} else if (t == "number") {
					k.text = "float";
				} else if (t == "round") {
					k.text = "roundi";
				} else if (t == "floor") {
					k.text = "floori";
				} else if (t == "ceil") {
					k.text = "ceili";
				} else if (t != "bool" && t != "min" && t != "max" && t != "abs" && t != "int" && t != "seen" && !reported.has("fn:" + t)) {
					reported.insert("fn:" + t);
					o.warn(p_line, "yarn.function", "The function `" + t + "(...)` is not a Yarn built-in the importer knows; it is kept as written.", "Provide `" + t + "` on an autoload or an object in the conversation's context, or rewrite the expression.");
				}
			}
		}
		return join_tokens(toks).strip_edges();
	}

	static int find_close(const Vector<Tok> &p_toks, int p_open) {
		int depth = 0;
		for (int i = p_open; i < p_toks.size(); i++) {
			if (p_toks[i].kind == Tok::OP && p_toks[i].text == "(") {
				depth++;
			} else if (p_toks[i].kind == Tok::OP && p_toks[i].text == ")") {
				depth--;
				if (depth == 0) {
					return i;
				}
			}
		}
		return -1;
	}

	String convert_text(const String &p_text, int p_line) {
		// `\#`, `\<` and the like are the characters themselves.
		String t;
		for (int i = 0; i < p_text.length(); i++) {
			if (p_text[i] == '\\' && i + 1 < p_text.length() && p_text[i + 1] != '{' && p_text[i + 1] != '}' && p_text[i + 1] != '\\') {
				t += String::chr(p_text[++i]);
			} else {
				t += String::chr(p_text[i]);
			}
		}
		Vector<DialogueTalk::Interpolation> found;
		DialogueTalk::find_interpolations(t, found);
		for (int i = found.size() - 1; i >= 0; i--) {
			const DialogueTalk::Interpolation &ip = found[i];
			t = t.substr(0, ip.start) + "{" + expr(ip.expr, p_line) + "}" + t.substr(ip.end);
		}
		for (const char *m : { "[select", "[plural", "[ordinal" }) {
			if (t.contains(m) && !reported.has(m)) {
				reported.insert(m);
				o.warn(p_line, "yarn.markup", String("The markup `") + m + " ...]` has no equivalent here and is kept in the text.", "Write the variants as an `if`, or as a translation with its own plural form.");
			}
		}
		return t;
	}

	// ----- Commands

	static Cmd parse_command(const String &p_text) {
		Cmd c;
		if (!p_text.begins_with("<<") || !p_text.ends_with(">>")) {
			return c;
		}
		const String body = p_text.substr(2, p_text.length() - 4).strip_edges();
		const int sp = body.find_char(' ');
		c.name = sp < 0 ? body : body.left(sp);
		c.rest = sp < 0 ? String() : body.substr(sp + 1).strip_edges();
		c.ok = !c.name.is_empty();
		return c;
	}

	// Takes `<<if cond>>`, `<<once>>` and `#tags` off the end of a line or option.
	void take_tail(String &r_text, String &r_cond, bool &r_once, Dictionary &r_tags, int p_line) {
		Vector<YPair> tags_rev;
		while (true) {
			r_text = r_text.strip_edges();
			if (r_text.ends_with(">>")) {
				const int open = r_text.rfind("<<");
				if (open < 0) {
					break;
				}
				const Cmd c = parse_command(r_text.substr(open));
				if (c.name == "if") {
					r_cond = expr(c.rest, p_line);
				} else if (c.name == "once") {
					r_once = true;
					if (c.rest.begins_with("if ")) {
						r_cond = expr(c.rest.substr(3), p_line);
					}
				} else {
					break;
				}
				r_text = r_text.left(open);
				continue;
			}
			const int ws = MAX(r_text.rfind(" "), r_text.rfind("\t"));
			const String tok = ws < 0 ? r_text : r_text.substr(ws + 1);
			if (tok.begins_with("#") && tok.length() > 1 && ws >= 0) {
				YPair p;
				const int colon = tok.find_char(':');
				p.key = colon < 0 ? tok.substr(1) : tok.substr(1, colon - 1);
				p.value = colon < 0 ? String() : tok.substr(colon + 1);
				tags_rev.push_back(p);
				r_text = r_text.left(ws);
				continue;
			}
			break;
		}
		for (int i = tags_rev.size() - 1; i >= 0; i--) {
			YPair &p = tags_rev.write[i];
			if (p.key == "line") {
				r_tags["id"] = p.value;
			} else {
				r_tags[sanitize_name(p.key)] = sanitize_tag_value(p.value);
			}
		}
	}

	String node_name(const String &p_title) {
		return sanitize_name(p_title);
	}

	// ----- Statements

	void cue_command(const Cmd &p_cmd, const Out::At &p_at, int p_line) {
		Vector<String> args = split_args(p_cmd.rest);
		for (int i = 0; i < args.size(); i++) {
			if (args[i].contains("{")) {
				args.write[i] = convert_text(args[i], p_line);
			}
		}
		o.cur_line = p_line;
		o.cue(p_at, p_cmd.name, args);
		if (!reported.has("cmd:" + p_cmd.name)) {
			reported.insert("cmd:" + p_cmd.name);
			o.info(p_line, "yarn.command", "The command `<<" + p_cmd.name + ">>` became `cue " + p_cmd.name + "`.", "The game needs a handler for the cue `" + p_cmd.name + "` (DialogueRunner.cue).");
		}
	}

	void command(int &r_i, const Out::At &p_at) {
		const YLine l = (*body)[r_i];
		const Cmd c = parse_command(l.text);
		o.cur_line = l.no;
		r_i++;
		if (c.name == "set") {
			String t = c.rest;
			const int sp = t.find_char(' ');
			const String name = sp < 0 ? t : t.left(sp);
			String rest = sp < 0 ? String() : t.substr(sp + 1).strip_edges();
			String op = "=";
			if (rest.begins_with("to ") || rest == "to") {
				rest = rest.substr(2).strip_edges();
			} else {
				for (const char *c2 : { "+=", "-=", "*=", "/=", "=" }) {
					if (rest.begins_with(c2)) {
						op = c2;
						rest = rest.substr(op.length()).strip_edges();
						break;
					}
				}
			}
			o.set(p_at, var(name), op, expr(rest, l.no));
		} else if (c.name == "declare") {
			o.info(l.no, "yarn.declare", "`<<declare " + c.rest + ">>` has no equivalent: the file does not declare variables.", "Set the variable's starting value in the game (the context passed to DialogueRunner.start), or `set` it at the top of the first node.");
		} else if (c.name == "jump") {
			if (c.rest.begins_with("{")) {
				o.comment(p_at, l.text);
				o.warn(l.no, "yarn.jump_dynamic", "`<<jump " + c.rest + ">>` jumps to a node chosen by a variable, which `->` cannot do.", "Write an `if` for each node it can be.");
			} else {
				o.jump(p_at, node_name(c.rest));
			}
		} else if (c.name == "detour") {
			o.call(p_at, node_name(c.rest));
		} else if (c.name == "stop" || c.name == "return") {
			o.jump(p_at, "END");
		} else if (c.name == "call") {
			o.do_expr(p_at, expr(c.rest, l.no));
		} else if (c.name == "if") {
			r_i--;
			parse_if(r_i, p_at);
		} else if (c.name == "once") {
			o.warn(l.no, "yarn.once", "`<<once>> ... <<endonce>>` has no equivalent for a block, so its lines are kept and run every time.", "Guard it with `set` and `if` on your own variable, or mark single lines `[once]` in the converted file.");
		} else if (c.name == "endonce") {
		} else if (c.name == "enum" || c.name == "case" || c.name == "endenum") {
			o.comment(p_at, l.text);
			o.warn(l.no, "yarn.enum", "`<<" + c.name + ">>` (an enum) has no equivalent and was kept as a comment.", "Use plain strings or numbers in the expressions that use it.");
		} else if (c.name == "elseif" || c.name == "else" || c.name == "endif") {
			o.warn(l.no, "yarn.stray", "`<<" + c.name + ">>` has no `<<if>>` before it, and was left out.", "Check the Yarn file.");
		} else {
			cue_command(c, p_at, l.no);
		}
	}

	void parse_if(int &r_i, const Out::At &p_at) {
		const YLine l = (*body)[r_i];
		const Cmd c = parse_command(l.text);
		o.cur_line = l.no;
		int cur = o.if_stmt(p_at, expr(c.rest, l.no));
		r_i++;
		parse_seq(r_i, Out::At{ cur, 0 }, -1);
		while (r_i < body->size()) {
			const YLine &t = (*body)[r_i];
			const Cmd n = parse_command(t.text);
			if (n.name == "elseif") {
				o.cur_line = t.no;
				cur = o.if_stmt(Out::At{ cur, 1 }, expr(n.rest, t.no), true);
				r_i++;
				parse_seq(r_i, Out::At{ cur, 0 }, -1);
			} else if (n.name == "else") {
				r_i++;
				parse_seq(r_i, Out::At{ cur, 1 }, -1);
			} else if (n.name == "endif") {
				r_i++;
				return;
			} else {
				break;
			}
		}
		o.warn(l.no, "yarn.endif", "This `<<if>>` has no `<<endif>>`.", "Add the `<<endif>>` in the Yarn file.");
	}

	void option(int &r_i, const Out::At &p_at) {
		const YLine l = (*body)[r_i];
		o.cur_line = l.no;
		String text = l.text.substr(2).strip_edges();
		String cond;
		bool once = false;
		Dictionary tags;
		take_tail(text, cond, once, tags, l.no);
		const int choice = o.choice(p_at, convert_text(text, l.no), cond, once, false, String(), false, tags);
		r_i++;
		parse_seq(r_i, Out::At{ choice, 0 }, l.indent);
	}

	void dialogue_line(int &r_i, const Out::At &p_at) {
		const YLine l = (*body)[r_i];
		o.cur_line = l.no;
		String text = l.text;
		String cond;
		bool once = false;
		Dictionary tags;
		take_tail(text, cond, once, tags, l.no);
		String name;
		String mood;
		String rest = text;
		String speaker_id = o.narrator;
		if (speaker_prefix(text, name, mood, rest)) {
			speaker_id = sanitize_name(name.to_lower());
			o.speaker(speaker_id, name);
		} else {
			o.speaker(o.narrator, String());
		}
		if (once) {
			o.info(l.no, "yarn.line_once", "`<<once>>` on a line has no equivalent for a line, and was left out.", "Use a choice with `[once]`, or a variable.");
		}
		o.line(p_at, speaker_id, convert_text(rest, l.no), mood, cond, tags);
		r_i++;
	}

	// Statements up to the end of the option body (a line indented no further than p_option_indent), or a command that ends an `if`.
	void parse_seq(int &r_i, const Out::At &p_at, int p_option_indent) {
		while (r_i < body->size()) {
			const YLine &l = (*body)[r_i];
			if (p_option_indent >= 0 && l.indent <= p_option_indent) {
				return;
			}
			if (l.text.begins_with("//")) {
				o.cur_line = l.no;
				o.comment(p_at, l.text.substr(2));
				r_i++;
				continue;
			}
			if (l.text.begins_with("<<") && l.text.ends_with(">>")) {
				const Cmd c = parse_command(l.text);
				if (c.name == "elseif" || c.name == "else" || c.name == "endif") {
					return;
				}
				command(r_i, p_at);
				continue;
			}
			if (l.text.begins_with("->")) {
				option(r_i, p_at);
				continue;
			}
			dialogue_line(r_i, p_at);
		}
	}

	void run() {
		for (YNode &n : nodes) {
			if (n.title.is_empty()) {
				o.warn(n.line, "yarn.no_title", "A node has no `title:` header, and was left out.", "Give it a title in the Yarn file.");
				continue;
			}
			const String name = node_name(n.title);
			if (name != n.title) {
				o.info(n.line, "yarn.title_renamed", "The title `" + n.title + "` became the node `" + name + "`.", "Jumps to it were renamed too.");
			}
			String when;
			Vector<String> comments;
			Vector2 position;
			bool has_position = false;
			for (const YPair &h : n.headers) {
				if (h.key == "title") {
					continue;
				}
				if (h.key == "position") {
					const Vector<String> xy = h.value.split(",");
					if (xy.size() == 2) {
						position = Vector2(xy[0].strip_edges().to_float(), xy[1].strip_edges().to_float());
						has_position = true;
					}
				} else if (h.key == "when") {
					if (h.value == "always") {
					} else if (h.value.begins_with("once")) {
						o.warn(n.line, "yarn.when_once", "`when: " + h.value + "` makes the node run once, which a node's `when` cannot say.", "Count it yourself: `set` a variable at its end and test it in `when`.");
						if (h.value.begins_with("once if ")) {
							when = expr(h.value.substr(8), n.line);
						}
					} else {
						when = expr(h.value, n.line);
					}
				} else {
					comments.push_back(h.key + ": " + h.value);
				}
			}
			cur_title = n.title;
			o.cur_line = n.line;
			cur_node = o.node(name, when);
			if (has_position) {
				o.res->set_node_position(name, position);
			}
			const Out::At at{ cur_node, 0 };
			for (const String &c : comments) {
				o.comment(at, c);
			}
			body = &n.body;
			int i = 0;
			while (i < n.body.size()) {
				parse_seq(i, at, -1);
				if (i < n.body.size()) {
					command(i, at); // a `<<else>>` with no `<<if>>`: said, and passed
				}
			}
		}
	}
};

} // namespace

Error import_yarn(const String &p_source, Out &p_out) {
	Yarn y(p_out);
	y.scope = p_out.get_string("variable_scope", String());
	y.read(p_source);
	if (y.nodes.is_empty()) {
		p_out.warn(0, "yarn.empty", "The file has no nodes.", "Check that it is a Yarn Spinner script (.yarn): headers, `---`, the body, `===`.");
		return OK;
	}
	y.run();
	return OK;
}

} // namespace DialogueImportImpl
