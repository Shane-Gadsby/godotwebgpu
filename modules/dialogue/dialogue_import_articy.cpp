/**************************************************************************/
/*  dialogue_import_articy.cpp                                            */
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

#include "core/io/json.h"

// articy:draft JSON export to .talk. The export lists the project's objects as `Packages[].Models[]`: entities (the speakers), dialogues
// and flow fragments (containers), dialogue fragments (a line, with a `MenuText` when it is a choice), hubs, conditions (a script and two
// output pins: true, then false), instructions (a script that changes variables) and jumps. Their output pins hold connections to other
// objects' input pins.
//
// A flow graph is not a tree, so the importer cuts it into nodes: every container, every object that more than one connection leads to
// (a merge) and every object a jump names is a node, and the objects between them are written inline, one after the other. An object with
// several ways out is a group of choices (a fragment with a `MenuText` is an option), a condition is an `if`. Object IDs are kept as line
// IDs (`#id:0x0100000000000A6E`; a choice's menu text is `<id>_menu`). Stage directions are comments.
//
// This follows the structure of the export as documented by articy; a real export of your project is the test of it.

namespace DialogueImportImpl {

namespace {

struct Model {
	String id;
	String type;
	Dictionary props;
	int order = 0;
	String node; // the node's name, when it is one
};

struct Articy {
	Out &o;
	HashMap<String, Model> models;
	Vector<String> order;
	HashMap<String, String> out_pin_owner; // pin id to the object that owns it
	HashMap<String, int> preds;
	HashSet<String> jump_targets;
	HashSet<String> emitted;
	HashSet<String> node_names;
	HashSet<String> reported;
	String scope;

	Articy(Out &p_out) :
			o(p_out) {}

	static bool is_container(const Model &p_m) {
		return p_m.type == "Dialogue" || p_m.type == "FlowFragment";
	}

	String str(const Model &p_m, const char *p_key) const {
		return p_m.props.has(p_key) ? String(p_m.props[p_key]) : String();
	}

	const Model *get(const String &p_id) const {
		HashMap<String, Model>::ConstIterator it = models.find(p_id);
		return it ? &it->value : nullptr;
	}

	Array pins(const Model &p_m, const char *p_key) const {
		return p_m.props.has(p_key) && p_m.props[p_key].get_type() == Variant::ARRAY ? Array(p_m.props[p_key]) : Array();
	}

	// ----- Text and expressions

	String text_of(const String &p_raw) {
		String t = p_raw.strip_edges();
		t = t.replace("<br>", "[br]").replace("<br/>", "[br]").replace("<br />", "[br]").replace("\r\n", "[br]").replace("\n", "[br]");
		for (const char *tag : { "b", "i", "u", "s" }) {
			t = t.replace(String("<") + tag + ">", String("[") + tag + "]").replace(String("</") + tag + ">", String("[/") + tag + "]");
		}
		// Whatever markup is left is not BBCode.
		int open = t.find_char('<');
		while (open >= 0) {
			const int close = t.find_char('>', open);
			if (close < 0) {
				break;
			}
			if (!reported.has("markup")) {
				reported.insert("markup");
				o.warn(0, "articy.markup", "The text has markup (`" + t.substr(open, close - open + 1) + "`) that is not BBCode, and is kept as written.", "Replace it with BBCode (`[b]`, `[color=red]`) in the converted file.");
			}
			open = t.find_char('<', close);
		}
		return t;
	}

	String expr(const String &p_in) {
		Vector<Tok> toks = tokenize(p_in);
		for (int i = 0; i < toks.size(); i++) {
			Tok &k = toks.write[i];
			if (k.kind != Tok::IDENT) {
				continue;
			}
			const bool call = i + 1 < toks.size() && toks[i + 1].kind == Tok::OP && toks[i + 1].text == "(";
			const bool member = i > 0 && toks[i - 1].kind == Tok::OP && toks[i - 1].text == ".";
			if (call && !member) {
				if (k.text == "random") {
					k.text = "randi_range";
				} else if (!reported.has("fn:" + k.text)) {
					reported.insert("fn:" + k.text);
					o.warn(0, "articy.function", "The articy function `" + k.text + "(...)` has no equivalent and is kept as written.", "Provide `" + k.text + "` on an autoload, or rewrite the script.");
				}
			}
		}
		String r = join_tokens(toks).strip_edges();
		if (!scope.is_empty()) {
			r = scope + "." + r;
		}
		return r;
	}

