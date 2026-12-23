/**************************************************************************/
/*  dialogue_diff.cpp                                                     */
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

#include "dialogue_diff.h"

#include "dialogue_tree.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

using namespace DialogueTalk;

namespace {

String quote(const String &p_text) {
	return p_text.is_empty() ? String("(none)") : "\"" + p_text + "\"";
}

String excerpt(const String &p_text, int p_length = 40) {
	const String t = bbcode_to_plain(p_text).strip_edges();
	return t.length() > p_length ? t.substr(0, p_length - 3) + "..." : t;
}

String join_tags(const Stmt *p_stmt) {
	Vector<String> out;
	for (int i = 0; i < p_stmt->tags.size(); i++) {
		if (p_stmt->tags[i].key != "id") {
			out.push_back(p_stmt->tags[i].key + (p_stmt->tags[i].value.is_empty() ? String() : ":" + p_stmt->tags[i].value));
		}
	}
	return String(", ").join(out);
}

// The statement as a writer would type its first line (without what is in its body).
String describe(const Stmt *p_s) {
	switch (p_s->type) {
		case ST_LINE: {
			String out = p_s->speaker.is_empty() ? String() : p_s->speaker;
			if (!p_s->mood.is_empty()) {
				out += " (" + p_s->mood + ")";
			}
			out += out.is_empty() ? p_s->text : ": " + p_s->text;
			if (!p_s->cond.is_empty()) {
				out += "  [if " + p_s->cond + "]";
			}
			if (p_s->once) {
				out += "  [once]";
			}
			return out;
		}
		case ST_CHOICE: {
			String out = "- " + p_s->text;
			if (!p_s->cond.is_empty()) {
				out += "  [if " + p_s->cond + "]";
			}
			if (p_s->locked) {
				out += "  [locked" + (p_s->locked_reason.is_empty() ? String() : " \"" + p_s->locked_reason + "\"") + "]";
			}
			if (p_s->once) {
				out += "  [once]";
			}
			if (p_s->fallback) {
				out += "  [fallback]";
			}
			return out;
		}
		case ST_IF:
			return String(p_s->elif ? "else if " : "if ") + p_s->expr;
		case ST_SET:
			return "set " + p_s->name + " " + (p_s->op.is_empty() ? String("=") : p_s->op) + " " + p_s->expr;
		case ST_DO:
			return "do " + p_s->expr;
		case ST_CUE:
			return "cue " + p_s->name + (p_s->args.is_empty() ? String() : " " + join_words(p_s->args));
		case ST_JUMP:
			return "-> " + p_s->target;
		case ST_CALL:
			return "call " + p_s->target;
		case ST_NODE:
			return "node " + p_s->name + (p_s->expr.is_empty() ? String() : "  when " + p_s->expr);
		case ST_POOL:
			return "pool " + p_s->name + (p_s->expr.is_empty() ? String() : "  when " + p_s->expr);
		default:
			return String();
	}
}

String what_of(const Stmt *p_s) {
	return stmt_type_name(p_s->type);
}

// Who a statement is, so the same one is found in the other version.
String item_key(const Stmt *p_s) {
	const String id = p_s->get_tag("id");
	switch (p_s->type) {
		case ST_LINE:
			return id.is_empty() ? "line:" + p_s->speaker + "|" + p_s->text : "id:" + id;
		case ST_CHOICE:
			return id.is_empty() ? "choice:" + p_s->text : "id:" + id;
		case ST_IF:
			return "if:" + p_s->expr;
		case ST_SET:
			return "set:" + p_s->name;
		case ST_DO:
			return "do:" + p_s->expr;
		case ST_CUE:
			return "cue:" + p_s->name;
		case ST_JUMP:
			return "jump:" + p_s->target;
		case ST_CALL:
			return "call:" + p_s->target;
		default:
			return String();
	}
}

// A line or a choice is something that can move to another node; a jump or a `set` is not worth reporting as moved.
bool movable(const String &p_key) {
	return p_key.begins_with("id:") || p_key.begins_with("line:") || p_key.begins_with("choice:");
}

void field_diff(const Stmt *p_a, const Stmt *p_b, Vector<String> &r_out) {
	auto text = [&](const char *p_label, const String &p_x, const String &p_y) {
		if (p_x != p_y) {
			r_out.push_back(String(p_label) + ": " + quote(p_x) + " -> " + quote(p_y));
		}
	};
	auto flag = [&](const char *p_label, bool p_x, bool p_y) {
		if (p_x != p_y) {
			r_out.push_back(String("[") + p_label + "] " + (p_y ? "added" : "removed"));
		}
	};
	switch (p_b->type) {
		case ST_LINE:
			text("speaker", p_a->speaker, p_b->speaker);
			text("mood", p_a->mood, p_b->mood);
			text("text", p_a->text, p_b->text);
			text("condition", p_a->cond, p_b->cond);
			flag("once", p_a->once, p_b->once);
			text("note for the translator", String("\n").join(p_a->notes), String("\n").join(p_b->notes));
			text("tags", join_tags(p_a), join_tags(p_b));
			break;
		case ST_CHOICE:
			text("text", p_a->text, p_b->text);
			text("condition", p_a->cond, p_b->cond);
			flag("locked", p_a->locked, p_b->locked);
			text("locked reason", p_a->locked_reason, p_b->locked_reason);
			flag("once", p_a->once, p_b->once);
			flag("fallback", p_a->fallback, p_b->fallback);
			text("note for the translator", String("\n").join(p_a->notes), String("\n").join(p_b->notes));
			text("tags", join_tags(p_a), join_tags(p_b));
			break;
		case ST_IF:
			text("condition", p_a->expr, p_b->expr);
			break;
		case ST_SET:
			text("variable", p_a->name, p_b->name);
			text("operator", p_a->op.is_empty() ? String("=") : p_a->op, p_b->op.is_empty() ? String("=") : p_b->op);
			text("value", p_a->expr, p_b->expr);
			break;
		case ST_DO:
			text("expression", p_a->expr, p_b->expr);
			break;
		case ST_CUE:
			text("cue", p_a->name, p_b->name);
			text("arguments", join_words(p_a->args), join_words(p_b->args));
			break;
		case ST_JUMP:
		case ST_CALL:
			text("target", p_a->target, p_b->target);
			break;
		default:
			break;
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// The statements of one node, flattened in the order they are written

struct Item {
	const Stmt *s = nullptr;
	String key;
	String context; // where it sits: `choice "I will." > if Quest.met_keeper`
	bool is_set() const { return s != nullptr; }
};

void flatten(const Stmt::Block &p_block, const String &p_context, Vector<Item> &r_out) {
	for (uint32_t i = 0; i < p_block.size(); i++) {
		const Stmt *c = p_block[i];
		switch (c->type) {
			case ST_COMMENT:
			case ST_USE_CAST:
			case ST_SPEAKER:
				break;
			case ST_CHOICES:
				flatten(c->blocks[0], p_context, r_out);
				break;
			default: {
				Item it;
				it.s = c;
				it.key = item_key(c);
				it.context = p_context;
				r_out.push_back(it);
				String inner = p_context + (p_context.is_empty() ? String() : " > ");
				if (c->type == ST_CHOICE) {
					if (c->blocks.size() > 0) {
						flatten(c->blocks[0], inner + "choice \"" + excerpt(c->text, 24) + "\"", r_out);
					}
				} else if (c->type == ST_IF) {
					if (c->blocks.size() > 0) {
						flatten(c->blocks[0], inner + "if " + c->expr, r_out);
					}
					if (c->blocks.size() > 1) {
						flatten(c->blocks[1], inner + "else (of if " + c->expr + ")", r_out);
					}
				}
			} break;
		}
	}
}

struct Op {
	enum Kind {
		MATCH,
		OLD,
		NEW,
	};
	Kind kind = MATCH;
	int a = -1;
	int b = -1;
};

// The statements both have, in order (a longest common subsequence), and what only one has.
Vector<Op> sequence_ops(const Vector<Item> &p_a, const Vector<Item> &p_b) {
	Vector<Op> head;
	Vector<Op> tail;
	int a0 = 0;
	int b0 = 0;
	int a1 = p_a.size();
	int b1 = p_b.size();
	while (a0 < a1 && b0 < b1 && p_a[a0].key == p_b[b0].key) {
		Op o;
		o.kind = Op::MATCH;
		o.a = a0++;
		o.b = b0++;
		head.push_back(o);
	}
	while (a0 < a1 && b0 < b1 && p_a[a1 - 1].key == p_b[b1 - 1].key) {
		Op o;
		o.kind = Op::MATCH;
		o.a = --a1;
		o.b = --b1;
		tail.push_back(o);
	}
	Vector<Op> mid;
	const int n = a1 - a0;
	const int m = b1 - b0;
	if ((int64_t)n * m > 4000000 || n == 0 || m == 0) {
		for (int i = a0; i < a1; i++) {
			Op o;
			o.kind = Op::OLD;
			o.a = i;
			mid.push_back(o);
		}
		for (int j = b0; j < b1; j++) {
			Op o;
			o.kind = Op::NEW;
			o.b = j;
			mid.push_back(o);
		}
	} else {
		Vector<int> dp;
		dp.resize((n + 1) * (m + 1));
		int *t = dp.ptrw();
		for (int i = n; i >= 0; i--) {
			for (int j = m; j >= 0; j--) {
				int v = 0;
				if (i < n && j < m) {
					v = p_a[a0 + i].key == p_b[b0 + j].key ? t[(i + 1) * (m + 1) + j + 1] + 1 : MAX(t[(i + 1) * (m + 1) + j], t[i * (m + 1) + j + 1]);
				}
				t[i * (m + 1) + j] = v;
			}
		}
		int i = 0;
		int j = 0;
		while (i < n || j < m) {
			Op o;
			if (i < n && j < m && p_a[a0 + i].key == p_b[b0 + j].key) {
				o.kind = Op::MATCH;
				o.a = a0 + i;
				o.b = b0 + j;
				i++;
				j++;
			} else if (i < n && (j >= m || t[(i + 1) * (m + 1) + j] >= t[i * (m + 1) + j + 1])) {
				o.kind = Op::OLD;
				o.a = a0 + i;
				i++;
			} else {
				o.kind = Op::NEW;
				o.b = b0 + j;
				j++;
			}
			mid.push_back(o);
		}
	}
	Vector<Op> out = head;
	out.append_array(mid);
	for (int i = tail.size() - 1; i >= 0; i--) {
		out.push_back(tail[i]);
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The comparison

struct Pending {
	enum Kind {
		CHANGED, // a statement both versions have, with something different in it
		OLD, // only the old version has it
		NEW, // only the new version has it
	};
	Kind kind = CHANGED;
	Item a;
	Item b;
	Vector<String> details;
	bool moved = false; // an OLD whose statement turned up elsewhere (it says nothing here), or a NEW that came from elsewhere
	int partner = -1; // the other end of a move
};

struct Group {
	String key; // the node as the new version names it (the old one's for a node that is gone)
	String old_key;
	const Stmt *old_entry = nullptr;
	const Stmt *new_entry = nullptr;
	Vector<String> details; // renamed, guard changed...
	int first = 0; // its Pending entries are [first, last)
	int last = 0;
};

struct Comparison {
	Vector<Pending> pend;
	Vector<Group> groups;

	void add_entry_ops(Group &r_group, const Vector<Item> &p_a, const Vector<Item> &p_b) {
		const Vector<Op> ops = sequence_ops(p_a, p_b);
		int i = 0;
		while (i < ops.size()) {
			if (ops[i].kind == Op::MATCH) {
				const Item &a = p_a[ops[i].a];
				const Item &b = p_b[ops[i].b];
				Vector<String> details;
				field_diff(a.s, b.s, details);
				if (!details.is_empty()) {
					Pending p;
					p.kind = Pending::CHANGED;
					p.a = a;
					p.b = b;
					p.details = details;
					pend.push_back(p);
				}
				i++;
				continue;
			}
			// A run of statements only one side has: those of the same kind and not both with an ID are the same statement, edited.
			int j = i;
			Vector<int> olds;
			Vector<int> news;
			while (j < ops.size() && ops[j].kind != Op::MATCH) {
				(ops[j].kind == Op::OLD ? olds : news).push_back(j);
				j++;
			}
			Vector<bool> used;
			used.resize(news.size());
			used.fill(false);
			// In the order they were written, so the pairs and the leftovers keep it.
			for (int k = i; k < j; k++) {
				if (ops[k].kind == Op::OLD) {
					const Item &a = p_a[ops[k].a];
					int partner = -1;
					for (int q = 0; q < news.size(); q++) {
						if (used[q]) {
							continue;
						}
						const Item &b = p_b[ops[news[q]].b];
						if (b.s->type != a.s->type) {
							continue;
						}
						const bool both_ids = !a.s->get_tag("id").is_empty() && !b.s->get_tag("id").is_empty();
						if (both_ids) {
							continue;
						}
						partner = q;
						break;
					}
					if (partner >= 0) {
						used.write[partner] = true;
						Pending p;
						p.kind = Pending::CHANGED;
						p.a = a;
						p.b = p_b[ops[news[partner]].b];
						field_diff(a.s, p.b.s, p.details);
						if (p.details.is_empty()) {
							p.details.push_back(describe(a.s) + "  ->  " + describe(p.b.s));
						}
						pend.push_back(p);
					} else {
						Pending p;
						p.kind = Pending::OLD;
						p.a = a;
						pend.push_back(p);
					}
				} else {
					int q = -1;
					for (int z = 0; z < news.size(); z++) {
						if (news[z] == k) {
							q = z;
							break;
						}
					}
					if (q >= 0 && !used[q]) {
						Pending p;
						p.kind = Pending::NEW;
						p.b = p_b[ops[k].b];
						pend.push_back(p);
					}
				}
			}
			i = j;
		}
	}
};

Dictionary make_change(const String &p_kind, const String &p_what, const String &p_node, const String &p_id, int p_old_line, int p_new_line, const String &p_old_text, const String &p_new_text, const String &p_context, const Vector<String> &p_details, const String &p_from = String()) {
	Dictionary d;
	d["kind"] = p_kind;
	d["what"] = p_what;
	d["node"] = p_node;
	d["id"] = p_id;
	d["old_line"] = p_old_line;
	d["new_line"] = p_new_line;
	d["old_text"] = p_old_text;
	d["new_text"] = p_new_text;
	d["context"] = p_context;
	d["from_node"] = p_from;
	Array details;
	for (const String &s : p_details) {
		details.push_back(s);
	}
	d["details"] = details;
	return d;
}

void parse_into(const String &p_text, Tree &r_tree) {
	Vector<Diagnostic> ignored;
	r_tree.parse(p_text, ignored);
}

Array collect_ids(const Vector<Item> &p_items) {
	Array out;
	for (const Item &it : p_items) {
		if (movable(it.key)) {
			out.push_back(it.key);
		}
	}
	return out;
}

} // namespace

Dictionary DialogueDiff::compare(const String &p_old, const String &p_new, const String &p_old_name, const String &p_new_name) {
	Tree old_tree;
	Tree new_tree;
	parse_into(p_old, old_tree);
	parse_into(p_new, new_tree);

	Array changes;
	int added = 0;
	int removed = 0;
	int changed = 0;
	int moved = 0;
	int nodes_added = 0;
	int nodes_removed = 0;
	int nodes_changed = 0;
	auto count = [&](const String &p_kind) {
		if (p_kind == "added") {
			added++;
		} else if (p_kind == "removed") {
			removed++;
		} else if (p_kind == "changed") {
			changed++;
		} else {
			moved++;
		}
	};

	// Speakers and cast files first: who is in the conversation.
	{
		HashMap<String, const Stmt *> old_speakers;
		for (uint32_t i = 0; i < old_tree.root.size(); i++) {
			if (old_tree.root[i]->type == ST_SPEAKER) {
				old_speakers[old_tree.root[i]->name] = old_tree.root[i];
			} else if (old_tree.root[i]->type == ST_USE_CAST) {
				old_speakers["cast:" + old_tree.root[i]->name] = old_tree.root[i];
			}
		}
		for (uint32_t i = 0; i < new_tree.root.size(); i++) {
			const Stmt *s = new_tree.root[i];
			if (s->type != ST_SPEAKER && s->type != ST_USE_CAST) {
				continue;
			}
			const bool cast = s->type == ST_USE_CAST;
			const String key = cast ? "cast:" + s->name : s->name;
			const String what = cast ? "cast" : "speaker";
			const String label = cast ? "use cast \"" + s->name + "\"" : "speaker " + s->name + (s->display.is_empty() ? String() : " \"" + s->display + "\"");
			HashMap<String, const Stmt *>::Iterator it = old_speakers.find(key);
			if (!it) {
				changes.push_back(make_change("added", what, "", String(), 0, s->line, String(), label, String(), Vector<String>()));
				count("added");
				continue;
			}
			Vector<String> details;
			if (!cast) {
				if (it->value->display != s->display) {
					details.push_back("name: " + quote(it->value->display) + " -> " + quote(s->display));
				}
				HashSet<String> keys;
				for (int k = 0; k < it->value->props.size(); k++) {
					keys.insert(it->value->props[k].key);
				}
				for (int k = 0; k < s->props.size(); k++) {
					keys.insert(s->props[k].key);
				}
				Vector<String> sorted;
				for (const String &k : keys) {
					sorted.push_back(k);
				}
				sorted.sort();
				for (const String &k : sorted) {
					const String x = it->value->get_prop(k);
					const String y = s->get_prop(k);
					if (x != y) {
						details.push_back(k + ": " + quote(x) + " -> " + quote(y));
					}
				}
			}
			if (!details.is_empty()) {
				changes.push_back(make_change("changed", what, "", String(), it->value->line, s->line, label, label, String(), details));
				count("changed");
			}
			old_speakers.erase(key);
		}
		for (uint32_t i = 0; i < old_tree.root.size(); i++) {
			const Stmt *s = old_tree.root[i];
			if (s->type != ST_SPEAKER && s->type != ST_USE_CAST) {
				continue;
			}
			const bool cast = s->type == ST_USE_CAST;
			const String key = cast ? "cast:" + s->name : s->name;
			if (old_speakers.has(key)) {
				changes.push_back(make_change("removed", cast ? "cast" : "speaker", "", String(), s->line, 0, cast ? "use cast \"" + s->name + "\"" : "speaker " + s->name, String(), String(), Vector<String>()));
				count("removed");
			}
		}
	}

	// Nodes: by name; the rest by what they hold.
	Vector<String> old_keys;
	Vector<String> new_keys;
	const Vector<Stmt *> old_entries = old_tree.get_entries_in_order(&old_keys);
	const Vector<Stmt *> new_entries = new_tree.get_entries_in_order(&new_keys);
	HashMap<String, int> old_by_key;
	for (int i = 0; i < old_keys.size(); i++) {
		old_by_key[old_keys[i]] = i;
	}
	Vector<int> new_to_old;
	new_to_old.resize(new_entries.size());
	new_to_old.fill(-1);
	Vector<bool> old_used;
	old_used.resize(old_entries.size());
	old_used.fill(false);
	for (int i = 0; i < new_keys.size(); i++) {
		HashMap<String, int>::Iterator it = old_by_key.find(new_keys[i]);
		if (it) {
			new_to_old.write[i] = it->value;
			old_used.write[it->value] = true;
		}
	}
	Vector<Vector<Item>> old_items;
	Vector<Vector<Item>> new_items;
	old_items.resize(old_entries.size());
	new_items.resize(new_entries.size());
	for (int i = 0; i < old_entries.size(); i++) {
		flatten(old_entries[i]->blocks[0], String(), old_items.write[i]);
	}
	for (int i = 0; i < new_entries.size(); i++) {
		flatten(new_entries[i]->blocks[0], String(), new_items.write[i]);
	}
	// A node that was renamed is the unmatched old one that shares most lines with an unmatched new one.
	Vector<String> rename_notes;
	rename_notes.resize(new_entries.size());
	for (int i = 0; i < new_entries.size(); i++) {
		if (new_to_old[i] >= 0) {
			continue;
		}
		const Array mine = collect_ids(new_items[i]);
		if (mine.is_empty()) {
			continue;
		}
		int best = -1;
		int best_overlap = 0;
		for (int o = 0; o < old_entries.size(); o++) {
			if (old_used[o]) {
				continue;
			}
			const Array theirs = collect_ids(old_items[o]);
			int overlap = 0;
			for (int k = 0; k < mine.size(); k++) {
				overlap += theirs.has(mine[k]) ? 1 : 0;
			}
			if (overlap > best_overlap && overlap * 2 >= MIN(mine.size(), theirs.size())) {
				best_overlap = overlap;
				best = o;
			}
		}
		if (best >= 0) {
			new_to_old.write[i] = best;
			old_used.write[best] = true;
			rename_notes.write[i] = "renamed from `" + old_keys[best] + "`";
		}
	}

	Comparison cmp;
	for (int i = 0; i < new_entries.size(); i++) {
		Group g;
		g.key = new_keys[i];
		g.new_entry = new_entries[i];
		g.first = cmp.pend.size();
		if (new_to_old[i] >= 0) {
			g.old_entry = old_entries[new_to_old[i]];
			g.old_key = old_keys[new_to_old[i]];
			if (!rename_notes[i].is_empty()) {
				g.details.push_back(rename_notes[i]);
			}
			if (g.old_entry->type != g.new_entry->type) {
				g.details.push_back(String("is now a ") + (g.new_entry->type == ST_POOL ? "pool" : "node") + ", was a " + (g.old_entry->type == ST_POOL ? "pool" : "node"));
			}
			if (g.old_entry->expr != g.new_entry->expr) {
				g.details.push_back("guard (`when`): " + quote(g.old_entry->expr) + " -> " + quote(g.new_entry->expr));
			}
			if (g.old_entry->cooldown != g.new_entry->cooldown) {
				g.details.push_back("cooldown: " + format_duration(g.old_entry->cooldown) + " -> " + format_duration(g.new_entry->cooldown));
			}
			cmp.add_entry_ops(g, old_items[new_to_old[i]], new_items[i]);
		} else {
			for (const Item &it : new_items[i]) {
				Pending p;
				p.kind = Pending::NEW;
				p.b = it;
				cmp.pend.push_back(p);
			}
		}
		g.last = cmp.pend.size();
		cmp.groups.push_back(g);
	}
	for (int o = 0; o < old_entries.size(); o++) {
		if (old_used[o]) {
			continue;
		}
		Group g;
		g.key = old_keys[o];
		g.old_key = old_keys[o];
		g.old_entry = old_entries[o];
		g.first = cmp.pend.size();
		for (const Item &it : old_items[o]) {
			Pending p;
			p.kind = Pending::OLD;
			p.a = it;
			cmp.pend.push_back(p);
		}
		g.last = cmp.pend.size();
		cmp.groups.push_back(g);
	}

	// A line or choice that left one place and appeared in another is moved, not removed and added.
	{
		HashMap<String, Vector<int>> added_by_key;
		for (int i = 0; i < cmp.pend.size(); i++) {
			if (cmp.pend[i].kind == Pending::NEW && movable(cmp.pend[i].b.key)) {
				added_by_key[cmp.pend[i].b.key].push_back(i);
			}
		}
		for (int i = 0; i < cmp.pend.size(); i++) {
			Pending &p = cmp.pend.write[i];
			if (p.kind != Pending::OLD || !movable(p.a.key)) {
				continue;
			}
			HashMap<String, Vector<int>>::Iterator it = added_by_key.find(p.a.key);
			if (!it) {
				continue;
			}
			int found = -1;
			for (int q : it->value) {
				if (!cmp.pend[q].moved) {
					found = q;
					break;
				}
			}
			if (found < 0) {
				continue;
			}
			p.moved = true;
			p.partner = found;
			Pending &dest = cmp.pend.write[found];
			dest.moved = true;
			dest.partner = i;
			dest.a = p.a;
			field_diff(p.a.s, dest.b.s, dest.details);
		}
	}

	for (const Group &g : cmp.groups) {
		const bool is_new = g.old_entry == nullptr;
		const bool is_gone = g.new_entry == nullptr;
		const Stmt *e = is_gone ? g.old_entry : g.new_entry;
		const String what = e->type == ST_POOL ? "pool" : "node";
		Array group_changes;
		for (int i = g.first; i < g.last; i++) {
			const Pending &p = cmp.pend[i];
			const Stmt *sb = p.b.s;
			const Stmt *sa = p.a.s;
			if (p.kind == Pending::OLD) {
				if (p.moved) {
					continue; // said where it went
				}
				const String id = sa->get_tag("id");
				group_changes.push_back(make_change("removed", what_of(sa), g.key, id, sa->line, 0, describe(sa), String(), p.a.context, Vector<String>()));
				removed++;
			} else if (p.kind == Pending::NEW) {
				const String id = sb->get_tag("id");
				if (p.moved) {
					const Pending &from = cmp.pend[p.partner];
					String from_node;
					for (const Group &og : cmp.groups) {
						if (p.partner >= og.first && p.partner < og.last) {
							from_node = og.old_key.is_empty() ? og.key : og.old_key;
							break;
						}
					}
					Vector<String> details = p.details;
					const bool same_node = from_node == g.key || from_node == g.old_key;
					details.insert(0, same_node ? String("moved within the node") : "moved from node `" + from_node + "`");
					group_changes.push_back(make_change("moved", what_of(sb), g.key, id, from.a.s->line, sb->line, describe(from.a.s), describe(sb), p.b.context, details, same_node ? String() : from_node));
					moved++;
				} else {
					group_changes.push_back(make_change("added", what_of(sb), g.key, id, 0, sb->line, String(), describe(sb), p.b.context, Vector<String>()));
					added++;
				}
			} else {
				const String id = sb->get_tag("id");
				group_changes.push_back(make_change("changed", what_of(sb), g.key, id, sa->line, sb->line, describe(sa), describe(sb), p.b.context, p.details));
				changed++;
			}
		}
		const bool node_level = is_new || is_gone || !g.details.is_empty();
		if (!node_level && group_changes.is_empty()) {
			continue;
		}
		if (is_new) {
			nodes_added++;
		} else if (is_gone) {
			nodes_removed++;
		} else {
			nodes_changed++;
		}
		if (node_level) {
			const String kind = is_new ? "added" : (is_gone ? "removed" : "changed");
			count(kind);
			changes.push_back(make_change(kind, what, g.key, String(), is_new ? 0 : g.old_entry->line, is_gone ? 0 : g.new_entry->line, is_new ? String() : describe(g.old_entry), is_gone ? String() : describe(g.new_entry), String(), g.details));
		}
		for (int i = 0; i < group_changes.size(); i++) {
			changes.push_back(group_changes[i]);
		}
	}

	Dictionary summary;
	summary["added"] = added;
	summary["removed"] = removed;
	summary["changed"] = changed;
	summary["moved"] = moved;
	summary["nodes_added"] = nodes_added;
	summary["nodes_removed"] = nodes_removed;
	summary["nodes_changed"] = nodes_changed;
	Dictionary out;
	out["old_name"] = p_old_name;
	out["new_name"] = p_new_name;
	out["empty"] = changes.is_empty();
	out["summary"] = summary;
	out["changes"] = changes;
	return out;
}

Dictionary DialogueDiff::compare_files(const String &p_old_path, const String &p_new_path) {
	Dictionary out;
	Error err = OK;
	Ref<FileAccess> a = FileAccess::open(p_old_path, FileAccess::READ, &err);
	if (err != OK) {
		out["error"] = "Could not read " + p_old_path + ".";
		return out;
	}
	Ref<FileAccess> b = FileAccess::open(p_new_path, FileAccess::READ, &err);
	if (err != OK) {
		out["error"] = "Could not read " + p_new_path + ".";
		return out;
	}
	return compare(a->get_as_text(), b->get_as_text(), p_old_path, p_new_path);
}

static bool _run_git(const String &p_dir, const Vector<String> &p_args, String &r_out, int &r_exit, bool p_stderr = false) {
	List<String> args;
	args.push_back("-C");
	args.push_back(p_dir);
	for (const String &a : p_args) {
		args.push_back(a);
	}
	r_out = String();
	r_exit = -1;
	const Error err = OS::get_singleton()->execute("git", args, &r_out, &r_exit, p_stderr);
	return err == OK;
}

String DialogueDiff::get_git_text(const String &p_path, const String &p_revision, String *r_error, bool *r_exists) {
	if (r_exists) {
		*r_exists = false;
	}
	const String global = ProjectSettings::get_singleton()->globalize_path(p_path);
	const String dir = global.get_base_dir();
	String out;
	int code = -1;
	Vector<String> probe;
	probe.push_back("rev-parse");
	probe.push_back("--is-inside-work-tree");
	if (!_run_git(dir, probe, out, code) || code != 0) {
		if (r_error) {
			*r_error = "git could not be run here, or " + dir + " is not inside a git repository.";
		}
		return String();
	}
	Vector<String> show;
	show.push_back("show");
	show.push_back(p_revision + ":./" + global.get_file());
	if (!_run_git(dir, show, out, code) || code != 0) {
		if (r_error) {
			*r_error = String(); // not in that revision: a new file
		}
		return String();
	}
	if (r_exists) {
		*r_exists = true;
	}
	return out;
}

Dictionary DialogueDiff::compare_with_git(const String &p_path, const String &p_revision, const Variant &p_current_text) {
	Dictionary out;
	String error;
	bool exists = false;
	const String old_text = get_git_text(p_path, p_revision, &error, &exists);
	if (!error.is_empty()) {
		out["error"] = error;
		return out;
	}
	String new_text;
	if (p_current_text.get_type() == Variant::STRING) {
		new_text = p_current_text;
	} else {
		Error err = OK;
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
		if (err != OK) {
			out["error"] = "Could not read " + p_path + ".";
			return out;
		}
		new_text = f->get_as_text();
	}
	return compare(old_text, new_text, p_path.get_file() + " (" + (exists ? p_revision : String("not in ") + p_revision) + ")", p_path.get_file() + " (now)");
}

// ---------------------------------------------------------------------------------------------------------------------------
// Text and HTML

static String _marker(const String &p_kind) {
	if (p_kind == "added") {
		return "+";
	}
	if (p_kind == "removed") {
		return "-";
	}
	if (p_kind == "moved") {
		return ">";
	}
	return "~";
}

static String _where(const Dictionary &p_c) {
	const int o = p_c.get("old_line", 0);
	const int n = p_c.get("new_line", 0);
	if (n > 0 && o > 0 && o != n) {
		return vformat("line %d, was line %d", n, o);
	}
	if (n > 0) {
		return vformat("line %d", n);
	}
	if (o > 0) {
		return vformat("was line %d", o);
	}
	return String();
}

static String _headline(const Dictionary &p_c) {
	String what = p_c["what"];
	String s = what;
	const String id = p_c.get("id", "");
	if (!id.is_empty()) {
		s += " #" + id;
	}
	if (what == "node" || what == "pool") {
		s = what + " `" + String(p_c.get("node", "")) + "`";
	}
	const String where = _where(p_c);
	if (!where.is_empty()) {
		s += " (" + where + ")";
	}
	return s;
}

static String _shown_text(const Dictionary &p_c) {
	const String kind = p_c["kind"];
	return kind == "removed" ? String(p_c.get("old_text", "")) : String(p_c.get("new_text", ""));
}

String DialogueDiff::change_title(const Dictionary &p_change) {
	const String ctx = p_change.get("context", "");
	return _marker(p_change.get("kind", "changed")) + " " + _headline(p_change) + (ctx.is_empty() ? String() : ", in " + ctx);
}

String DialogueDiff::to_text(const Dictionary &p_diff) {
	if (p_diff.has("error")) {
		return String(p_diff["error"]) + "\n";
	}
	String out = "Story changes: " + String(p_diff.get("old_name", "")) + " -> " + String(p_diff.get("new_name", "")) + "\n";
	const Dictionary sum = p_diff.get("summary", Dictionary());
	if (bool(p_diff.get("empty", true))) {
		return out + "No changes to the story (comments, blank lines and node positions do not count).\n";
	}
	out += vformat("%d added, %d removed, %d changed, %d moved.\n", int(sum.get("added", 0)), int(sum.get("removed", 0)), int(sum.get("changed", 0)), int(sum.get("moved", 0)));
	String current;
	bool first = true;
	const Array changes = p_diff.get("changes", Array());
	for (int i = 0; i < changes.size(); i++) {
		const Dictionary c = changes[i];
		const String node = c.get("node", "");
		const String what = c["what"];
		if (first || node != current) {
			current = node;
			first = false;
			out += node.is_empty() ? String("\ncast and speakers\n") : "\n" + String(what == "pool" ? "pool " : "node ") + node + "\n";
		}
		out += "  " + change_title(c) + "\n";
		const String shown = _shown_text(c);
		if (!shown.is_empty() && c["kind"] != "changed") {
			out += "      " + shown + "\n";
		}
		const Array details = c.get("details", Array());
		for (int k = 0; k < details.size(); k++) {
			out += "      " + String(details[k]) + "\n";
		}
	}
	return out;
}

String DialogueDiff::to_html(const Dictionary &p_diff, const String &p_title) {
	const String title = p_title.is_empty() ? String("Story changes") : p_title;
	String out = "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>" + title.xml_escape() + "</title>\n";
	out += "<style>body{font:15px/1.5 system-ui,sans-serif;margin:2em auto;max-width:56em;padding:0 1em;color:#222}"
		   "h1{font-size:1.4em}h2{font-size:1.1em;margin:1.6em 0 .4em;border-bottom:1px solid #ccc}"
		   ".c{margin:.5em 0;padding:.3em .7em;border-left:4px solid #999;background:#f6f6f6}"
		   ".added{border-color:#2e9e44;background:#eaf7ed}.removed{border-color:#c0392b;background:#fbeceb}"
		   ".changed{border-color:#d68910;background:#fdf4e3}.moved{border-color:#2874a6;background:#e9f2f9}"
		   ".k{font-weight:600;text-transform:uppercase;font-size:.75em;letter-spacing:.05em;margin-right:.5em}"
		   ".w{color:#666;font-size:.85em}.t{margin:.2em 0 0 0;font-family:ui-monospace,monospace;white-space:pre-wrap}"
		   ".d{margin:.2em 0 0 1em;font-family:ui-monospace,monospace;font-size:.9em;white-space:pre-wrap}</style></head><body>\n";
	out += "<h1>" + title.xml_escape() + "</h1>\n";
	if (p_diff.has("error")) {
		out += "<p>" + String(p_diff["error"]).xml_escape() + "</p></body></html>\n";
		return out;
	}
	out += "<p>" + String(p_diff.get("old_name", "")).xml_escape() + " &rarr; " + String(p_diff.get("new_name", "")).xml_escape() + "</p>\n";
	if (bool(p_diff.get("empty", true))) {
		out += "<p>No changes to the story (comments, blank lines and node positions do not count).</p></body></html>\n";
		return out;
	}
	const Dictionary sum = p_diff.get("summary", Dictionary());
	out += vformat("<p>%d added, %d removed, %d changed, %d moved.</p>\n", int(sum.get("added", 0)), int(sum.get("removed", 0)), int(sum.get("changed", 0)), int(sum.get("moved", 0)));
	String current;
	bool first = true;
	const Array changes = p_diff.get("changes", Array());
	for (int i = 0; i < changes.size(); i++) {
		const Dictionary c = changes[i];
		const String node = c.get("node", "");
		const String what = c["what"];
		if (first || node != current) {
			current = node;
			first = false;
			out += "<h2>" + (node.is_empty() ? String("Cast and speakers") : String(what == "pool" ? "Pool " : "Node ") + node).xml_escape() + "</h2>\n";
		}
		const String kind = c["kind"];
		const String ctx = c.get("context", "");
		out += "<div class=\"c " + kind + "\"><span class=\"k\">" + kind + "</span>" + _headline(c).xml_escape();
		if (!ctx.is_empty()) {
			out += " <span class=\"w\">in " + ctx.xml_escape() + "</span>";
		}
		const String shown = _shown_text(c);
		if (!shown.is_empty() && kind != "changed") {
			out += "<div class=\"t\">" + shown.xml_escape() + "</div>";
		}
		const Array details = c.get("details", Array());
		for (int k = 0; k < details.size(); k++) {
			out += "<div class=\"d\">" + String(details[k]).xml_escape() + "</div>";
		}
		out += "</div>\n";
	}
	out += "</body></html>\n";
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// --dialogue-diff

int DialogueDiff::run(const List<String> &p_args) {
	bool seen = false;
	bool html = false;
	bool json = false;
	bool git = false;
	String revision = "HEAD";
	String out_path;
	Vector<String> paths;
	for (const List<String>::Element *E = p_args.front(); E; E = E->next()) {
		const String &arg = E->get();
		if (!seen) {
			seen = arg == "--dialogue-diff";
			continue;
		}
		if (arg == "--html") {
			html = true;
		} else if (arg == "--json") {
			json = true;
		} else if (arg == "--git") {
			git = true;
		} else if (arg == "--rev" && E->next()) {
			E = E->next();
			revision = E->get();
		} else if (arg == "--out" && E->next()) {
			E = E->next();
			out_path = E->get();
		} else if (arg == "--path" && E->next()) {
			E = E->next();
		} else if (!arg.begins_with("-")) {
			paths.push_back(arg);
		}
	}
	const bool have_project = !ProjectSettings::get_singleton()->get_resource_path().is_empty();
	Vector<Dictionary> diffs;
	if (git) {
		Vector<String> files = paths;
		if (files.is_empty()) {
			if (!have_project) {
				OS::get_singleton()->printerr("--dialogue-diff --git works on a Godot project: run it in the project's folder, add --path <project>, or name the files.\n");
				return 1;
			}
			const String dir = ProjectSettings::get_singleton()->get_resource_path();
			String listed;
			int code = -1;
			Vector<String> changed_args;
			changed_args.push_back("diff");
			changed_args.push_back("--name-only");
			changed_args.push_back("--relative");
			changed_args.push_back(revision);
			changed_args.push_back("--");
			changed_args.push_back("*.talk");
			if (!_run_git(dir, changed_args, listed, code) || code != 0) {
				OS::get_singleton()->printerr("git could not list the changed files: is the project in a git repository?\n");
				return 1;
			}
			Vector<String> untracked_args;
			untracked_args.push_back("ls-files");
			untracked_args.push_back("--others");
			untracked_args.push_back("--exclude-standard");
			untracked_args.push_back("--");
			untracked_args.push_back("*.talk");
			String more;
			if (_run_git(dir, untracked_args, more, code) && code == 0) {
				listed += "\n" + more;
			}
			for (const String &f : listed.split("\n", false)) {
				const String name = f.strip_edges();
				if (!name.is_empty() && FileAccess::exists(dir.path_join(name))) {
					files.push_back(dir.path_join(name));
				}
			}
		}
		for (const String &f : files) {
			Dictionary d = compare_with_git(f, revision);
			if (d.has("error")) {
				OS::get_singleton()->printerr("%s\n", String(d["error"]).utf8().get_data());
				return 1;
			}
			diffs.push_back(d);
		}
	} else {
		if (paths.size() != 2) {
			OS::get_singleton()->printerr("--dialogue-diff needs the old file and the new one (--dialogue-diff old.talk new.talk), or --git [files] to compare with the committed version.\n");
			return 1;
		}
		const Dictionary d = compare_files(paths[0], paths[1]);
		if (d.has("error")) {
			OS::get_singleton()->printerr("%s\n", String(d["error"]).utf8().get_data());
			return 1;
		}
		diffs.push_back(d);
	}
	String out;
	if (json) {
		Array all;
		for (const Dictionary &d : diffs) {
			all.push_back(d);
		}
		out = JSON::stringify(all, "  ") + "\n";
	} else if (html) {
		// One page for all of them: each file's own page body is what to_html makes, so a single file is its own document.
		if (diffs.size() == 1) {
			out = to_html(diffs[0], "Story changes: " + String(diffs[0].get("new_name", "")));
		} else {
			out = "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>Story changes</title></head><body>\n<h1>Story changes</h1>\n";
			for (const Dictionary &d : diffs) {
				String page = to_html(d, String(d.get("new_name", "")));
				const int body = page.find("<body>");
				const int end = page.rfind("</body>");
				out += body >= 0 && end > body ? page.substr(body + 6, end - body - 6) : page;
			}
			out += "</body></html>\n";
		}
	} else {
		if (diffs.is_empty()) {
			out = "No .talk files have changed.\n";
		}
		for (const Dictionary &d : diffs) {
			out += to_text(d) + "\n";
		}
	}
	if (out_path.is_empty()) {
		OS::get_singleton()->print("%s", out.utf8().get_data());
	} else {
		Ref<FileAccess> f = FileAccess::open(out_path, FileAccess::WRITE);
		if (f.is_null()) {
			OS::get_singleton()->printerr("Could not write %s.\n", out_path.utf8().get_data());
			return 1;
		}
		f->store_string(out);
	}
	return 0;
}

const char *DialogueDiff::get_help() {
	return "Show what changed in the story between two versions of a .talk file, by structure rather than by text line: nodes added, removed, renamed or moved, lines and choices by ID (what was said differently, what was moved to another node), and changed conditions, jumps, set, do and cue commands. Comments, blank lines and node positions do not count. --dialogue-diff old.talk new.talk compares two files; --dialogue-diff --git [files] compares each file (or every changed or new .talk file of the project) with its committed version (--rev <revision>, default HEAD). Add --html for a page a reviewer can read, --json for machine-readable output, --out <file> to write it to a file. Exit code 0 unless the files cannot be read.\n";
}

void DialogueDiff::_bind_methods() {
	ClassDB::bind_static_method("DialogueDiff", D_METHOD("compare", "old_text", "new_text", "old_name", "new_name"), &DialogueDiff::compare, DEFVAL(String()), DEFVAL(String()));
	ClassDB::bind_static_method("DialogueDiff", D_METHOD("compare_files", "old_path", "new_path"), &DialogueDiff::compare_files);
	ClassDB::bind_static_method("DialogueDiff", D_METHOD("compare_with_git", "path", "revision", "current_text"), &DialogueDiff::compare_with_git, DEFVAL("HEAD"), DEFVAL(Variant()));
	ClassDB::bind_static_method("DialogueDiff", D_METHOD("change_title", "change"), &DialogueDiff::change_title);
	ClassDB::bind_static_method("DialogueDiff", D_METHOD("to_text", "diff"), &DialogueDiff::to_text);
	ClassDB::bind_static_method("DialogueDiff", D_METHOD("to_html", "diff", "title"), &DialogueDiff::to_html, DEFVAL(String()));
}