	// ----- The graph

	// Where a connection leads once the containers it leaves are passed through.
	void resolve(const String &p_target, const String &p_pin, Vector<String> &r_out, int p_depth) {
		const Model *m = get(p_target);
		if (!m) {
			o.warn(0, "articy.dangling", "A connection leads to the object " + p_target + ", which is not in the export.", "Export the package that has it, or connect the flow in the converted file.");
			return;
		}
		if (is_container(*m) && p_depth < 16 && out_pin_owner.has(p_pin) && out_pin_owner[p_pin] == p_target) {
			const Array outs = pins(*m, "OutputPins");
			for (int i = 0; i < outs.size(); i++) {
				const Dictionary pin = outs[i];
				if (String(pin.get("Id", "")) == p_pin) {
					const Array conns = pin.get("Connections", Array());
					for (int c = 0; c < conns.size(); c++) {
						const Dictionary conn = conns[c];
						resolve(conn.get("Target", ""), conn.get("TargetPin", ""), r_out, p_depth + 1);
					}
				}
			}
			return;
		}
		r_out.push_back(p_target);
	}

	// The objects an output pin (all of them with p_pin < 0) leads to.
	Vector<String> successors(const Model &p_m, int p_pin = -1) {
		Vector<String> out;
		const Array outs = pins(p_m, is_container(p_m) ? "InputPins" : "OutputPins");
		for (int i = 0; i < outs.size(); i++) {
			if (p_pin >= 0 && i != p_pin) {
				continue;
			}
			const Dictionary pin = outs[i];
			const Array conns = pin.get("Connections", Array());
			for (int c = 0; c < conns.size(); c++) {
				const Dictionary conn = conns[c];
				resolve(conn.get("Target", ""), conn.get("TargetPin", ""), out, 0);
			}
		}
		return out;
	}

	bool is_node(const String &p_id) const {
		const Model *m = get(p_id);
		return m && !m->node.is_empty();
	}

	String name_for(Model &p_m) {
		String own = str(p_m, "TechnicalName");
		if (own.is_empty()) {
			own = str(p_m, "DisplayName");
		}
		if (own.is_empty()) {
			// Named after the dialogue it is in, and the end of its ID.
			const Model *parent = get(str(p_m, "Parent"));
			const String parent_name = parent ? (str(*parent, "TechnicalName").is_empty() ? str(*parent, "DisplayName") : str(*parent, "TechnicalName")) : String();
			own = (parent_name.is_empty() ? String("n") : parent_name + "_n") + p_m.id.right(6);
		}
		String base = sanitize_name(own);
		String name = base;
		int n = 2;
		while (node_names.has(name)) {
			name = base + "_" + itos(n++);
		}
		node_names.insert(name);
		return name;
	}

	String speaker_of(const Model &p_m) {
		const String sid = str(p_m, "Speaker");
		const Model *e = sid.is_empty() ? nullptr : get(sid);
		if (!e) {
			o.speaker(o.narrator, String());
			return o.narrator;
		}
		String tech = str(*e, "TechnicalName");
		String display = str(*e, "DisplayName");
		const String id = sanitize_name((tech.is_empty() ? display : tech).to_lower());
		Dictionary props;
		if (e->props.has("Color") && e->props["Color"].get_type() == Variant::DICTIONARY) {
			const Dictionary c = e->props["Color"];
			const Color col(float(c.get("r", 1.0)), float(c.get("g", 1.0)), float(c.get("b", 1.0)));
			props["color"] = "#" + col.to_html(false);
		}
		o.speaker(id, display.is_empty() ? tech : display, props);
		return id;
	}

	// ----- Emitting

	void say(const Model &p_m, const Out::At &p_at) {
		const String text = str(p_m, "Text");
		const String stage = str(p_m, "StageDirections");
		if (!stage.is_empty()) {
			o.comment(p_at, "Stage directions: " + stage.replace("\n", " "));
		}
		if (text.strip_edges().is_empty()) {
			return;
		}
		Dictionary tags;
		tags["id"] = p_m.id;
		o.line(p_at, speaker_of(p_m), text_of(text), String(), String(), tags);
		emitted.insert(p_m.id);
	}

	void instruction(const Model &p_m, const Out::At &p_at) {
		String script = str(p_m, "Expression");
		script = script.replace("\r", "");
		Vector<String> parts;
		String cur;
		int depth = 0;
		bool in_quote = false;
		for (int i = 0; i < script.length(); i++) {
			const char32_t c = script[i];
			if (c == '"') {
				in_quote = !in_quote;
			}
			if (!in_quote && (c == '(' || c == '[')) {
				depth++;
			} else if (!in_quote && (c == ')' || c == ']')) {
				depth--;
			}
			if (!in_quote && depth == 0 && (c == ';' || c == '\n')) {
				parts.push_back(cur);
				cur = String();
			} else {
				cur += String::chr(c);
			}
		}
		parts.push_back(cur);
		for (const String &part : parts) {
			const String stmt = part.strip_edges();
			if (stmt.is_empty() || stmt.begins_with("//")) {
				continue;
			}
			const Vector<Tok> toks = tokenize(stmt);
			int at = -1;
			int d = 0;
			for (int i = 0; i < toks.size(); i++) {
				if (toks[i].kind != Tok::OP) {
					continue;
				}
				const String &t = toks[i].text;
				if (t == "(" || t == "[") {
					d++;
				} else if (t == ")" || t == "]") {
					d--;
				} else if (d == 0 && (t == "=" || t == "+=" || t == "-=" || t == "*=" || t == "/=")) {
					at = i;
					break;
				}
			}
			if (at > 0) {
				Vector<Tok> lhs = toks.slice(0, at);
				const String left = join_tokens(lhs).strip_edges();
				const String op = toks[at].text;
				const int op_at = stmt.find(op, left.length());
				o.set(p_at, scope.is_empty() ? left : scope + "." + left, op, expr(stmt.substr(op_at + op.length())));
			} else {
				o.do_expr(p_at, expr(stmt));
			}
		}
	}

	void continue_to(const String &p_id, const Out::At &p_at) {
		const Model *m = get(p_id);
		if (!m) {
			return;
		}
		if (!m->node.is_empty()) {
			o.jump(p_at, m->node);
			return;
		}
		emit(*m, p_at);
	}

	void continue_all(const Vector<String> &p_targets, const Out::At &p_at) {
		if (p_targets.is_empty()) {
			return;
		}
		if (p_targets.size() == 1) {
			continue_to(p_targets[0], p_at);
			return;
		}
		for (const String &t : p_targets) {
			choice_for(t, p_at);
		}
	}

	void choice_for(const String &p_id, const Out::At &p_at) {
		const Model *m = get(p_id);
		if (!m) {
			return;
		}
		String cond;
		const Model *frag = m;
		if (m->type == "Condition" && m->node.is_empty()) {
			const Vector<String> yes = successors(*m, 0);
			const Vector<String> no = successors(*m, 1);
			const Model *only = yes.size() == 1 ? get(yes[0]) : nullptr;
			if (no.is_empty() && only && only->type == "DialogueFragment") {
				cond = expr(str(*m, "Expression"));
				frag = only;
			} else {
				o.warn(0, "articy.condition_choice", "A condition between a fragment and its options does not map to a plain `[if]`: the option reads `...` and holds the condition as an `if`.", "Check the converted choice.");
				const int ch = o.choice(p_at, "...", String(), false, false);
				emit(*m, Out::At{ ch, 0 });
				return;
			}
		}
		const String menu = str(*frag, "MenuText").strip_edges();
		const String text = str(*frag, "Text").strip_edges();
		if (frag->type != "DialogueFragment") {
			o.warn(0, "articy.choice_target", "A " + frag->type + " follows a fragment together with other options, so it became an option reading `...`.", "Check the converted choice.");
			const int ch = o.choice(p_at, "...", cond, false, false);
			continue_to(frag->id, Out::At{ ch, 0 });
			return;
		}
		Dictionary tags;
		const String shown = menu.is_empty() ? text : menu;
		tags["id"] = menu.is_empty() ? frag->id : frag->id + "_menu";
		const int ch = o.choice(p_at, text_of(shown), cond, false, false, String(), false, tags);
		const Out::At body{ ch, 0 };
		if (!frag->node.is_empty()) {
			o.jump(body, frag->node);
			return;
		}
		if (!menu.is_empty()) {
			say(*frag, body);
		} else {
			const String stage = str(*frag, "StageDirections");
			if (!stage.is_empty()) {
				o.comment(body, "Stage directions: " + stage.replace("\n", " "));
			}
			emitted.insert(frag->id);
		}
		continue_all(successors(*frag), body);
	}

	void emit(const Model &p_m, const Out::At &p_at) {
		if (emitted.has(p_m.id) && p_m.node.is_empty() && p_m.type == "DialogueFragment") {
			o.warn(0, "articy.revisited", "The fragment " + p_m.id + " is reached twice by flow that the importer wrote inline.", "Check the converted file around it.");
			return;
		}
		if (p_m.type == "DialogueFragment") {
			say(p_m, p_at);
			continue_all(successors(p_m), p_at);
		} else if (p_m.type == "Hub") {
			continue_all(successors(p_m), p_at);
		} else if (p_m.type == "Condition") {
			const String script = str(p_m, "Expression").strip_edges();
			const Vector<String> yes = successors(p_m, 0);
			const Vector<String> no = successors(p_m, 1);
			if (yes.is_empty() && no.is_empty()) {
				return;
			}
			const int id = o.if_stmt(p_at, script.is_empty() ? String("true") : expr(script));
			continue_all(yes, Out::At{ id, 0 });
			if (!no.is_empty()) {
				continue_all(no, Out::At{ id, 1 });
			}
		} else if (p_m.type == "Instruction") {
			instruction(p_m, p_at);
			continue_all(successors(p_m), p_at);
		} else if (p_m.type == "Jump") {
			Vector<String> to;
			resolve(str(p_m, "Target"), str(p_m, "TargetPin"), to, 0);
			if (to.is_empty()) {
				o.jump(p_at, "END");
			} else {
				const Model *t = get(to[0]);
				if (t && !t->node.is_empty()) {
					o.jump(p_at, t->node);
				}
			}
		} else if (is_container(p_m)) {
			o.jump(p_at, p_m.node);
		} else {
			note(p_m);
			continue_all(successors(p_m), p_at);
		}
	}

	void note(const Model &p_m) {
		if (!reported.has("type:" + p_m.type)) {
			reported.insert("type:" + p_m.type);
			o.info(0, "articy.type", "Objects of the type `" + p_m.type + "` are not dialogue (entities and templates aside) and were passed over.", "Nothing, unless they are part of a flow: then check the converted file there.");
		}
	}

	// ----- The file

	void index(const Dictionary &p_root) {
		const Array packages = p_root.get("Packages", Array());
		int order_no = 0;
		for (int p = 0; p < packages.size(); p++) {
			const Dictionary pkg = packages[p];
			const Array list = pkg.get("Models", Array());
			for (int i = 0; i < list.size(); i++) {
				const Dictionary md = list[i];
				if (!md.has("Properties") || md["Properties"].get_type() != Variant::DICTIONARY) {
					continue;
				}
				Model m;
				m.type = md.get("Type", "");
				m.props = md["Properties"];
				m.id = m.props.get("Id", "");
				if (m.id.is_empty()) {
					continue;
				}
				m.order = ++order_no;
				models[m.id] = m;
				order.push_back(m.id);
				const Array outs = m.props.get("OutputPins", Array());
				for (int k = 0; k < outs.size(); k++) {
					out_pin_owner[String(Dictionary(outs[k]).get("Id", ""))] = m.id;
				}
			}
		}
	}

	void variables(const Dictionary &p_root) {
		const Array spaces = p_root.get("GlobalVariables", Array());
		for (int i = 0; i < spaces.size(); i++) {
			const Dictionary ns = spaces[i];
			const Array vars = ns.get("Variables", Array());
			Vector<String> list;
			for (int k = 0; k < vars.size(); k++) {
				const Dictionary v = vars[k];
				list.push_back(String(ns.get("Namespace", "")) + "." + String(v.get("Variable", "")) + " = " + String(v.get("Value", "")));
			}
			if (!list.is_empty()) {
				o.info(0, "articy.variables", "The variables of `" + String(ns.get("Namespace", "")) + "` start as: " + String(", ").join(list) + ".", "A conversation has no declarations: give these values to the game (an autoload, or the context passed to DialogueRunner.start).");
			}
		}
	}

	void run() {
		// Who leads where.
		for (const String &id : order) {
			const Model &m = *get(id);
			if (m.type == "Jump") {
				Vector<String> to;
				resolve(str(m, "Target"), str(m, "TargetPin"), to, 0);
				for (const String &t : to) {
					preds[t]++;
					jump_targets.insert(t);
				}
				continue;
			}
			if (m.type == "Entity" || m.type == "Comment" || m.type == "Location" || m.type == "Asset" || m.type == "Document" || m.type == "Zone" || m.type == "Path") {
				continue;
			}
			const bool flow = m.type == "DialogueFragment" || m.type == "Hub" || m.type == "Condition" || m.type == "Instruction" || is_container(m);
			if (!flow) {
				continue;
			}
			const Vector<String> to = successors(m);
			for (const String &t : to) {
				preds[t]++;
			}
		}
		// Which objects are nodes: containers, merges, jump targets and the objects nothing leads to.
		for (const String &id : order) {
			Model &m = models[id];
			// A jump is written where it is reached (as `-> target`), so it is never a node.
			const bool flow = m.type == "DialogueFragment" || m.type == "Hub" || m.type == "Condition" || m.type == "Instruction" || is_container(m);
			if (!flow) {
				continue;
			}
			const int n = preds.has(id) ? preds[id] : 0;
			if (is_container(m) || n != 1 || jump_targets.has(id)) {
				m.node = name_for(m);
			}
		}
		// A node's body.
		int count = 0;
		for (const String &id : order) {
			const Model &m = *get(id);
			if (m.node.is_empty()) {
				continue;
			}
			if (!is_container(m) && !preds.has(id) && m.type != "Jump" && !jump_targets.has(id)) {
				o.warn(0, "articy.unconnected", "The " + m.type + " `" + m.node + "` has nothing leading to it, so it only runs when a node of that name is started.", "Connect it in articy, or delete it.");
			}
			o.node(m.node);
			if (m.props.has("Position") && m.props["Position"].get_type() == Variant::DICTIONARY) {
				const Dictionary p = m.props["Position"];
				o.res->set_node_position(m.node, Vector2(float(p.get("x", 0.0)), float(p.get("y", 0.0))));
			}
			const Out::At at{ o.res->find_node_id(m.node), 0 };
			if (is_container(m)) {
				continue_all(successors(m), at);
			} else {
				// Emitting a node's own object: it is written here, not jumped to.
				Model copy = m;
				copy.node = String();
				emit_as_root(copy, at);
			}
			count++;
		}
		if (count == 0) {
			o.warn(0, "articy.empty", "The export has no dialogue.", "Export the Dialogue or Flow objects of the project with articy:draft's JSON exporter.");
		}
	}

	void emit_as_root(const Model &p_copy, const Out::At &p_at) {
		emit(p_copy, p_at);
	}
};

} // namespace

Error import_articy(const String &p_source, Out &p_out) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(p_source);
	if (err != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		p_out.error(json->get_error_line(), "articy.json", "This is not JSON, or not an articy:draft export: " + json->get_error_message() + ".", "Export the project with articy:draft's JSON exporter (Export > Json) and give that file.");
		return ERR_PARSE_ERROR;
	}
	const Dictionary root = json->get_data();
	if (!root.has("Packages")) {
		p_out.error(0, "articy.no_packages", "The JSON has no `Packages`, so it is not an articy:draft export.", "Export the project with articy:draft's JSON exporter (Export > Json).");
		return ERR_PARSE_ERROR;
	}
	Articy a(p_out);
	a.scope = p_out.get_string("variable_scope", String());
	a.index(root);
	a.variables(root);
	a.run();
	return OK;
}

} // namespace DialogueImportImpl
