/**************************************************************************/
/*  html_binding.cpp                                                      */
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

#include "html_binding.h"

#include "../dom/html_parser.h"
#include "../language/lang_problems.h"
#include "form_controls.h"
#include "html_locale_format.h"
#include "html_model_history.h"
#include "html_view.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// Internals

namespace HtmlUI {

// Lets an expression read the members of a Dictionary model the way it reads the properties of an Object: Expression turns a
// bare `player` into `self.player`, and `self` has to be an Object.
class HtmlBindProxy : public Object {
	GDCLASS(HtmlBindProxy, Object);

	Variant target;

protected:
	static void _bind_methods() {}

	bool _get(const StringName &p_name, Variant &r_ret) const {
		if (target.get_type() == Variant::DICTIONARY) {
			const Dictionary d = target;
			if (const Variant *v = d.getptr(p_name)) {
				r_ret = *v;
				return true;
			}
		} else if (Object *o = target.get_validated_object()) {
			bool valid = false;
			const Variant v = o->get(p_name, &valid);
			if (valid) {
				r_ret = v;
				return true;
			}
		}
		return false;
	}

public:
	void set_target(const Variant &p_target) { target = p_target; }
	Object *get_target_object() const { return target.get_validated_object(); }

	// The locale helpers a binding expression can call next to the model's own members: `format_number(score)`,
	// `format_percent(hp / max_hp)`, `format_date(stamp, "long")`, `format_currency(price, "EUR")`, `format_relative_time(-3, "day")`.
	// Anything else goes to the model when that is an Object.
	virtual Variant call_const(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) override {
		const String m = p_method;
		auto arg_or = [&](int p_i, const Variant &p_default) { return p_i < p_argcount ? *p_args[p_i] : p_default; };
		r_error.error = Callable::CallError::CALL_OK;
		if (m == "format_number" && p_argcount >= 1 && p_argcount <= 3) {
			return HtmlUI::LocaleFormat::format_number(*p_args[0], arg_or(1, -1), arg_or(2, String()));
		}
		if (m == "format_percent" && p_argcount >= 1 && p_argcount <= 3) {
			return HtmlUI::LocaleFormat::format_percent(*p_args[0], arg_or(1, 0), arg_or(2, String()));
		}
		if (m == "format_date" && p_argcount >= 1 && p_argcount <= 3) {
			return HtmlUI::LocaleFormat::format_date(*p_args[0], arg_or(1, "medium"), arg_or(2, String()), true);
		}
		if (m == "format_currency" && p_argcount >= 2 && p_argcount <= 4) {
			return HtmlUI::LocaleFormat::format_currency(*p_args[0], *p_args[1], arg_or(2, "symbol"), arg_or(3, String()));
		}
		if (m == "format_relative_time" && p_argcount >= 2 && p_argcount <= 5) {
			return HtmlUI::LocaleFormat::format_relative_time(*p_args[0], *p_args[1], arg_or(2, "long"), arg_or(3, "always"), arg_or(4, String()));
		}
		if (Object *o = target.get_validated_object()) {
			if (o->has_method(p_method)) {
				return o->call_const(p_method, p_args, p_argcount, r_error);
			}
		}
		return Object::call_const(p_method, p_args, p_argcount, r_error);
	}
};

// The call check of a sandboxed page's expressions (HtmlView::sandbox_allows_call): every method an expression calls goes through
// Expression's call filter, which is how a page cannot name a call path that skips it. A bare name is called on the base: the model
// itself, or the proxy that forwards to it, whose locale helpers (format_number() and the like) are the page's own.
static bool binding_call_filter(void *p_view, const Variant &p_receiver, const StringName &p_method, const Variant **p_args, int p_argc, Object *p_base, String &r_reason) {
	const HtmlView *view = static_cast<const HtmlView *>(p_view);
	if (!view->get_sandbox()) {
		return true;
	}
	if (HtmlBindProxy *proxy = Object::cast_to<HtmlBindProxy>(p_base)) {
		if (p_receiver.get_validated_object() == proxy) {
			if (String(p_method).begins_with("format_")) {
				return true;
			}
			Object *target = proxy->get_target_object();
			if (!target) {
				return true; // a Dictionary model has no methods: the call fails by itself
			}
			return view->sandbox_allows_call(Variant(target), p_method, p_args, p_argc, target, r_reason);
		}
	}
	return view->sandbox_allows_call(p_receiver, p_method, p_args, p_argc, p_base, r_reason);
}

// The same for the global utility functions (instance_from_id(), str_to_var(), ...), which Expression runs without the call filter.
static bool binding_utility_filter(void *p_view, const StringName &p_function, const Variant **p_args, int p_argc, String &r_reason) {
	return static_cast<const HtmlView *>(p_view)->sandbox_allows_function(p_function, r_reason);
}

} // namespace HtmlUI

struct ViewBindings::Scope {
	Scope *parent = nullptr;
	StringName item_name;
	Vector<StringName> index_names;
	Variant item;
	int64_t index = 0;
	bool path_known = false;
	Vector<StringName> item_path; // Model path of the item, ending in `*` (the row).
	Vector<int64_t *> wild_indexes; // The `index` of this scope and of the outer scopes the path runs through, outermost first.
	Vector<BindDep> source_deps; // When the path is not known: what the list expression read.
	HashSet<uint32_t> item_users;
	HashSet<uint32_t> index_users;
	// The bindings sitting in this row whose model dependencies run through the row (`items.*.name`): a change to one entry looks only at
	// its row's bindings, not at the bindings of every row (_register_deps, _mark_path). Only for the rows of a list at the top level.
	LocalVector<uint32_t> row_bindings;
	// The bind:for binding that made this row: where a write to the bare row variable goes (bind:value="item").
	uint32_t for_id = UINT32_MAX;
	uint32_t for_serial = 0;
};

struct ViewBindings::Program {
	struct Input {
		Scope *scope = nullptr;
		bool is_index = false;
		bool is_event = false; // `$event`: the event a handler runs for (Program::event), no row variable
		StringName global; // An autoload or engine singleton name: the model's member of that name if it has one, else the global
	};
	Variant event;
	String text;
	Ref<Expression> expr;
	bool ok = false;
	bool whole = false; // A single path: walked directly, Expression is not involved.
	bool uses_model = false;
	bool wide = false;
	Vector<String> input_names;
	LocalVector<Input> inputs;
	LocalVector<Chain> chains;
	// The fast form (task 725): every path of the text is read once by _run and handed to `expr` as an input, so the Expression
	// holds no property reads of its own. `expr` is then that rewritten text; `legacy` is the original text, parsed the first time
	// a path does not resolve (an untaken side of a conditional may be one) so that every error is the one the original gives.
	bool fast = false;
	bool uses_format = false; // The text names a locale helper: a bare call goes through the proxy even when the model is an Object.
	String legacy_text;
	Ref<Expression> legacy;
	LocalVector<uint32_t> fast_inputs; // The scope variables the rewritten text may still name: indexes into `inputs`.
	LocalVector<uint32_t> slot_chain; // Each distinct path: the index of its first chain.
};

struct ViewBindings::HandlerProgram {
	Program program;
	bool in_use = false;
};

struct ViewBindings::Row {
	Variant key;
	Scope *scope = nullptr; // Null for a conditional <template> (its content shares the binding's scope).
	LocalVector<NodeId> nodes;
	LocalVector<uint32_t> generations;
	int old_pos = -1;
	uint32_t pass = 0;
};

struct ViewBindings::ForState {
	NodeId tmpl = INVALID_NODE;
	bool single = false; // A conditional <template>: zero or one row.
	Scope proto; // The scope the key expression and the dependency analysis see; rows get their own.
	Program key;
	bool has_key = false;
	LocalVector<NodeId> content; // The template's children, taken out of the document: rows are clones of these.
	LocalVector<uint32_t> content_generations;
	LocalVector<Row *> rows;
	HashMap<Variant, Row *, HashMapHasherDefault, StringLikeVariantComparator> by_key;
	uint32_t pass = 0;
	bool dup_warned = false;
	bool key_warned = false;
	// bind:virtual (task 631): only the rows in view and an overscan are built, between two spacers that stand for the rest.
	bool is_virtual = false;
	float row_height = 0; // the fixed height of a row, in px (bind:virtual="48px")
	int overscan = 4; // rows built beyond each edge of the scrollport (bind:overscan)
	NodeId top = INVALID_NODE; // the spacers before and after the rows
	NodeId bottom = INVALID_NODE;
	uint32_t top_generation = 0;
	uint32_t bottom_generation = 0;
	int first = 0; // the list index of rows[0]
	int count = 0; // the items the list has (all of them, built or not)
	float last_scroll = -1; // the scroll offset the window was worked out for
	int req_first = -1; // the window asked for (the rows built can be fewer when the page is full)
	int req_last = -1;
	float last_top = -1; // the heights the spacers have
	float last_bottom = -1;
	bool warned_container = false;
	bool warned_height = false;
	bool warned_window = false;
};

struct ViewBindings::IfState {
	NodeId anchor = INVALID_NODE;
	uint32_t anchor_generation = 0;
	bool present = true;
};

// `Hello {{ name }}, {{ count }} left`: the literal pieces around the expressions (literals.size() == programs.size() + 1).
struct ViewBindings::InterpState {
	Vector<String> literals;
	LocalVector<Program> programs;
	Vector<String> expression_texts;
	int source_offset = -1; // Where the text or attribute value starts in the view's source (for messages), -1 when unknown.
	String source; // ... and what it said there, so an offset into some other text is not trusted.
};

struct ViewBindings::Binding {
	uint32_t id = 0;
	uint32_t serial = 0;
	Kind kind = K_TEXT;
	NodeId node = INVALID_NODE;
	uint32_t node_generation = 0;
	NodeId root_node = INVALID_NODE; // The model root: INVALID_NODE is the view's model.
	Scope *scope = nullptr;
	StringName attr_name; // `bind:class.low`
	StringName target; // `low`, `src`, `width`
	String unit;
	Program prog;
	Vector<BindDep> deps;
	bool dirty = false;
	bool warned = false;
	bool has_last = false;
	bool pending = false; // Was dirty while its subtree was hidden.
	int suspend = 0;
	Variant last;
	String original_display;
	bool display_saved = false;
	Vector<String> applied_classes;
	ForState *for_state = nullptr;
	IfState *if_state = nullptr;
	InterpState *interp = nullptr;
#ifdef DEBUG_ENABLED
	uint32_t sample_hash = 0; // Of the value the last evaluation produced: the unnotified-change detector compares it (task 654).
	bool sampled = false;
#endif
	LocalVector<ObsRef> observed_refs; // The objects it reads through, and the member it reads of each (empty: whatever it is told changed).
	LocalVector<StringName> root_keys;
	LocalVector<Scope *> item_scopes; // Scopes whose item this reads / whose index this reads.
	LocalVector<Scope *> index_scopes;
	StringName list_root; // A list at the top level that rows' paths run through: listed in lists_by_root under this name.
	bool row_indexed = false; // Listed in `scope->row_bindings`: its dependencies through the row are not in by_root.
};

// ---- Small helpers ----

static _FORCE_INLINE_ bool is_ident_start(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || p_c == '_';
}

static _FORCE_INLINE_ bool is_ident_char(char32_t p_c) {
	return is_ident_start(p_c) || (p_c >= '0' && p_c <= '9');
}

static _FORCE_INLINE_ bool is_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r';
}

static const StringName &wildcard() {
	static const StringName s("*");
	return s;
}

static const StringName &tag_template() {
	static const StringName s("template");
	return s;
}

static bool is_unitless_property(const String &p_name) {
	static const char *names[] = { "opacity", "z-index", "flex-grow", "flex-shrink", "flex", "order", "line-height", "font-weight", "zoom", "scale", "tab-size", "orphans", "widows", "column-count", "fill-opacity", "stroke-opacity", "aspect-ratio", "grid-row", "grid-column", "counter-increment", "counter-reset", nullptr };
	if (p_name.begins_with("--")) {
		return true;
	}
	for (int i = 0; names[i]; i++) {
		if (p_name == names[i]) {
			return true;
		}
	}
	return false;
}

// What the scanner found in an expression text.
struct RawChain {
	String root;
	Vector<BindSeg> segs;
	bool whole = false;
	int begin = 0; // The chain's first and one past its last character in the scanned text (the segments the scanner took).
	int end = 0;
};

// bind:virtual="48px": the fixed height of a row (a bare number is px too).
static bool parse_row_height(const String &p_text, float &r_height) {
	String t = p_text.strip_edges();
	if (t.ends_with("px")) {
		t = t.substr(0, t.length() - 2).strip_edges();
	}
	if (!t.is_valid_float()) {
		return false;
	}
	r_height = t.to_float();
	return r_height >= 1.0f && r_height <= 100000.0f;
}

static int skip_space(const String &p_s, int p_i) {
	while (p_i < p_s.length() && is_space(p_s[p_i])) {
		p_i++;
	}
	return p_i;
}

// Finds the paths an expression reads, so that dependencies can be known without running it: identifiers that start a chain
// of `.name` and `[3]` / `["name"]` steps. A call on a chain (`items.size()`) ends the chain before the call (the result
// depends on everything under it); an index that is not a literal (`items[selected]`) does the same and the index expression
// is scanned for its own paths. A bare call to anything but a built-in function, and `self`, mean the expression may read
// anything on the model (r_wide).
static void scan_expression(const String &p_s, LocalVector<RawChain> &r_chains, bool &r_wide) {
	const int n = p_s.length();
	int first_sig = skip_space(p_s, 0);
	int last_sig = n;
	while (last_sig > first_sig && is_space(p_s[last_sig - 1])) {
		last_sig--;
	}
	int i = 0;
	char32_t prev = 0;
	while (i < n) {
		const char32_t c = p_s[i];
		if (is_space(c)) {
			i++;
			continue;
		}
		if (c == '"' || c == '\'') {
			const char32_t q = c;
			i++;
			while (i < n && p_s[i] != q) {
				if (p_s[i] == '\\') {
					i++;
				}
				i++;
			}
			i++;
			prev = q;
			continue;
		}
		if ((c >= '0' && c <= '9') || (c == '.' && i + 1 < n && p_s[i + 1] >= '0' && p_s[i + 1] <= '9' && prev != 'a' && prev != ')' && prev != ']')) {
			while (i < n && (is_ident_char(p_s[i]) || p_s[i] == '.')) {
				i++;
			}
			prev = '0';
			continue;
		}
		if (!is_ident_start(c)) {
			prev = c;
			i++;
			continue;
		}
		const int start = i;
		while (i < n && is_ident_char(p_s[i])) {
			i++;
		}
		const String id = p_s.substr(start, i - start);
		if (prev == '.') {
			prev = 'a'; // A member of something that is not a plain chain (`f(x).y`).
			continue;
		}
		prev = 'a';
		if (id == "true" || id == "false" || id == "null" || id == "in" || id == "and" || id == "or" || id == "not" || id == "if" || id == "else" || id == "PI" || id == "TAU" || id == "INF" || id == "NAN" || Variant::get_type_by_name(id) < Variant::VARIANT_MAX) {
			continue;
		}
		if (id == "self") {
			r_wide = true;
			continue;
		}
		const int after = skip_space(p_s, i);
		if (after < n && p_s[after] == '(') {
			if (!Variant::has_utility_function(id)) {
				r_wide = true;
			}
			continue;
		}
		RawChain ch;
		ch.root = id;
		int end = i;
		int taken = i; // Where the chain ends in the text, whatever follows it (a call, an index that is not a literal).
		bool whole = true;
		while (true) {
			const int k = skip_space(p_s, end);
			if (k < n && p_s[k] == '.') {
				const int m = skip_space(p_s, k + 1);
				if (m < n && is_ident_start(p_s[m])) {
					int e = m;
					while (e < n && is_ident_char(p_s[e])) {
						e++;
					}
					const int p = skip_space(p_s, e);
					if (p < n && p_s[p] == '(') {
						whole = false;
						i = k; // The call and its arguments are scanned as ordinary text.
						end = -1;
						break;
					}
					BindSeg seg;
					seg.name = StringName(p_s.substr(m, e - m));
					ch.segs.push_back(seg);
					end = e;
					taken = e;
					continue;
				}
				whole = false;
				break;
			}
			if (k < n && p_s[k] == '[') {
				int depth = 0;
				int close = -1;
				for (int j = k; j < n; j++) {
					const char32_t d = p_s[j];
					if (d == '"' || d == '\'') {
						j++;
						while (j < n && p_s[j] != d) {
							if (p_s[j] == '\\') {
								j++;
							}
							j++;
						}
					} else if (d == '[') {
						depth++;
					} else if (d == ']') {
						depth--;
						if (depth == 0) {
							close = j;
							break;
						}
					}
				}
				if (close < 0) {
					whole = false;
					break;
				}
				const String inner = p_s.substr(k + 1, close - k - 1).strip_edges();
				BindSeg seg;
				if (inner.is_valid_int() && !inner.begins_with("+")) {
					seg.is_index = true;
					seg.index = inner.to_int();
					seg.name = StringName(inner);
				} else if (inner.length() >= 2 && (inner[0] == '"' || inner[0] == '\'') && inner[inner.length() - 1] == inner[0] && inner.find_char(inner[0], 1) == inner.length() - 1) {
					seg.name = StringName(inner.substr(1, inner.length() - 2));
				} else {
					whole = false;
					i = k; // The index expression is scanned for its own paths.
					end = -1;
					break;
				}
				ch.segs.push_back(seg);
				end = close + 1;
				taken = end;
				continue;
			}
			break;
		}
		if (end >= 0) {
			i = end;
		}
		ch.whole = whole && end >= 0 && start == first_sig && end == last_sig;
		ch.begin = start;
		ch.end = taken;
		r_chains.push_back(ch);
	}
}

// "inventory[3].name" -> inventory, 3, name.
static Vector<StringName> parse_path_text(const String &p_path) {
	Vector<StringName> out;
	const String s = p_path.strip_edges();
	int i = 0;
	const int n = s.length();
	String cur;
	while (i < n) {
		const char32_t c = s[i];
		if (c == '.') {
			if (!cur.is_empty()) {
				out.push_back(StringName(cur));
				cur = String();
			}
			i++;
		} else if (c == '[') {
			if (!cur.is_empty()) {
				out.push_back(StringName(cur));
				cur = String();
			}
			const int close = s.find_char(']', i);
			if (close < 0) {
				break;
			}
			String inner = s.substr(i + 1, close - i - 1).strip_edges();
			if (inner.length() >= 2 && (inner[0] == '"' || inner[0] == '\'')) {
				inner = inner.substr(1, inner.length() - 2);
			}
			out.push_back(StringName(inner));
			i = close + 1;
		} else {
			cur += String::chr(c);
			i++;
		}
	}
	if (!cur.is_empty()) {
		out.push_back(StringName(cur));
	}
	return out;
}

static bool dep_matches(const BindDep &p_dep, const Vector<StringName> &p_changed, const Vector<int64_t> &p_changed_index) {
	const int n = MIN(p_dep.path.size(), p_changed.size());
	int wild = 0;
	for (int i = 0; i < n; i++) {
		if (p_dep.path[i] == wildcard()) {
			const int64_t *w = wild < p_dep.wild.size() ? p_dep.wild[wild] : nullptr;
			wild++;
			if (w && p_changed[i] != wildcard() && p_changed_index[i] != *w) {
				return false;
			}
		} else if (p_changed[i] != wildcard() && p_dep.path[i] != p_changed[i]) {
			return false;
		}
	}
	if (p_changed.size() <= p_dep.path.size()) {
		return true; // The change is at or above what is read.
	}
	return p_dep.deep; // The change is below what is read: only a binding that reads the whole subtree cares.
}

static String element_path(const Dom &p_dom, NodeId p_node) {
	Vector<String> parts;
	for (NodeId n = p_node; n != INVALID_NODE && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		int index = 1;
		for (NodeId s = p_dom.get(n).prev_sibling; s != INVALID_NODE; s = p_dom.get(s).prev_sibling) {
			if (p_dom.get(s).type == NODE_ELEMENT) {
				index++;
			}
		}
		const NodeId parent = p_dom.get(n).parent;
		String part = String(p_dom.get(n).tag);
		if (parent != INVALID_NODE && p_dom.get(parent).type == NODE_ELEMENT) {
			part += ":nth-child(" + itos(index) + ")";
		}
		parts.push_back(part);
	}
	String out;
	for (int i = parts.size() - 1; i >= 0; i--) {
		out += parts[i];
		if (i > 0) {
			out += ">";
		}
	}
	return out;
}

static String variant_to_text(const Variant &p_value) {
	if (p_value.get_type() == Variant::NIL) {
		return String();
	}
	return String(p_value);
}

static bool truthy(const Variant &p_value) {
	return p_value.booleanize();
}

static int phase_of(int p_kind) {
	switch (p_kind) {
		case 0: // K_FOR
		case 1: // K_IF
			return 0;
		case 8: // K_VALUE
		case 9: // K_CHECKED
			return 2;
		default:
			return 1;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Compiling an expression

// `$index` and `$item` mean the innermost row's index and item whatever its bind:for called them (`remove($index)`); quoted
// text is left alone, and so is `$` anywhere with no row around.
template <class ScopeT>
static String substitute_row_names(const String &p_text, const ScopeT *p_scope) {
	if (!p_scope || p_text.find_char('$') < 0) {
		return p_text;
	}
	String out;
	const int n = p_text.length();
	int i = 0;
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == '"' || c == '\'') {
			int j = i + 1;
			while (j < n && p_text[j] != c) {
				if (p_text[j] == '\\') {
					j++;
				}
				j++;
			}
			out += p_text.substr(i, MIN(j + 1, n) - i);
			i = j + 1;
			continue;
		}
		if (c == '$' && i + 1 < n && is_ident_start(p_text[i + 1]) && (i == 0 || !is_ident_char(p_text[i - 1]))) {
			int j = i + 1;
			while (j < n && is_ident_char(p_text[j])) {
				j++;
			}
			const String name = p_text.substr(i + 1, j - i - 1);
			if (name == "index" && !p_scope->index_names.is_empty()) {
				out += String(p_scope->index_names[0]);
				i = j;
				continue;
			}
			if (name == "item") {
				out += String(p_scope->item_name);
				i = j;
				continue;
			}
		}
		out += String::chr(c);
		i++;
	}
	return out;
}

static const char *EVENT_INPUT = "__html_event__";

// `$event` outside quotes becomes the name of the Expression input that carries the event of a handler.
static String substitute_event_name(const String &p_text) {
	if (p_text.find("$event") < 0) {
		return p_text;
	}
	String out;
	const int n = p_text.length();
	int i = 0;
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == '"' || c == '\'') {
			int j = i + 1;
			while (j < n && p_text[j] != c) {
				if (p_text[j] == '\\') {
					j++;
				}
				j++;
			}
			out += p_text.substr(i, MIN(j + 1, n) - i);
			i = j + 1;
			continue;
		}
		if (c == '$' && p_text.substr(i + 1, 5) == "event" && (i == 0 || !is_ident_char(p_text[i - 1])) && (i + 6 >= n || !is_ident_char(p_text[i + 6]))) {
			out += EVENT_INPUT;
			i += 6;
			continue;
		}
		out += String::chr(c);
		i++;
	}
	return out;
}

bool ViewBindings::_compile(Program &r_program, const String &p_original, Scope *p_scope, String &r_error, bool p_with_event, bool p_fast) {
	r_program = Program();
	r_program.text = p_original;
	r_program.uses_format = p_original.find("format_") >= 0;
	const String p_text = substitute_row_names(p_with_event ? substitute_event_name(p_original) : p_original, p_scope);
	if (p_text.strip_edges().is_empty()) {
		r_error = "the expression is empty";
		return false;
	}
	LocalVector<RawChain> raw;
	bool wide = false;
	scan_expression(p_text, raw, wide);
	r_program.wide = wide;
	bool uses_event = false;
	if (p_with_event) {
		r_program.input_names.push_back(String(EVENT_INPUT));
		Program::Input in;
		in.is_event = true;
		r_program.inputs.push_back(in);
	}
	for (Scope *s = p_scope; s; s = s->parent) {
		if (!r_program.input_names.has(String(s->item_name))) {
			r_program.input_names.push_back(String(s->item_name));
			Program::Input in;
			in.scope = s;
			r_program.inputs.push_back(in);
		}
		for (const StringName &n : s->index_names) {
			if (!r_program.input_names.has(String(n))) {
				r_program.input_names.push_back(String(n));
				Program::Input in;
				in.scope = s;
				in.is_index = true;
				r_program.inputs.push_back(in);
			}
		}
	}
	for (const RawChain &rc : raw) {
		if (p_with_event && rc.root == EVENT_INPUT) {
			uses_event = true; // not a member of the model
			continue;
		}
		Chain c;
		c.root = StringName(rc.root);
		c.segs = rc.segs;
		c.whole = rc.whole;
		for (Scope *s = p_scope; s; s = s->parent) {
			if (c.root == s->item_name) {
				c.scope = s;
				break;
			}
			if (s->index_names.has(c.root)) {
				c.scope = s;
				c.is_index = true;
				break;
			}
		}
		if (!c.scope) {
			c.global = is_global_name(c.root);
			if (!c.global) {
				r_program.uses_model = true;
			} else if (!r_program.input_names.has(String(c.root))) {
				// An Expression input, so the name is never looked for on `self`: _run passes the model's member when it has one.
				r_program.input_names.push_back(String(c.root));
				Program::Input in;
				in.global = c.root;
				r_program.inputs.push_back(in);
			}
		}
		r_program.chains.push_back(c);
	}
	if (wide) {
		r_program.uses_model = true;
	}
	r_program.whole = raw.size() == 1 && raw[0].whole && !wide && !uses_event;
	if (r_program.whole) {
		r_program.ok = true;
		return true;
	}
	if (p_fast && !p_with_event && !raw.is_empty()) {
		// Each distinct path becomes an input of the Expression, read once by _run: `hp + hp * 2` is `__html_p0__ + __html_p0__ * 2`.
		Vector<String> names;
		for (uint32_t i = 0; i < r_program.inputs.size(); i++) {
			if (r_program.inputs[i].global == StringName()) {
				names.push_back(r_program.input_names[i]);
				r_program.fast_inputs.push_back(i);
			}
		}
		HashMap<String, int> slot_of;
		String rewritten;
		int pos = 0;
		for (uint32_t i = 0; i < raw.size(); i++) {
			const RawChain &rc = raw[i];
			String key = rc.root;
			for (const BindSeg &seg : rc.segs) {
				key += seg.is_index ? vformat("[%d]", (int64_t)seg.index) : vformat(".%s", String(seg.name));
			}
			HashMap<String, int>::Iterator it = slot_of.find(key);
			if (!it) {
				it = slot_of.insert(key, (int)r_program.slot_chain.size());
				r_program.slot_chain.push_back(i);
				names.push_back(vformat("__html_p%d__", it->value));
			}
			rewritten += p_text.substr(pos, rc.begin - pos);
			rewritten += vformat("__html_p%d__", it->value);
			pos = rc.end;
		}
		rewritten += p_text.substr(pos);
		if (_parse_shared(r_program.expr, rewritten, names, p_with_event)) {
			r_program.fast = true;
			r_program.legacy_text = p_text;
			r_program.ok = true;
			return true;
		}
		// Whatever the original text says about it is what the author is told.
		r_program.slot_chain.clear();
		r_program.fast_inputs.clear();
	}
	if (!_parse_shared(r_program.expr, p_text, r_program.input_names, p_with_event)) {
		r_error = r_program.expr.is_valid() ? r_program.expr->get_error_text() : String();
		return false;
	}
	r_program.ok = true;
	return true;
}

// The Expression of a text and its input names: parsed once for every binding that has them (the rows of a list have the same texts), the
// Expression holding nothing that belongs to a run but its error text, which is read straight after the run. A failed parse is never shared.
bool ViewBindings::_parse_shared(Ref<Expression> &r_expr, const String &p_text, const Vector<String> &p_names, bool p_with_event) {
	String key;
	const bool share = !p_with_event && !test_old_lists;
	if (share) {
		key = p_text;
		for (const String &n : p_names) {
			key += String::chr(1) + n;
		}
		if (list_tables.is_made()) {
			if (HashMap<String, Ref<Expression>>::Iterator it = list_tables->expressions.find(key)) {
				r_expr = it->value;
				return true;
			}
		}
	}
	r_expr.instantiate();
	_counts().parses++;
	if (r_expr->parse(p_text, p_names) != OK) {
		return false;
	}
	if (share && list_tables.make().expressions.size() < MAX_SHARED_EXPRESSIONS) {
		list_tables->expressions[key] = r_expr;
	}
	return true;
}

void ViewBindings::_build_deps(const Program &p_program, bool p_shallow_first, Vector<BindDep> &r_deps) const {
	bool first = true;
	for (const Chain &c : p_program.chains) {
		const bool shallow = p_shallow_first && first && p_program.whole;
		first = false;
		if (c.scope) {
			if (c.is_index) {
				continue;
			}
			if (c.scope->path_known) {
				BindDep d;
				d.path = c.scope->item_path;
				d.wild = c.scope->wild_indexes;
				for (const BindSeg &seg : c.segs) {
					d.path.push_back(seg.name);
				}
				r_deps.push_back(d);
			} else {
				for (const BindDep &sd : c.scope->source_deps) {
					BindDep d = sd;
					d.deep = true;
					r_deps.push_back(d);
				}
			}
		} else {
			BindDep d;
			d.path.push_back(c.root);
			for (const BindSeg &seg : c.segs) {
				d.path.push_back(seg.name);
			}
			d.deep = !shallow;
			r_deps.push_back(d);
		}
	}
}

NodeId ViewBindings::_resolve_root(HtmlView &p_view, NodeId p_node) const {
	if (node_models.is_empty() && !p_view.components.has_instances()) {
		return INVALID_NODE;
	}
	const Dom &dom = p_view.get_dom();
	const NodeId scope_host = p_view.components.get_scope_host(p_node);
	// An element's own attributes belong to the scope around it: a model set on an element reaches its descendants.
	for (NodeId n = dom.get(p_node).parent; n != INVALID_NODE; n = dom.get(n).parent) {
		if (node_models.has(n)) {
			return n;
		}
		if (n == scope_host && p_view.components.get_component(n).is_valid()) {
			return n;
		}
	}
	return INVALID_NODE;
}

// ---------------------------------------------------------------------------------------------------------------------
// Registration

ViewBindings::~ViewBindings() {
	if (history) {
		memdelete(history);
	}
	for (uint32_t i = 0; i < slots.size(); i++) {
		Binding *b = slots[i];
		if (!b) {
			continue;
		}
		if (b->for_state) {
			for (Row *r : b->for_state->rows) {
				if (r->scope) {
					_drop_handler_programs();
					memdelete(r->scope);
				}
				memdelete(r);
			}
			memdelete(b->for_state);
		}
		if (b->if_state) {
			memdelete(b->if_state);
		}
		if (b->interp) {
			memdelete(b->interp);
		}
		memdelete(b);
	}
	if (proxy) {
		memdelete(proxy);
	}
	_free_handler_programs();
}

void ViewBindings::clear(HtmlView &p_view) {
	for (KeyValue<ObjectID, Observed> &kv : observed) {
		Object *o = ObjectDB::get_instance(kv.key);
		if (o && kv.value.connected) {
			static const StringName changed("changed"), property_changed("property_changed");
			for (const StringName &sig : { changed, property_changed }) {
				if (o->has_signal(sig)) {
					List<Object::Connection> conns;
					o->get_signal_connection_list(sig, &conns);
					for (const Object::Connection &c : conns) {
						if (c.callable.get_object() == &p_view) {
							o->disconnect(sig, c.callable);
						}
					}
				}
			}
		}
	}
	observed.clear();
	for (uint32_t i = 0; i < slots.size(); i++) {
		Binding *b = slots[i];
		if (!b) {
			continue;
		}
		if (b->for_state) {
			for (Row *r : b->for_state->rows) {
				if (r->scope) {
					_drop_handler_programs();
					memdelete(r->scope);
				}
				memdelete(r);
			}
			memdelete(b->for_state);
		}
		if (b->if_state) {
			memdelete(b->if_state);
		}
		if (b->interp) {
			memdelete(b->interp);
		}
		memdelete(b);
	}
	slots.clear();
	free_slots.clear();
	by_node.clear();
	by_root.clear();
	list_tables.reset();
	if (p_view.rare.is_made()) {
		p_view.rare->virtual_lists.clear();
	}
	wide_bindings.clear();
	node_models.clear();
	anchors.clear();
	row_scopes.clear();
	_drop_handler_programs();
	for (int i = 0; i < 3; i++) {
		queues[i].clear();
	}
	live_count = 0;
	sample_model = Variant();
	sample_loaded = false;
	settled_warned = false;
}

ViewBindings::Binding *ViewBindings::_get(uint32_t p_id, uint32_t p_serial) const {
	if (p_id >= slots.size()) {
		return nullptr;
	}
	Binding *b = slots[p_id];
	return b && b->serial == p_serial ? b : nullptr;
}

void ViewBindings::_mark(Binding &p_binding) {
	if (p_binding.dirty) {
		return;
	}
	p_binding.dirty = true;
	if (history) {
		history->note_mark(p_binding.id);
	}
	QueueEntry e;
	e.id = p_binding.id;
	e.serial = p_binding.serial;
	queues[phase_of(p_binding.kind)].push_back(e);
}

void ViewBindings::_mark_id(uint32_t p_id) {
	if (p_id < slots.size() && slots[p_id]) {
		_mark(*slots[p_id]);
	}
}

void ViewBindings::_mark_all(bool p_poll_only) {
	for (uint32_t i = 0; i < slots.size(); i++) {
		if (slots[i]) {
			_mark(*slots[i]);
		}
	}
}

void ViewBindings::_mark_path(const Vector<StringName> &p_path, NodeId p_root, bool p_any_root, uint32_t p_skip, bool p_membership) {
	if (p_path.is_empty()) {
		for (uint32_t i = 0; i < slots.size(); i++) {
			Binding *b = slots[i];
			if (b && i != p_skip && (p_any_root || b->root_node == p_root)) {
				_mark(*b);
			}
		}
		return;
	}
	Vector<int64_t> changed_index;
	for (const StringName &seg : p_path) {
		const String t = String(seg);
		changed_index.push_back(t.is_valid_int() ? t.to_int() : -1);
	}
	// _mark only queues, so the sets are read in place.
	ListCounts &counts = _counts();
	const auto consider = [&](uint32_t p_id) {
		Binding *b = p_id < slots.size() ? slots[p_id] : nullptr;
		counts.candidates++;
		if (!b || p_id == p_skip || b->dirty || (!p_any_root && b->root_node != p_root)) {
			return;
		}
		if (b->prog.wide) {
			_mark(*b);
			return;
		}
		for (const BindDep &d : b->deps) {
			if (p_membership && d.path.size() > p_path.size() && d.path[p_path.size()] == wildcard()) {
				continue; // It reads inside the entries, which a change of the list's membership leaves as they are.
			}
			counts.dep_tests++;
			if (dep_matches(d, p_path, changed_index)) {
				_mark(*b);
				return;
			}
		}
	};
	if (HashMap<StringName, HashSet<uint32_t>>::Iterator it = by_root.find(p_path[0])) {
		for (const uint32_t id : it->value) {
			consider(id);
		}
	}
	for (const uint32_t id : wide_bindings) {
		consider(id);
	}
	// The bindings of the rows of a list the path runs through: the row it names, or every row when it names the list or something above it.
	HashMap<StringName, LocalVector<uint32_t>>::Iterator list_it = list_tables.is_made() ? list_tables->lists_by_root.find(p_path[0]) : HashMap<StringName, LocalVector<uint32_t>>::Iterator();
	if (list_tables.is_made() && list_it) {
		for (const uint32_t list_id : list_it->value) {
			const Binding *lb = list_id < slots.size() ? slots[list_id] : nullptr;
			if (!lb || !lb->for_state || (!p_any_root && lb->root_node != p_root)) {
				continue;
			}
			const ForState &fs = *lb->for_state;
			const int m = (int)fs.proto.item_path.size() - 1; // the list's own path: item_path ends in the `*` of its rows
			bool through = true;
			for (int i = 0; i < m && i < p_path.size() && through; i++) {
				through = p_path[i] == fs.proto.item_path[i] || p_path[i] == wildcard();
			}
			if (!through) {
				continue;
			}
			const auto all_rows = [&]() {
				for (const Row *r : fs.rows) {
					if (r->scope) {
						for (const uint32_t id : r->scope->row_bindings) {
							consider(id);
						}
					}
				}
			};
			if (p_path.size() <= m) {
				if (!p_membership) {
					all_rows();
				}
			} else if (p_path[m] == wildcard()) {
				all_rows();
			} else if (changed_index[m] >= 0) {
				const int64_t i = changed_index[m];
				const int64_t pos = i - fs.first; // (a bind:virtual list builds a window of its items, from fs.first)
				if (pos >= 0 && pos < (int64_t)fs.rows.size() && fs.rows[pos]->scope && fs.rows[pos]->scope->index == i) {
					for (const uint32_t id : fs.rows[pos]->scope->row_bindings) {
						consider(id);
					}
				} else if (!fs.is_virtual || (pos >= 0 && pos < (int64_t)fs.rows.size())) {
					all_rows(); // the rows are not where the model says yet (a change is waiting for the list to be reconciled)
				} // else: no row is built for that item, and one made for it later reads the model as it is then
			}
		}
	}
}

// Files what a binding reads: by the first word of each path, or, for what runs through the rows of a list at the top level, under the row.
void ViewBindings::_register_deps(Binding *b) {
	Scope *s = b->scope;
	const bool in_row = !test_old_lists && s && s->path_known && s->wild_indexes.size() == 1 && s->wild_indexes[0] == &s->index;
	bool indexed = false;
	for (const BindDep &d : b->deps) {
		if (d.path.is_empty()) {
			continue;
		}
		if (in_row && d.wild.size() == 1 && d.wild[0] == &s->index && d.path.size() >= s->item_path.size()) {
			bool same = true;
			for (int i = 0; i < s->item_path.size() && same; i++) {
				same = d.path[i] == s->item_path[i];
			}
			if (same) {
				indexed = true;
				continue;
			}
		}
		if (!b->root_keys.has(d.path[0])) {
			b->root_keys.push_back(d.path[0]);
			by_root[d.path[0]].insert(b->id);
		}
	}
	if (indexed) {
		s->row_bindings.push_back(b->id);
		b->row_indexed = true;
	}
}

ViewBindings::Binding *ViewBindings::_alloc_binding(HtmlView &p_view, Kind p_kind, NodeId p_node, const StringName &p_attr, Scope *p_scope, NodeId p_root, bool p_has_context) {
	Dom &dom = p_view.get_dom();
	Binding *b = memnew(Binding);
	b->kind = p_kind;
	b->node = p_node;
	b->node_generation = dom.get(p_node).generation;
	b->root_node = p_has_context ? p_root : _resolve_root(p_view, p_node);
	b->scope = p_scope;
	b->attr_name = p_attr;
	b->serial = next_serial++;
	if (!free_slots.is_empty()) {
		b->id = free_slots[free_slots.size() - 1];
		free_slots.resize(free_slots.size() - 1);
		slots[b->id] = b;
	} else {
		b->id = slots.size();
		slots.push_back(b);
	}
	live_count++;
	return b;
}

// The row scope an element sits in: the innermost row it is part of.
ViewBindings::Scope *ViewBindings::_scope_at(HtmlView &p_view, NodeId p_node) const {
	const Dom &dom = p_view.get_dom();
	for (NodeId n = p_node; n != INVALID_NODE; n = dom.get(n).parent) {
		if (HashMap<NodeId, Scope *>::ConstIterator it = row_scopes.find(n)) {
			return it->value;
		}
	}
	return nullptr;
}

// "file:line: path" for a message. The line comes from the offset of the text in the view's source, and only when the source
// still says p_expect there (a node made by innerHTML or a component template has offsets into some other text).
void ViewBindings::_locate(HtmlView &p_view, int p_source_offset, const String &p_expect, String &r_file, int &r_line) const {
	r_file = p_view.get_base_path();
	r_line = 0;
	const String &source = p_view.html_source;
	if (p_source_offset >= 0 && p_source_offset + p_expect.length() <= source.length() && source.substr(p_source_offset, p_expect.length()) == p_expect) {
		int line = 1;
		for (int i = 0; i < p_source_offset; i++) {
			if (source[i] == '\n') {
				line++;
			}
		}
		r_line = line;
	}
}

void ViewBindings::_console_note(HtmlView &p_view, NodeId p_node, int p_source_offset, const String &p_expect, const String &p_subject, const String &p_message) const {
	String file;
	int line = 0;
	_locate(p_view, p_source_offset, p_expect, file, line);
	p_view.console_page_entry(HtmlConsole::LEVEL_WARNING, vformat("%s: %s", p_subject, p_message), file, line, p_node);
}

// ---- bind:roll ----

static bool parse_roll(const String &p_text, double &r_duration, CanvasItemMotion::Easing &r_easing) {
	r_duration = 0.5;
	r_easing.parse("ease-out");
	const String text = p_text.strip_edges();
	if (text.is_empty()) {
		return true;
	}
	// "600ms", "ease-in", "600ms cubic-bezier(0, 0, 1, 1)"
	const int space = text.find_char(' ');
	const String first = space < 0 ? text : text.substr(0, space);
	if (CanvasItemMotion::parse_time(first, r_duration)) {
		return space < 0 || r_easing.parse(text.substr(space + 1));
	}
	return r_easing.parse(text);
}

// The zero of the digits a character belongs to, or 0.
static char32_t digit_zero(char32_t p_char) {
	static const char32_t zeros[] = { '0', 0x660, 0x6f0, 0x966, 0x9e6, 0xa66, 0xae6, 0xb66, 0xbe6, 0xc66, 0xce6, 0xd66, 0xe50, 0xed0, 0x1040, 0x17e0 };
	for (const char32_t zero : zeros) {
		if (p_char >= zero && p_char < zero + 10) {
			return zero;
		}
	}
	return 0;
}

struct NumberInText {
	int begin = -1, end = -1;
	double value = 0;
	char32_t zero = '0';
	char32_t minus = '-';
	char32_t group = 0, point = 0;
	int decimals = 0;
	int far_group = 3; // digits between the groups above the thousands: 2 in India
	bool is_valid() const { return begin >= 0; }
};

static bool is_separator(char32_t p_char) {
	return p_char == ',' || p_char == '.' || p_char == '\'' || p_char == ' ' || p_char == 0xa0 || p_char == 0x202f || p_char == 0x2019 || p_char == 0x66b || p_char == 0x66c;
}

// The number at or after p_from, with how it is written.
static NumberInText find_number(const String &p_text, int p_from) {
	NumberInText n;
	const int length = p_text.length();
	int i = p_from;
	while (i < length && !digit_zero(p_text[i])) {
		i++;
	}
	if (i >= length) {
		return n;
	}
	n.zero = digit_zero(p_text[i]);
	n.begin = i;
	LocalVector<int> marks; // where separators are
	while (i < length) {
		if (digit_zero(p_text[i]) == n.zero) {
			i++;
		} else if (is_separator(p_text[i]) && i + 1 < length && digit_zero(p_text[i + 1]) == n.zero) {
			// "3 5" is two numbers; "3 500" is one.
			const bool space = p_text[i] == ' ' || p_text[i] == 0xa0 || p_text[i] == 0x202f;
			int run = 0;
			while (i + 1 + run < length && digit_zero(p_text[i + 1 + run]) == n.zero) {
				run++;
			}
			if (space && run != 3) {
				break;
			}
			marks.push_back(i);
			i++;
		} else {
			break;
		}
	}
	n.end = i;
	if (!marks.is_empty()) {
		const int last = marks[marks.size() - 1];
		const char32_t c = p_text[last];
		const int after = n.end - last - 1;
		bool repeated = false;
		for (uint32_t m = 0; m + 1 < marks.size(); m++) {
			repeated = repeated || p_text[marks[m]] == c;
		}
		const bool can_be_point = c == '.' || c == ',' || c == 0x66b;
		const bool leading_zero = p_text[n.begin] == n.zero && last == n.begin + 1;
		const bool mixed = marks.size() > 1 && !repeated;
		if (can_be_point && !repeated && (after != 3 || leading_zero || mixed || c == 0x66b)) {
			n.point = c;
			n.decimals = after;
			if (marks.size() > 1) {
				n.group = p_text[marks[0]];
			}
		} else {
			n.group = c;
		}
		LocalVector<int> groups;
		for (const int m : marks) {
			if (p_text[m] == n.group) {
				groups.push_back(m);
			}
		}
		if (groups.size() > 1) {
			n.far_group = groups[1] - groups[0] - 1;
		}
	}
	String plain;
	for (int k = n.begin; k < n.end; k++) {
		if (digit_zero(p_text[k])) {
			plain += char32_t('0' + (p_text[k] - n.zero));
		} else if (n.point && p_text[k] == n.point) {
			plain += ".";
		}
	}
	n.value = plain.to_float();
	if (n.begin > 0 && (p_text[n.begin - 1] == '-' || p_text[n.begin - 1] == 0x2212) && (n.begin == 1 || !digit_zero(p_text[n.begin - 2]))) {
		n.begin--;
		n.minus = p_text[n.begin];
		n.value = -n.value;
	}
	return n;
}

static String write_number(double p_value, const NumberInText &p_like) {
	const String plain = String::num(Math::abs(p_value), p_like.decimals).pad_decimals(p_like.decimals);
	const int point = plain.find_char('.');
	const int whole = point < 0 ? plain.length() : point;
	String out;
	if (p_value < 0 && plain.to_float() != 0) {
		out += p_like.minus;
	}
	for (int i = 0; i < plain.length(); i++) {
		if (i == whole) {
			out += p_like.point;
			continue;
		}
		const int left = whole - i; // digits still to come before the point
		if (p_like.group && i > 0 && i < whole && (left == 3 || (left > 3 && (left - 3) % p_like.far_group == 0))) {
			out += p_like.group;
		}
		out += char32_t(p_like.zero + (plain[i] - '0'));
	}
	return out;
}

void ViewBindings::_write_text(HtmlView &p_view, NodeId p_text, const String &p_value, bool p_first) {
	Dom &dom = p_view.get_dom();
	const NodeId parent = dom.get(p_text).parent;
	const String *how = parent == INVALID_NODE ? nullptr : dom.get_attribute(parent, SNAME("bind:roll"));
	rolls.erase(p_text);
	Roll roll;
	if (how && !p_first && !p_view.is_reduced_motion_active() && parse_roll(*how, roll.duration, roll.easing) && roll.duration > 0) {
		// One number changed and nothing else: it counts. Anything else is a new text.
		const String shown = dom.get(p_text).text;
		int at = 0;
		while (true) {
			const NumberInText from = find_number(shown, at);
			const NumberInText to = find_number(p_value, at);
			if (!from.is_valid() || !to.is_valid() || from.begin != to.begin || shown.substr(0, from.begin) != p_value.substr(0, to.begin)) {
				break;
			}
			if (shown.substr(from.begin, from.end - from.begin) == p_value.substr(to.begin, to.end - to.begin)) {
				at = to.end;
				continue;
			}
			if (shown.substr(from.end) == p_value.substr(to.end)) {
				roll.generation = dom.get(p_text).generation;
				roll.final_text = p_value;
				roll.begin = to.begin;
				roll.end = to.end;
				roll.from = from.value;
				roll.to = to.value;
				rolls[p_text] = roll;
				p_view.queue_update();
				return; // What is shown stays, and step_rolls() goes on from it.
			}
			break;
		}
	}
	dom.set_text(p_text, p_value);
}

namespace {
struct OwnWrites {
	int &count;
	explicit OwnWrites(int &p_count) :
			count(p_count) {
		count++;
	}
	~OwnWrites() { count--; }
};
} // namespace

void ViewBindings::step_rolls(HtmlView &p_view, double p_delta) {
	if (likely(rolls.is_empty())) {
		return;
	}
	OwnWrites own(own_writes);
	Dom &dom = p_view.get_dom();
	LocalVector<NodeId> ended;
	for (KeyValue<NodeId, Roll> &kv : rolls) {
		Roll &roll = kv.value;
		if (!dom.is_alive(kv.key, roll.generation)) {
			ended.push_back(kv.key);
			continue;
		}
		roll.elapsed += p_delta;
		String text = roll.final_text;
		if (roll.elapsed >= roll.duration) {
			ended.push_back(kv.key);
		} else {
			NumberInText like = find_number(text, roll.begin);
			const String before = dom.get(kv.key).text;
			const NumberInText shown = find_number(before, MIN(roll.begin, before.length()));
			if (!like.group && Math::abs(roll.from) > Math::abs(roll.to)) {
				like.group = shown.group; // 1,200 to 900: the thousands keep their comma on the way down.
			}
			const double value = Math::lerp(roll.from, roll.to, (double)roll.easing.sample(roll.elapsed / roll.duration));
			text = text.substr(0, roll.begin) + write_number(value, like) + text.substr(roll.end);
		}
		if (dom.get(kv.key).text != text) {
			dom.set_text(kv.key, text);
			p_view.note_node_changed(dom.get(kv.key).parent);
		}
	}
	for (const NodeId n : ended) {
		rolls.erase(n);
	}
}

const String &ViewBindings::get_final_text(const Dom &p_dom, NodeId p_text) const {
	const Roll *roll = rolls.is_empty() ? nullptr : rolls.getptr(p_text);
	return roll && roll->generation == p_dom.get(p_text).generation ? roll->final_text : p_dom.get(p_text).text;
}

String ViewBindings::_where(HtmlView &p_view, NodeId p_node, int p_source_offset, const String &p_expect) const {
	String file;
	int line = 0;
	_locate(p_view, p_source_offset, p_expect, file, line);
	if (file.is_empty()) {
		file = "<string>";
	}
	if (line > 0) {
		file += ":" + itos(line);
	}
	const Dom &dom = p_view.get_dom();
	const NodeId element = dom.get(p_node).type == NODE_ELEMENT || dom.get(p_node).parent == INVALID_NODE ? p_node : dom.get(p_node).parent; // a text node is named by its element
	return vformat("%s: %s", file, element_path(dom, element));
}

void ViewBindings::_register_attribute(HtmlView &p_view, NodeId p_node, const StringName &p_attr, const String &p_text, Scope *p_scope, NodeId p_root, bool p_has_context, LocalVector<uint32_t> *r_created) {
	Dom &dom = p_view.get_dom();
	const String attr = String(p_attr);
	const String rest = attr.substr(5);
	const bool is_template = dom.get(p_node).tag == tag_template();

	// Already registered (a subtree scanned twice, or an attribute set again)?
	if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(p_node)) {
		for (const uint32_t id : it->value) {
			if (slots[id] && slots[id]->attr_name == p_attr) {
				return;
			}
		}
	}

	const auto warn = [&](const String &p_message) {
		int offset = -1;
		for (uint32_t i = 0; i < dom.get(p_node).attributes.size(); i++) {
			if (dom.get(p_node).attributes[i].name == p_attr) {
				offset = dom.get_attribute_value_span(p_node, i).begin;
			}
		}
		const String text = vformat("HtmlView: %s: %s=\"%s\": %s", _where(p_view, p_node, offset, p_text), attr, p_text, p_message);
		_console_note(p_view, p_node, offset, p_text, vformat("%s=\"%s\"", attr, p_text), p_message);
		if (preview) {
			print_verbose(text);
		} else {
			WARN_PRINT(text);
		}
	};

	Kind kind = K_TEXT;
	StringName target;
	String unit;
	if (rest == "for") {
		kind = K_FOR;
	} else if (rest == "key") {
		if (!dom.has_attribute(p_node, SNAME("bind:for"))) {
			warn("bind:key needs bind:for on the same element.");
		}
		return;
	} else if (rest == "move" || rest == "leave") {
		double duration = 0;
		CanvasItemMotion::Easing easing;
		if (!parse_roll(p_text, duration, easing)) {
			warn(vformat("bind:%s takes a duration, such as \"300ms\"%s.", rest, rest == "move" ? ", and an easing" : ""));
		}
		if (!is_template || !dom.has_attribute(p_node, SNAME("bind:for"))) {
			warn(vformat("bind:%s needs bind:for on the same element.", rest));
		}
		return; // Read when the list changes.
	} else if (rest == "virtual" || rest == "overscan") {
		float height = 0;
		if (rest == "virtual" && !parse_row_height(p_text, height)) {
			warn("bind:virtual takes the fixed height of a row, such as \"48px\" (variable heights are not supported).");
		} else if (rest == "overscan" && !(p_text.strip_edges().is_valid_int() && p_text.strip_edges().to_int() >= 0)) {
			warn("bind:overscan takes a number of rows, such as \"4\".");
		}
		if (!is_template || !dom.has_attribute(p_node, SNAME("bind:for"))) {
			warn(vformat("bind:%s needs bind:for on the same element.", rest));
		} else if (rest == "overscan" && !dom.has_attribute(p_node, SNAME("bind:virtual"))) {
			warn("bind:overscan needs bind:virtual on the same element.");
		}
		return; // Read when the list is registered.
	} else if (rest == "roll") {
		double duration = 0;
		CanvasItemMotion::Easing easing;
		if (!parse_roll(p_text, duration, easing)) {
			warn("bind:roll takes a duration and an easing, such as \"600ms ease-out\". Both may be left out.");
		}
		return; // Read when the text changes.
	} else if (rest == "text") {
		kind = K_TEXT;
	} else if (rest == "if") {
		kind = K_IF;
	} else if (rest == "show") {
		kind = K_SHOW;
	} else if (rest == "html") {
		kind = K_HTML;
	} else if (rest == "value") {
		kind = K_VALUE;
	} else if (rest == "checked") {
		kind = K_CHECKED;
	} else if (rest == "class") {
		kind = K_CLASS;
	} else if (rest.begins_with("class.") && rest.length() > 6) {
		kind = K_CLASS_TOGGLE;
		target = StringName(rest.substr(6));
	} else if (rest.begins_with("attr.") && rest.length() > 5) {
		kind = K_ATTR;
		target = StringName(rest.substr(5));
	} else if (rest.begins_with("style.") && rest.length() > 6) {
		kind = K_STYLE;
		const String spec = rest.substr(6);
		const int dot = spec.find_char('.');
		target = StringName(dot < 0 ? spec : spec.substr(0, dot));
		unit = dot < 0 ? String() : spec.substr(dot + 1).to_lower();
		if (unit == "pct") {
			unit = "%";
		}
	} else {
		warn("unknown binding; the kinds are bind:text, bind:html, bind:attr.<name>, bind:class[.<name>], bind:style.<property>[.<unit>], bind:if, bind:show, bind:for, bind:key, bind:move, bind:leave, bind:virtual, bind:overscan, bind:roll, bind:value and bind:checked.");
		return;
	}
	if (is_template && kind != K_FOR && kind != K_IF) {
		warn("a <template> takes only bind:for (with bind:key) or bind:if.");
		return;
	}
	if (kind == K_FOR && !is_template) {
		return; // Wrapped by the caller first.
	}

	Binding *b = _alloc_binding(p_view, kind, p_node, p_attr, p_scope, p_root, p_has_context);
	b->target = target;
	b->unit = unit;

	String source_text = p_text;
	Scope *proto_parent = p_scope;
	if (kind == K_FOR) {
		// "item in list", "item, i in list", "(item, i) in list"
		const String normal = p_text.replace("\t", " ").replace("\n", " ").replace("\r", " ");
		const int in_pos = normal.find(" in ");
		String left = in_pos < 0 ? String() : normal.substr(0, in_pos).strip_edges();
		source_text = in_pos < 0 ? String() : normal.substr(in_pos + 4).strip_edges();
		if (left.begins_with("(") && left.ends_with(")")) {
			left = left.substr(1, left.length() - 2);
		}
		Vector<String> names = left.split(",");
		bool names_ok = in_pos >= 0 && names.size() >= 1 && names.size() <= 2;
		for (int i = 0; i < names.size() && names_ok; i++) {
			names.write[i] = names[i].strip_edges();
			names_ok = !names[i].is_empty() && is_ident_start(names[i][0]);
			for (int j = 0; j < names[i].length() && names_ok; j++) {
				names_ok = is_ident_char(names[i][j]);
			}
		}
		if (!names_ok) {
			warn("expected `item in list` or `item, index in list`.");
			b->prog.ok = false;
			b->for_state = nullptr;
		} else {
			ForState *fs = memnew(ForState);
			fs->tmpl = p_node;
			fs->proto.parent = proto_parent;
			fs->proto.item_name = StringName(names[0]);
			fs->proto.index_names.push_back(SNAME("index"));
			if (names.size() == 2 && names[1] != "index") {
				fs->proto.index_names.push_back(StringName(names[1]));
			}
			if (const String *virtual_text = dom.get_attribute(p_node, SNAME("bind:virtual"))) {
				float height = 0;
				if (parse_row_height(*virtual_text, height)) {
					fs->is_virtual = true;
					fs->row_height = height;
					if (const String *overscan_text = dom.get_attribute(p_node, SNAME("bind:overscan"))) {
						if (overscan_text->strip_edges().is_valid_int() && overscan_text->strip_edges().to_int() >= 0) {
							fs->overscan = MIN(overscan_text->strip_edges().to_int(), 1000);
						}
					}
				}
			}
			b->for_state = fs;
		}
	} else if (kind == K_IF && is_template) {
		ForState *fs = memnew(ForState);
		fs->tmpl = p_node;
		fs->single = true;
		fs->proto.parent = p_scope;
		b->for_state = fs;
	} else if (kind == K_IF) {
		b->if_state = memnew(IfState);
	}

	String error;
	if (kind != K_FOR || b->for_state) {
		if (!_compile(b->prog, source_text, p_scope, error)) {
			warn(vformat("cannot parse the expression: %s", error));
			b->prog.ok = false;
		}
	}

	if (b->prog.ok) {
		_build_deps(b->prog, kind == K_FOR, b->deps);
	}

	if (kind == K_FOR && b->for_state && b->prog.ok) {
		ForState &fs = *b->for_state;
		// The row scope's path: where the item lives in the model, so a dependency on `item.name` becomes `list.*.name`.
		if (b->prog.whole) {
			const Chain &c = b->prog.chains[0];
			if (!c.scope) {
				fs.proto.path_known = true;
				fs.proto.item_path.push_back(c.root);
			} else if (!c.is_index && c.scope->path_known) {
				fs.proto.path_known = true;
				fs.proto.item_path = c.scope->item_path;
				fs.proto.wild_indexes = c.scope->wild_indexes;
			}
			if (fs.proto.path_known) {
				for (const BindSeg &seg : c.segs) {
					fs.proto.item_path.push_back(seg.name);
				}
				fs.proto.item_path.push_back(wildcard());
			}
		}
		if (!fs.proto.path_known) {
			for (const BindDep &d : b->deps) {
				BindDep deep = d;
				deep.deep = true;
				fs.proto.source_deps.push_back(deep);
			}
		}
		// bind:key
		if (const String *key_text = dom.get_attribute(p_node, SNAME("bind:key"))) {
			String key_error;
			fs.has_key = true;
			if (!_compile(fs.key, *key_text, &fs.proto, key_error)) {
				warn(vformat("bind:key=\"%s\": cannot parse the expression: %s", *key_text, key_error));
				fs.has_key = false;
			} else {
				_build_deps(fs.key, false, b->deps);
			}
		}
	}
	if (b->for_state) {
		_adopt_template_content(p_view, *b->for_state);
	}
	if (!test_old_lists && kind == K_FOR && b->for_state && b->prog.ok && b->for_state->proto.path_known && b->for_state->proto.wild_indexes.is_empty()) {
		list_tables.make().lists_by_root[b->for_state->proto.item_path[0]].push_back(b->id);
		b->list_root = b->for_state->proto.item_path[0];
	}
	// Row variables this reads: when the row's item or index changes, it is re-evaluated.
	for (const Chain &c : b->prog.chains) {
		if (c.scope) {
			(c.is_index ? b->index_scopes : b->item_scopes).push_back(c.scope);
			(c.is_index ? c.scope->index_users : c.scope->item_users).insert(b->id);
		}
	}
	if (b->prog.ok && b->prog.expr.is_null() && !b->prog.whole && kind != K_FOR) {
		b->prog.ok = false;
	}
	if (b->prog.wide) {
		wide_bindings.insert(b->id);
	}
	_register_deps(b);
	by_node[p_node].push_back(b->id);
	if (kind == K_SHOW) {
		b->original_display = p_view.get_style_engine().get_inline_property(dom, p_node, SNAME("display"));
		b->display_saved = true;
	}
	if (r_created) {
		r_created->push_back(b->id);
	}
	_mark(*b);
}

// Splits `Hello {{ name }}, {{ n }} left` into the literal pieces and the expression texts. A `}}` inside quotes or inside a
// braced dictionary literal does not end an expression. Returns false, with r_error, for a `{{` that is never closed or an
// empty `{{ }}`.
static bool split_interpolation(const String &p_text, Vector<String> &r_literals, Vector<String> &r_expressions, String &r_error) {
	const int n = p_text.length();
	String literal;
	int i = 0;
	while (i < n) {
		if (i + 1 < n && p_text[i] == '{' && p_text[i + 1] == '{') {
			int j = i + 2;
			int depth = 0;
			int close = -1;
			while (j < n) {
				const char32_t c = p_text[j];
				if (c == '"' || c == '\'') {
					j++;
					while (j < n && p_text[j] != c) {
						if (p_text[j] == '\\') {
							j++;
						}
						j++;
					}
				} else if (c == '{') {
					depth++;
				} else if (c == '}') {
					if (depth > 0) {
						depth--;
					} else if (j + 1 < n && p_text[j + 1] == '}') {
						close = j;
						break;
					}
				}
				j++;
			}
			if (close < 0) {
				r_error = "`{{` is never closed by `}}`.";
				return false;
			}
			const String expression = p_text.substr(i + 2, close - i - 2).strip_edges();
			if (expression.is_empty()) {
				r_error = "`{{ }}` holds no expression.";
				return false;
			}
			r_literals.push_back(literal);
			r_expressions.push_back(expression);
			literal = String();
			i = close + 2;
			continue;
		}
		literal += String::chr(p_text[i]);
		i++;
	}
	r_literals.push_back(literal);
	return true;
}

// `{{ expression }}` in a text node (p_attr empty) or an attribute value: one binding for the whole text or value, which
// evaluates every expression and writes the result only when it differs. The result is text (a text node's data, or the value
// of the attribute), never markup.
void ViewBindings::_register_interpolation(HtmlView &p_view, NodeId p_node, const StringName &p_attr, const String &p_text, int p_source_offset, Scope *p_scope, NodeId p_root, bool p_has_context, LocalVector<uint32_t> *r_created) {
	const bool is_attr = !p_attr.is_empty();
	const StringName key(is_attr ? "{{" + String(p_attr) + "}}" : String("{{text}}"));
	if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(p_node)) {
		for (const uint32_t id : it->value) {
			if (slots[id] && slots[id]->attr_name == key) {
				return;
			}
		}
	}
	const auto warn = [&](const String &p_message) {
		const String subject = is_attr ? vformat("%s=\"%s\"", String(p_attr), p_text) : vformat("{{ }} in \"%s\"", p_text.strip_edges());
		const String text = vformat("HtmlView: %s: %s: %s", _where(p_view, p_node, p_source_offset, p_text), subject, p_message);
		_console_note(p_view, p_node, p_source_offset, p_text, subject, p_message);
		if (preview) {
			print_verbose(text);
		} else {
			WARN_PRINT(text);
		}
	};
	Vector<String> literals, expressions;
	String error;
	if (!split_interpolation(p_text, literals, expressions, error)) {
		warn(error);
		return;
	}
	InterpState *state = memnew(InterpState);
	state->literals = literals;
	state->expression_texts = expressions;
	state->source_offset = p_source_offset;
	state->source = p_text;
	state->programs.resize(expressions.size());
	for (int i = 0; i < expressions.size(); i++) {
		if (!_compile(state->programs[i], expressions[i], p_scope, error)) {
			warn(vformat("cannot parse `{{ %s }}`: %s", expressions[i], error));
			memdelete(state);
			return;
		}
		if (state->programs[i].expr.is_null() && !state->programs[i].whole) {
			warn(vformat("cannot parse `{{ %s }}`.", expressions[i]));
			memdelete(state);
			return;
		}
	}
	Binding *b = _alloc_binding(p_view, is_attr ? K_INTERP_ATTR : K_INTERP_TEXT, p_node, key, p_scope, p_root, p_has_context);
	b->target = p_attr;
	b->interp = state;
	b->prog.text = p_text;
	b->prog.ok = true;
	for (const Program &prog : state->programs) {
		_build_deps(prog, false, b->deps);
		b->prog.wide = b->prog.wide || prog.wide;
		for (const Chain &c : prog.chains) {
			if (c.scope) {
				(c.is_index ? b->index_scopes : b->item_scopes).push_back(c.scope);
				(c.is_index ? c.scope->index_users : c.scope->item_users).insert(b->id);
			}
		}
	}
	if (b->prog.wide) {
		wide_bindings.insert(b->id);
	}
	_register_deps(b);
	by_node[p_node].push_back(b->id);
	if (r_created) {
		r_created->push_back(b->id);
	}
	_mark(*b);
}

// `<li bind:for="x in xs">` becomes `<template bind:for="x in xs"><li></li></template>`, in place. Returns the template.
NodeId ViewBindings::_wrap_for_element(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.get_dom();
	const NodeId parent = dom.get(p_node).parent;
	if (parent == INVALID_NODE) {
		return INVALID_NODE;
	}
	const String for_text = *dom.get_attribute(p_node, SNAME("bind:for"));
	SourceSpan for_span, key_span;
	for (uint32_t i = 0; i < dom.get(p_node).attributes.size(); i++) {
		const StringName &attribute_name = dom.get(p_node).attributes[i].name;
		if (attribute_name == SNAME("bind:for")) {
			for_span = dom.get_attribute_value_span(p_node, i);
		} else if (attribute_name == SNAME("bind:key")) {
			key_span = dom.get_attribute_value_span(p_node, i);
		}
	}
	const String *key = dom.get_attribute(p_node, SNAME("bind:key"));
	const String key_text = key ? *key : String();
	const bool has_key = key != nullptr;
	const NodeId tmpl = dom.create_element(tag_template());
	dom.get_mut(tmpl).inert = dom.get(p_node).inert;
	dom.set_attribute(tmpl, SNAME("bind:for"), for_text);
	if (has_key) {
		dom.set_attribute(tmpl, SNAME("bind:key"), key_text);
	}
	for (const StringName &name : { SNAME("bind:move"), SNAME("bind:leave"), SNAME("bind:virtual"), SNAME("bind:overscan") }) {
		if (const String *value = dom.get_attribute(p_node, name)) {
			const String text = *value;
			dom.set_attribute(tmpl, name, text);
			dom.remove_attribute(p_node, name);
		}
	}
	for (uint32_t i = 0; i < dom.get(tmpl).attributes.size(); i++) {
		dom.set_attribute_spans(tmpl, i, SourceSpan(), dom.get(tmpl).attributes[i].name == SNAME("bind:for") ? for_span : key_span); // messages find their line through it
	}
	dom.remove_attribute(p_node, SNAME("bind:for"));
	dom.remove_attribute(p_node, SNAME("bind:key"));
	dom.insert_before(parent, tmpl, p_node);
	dom.remove_child(p_node);
	dom.append_child(tmpl, p_node);
	p_view.components.adopt_scope(tmpl, p_node);
	return tmpl;
}

// Elements inside a template that repeat themselves (`<li bind:for>`) become templates of their own, in place.
void ViewBindings::_normalize_template_content(HtmlView &p_view, NodeId p_template) {
	Dom &dom = p_view.get_dom();
	for (NodeId n = dom.get(p_template).first_child; n != INVALID_NODE;) {
		if (dom.get(n).type != NODE_ELEMENT) {
			n = dom.next_in_tree_order(n, p_template);
			continue;
		}
		if (dom.get(n).tag == tag_template()) {
			n = dom.next_skipping_children(n, p_template);
		} else if (dom.has_attribute(n, SNAME("bind:for"))) {
			const NodeId wrapper = _wrap_for_element(p_view, n);
			n = wrapper == INVALID_NODE ? dom.next_skipping_children(n, p_template) : dom.next_skipping_children(wrapper, p_template);
		} else {
			n = dom.next_in_tree_order(n, p_template);
		}
	}
}

// The content of a bind:for / bind:if template leaves the document: it is a pattern, not content, so selectors, queries and
// layout must not see it.
void ViewBindings::_adopt_template_content(HtmlView &p_view, ForState &p_state) {
	Dom &dom = p_view.get_dom();
	_normalize_template_content(p_view, p_state.tmpl);
	for (NodeId c = dom.get(p_state.tmpl).first_child; c != INVALID_NODE;) {
		const NodeId next = dom.get(c).next_sibling;
		dom.remove_child(c);
		p_state.content.push_back(c);
		p_state.content_generations.push_back(dom.get(c).generation);
		c = next;
	}
}

// Where `{{ }}` is not interpolated: text that is code or data.
static bool interpolation_excluded_tag(const StringName &p_tag) {
	static const char *names[] = { "script", "style", "textarea", "title", "code", "kbd", "samp", nullptr };
	const String t = p_tag;
	for (int i = 0; names[i]; i++) {
		if (t == names[i]) {
			return true;
		}
	}
	return false;
}

static bool is_interpolated_attribute(const Attribute &p_attribute) {
	const String &name = p_attribute.name.string();
	return p_attribute.value.find("{{") >= 0 && !name.begins_with("bind:") && !name.begins_with("on:");
}

void ViewBindings::_scan_node(HtmlView &p_view, NodeId p_node, Scope *p_scope, NodeId p_root, bool p_has_context, LocalVector<uint32_t> *r_created) {
	Dom &dom = p_view.get_dom();
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return;
	}
	// Collect first: wrapping an element in a <template> changes the tree.
	LocalVector<NodeId> found;
	LocalVector<NodeId> found_text;
	for (NodeId n = p_node; n != INVALID_NODE;) {
		bool skip_children = false;
		if (dom.get(n).inert) {
			// A mod's markup away from its page: nothing in it is bound. The page's own content in its slots is.
			skip_children = dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == tag_template();
		} else if (dom.get(n).type == NODE_ELEMENT) {
			bool has_bind = false;
			bool has_for = false;
			bool has_html = false;
			for (const Attribute &a : dom.get(n).attributes) {
				const String &name = a.name.string();
				if (name.begins_with("bind:")) {
					has_bind = true;
					has_for = has_for || name == "bind:for";
					has_html = has_html || name == "bind:html";
				} else if (is_interpolated_attribute(a)) {
					has_bind = true;
				}
			}
			if (has_bind) {
				found.push_back(n);
			}
			// A bind:html element's content is data that was sanitised: it is never scanned for bindings.
			skip_children = has_for || has_html || dom.get(n).tag == tag_template();
		} else if (dom.get(n).type == NODE_TEXT && dom.get(n).text.find("{{") >= 0) {
			// Only text that came from markup: a row's template text (p_has_context), a component template's, or a parsed one. Text a script made with
			// set_text_content() is data and is never an expression.
			if (p_has_context || dom.get(n).from_markup || dom.get(n).from_template) {
				found_text.push_back(n);
			}
		}
		n = skip_children ? dom.next_skipping_children(n, p_node) : dom.next_in_tree_order(n, p_node);
	}
	for (NodeId n : found) {
		if (!dom.is_alive(n)) {
			continue;
		}
		if (dom.get(n).tag != tag_template() && dom.has_attribute(n, SNAME("bind:for"))) {
			const NodeId wrapped = _wrap_for_element(p_view, n);
			if (wrapped == INVALID_NODE) {
				WARN_PRINT_ONCE("HtmlView: bind:for on an element that has no parent is ignored.");
				continue;
			}
			n = wrapped;
		}
		Vector<Attribute> attrs;
		Vector<Attribute> interpolated;
		Vector<int32_t> interpolated_offsets; // where each one's value is in the text (its span's begin)
		dom.materialize_style_text(n);
		for (uint32_t i = 0; i < dom.get(n).attributes.size(); i++) {
			const Attribute &a = dom.get(n).attributes[i];
			if (a.name.string().begins_with("bind:")) {
				attrs.push_back(a);
			} else if (is_interpolated_attribute(a)) {
				interpolated.push_back(a);
				interpolated_offsets.push_back(dom.get_attribute_value_span(n, i).begin);
			}
		}
		// Structure before the rest, so a for binding exists before anything that would read its row variables.
		for (const Attribute &a : attrs) {
			if (a.name == SNAME("bind:for")) {
				_register_attribute(p_view, n, a.name, a.value, p_scope, p_root, p_has_context, r_created);
			}
		}
		for (const Attribute &a : attrs) {
			if (a.name != SNAME("bind:for")) {
				_register_attribute(p_view, n, a.name, a.value, p_scope, p_root, p_has_context, r_created);
			}
		}
		if (dom.get(n).tag != tag_template()) {
			for (int i = 0; i < interpolated.size(); i++) {
				const Attribute &a = interpolated[i];
				_register_interpolation(p_view, n, a.name, a.value, interpolated_offsets[i], p_scope, p_root, p_has_context, r_created);
			}
		}
	}
	for (NodeId n : found_text) {
		if (!dom.is_alive(n)) {
			continue;
		}
		const NodeId parent = dom.get(n).parent;
		if (parent == INVALID_NODE || dom.get(parent).type != NODE_ELEMENT || interpolation_excluded_tag(dom.get(parent).tag) || dom.has_attribute(parent, SNAME("bind:text"))) {
			continue;
		}
		bool in_html = false;
		for (NodeId a = parent; a != INVALID_NODE && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
			if (dom.has_attribute(a, SNAME("bind:html"))) {
				in_html = true;
				break;
			}
		}
		if (!in_html) {
			_register_interpolation(p_view, n, StringName(), dom.get(n).text, dom.get_span(n).begin, p_scope, p_root, p_has_context, r_created);
		}
	}
}

void ViewBindings::scan(HtmlView &p_view, NodeId p_root) {
	_scan_node(p_view, p_root, nullptr, INVALID_NODE, false, nullptr);
}

void ViewBindings::attribute_changed(HtmlView &p_view, NodeId p_node, const StringName &p_name) {
	Dom &dom = p_view.get_dom();
	if (!dom.is_alive(p_node)) {
		return;
	}
	// Forget the old binding of that attribute, then register the new value if the attribute is still there.
	if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(p_node)) {
		const LocalVector<uint32_t> ids(it->value);
		for (const uint32_t id : ids) {
			Binding *b = id < slots.size() ? slots[id] : nullptr;
			if (b && b->attr_name == p_name) {
				_free_binding(p_view, b, true);
			}
		}
	}
	if (const String *value = dom.get(p_node).inert ? nullptr : dom.get_attribute(p_node, p_name)) {
		// A row's own bindings keep their scope: find it through the row the element sits in.
		Scope *scope = nullptr;
		for (NodeId n = p_node; n != INVALID_NODE && !scope; n = dom.get(n).parent) {
			if (HashMap<NodeId, Scope *>::Iterator rs = row_scopes.find(n)) {
				scope = rs->value;
			}
		}
		if (!scope && dom.get(p_node).tag != tag_template() && p_name == SNAME("bind:for")) {
			const NodeId wrapped = _wrap_for_element(p_view, p_node);
			if (wrapped != INVALID_NODE) {
				_scan_node(p_view, wrapped, nullptr, INVALID_NODE, false, nullptr);
			}
			p_view.queue_update();
			return;
		}
		_register_attribute(p_view, p_node, p_name, *value, scope, INVALID_NODE, false, nullptr);
	}
	p_view.queue_update();
}

// ---------------------------------------------------------------------------------------------------------------------
// Evaluation

Variant ViewBindings::_get_model(HtmlView &p_view, NodeId p_root) {
	if (p_root != INVALID_NODE) {
		if (HashMap<NodeId, Variant>::Iterator it = node_models.find(p_root)) {
			return it->value;
		}
		const Ref<RefCounted> component = p_view.components.get_component(p_root);
		if (component.is_valid()) {
			return Variant(component);
		}
	}
	if (model.get_type() != Variant::NIL) {
		return model;
	}
	if (preview) {
		if (!sample_loaded) {
			sample_loaded = true;
			sample_model = Variant();
			Dom &dom = p_view.get_dom();
			const NodeId n = dom.get_element_by_id(SNAME("html-sample-model"));
			if (n != INVALID_NODE && dom.get(n).type == NODE_ELEMENT) {
				sample_model = JSON::parse_string(dom.get_text_content(n));
			}
		}
		return sample_model;
	}
	return Variant();
}

// Whether p_member of p_object has a setter, which is what lets a change to it be announced by name (task 654): a plain variable has no
// setter, so a script that writes it announces nothing; a getter's value (a derived property) has none either, and it may read any member.
// Both are re-evaluated by every announcement the object makes, as before.
static bool member_announces_by_name(Object *p_object, const StringName &p_member) {
	return p_object->has_method(StringName(vformat("@%s_setter", String(p_member))));
}

void ViewBindings::_observe_object(HtmlView &p_view, Object *p_object, uint32_t p_binding_id, const StringName &p_member) {
	const ObjectID oid = p_object->get_instance_id();
	Binding *watcher = p_binding_id < slots.size() ? slots[p_binding_id] : nullptr;
	if (watcher) {
		for (const ObsRef &r : watcher->observed_refs) {
			if (r.object == oid && (r.member == p_member || r.member == StringName())) {
				return; // this binding already watches it: a path read again on every evaluation costs one look at a short list
			}
		}
	}
	HashMap<ObjectID, Observed>::Iterator it = observed.find(oid);
	if (!it) {
		Observed ob;
		static const StringName changed("changed"), property_changed("property_changed");
		const StringName names[2] = { changed, property_changed };
		for (int i = 0; i < 2; i++) {
			if (!p_object->has_signal(names[i])) {
				continue;
			}
			int argc = 0;
			List<MethodInfo> signals;
			p_object->get_signal_list(&signals);
			for (const MethodInfo &mi : signals) {
				if (mi.name == names[i]) {
					argc = mi.arguments.size();
					break;
				}
			}
			Callable callable;
			if (i == 1 && argc > 0) {
				// The first argument says which property changed: only the bindings that read it are looked at (task 654).
				callable = callable_mp(&p_view, &HtmlView::bound_property_changed).bind((uint64_t)oid);
				if (argc > 1) {
					callable = callable.unbind(argc - 1);
				}
				ob.names_property = true;
			} else {
				callable = callable_mp(&p_view, &HtmlView::bound_object_changed).bind((uint64_t)oid);
				if (argc > 0) {
					callable = callable.unbind(argc);
				}
			}
			if (!p_object->is_connected(names[i], callable)) {
				p_object->connect(names[i], callable);
			}
			ob.connected = true;
		}
		it = observed.insert(oid, ob);
	}
	if (!it->value.connected) {
		return;
	}
	it->value.bindings.insert(p_binding_id);
	StringName member;
	if (p_member != StringName() && it->value.names_property && member_announces_by_name(p_object, p_member)) {
		member = p_member;
		it->value.by_member[member].insert(p_binding_id);
	} else {
		it->value.any.insert(p_binding_id);
	}
	if (watcher) {
		ObsRef ref;
		ref.object = oid;
		ref.member = member;
		watcher->observed_refs.push_back(ref);
	}
}

void ViewBindings::_observe_value(HtmlView &p_view, const Variant &p_value, uint32_t p_binding_id, const StringName &p_member) {
	if (p_value.get_type() != Variant::OBJECT) {
		return;
	}
	if (Object *o = p_value.get_validated_object()) {
		_observe_object(p_view, o, p_binding_id, p_member);
	}
}

void ViewBindings::_unobserve_all(HtmlView &p_view, Binding &p_binding) {
	for (const ObsRef &ref : p_binding.observed_refs) {
		if (HashMap<ObjectID, Observed>::Iterator it = observed.find(ref.object)) {
			it->value.bindings.erase(p_binding.id);
			it->value.any.erase(p_binding.id);
			if (ref.member != StringName()) {
				if (HashMap<StringName, HashSet<uint32_t>>::Iterator m = it->value.by_member.find(ref.member)) {
					m->value.erase(p_binding.id);
					if (m->value.is_empty()) {
						it->value.by_member.remove(m);
					}
				}
			}
			if (it->value.bindings.is_empty()) {
				observed.remove(it);
			}
		}
	}
	p_binding.observed_refs.clear();
}

void ViewBindings::object_changed(HtmlView &p_view, ObjectID p_object) {
	HashMap<ObjectID, Observed>::Iterator it = observed.find(p_object);
	if (!it) {
		return;
	}
	if (history && history->is_enabled()) {
		history->begin(get_model(), "changed", String());
	}
	// _mark only queues, so the set is read in place.
	for (const uint32_t id : it->value.bindings) {
		_mark_id(id);
	}
	p_view.queue_update();
}

// The object announced that p_name changed (its `property_changed(name)` signal): the bindings that read that member of it, and those
// that read it whole or through something that may read anything (a getter, a method), are looked at. Any other name, or none, is a change
// to everything, as `changed` is.
void ViewBindings::object_property_changed(HtmlView &p_view, ObjectID p_object, const Variant &p_name) {
	const Variant::Type t = p_name.get_type();
	if (t != Variant::STRING_NAME && t != Variant::STRING) {
		object_changed(p_view, p_object);
		return;
	}
	HashMap<ObjectID, Observed>::Iterator it = observed.find(p_object);
	if (!it) {
		return;
	}
	if (history && history->is_enabled()) {
		history->begin(get_model(), "property_changed", String(p_name));
	}
	for (const uint32_t id : it->value.any) {
		_mark_id(id);
	}
	if (HashMap<StringName, HashSet<uint32_t>>::Iterator m = it->value.by_member.find(StringName(p_name))) {
		for (const uint32_t id : m->value) {
			_mark_id(id);
		}
	}
	p_view.queue_update();
}

// A member of a model (an object's property, a dictionary's key).
static bool read_member(const Variant &p_model, const StringName &p_name, Variant &r_value) {
	bool valid = false;
	if (Object *o = p_model.get_validated_object()) {
		r_value = o->get(p_name, &valid);
	} else if (p_model.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_model;
		if (const Variant *v = d.getptr(p_name)) {
			r_value = *v;
			valid = true;
		}
	}
	return valid;
}

// " Did you mean 'gold'?" for a name a model, or a value on the way along a path, does not have (task 637): the nearest property, or key
// of a Dictionary, or empty when none is near.
static String did_you_mean_member(const Variant &p_owner, const String &p_name) {
	Vector<String> names;
	if (Object *o = p_owner.get_validated_object()) {
		List<PropertyInfo> properties;
		o->get_property_list(&properties);
		for (const PropertyInfo &pi : properties) {
			if (!(pi.usage & (PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP)) && !pi.name.is_empty() && !pi.name.contains_char('/')) {
				names.push_back(pi.name);
			}
		}
	} else if (p_owner.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_owner;
		for (const Variant &k : d.keys()) {
			if (k.get_type() == Variant::STRING || k.get_type() == Variant::STRING_NAME) {
				names.push_back(String(k));
			}
		}
	}
	const Vector<String> nearest = lang_nearest_names(p_name, names, 1);
	return nearest.is_empty() ? String() : vformat(" Did you mean '%s'?", nearest[0]);
}

bool ViewBindings::is_global_name(const StringName &p_name) {
	if (p_name == StringName()) {
		return false;
	}
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings && settings->has_autoload(p_name)) {
		return true;
	}
	return Engine::get_singleton()->has_singleton(p_name);
}

bool ViewBindings::get_global(const StringName &p_name, Variant &r_value) {
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings && settings->has_autoload(p_name)) {
		// The node the autoload added under /root, as GDScript reaches it; it is there only while the game runs.
		SceneTree *tree = SceneTree::get_singleton();
		Window *root = tree ? tree->get_root() : nullptr;
		::Node *node = root ? root->get_node_or_null(NodePath(String(p_name))) : nullptr;
		if (!node) {
			return false;
		}
		r_value = node;
		return true;
	}
	if (Engine::get_singleton()->has_singleton(p_name)) {
		Object *o = Engine::get_singleton()->get_singleton_object(String(p_name));
		if (o) {
			r_value = o;
			return true;
		}
	}
	return false;
}

// An autoload or engine singleton for a page: none for a sandboxed one, which reads only its own model (the console says so once),
// unless the game listed it in sandbox_allowed_calls.
bool ViewBindings::_get_global_for(HtmlView &p_view, const StringName &p_name, Variant &r_value) {
	if (p_view.get_sandbox() && !p_view.sandbox_lists_global(p_name)) {
		p_view.sandbox_blocked("global:" + String(p_name), vformat("'%s' is an autoload or engine singleton, which a sandboxed page may not read or call unless the game lists it in sandbox_allowed_calls: it may read only its own model.", String(p_name)));
		return false;
	}
	return get_global(p_name, r_value);
}

bool ViewBindings::_fill_inputs(HtmlView &p_view, const Program &p_program, NodeId p_root, Array &r_inputs) {
	r_inputs.resize(p_program.inputs.size());
	Variant m;
	bool have_model = false;
	for (uint32_t i = 0; i < p_program.inputs.size(); i++) {
		const Program::Input &in = p_program.inputs[i];
		if (in.global != StringName()) {
			if (!have_model) {
				m = _get_model(p_view, p_root);
				have_model = true;
			}
			Variant v;
			if (!read_member(m, in.global, v) && !_get_global_for(p_view, in.global, v)) {
				return false;
			}
			r_inputs[i] = v;
			continue;
		}
		r_inputs[i] = in.is_event ? p_program.event : (in.is_index ? Variant(in.scope->index) : in.scope->item);
	}
	return true;
}

ViewBindings::Status ViewBindings::_resolve_chain(HtmlView &p_view, const Chain &p_chain, NodeId p_root, Variant &r_value, String &r_error, bool p_observe, uint32_t p_binding_id, bool p_parent_only, BindSeg *r_last) {
	Variant cur;
	if (p_chain.scope) {
		cur = p_chain.is_index ? Variant(p_chain.scope->index) : p_chain.scope->item;
	} else {
		const Variant m = _get_model(p_view, p_root);
		bool valid = false;
		if (m.get_type() != Variant::NIL) {
			if (p_observe) {
				_observe_value(p_view, m, p_binding_id, p_chain.root);
			}
			valid = read_member(m, p_chain.root, cur);
		}
		if (!valid && p_chain.global) {
			// An autoload or engine singleton; a model member of the same name wins, as above.
			if (!_get_global_for(p_view, p_chain.root, cur)) {
				return ST_UNAVAILABLE; // an autoload outside the running game (the editor's preview)
			}
			valid = true;
		}
		if (!valid) {
			if (m.get_type() == Variant::NIL) {
				return ST_UNAVAILABLE;
			}
			r_error = vformat("'%s' is not a property of the model (%s), an autoload or an engine singleton.%s", String(p_chain.root), Variant::get_type_name(m.get_type()), did_you_mean_member(m, String(p_chain.root)));
			return ST_ERROR;
		}
	}
	int count = p_chain.segs.size();
	if (p_parent_only) {
		count--;
		if (r_last && count >= 0) {
			*r_last = p_chain.segs[count];
		}
	}
	if (p_observe) {
		_observe_value(p_view, cur, p_binding_id, count > 0 && !p_chain.segs[0].is_index ? p_chain.segs[0].name : StringName());
	}
	for (int i = 0; i < count; i++) {
		const BindSeg &seg = p_chain.segs[i];
		bool valid = false;
		Variant next = seg.is_index ? cur.get(Variant(seg.index), &valid) : cur.get_named(seg.name, valid);
		if (!valid) {
			r_error = vformat("cannot read '%s' of a %s value.%s", String(seg.name), Variant::get_type_name(cur.get_type()), seg.is_index ? String() : did_you_mean_member(cur, String(seg.name)));
			return ST_ERROR;
		}
		cur = next;
		if (p_observe) {
			_observe_value(p_view, cur, p_binding_id, i + 1 < count && !p_chain.segs[i + 1].is_index ? p_chain.segs[i + 1].name : StringName());
		}
	}
	r_value = cur;
	return ST_OK;
}

// The Expression of a program that did not take the fast form, or the original text of one that did.
Expression *ViewBindings::_legacy_expression(Program &p_program) {
	if (!p_program.fast) {
		return p_program.expr.ptr();
	}
	if (p_program.legacy.is_null()) {
		p_program.legacy.instantiate();
		p_program.legacy->parse(p_program.legacy_text, p_program.input_names);
	}
	return p_program.legacy.ptr();
}

// The base instance of an Expression: the model, or the proxy that forwards to it when the model is not an Object (or the text calls a locale helper).
Object *ViewBindings::_expression_base(const Program &p_program, const Variant &p_model) {
	Object *base = p_model.get_validated_object();
	if (base && p_program.uses_format) {
		base = nullptr; // an expression that calls a locale helper goes through the proxy, which forwards to the model
	}
	if (!base) {
		if (!proxy) {
			proxy = memnew(HtmlBindProxy);
		}
		proxy->set_target(p_model);
		base = proxy;
	}
	return base;
}

ViewBindings::Status ViewBindings::_run(HtmlView &p_view, Program &p_program, NodeId p_root, Variant &r_value, String &r_error, bool p_observe, uint32_t p_binding_id, bool p_const_calls) {
	if (p_program.whole) {
		return _resolve_chain(p_view, p_program.chains[0], p_root, r_value, r_error, p_observe, p_binding_id);
	}
	Variant m;
	Object *base = nullptr;
	if (p_program.uses_model) {
		m = _get_model(p_view, p_root);
		if (m.get_type() == Variant::NIL) {
			return ST_UNAVAILABLE;
		}
		base = _expression_base(p_program, m);
	}
	bool observe_walk = p_observe; // the legacy run's own walk of every path
	if (p_program.fast && p_const_calls) {
		// Every path is read once, here, and handed to the Expression as an input: a getter on the model runs once, and the
		// walk that observes the objects on the way is the walk that reads them.
		Array local;
		const bool own = !scratch_busy;
		Array &inputs = own ? scratch_inputs : local;
		scratch_busy = true;
		const uint32_t fixed = p_program.fast_inputs.size();
		inputs.resize(fixed + p_program.slot_chain.size());
		for (uint32_t i = 0; i < fixed; i++) {
			const Program::Input &in = p_program.inputs[p_program.fast_inputs[i]];
			inputs[i] = in.is_event ? p_program.event : (in.is_index ? Variant(in.scope->index) : in.scope->item);
		}
		if (p_observe && m.get_type() != Variant::NIL && (p_program.wide || p_program.uses_format)) {
			_observe_value(p_view, m, p_binding_id); // a call on the model may read anything of it; a path reads one member, which its own walk below observes
		}
		bool resolved = true;
		bool unavailable = false;
		for (uint32_t i = 0; i < p_program.slot_chain.size(); i++) {
			Variant v;
			String ignored_error;
			const Status st = _resolve_chain(p_view, p_program.chains[p_program.slot_chain[i]], p_root, v, ignored_error, p_observe, p_binding_id);
			if (st == ST_UNAVAILABLE) {
				unavailable = true;
				break;
			}
			if (st == ST_ERROR) {
				resolved = false; // not on the model, or the side of a conditional that is not taken: the text says which
				continue;
			}
			inputs[fixed + i] = v;
		}
		if (resolved && !unavailable) {
			p_program.expr->set_call_filter(p_view.get_sandbox() ? &binding_call_filter : nullptr, &p_view, p_view.get_sandbox() ? &binding_utility_filter : nullptr);
			r_value = p_program.expr->execute(inputs, base, false, p_const_calls);
		}
		const bool failed = resolved && !unavailable && p_program.expr->has_execute_failed();
		if (failed) {
			r_error = p_program.expr->get_error_text();
		}
		for (int i = 0; i < inputs.size(); i++) {
			inputs[i] = Variant(); // a scratch must not keep the page's objects alive
		}
		if (own) {
			scratch_busy = false;
		}
		if (unavailable) {
			return ST_UNAVAILABLE;
		}
		if (resolved) {
			return failed ? ST_ERROR : ST_OK;
		}
		// A path did not resolve: run the original text, which reads only what it takes and says what is wrong. Every path was
		// walked above, observing what it reached, so the walk after the run is not made again.
		observe_walk = false;
	}
	Expression *expr = _legacy_expression(p_program);
	Array inputs;
	if (!_fill_inputs(p_view, p_program, p_root, inputs)) {
		return ST_UNAVAILABLE; // an autoload the expression reads is not there (the editor's preview)
	}
	// A binding only reads: it may call const methods. A handler's argument is an action, which may call any.
	expr->set_call_filter(p_view.get_sandbox() ? &binding_call_filter : nullptr, &p_view, p_view.get_sandbox() ? &binding_utility_filter : nullptr);
	r_value = expr->execute(inputs, base, false, p_const_calls);
	if (expr->has_execute_failed()) {
		r_error = expr->get_error_text();
		return ST_ERROR;
	}
	if (observe_walk) {
		if (m.get_type() != Variant::NIL && (p_program.wide || p_program.uses_format)) {
			_observe_value(p_view, m, p_binding_id);
		}
		for (const Chain &c : p_program.chains) {
			Variant ignored;
			String ignored_error;
			_resolve_chain(p_view, c, p_root, ignored, ignored_error, true, p_binding_id);
		}
	}
	return ST_OK;
}

void ViewBindings::_report(HtmlView &p_view, Binding &p_binding, const String &p_message, bool p_force) {
	if (p_binding.warned && !p_force) {
		return;
	}
	p_binding.warned = true;
	const Dom &dom = p_view.get_dom();
	String text;
	if (p_binding.interp) {
		const String subject = p_binding.kind == K_INTERP_ATTR ? vformat("%s=\"%s\"", String(p_binding.target), p_binding.prog.text) : vformat("{{ }} in \"%s\"", p_binding.prog.text);
		text = vformat("HtmlView: %s: %s: %s", _where(p_view, p_binding.node, p_binding.interp->source_offset, p_binding.interp->source), subject, p_message);
		_console_note(p_view, p_binding.node, p_binding.interp->source_offset, p_binding.interp->source, subject, p_message);
	} else {
		int offset = -1;
		String expect;
		for (uint32_t i = 0; i < dom.get(p_binding.node).attributes.size(); i++) {
			const Attribute &a = dom.get(p_binding.node).attributes[i];
			if (a.name == p_binding.attr_name) {
				offset = dom.get_attribute_value_span(p_binding.node, i).begin;
				expect = a.value;
			}
		}
		text = vformat("HtmlView: %s: %s=\"%s\": %s", _where(p_view, p_binding.node, offset, expect), String(p_binding.attr_name), p_binding.prog.text, p_message);
		_console_note(p_view, p_binding.node, offset, expect, vformat("%s=\"%s\"", String(p_binding.attr_name), p_binding.prog.text), p_message);
	}
	if (preview) {
		print_verbose(text);
	} else {
		WARN_PRINT(text);
	}
}

#ifdef DEBUG_ENABLED
// A value as the detector of unnotified changes compares it: its hash, which for an Array or Dictionary reads the entries (so an item
// appended in place shows), up to a size where a sample would cost more than a debug build should spend (a longer one is compared by size).
static uint32_t sample_hash_of(const Variant &p_value, bool p_shallow = false) {
	constexpr int MAX_ENTRIES = 2048;
	if (p_value.get_type() == Variant::ARRAY) {
		const Array a = p_value;
		if (a.size() > MAX_ENTRIES) {
			return uint32_t(a.size());
		}
		if (p_shallow) {
			// A list's own binding is about which entries it has, not what is inside them (that is what the bindings of its rows read).
			uint32_t h = hash_murmur3_one_32(uint32_t(a.size()));
			for (int i = 0; i < a.size(); i++) {
				const Variant &e = a[i];
				const uint64_t id = e.get_type() == Variant::DICTIONARY ? uint64_t((uintptr_t)Dictionary(e).id()) : e.get_type() == Variant::ARRAY ? uint64_t((uintptr_t)Array(e).id())
						: e.get_type() == Variant::OBJECT																						   ? uint64_t(e.operator ObjectID())
																																				   : uint64_t(e.hash());
				h = hash_murmur3_one_64(id, h);
			}
			return h;
		}
		return p_value.hash();
	}
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_value;
		if (d.size() > MAX_ENTRIES) {
			return uint32_t(d.size());
		}
		return p_shallow ? hash_murmur3_one_32(uint32_t(d.size())) : p_value.hash();
	}
	return p_value.hash();
}

// A model path as a notify_changed() takes it: `items[3].count` for the row 3 of a list.
static String dep_path_text(const BindDep &p_dep) {
	String out;
	int wild_at = 0;
	for (const StringName &seg : p_dep.path) {
		if (seg == wildcard()) {
			const int64_t *index = wild_at < p_dep.wild.size() ? p_dep.wild[wild_at] : nullptr;
			wild_at++;
			out += index ? vformat("[%d]", *index) : String("[*]");
		} else if (String(seg).is_valid_int()) {
			out += vformat("[%s]", String(seg));
		} else {
			out += (out.is_empty() ? "" : ".") + String(seg);
		}
	}
	return out;
}

// Debug builds (task 654): every frame a few bindings that nothing announced are evaluated again, and one whose value is not the one it
// last wrote is the model changed without notify_changed(). It says so once, with the page's line. Cost: a few evaluations per frame, not
// counted in the stats; the project setting html_ui/debug/warn_unnotified_changes turns it off.
void ViewBindings::_sample_unnotified(HtmlView &p_view) {
	if (poll || preview || live_count == 0 || flushing || has_pending() || slots.is_empty() || !unnotified_check_on) {
		return;
	}
	int budget = SAMPLES_PER_FRAME;
	Dom &dom = p_view.get_dom();
	for (uint32_t visited = 0; visited < slots.size() && budget > 0; visited++) {
		sample_cursor = (sample_cursor + 1) % slots.size();
		Binding *b = slots[sample_cursor];
		if (!b || !b->sampled || b->dirty || b->warned || b->suspend > 0 || (!b->prog.ok && !b->interp) || b->kind == K_VALUE || b->kind == K_CHECKED || !dom.is_alive(b->node, b->node_generation)) {
			continue;
		}
		budget--;
		uint32_t hash = 0;
		if (b->interp) {
			String out = b->interp->literals[0];
			bool ok = true;
			for (uint32_t i = 0; i < b->interp->programs.size() && ok; i++) {
				Variant value;
				String error;
				ok = _run(p_view, b->interp->programs[i], b->root_node, value, error, false, b->id) == ST_OK;
				out += variant_to_text(value);
				out += b->interp->literals[i + 1];
			}
			if (!ok) {
				continue;
			}
			hash = out.hash();
		} else {
			Variant value;
			String error;
			if (_run(p_view, b->prog, b->root_node, value, error, false, b->id) != ST_OK) {
				continue;
			}
			hash = sample_hash_of(value, b->kind == K_FOR);
		}
		if (hash == b->sample_hash) {
			continue;
		}
		b->sample_hash = hash;
		String paths;
		int shown = 0;
		for (const BindDep &d : b->deps) {
			if (!d.path.is_empty() && shown < 3) {
				paths += (shown++ ? ", " : "") + vformat("\"%s\"", dep_path_text(d));
			}
		}
		_report(p_view, *b, shown ? vformat("its value changed without a notify_changed(%s): the page still shows the old one. Call it where the data changes, or make the model announce its own changes (HtmlModel and @observable). A value that changes on its own, such as the time, needs bind_poll.", paths) : String("its value changed without a notify_changed(): the page still shows the old one. Call it where the data changes, or make the model announce its own changes (HtmlModel and @observable). A value that changes on its own, such as the time, needs bind_poll."));
	}
}
#endif // DEBUG_ENABLED

// ---- The model history (task 664) ----

ModelHistory *ViewBindings::get_history(bool p_make) {
	if (!history && p_make) {
		history = memnew(ModelHistory);
	}
	return history;
}

bool ViewBindings::is_history_on() const {
	return history && history->is_enabled();
}

// What a binding's value is called in a history: the text it writes, the size of a list, true or false for a condition.
static String history_text(const Variant &p_value, bool p_had, bool p_is_list, bool p_is_condition) {
	if (!p_had) {
		return "(nothing yet)";
	}
	String s;
	if (p_is_list && p_value.get_type() == Variant::ARRAY) {
		s = vformat("%d items", Array(p_value).size());
	} else if (p_is_condition) {
		s = truthy(p_value) ? "true" : "false";
	} else {
		s = variant_to_text(p_value);
	}
	return s.length() > 200 ? s.left(200) + "..." : s;
}

void ViewBindings::_record_run(HtmlView &p_view, Binding &p_binding, const Variant &p_before, bool p_had_before, const Variant &p_after, bool p_wrote) {
	const Dom &dom = p_view.get_dom();
	ModelHistory::Run run;
	run.binding = p_binding.id;
	switch (p_binding.kind) {
		case K_FOR:
			run.kind = "for";
			break;
		case K_IF:
			run.kind = "if";
			break;
		case K_TEXT:
			run.kind = "text";
			break;
		case K_ATTR:
			run.kind = "attribute " + String(p_binding.target);
			break;
		case K_CLASS:
			run.kind = "class";
			break;
		case K_CLASS_TOGGLE:
			run.kind = "class " + String(p_binding.target);
			break;
		case K_STYLE:
			run.kind = "style " + String(p_binding.target);
			break;
		case K_SHOW:
			run.kind = "show";
			break;
		case K_VALUE:
			run.kind = "value";
			break;
		case K_CHECKED:
			run.kind = "checked";
			break;
		case K_HTML:
			run.kind = "html";
			break;
		case K_INTERP_TEXT:
			run.kind = "text {{ }}";
			break;
		case K_INTERP_ATTR:
			run.kind = "attribute " + String(p_binding.target) + " {{ }}";
			break;
	}
	// The element as a person names it: tag#id.class.
	NodeId element = p_binding.node;
	if (dom.is_alive(element) && dom.get(element).type != NODE_ELEMENT && dom.get(element).parent != INVALID_NODE) {
		element = dom.get(element).parent;
	}
	if (dom.is_alive(element)) {
		String e = String(dom.get(element).tag);
		if (dom.get(element).id != StringName()) {
			e += "#" + String(dom.get(element).id);
		}
		for (const StringName &c : dom.get(element).classes) {
			e += "." + String(c);
		}
		run.element = e;
	}
	int offset = -1;
	String expect;
	if (p_binding.interp) {
		run.expression = p_binding.interp->source;
		offset = p_binding.interp->source_offset;
		expect = p_binding.interp->source;
	} else {
		run.expression = String(p_binding.attr_name) + "=\"" + p_binding.prog.text + "\"";
		for (uint32_t i = 0; i < dom.get(p_binding.node).attributes.size(); i++) {
			const Attribute &a = dom.get(p_binding.node).attributes[i];
			if (a.name == p_binding.attr_name) {
				offset = dom.get_attribute_value_span(p_binding.node, i).begin;
				expect = a.value;
			}
		}
	}
	String file;
	int line = 0;
	_locate(p_view, offset, expect, file, line);
	run.where = file.is_empty() ? String("<string>") : file;
	if (line > 0) {
		run.where += ":" + itos(line);
	}
	run.before = history_text(p_before, p_had_before, p_binding.kind == K_FOR, p_binding.kind == K_IF || p_binding.kind == K_SHOW);
	run.after = p_binding.interp ? String(p_after) : history_text(p_after, true, p_binding.kind == K_FOR, p_binding.kind == K_IF || p_binding.kind == K_SHOW);
	run.wrote = p_wrote;
	history->note_run(run);
}

void ViewBindings::_process(HtmlView &p_view, Binding &p_binding) {
	p_binding.dirty = false;
	Dom &dom = p_view.get_dom();
	if (!dom.is_alive(p_binding.node, p_binding.node_generation)) {
		return;
	}
	if (p_binding.suspend > 0) {
		p_binding.pending = true;
		return;
	}
	if (p_binding.interp) {
		_process_interpolation(p_view, p_binding);
		return;
	}
	if (!p_binding.prog.ok) {
		return;
	}
	Variant value;
	String error;
	stats.evaluations++;
	const Status st = _run(p_view, p_binding.prog, p_binding.root_node, value, error, !poll, p_binding.id);
	if (st == ST_UNAVAILABLE) {
		return;
	}
	if (st == ST_ERROR) {
		stats.errors++;
		_report(p_view, p_binding, error);
		return;
	}
#ifdef DEBUG_ENABLED
	p_binding.sample_hash = sample_hash_of(value, p_binding.kind == K_FOR);
	p_binding.sampled = true;
#endif
	if (history && history->is_enabled()) {
		const Variant before = p_binding.last;
		const bool had_before = p_binding.has_last;
		const uint64_t writes = stats.dom_writes;
		_apply(p_view, p_binding, value);
		_record_run(p_view, p_binding, before, had_before, value, stats.dom_writes != writes);
		return;
	}
	_apply(p_view, p_binding, value);
}

// ---------------------------------------------------------------------------------------------------------------------
// Writing results into the DOM

static void set_attribute_noting(HtmlView &p_view, Dom &p_dom, NodeId p_node, const StringName &p_name, const String *p_value) {
	// p_value null removes. The same steps as HtmlElement::set_attribute, so components hear about it.
	const String *old_ptr = p_dom.get_attribute(p_node, p_name);
	const String old = old_ptr ? *old_ptr : String();
	const bool had = old_ptr != nullptr;
	if (p_value) {
		p_dom.set_attribute(p_node, p_name, *p_value);
	} else if (old_ptr) {
		p_dom.remove_attribute(p_node, p_name);
	} else {
		return;
	}
	p_view.note_node_changed(p_node);
	p_view.get_components().attribute_changed(p_view, p_node, String(p_name), old, p_value ? *p_value : String(), had, p_value != nullptr);
}

static bool set_class_present(Dom &p_dom, NodeId p_node, const String &p_class, bool p_on) {
	if (p_dom.has_class(p_node, StringName(p_class)) == p_on) {
		return false;
	}
	const String *cur = p_dom.get_attribute(p_node, SNAME("class"));
	Vector<String> classes = cur ? cur->split_spaces() : Vector<String>();
	if (p_on) {
		classes.push_back(p_class);
	} else {
		Vector<String> kept;
		for (const String &c : classes) {
			if (c != p_class) {
				kept.push_back(c);
			}
		}
		classes = kept;
	}
	if (classes.is_empty()) {
		p_dom.remove_attribute(p_node, SNAME("class"));
	} else {
		p_dom.set_attribute(p_node, SNAME("class"), String(" ").join(classes));
	}
	return true;
}

void ViewBindings::_process_interpolation(HtmlView &p_view, Binding &p_binding) {
	InterpState &state = *p_binding.interp;
	Dom &dom = p_view.get_dom();
	String out = state.literals[0];
	for (uint32_t i = 0; i < state.programs.size(); i++) {
		Variant value;
		String error;
		stats.evaluations++;
		const Status st = _run(p_view, state.programs[i], p_binding.root_node, value, error, !poll, p_binding.id);
		if (st == ST_UNAVAILABLE) {
			return; // No model yet: the text stays as the page wrote it.
		}
		if (st == ST_ERROR) {
			stats.errors++;
			_report(p_view, p_binding, vformat("`{{ %s }}`: %s", state.expression_texts[i], error));
			return;
		}
		out += variant_to_text(value);
		out += state.literals[i + 1];
	}
#ifdef DEBUG_ENABLED
	p_binding.sample_hash = out.hash();
	p_binding.sampled = true;
#endif
	if (p_binding.has_last && String(p_binding.last) == out) {
		if (history && history->is_enabled()) {
			_record_run(p_view, p_binding, p_binding.last, true, out, false);
		}
		return;
	}
	const bool first_value = !p_binding.has_last;
	if (history && history->is_enabled()) {
		_record_run(p_view, p_binding, p_binding.last, p_binding.has_last, out, true);
	}
	p_binding.last = out;
	p_binding.has_last = true;
	stats.dom_writes++;
	if (p_binding.kind == K_INTERP_ATTR) {
		set_attribute_noting(p_view, dom, p_binding.node, p_binding.target, &out);
	} else {
		_write_text(p_view, p_binding.node, out, first_value);
		p_view.note_node_changed(dom.get(p_binding.node).parent);
	}
}

void ViewBindings::_apply(HtmlView &p_view, Binding &p_binding, const Variant &p_value) {
	Dom &dom = p_view.get_dom();
	const NodeId node = p_binding.node;
	switch (p_binding.kind) {
		case K_FOR: {
			_apply_for(p_view, p_binding, p_value);
		} break;
		case K_IF: {
			_apply_if(p_view, p_binding, truthy(p_value));
		} break;
		case K_TEXT: {
			const String s = variant_to_text(p_value);
			if (p_binding.has_last && String(p_binding.last) == s) {
				return;
			}
			const bool first_value = !p_binding.has_last;
			p_binding.last = s;
			p_binding.has_last = true;
			stats.dom_writes++;
			const NodeId first = dom.get(node).first_child;
			if (first != INVALID_NODE && dom.get(first).next_sibling == INVALID_NODE && dom.get(first).type == NODE_TEXT) {
				_write_text(p_view, first, s, first_value);
			} else if (first == INVALID_NODE && s.is_empty()) {
				return;
			} else {
				for (NodeId c = first; c != INVALID_NODE;) {
					const NodeId next = dom.get(c).next_sibling;
					p_view.notify_subtree_removed(c);
					c = next;
				}
				dom.set_text_content(node, s);
			}
			p_view.note_node_changed(node);
		} break;
		case K_ATTR: {
			ViewComponents::BindResult to_component = ViewComponents::BIND_NONE; // a component host's exported variable takes the real value (task 636)
			if (p_view.get_components().has_instances()) {
				const Variant::Type vt = p_value.get_type();
				const bool is_text = vt <= Variant::STRING || vt == Variant::STRING_NAME || vt == Variant::COLOR || vt == Variant::NODE_PATH || (vt >= Variant::VECTOR2 && vt <= Variant::RECT2I);
				if (!is_text) {
					if (p_view.get_components().bind_value(p_view, node, String(p_binding.target), p_value) == ViewComponents::BIND_DONE) {
						stats.dom_writes++;
						break;
					}
				}
			}
			const bool remove = p_value.get_type() == Variant::NIL || (p_value.get_type() == Variant::BOOL && !bool(p_value));
			const String s = p_value.get_type() == Variant::BOOL ? String() : variant_to_text(p_value);
			const Variant next = remove ? Variant() : Variant(s);
			if (p_binding.has_last && p_binding.last.get_type() == next.get_type() && p_binding.last.hash_compare(next)) {
				return;
			}
			p_binding.last = next;
			p_binding.has_last = true;
			stats.dom_writes++;
			if (p_view.get_components().has_instances()) {
				to_component = p_view.get_components().bind_value(p_view, node, String(p_binding.target), p_value);
			}
			ViewComponents::BindWrite writing(p_view.get_components(), to_component != ViewComponents::BIND_NONE);
			set_attribute_noting(p_view, dom, node, p_binding.target, remove ? nullptr : &s);
		} break;
		case K_CLASS_TOGGLE: {
			if (set_class_present(dom, node, String(p_binding.target), truthy(p_value))) {
				stats.dom_writes++;
				p_view.note_node_changed(node);
			}
		} break;
		case K_CLASS: {
			Vector<String> want;
			if (p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME) {
				want = String(p_value).split_spaces();
			} else if (p_value.get_type() == Variant::ARRAY) {
				const Array a = p_value;
				for (int i = 0; i < a.size(); i++) {
					const Vector<String> parts = String(a[i]).split_spaces();
					for (const String &part : parts) {
						want.push_back(part);
					}
				}
			} else if (p_value.get_type() == Variant::DICTIONARY) {
				const Dictionary d = p_value;
				for (const Variant &key : d.keys()) {
					if (truthy(d[key])) {
						const Vector<String> parts = String(key).split_spaces();
						for (const String &part : parts) {
							want.push_back(part);
						}
					}
				}
			}
			bool changed = false;
			for (const String &c : p_binding.applied_classes) {
				if (!want.has(c)) {
					changed |= set_class_present(dom, node, c, false);
				}
			}
			for (const String &c : want) {
				changed |= set_class_present(dom, node, c, true);
			}
			p_binding.applied_classes = want;
			if (changed) {
				stats.dom_writes++;
				p_view.note_node_changed(node);
			}
		} break;
		case K_STYLE: {
			String s;
			switch (p_value.get_type()) {
				case Variant::NIL:
					break;
				case Variant::BOOL:
					break; // true or false: nothing to write
				case Variant::INT:
				case Variant::FLOAT: {
					const String property = String(p_binding.target);
					s = p_value.get_type() == Variant::INT ? itos(int64_t(p_value)) : String::num(double(p_value));
					if (!p_binding.unit.is_empty()) {
						s += p_binding.unit;
					} else if (!is_unitless_property(property)) {
						s += "px";
					}
				} break;
				default:
					s = String(p_value);
			}
			if (p_binding.has_last && String(p_binding.last) == s) {
				return;
			}
			p_binding.last = s;
			p_binding.has_last = true;
			stats.dom_writes++;
			p_view.get_style_engine().set_inline_property(dom, node, p_binding.target, s);
			p_view.queue_update();
		} break;
		case K_SHOW: {
			const bool on = truthy(p_value);
			if (p_binding.has_last && bool(p_binding.last) == on) {
				return;
			}
			p_binding.last = on;
			p_binding.has_last = true;
			stats.dom_writes++;
			p_view.get_style_engine().set_inline_property(dom, node, SNAME("display"), on ? p_binding.original_display : String("none"));
			p_view.queue_update();
		} break;
		case K_VALUE:
		case K_CHECKED: {
			_apply_value(p_view, p_binding, p_value);
		} break;
		case K_HTML: {
			_apply_html(p_view, p_binding, p_value);
		} break;
		case K_INTERP_TEXT:
		case K_INTERP_ATTR:
			break; // _process_interpolation()
	}
}

// ---- bind:html ----
//
// The markup is parsed like innerHTML, then cleaned: bind:html shows data (an item description, a chat line), not a page. The
// page's own innerHTML does no cleaning, because there the script is the author; here the text comes from a model.
//  - Elements outside a small list of text, list, table and link tags are unwrapped (their children stay); the ones that
//    carry behaviour or load things are dropped with their content: script, style, link, meta, template, iframe, object, embed,
//    forms and their controls, media, svg, math, and component tags (any tag with a dash).
//  - Attributes are limited to class, title, lang, dir, and href (a), src, alt, width, height (img), colspan, rowspan (td, th),
//    start, reversed (ol), datetime (time). So no `on:*`, `bind:*`, `style`, `id` or event attributes survive, and nothing
//    in the result is ever bound or scanned for `{{ }}`.
//  - href takes http, https, mailto, `#` anchors and relative paths; src takes http, https, `res://` and relative paths.
//    `javascript:`, `data:` and the like are removed.
//  - Comments are removed.

static bool html_tag_allowed(const StringName &p_tag) {
	static HashSet<StringName> allowed;
	if (allowed.is_empty()) {
		static const char *names[] = { "a", "abbr", "b", "bdi", "bdo", "blockquote", "br", "caption", "cite", "code", "col", "colgroup", "data", "dd", "del", "dfn", "div", "dl", "dt", "em", "figcaption", "figure", "h1", "h2", "h3", "h4", "h5", "h6", "hr", "i", "img", "ins", "kbd", "li", "mark", "ol", "p", "pre", "q", "rp", "rt", "ruby", "s", "samp", "small", "span", "strong", "sub", "sup", "table", "tbody", "td", "tfoot", "th", "thead", "time", "tr", "u", "ul", "var", "wbr", nullptr };
		for (int i = 0; names[i]; i++) {
			allowed.insert(StringName(names[i]));
		}
	}
	return allowed.has(p_tag);
}

static bool html_tag_dropped(const StringName &p_tag) {
	static HashSet<StringName> dropped;
	if (dropped.is_empty()) {
		static const char *names[] = { "script", "style", "link", "meta", "template", "iframe", "object", "embed", "base", "title", "head", "noscript", "form", "input", "textarea", "select", "option", "optgroup", "button", "audio", "video", "lottie", "canvas", "svg", "math", "frame", "frameset", "applet", "portal", "dialog", "godot-slot", nullptr };
		for (int i = 0; names[i]; i++) {
			dropped.insert(StringName(names[i]));
		}
	}
	return dropped.has(p_tag) || String(p_tag).find_char('-') >= 0;
}

static bool html_url_allowed(const String &p_value, bool p_allow_res) {
	String v;
	for (int i = 0; i < p_value.length(); i++) {
		const char32_t c = p_value[i];
		if (c > 32 && c != 127) {
			v += String::chr(c); // white space and control characters hide a scheme (`java\tscript:`)
		}
	}
	v = v.to_lower();
	const int colon = v.find_char(':');
	if (colon < 0) {
		return true;
	}
	const int slash = MIN(MIN(v.find_char('/') < 0 ? INT32_MAX : v.find_char('/'), v.find_char('?') < 0 ? INT32_MAX : v.find_char('?')), v.find_char('#') < 0 ? INT32_MAX : v.find_char('#'));
	if (slash < colon) {
		return true; // a relative path that has a colon later on
	}
	const String scheme = v.substr(0, colon);
	return scheme == "http" || scheme == "https" || (scheme == "mailto" && !p_allow_res) || (scheme == "res" && p_allow_res);
}

static bool html_attribute_allowed(const StringName &p_tag, const String &p_name, const String &p_value) {
	if (p_name == "class" || p_name == "title" || p_name == "lang" || p_name == "dir") {
		return true;
	}
	const String tag = p_tag;
	if (tag == "a" && p_name == "href") {
		return html_url_allowed(p_value, false);
	}
	if (tag == "img") {
		if (p_name == "src") {
			return html_url_allowed(p_value, true);
		}
		return p_name == "alt" || p_name == "width" || p_name == "height";
	}
	if ((tag == "td" || tag == "th") && (p_name == "colspan" || p_name == "rowspan")) {
		return true;
	}
	if (tag == "ol" && (p_name == "start" || p_name == "reversed")) {
		return true;
	}
	return tag == "time" && p_name == "datetime";
}

static void sanitize_html_children(HtmlView &p_view, Dom &p_dom, NodeId p_parent) {
	NodeId c = p_dom.get(p_parent).first_child;
	while (c != INVALID_NODE) {
		const NodeId next = p_dom.get(c).next_sibling;
		const NodeType type = p_dom.get(c).type;
		if (type == NODE_COMMENT) {
			p_view.notify_subtree_removed(c);
			p_dom.destroy_subtree(c);
		} else if (type == NODE_ELEMENT) {
			const StringName tag = p_dom.get(c).tag;
			if (html_tag_dropped(tag)) {
				p_view.notify_subtree_removed(c);
				p_dom.destroy_subtree(c);
			} else if (!html_tag_allowed(tag)) {
				sanitize_html_children(p_view, p_dom, c);
				for (NodeId g = p_dom.get(c).first_child; g != INVALID_NODE;) {
					const NodeId g_next = p_dom.get(g).next_sibling;
					p_dom.remove_child(g);
					p_dom.insert_before(p_parent, g, c);
					g = g_next;
				}
				p_view.notify_subtree_removed(c);
				p_dom.destroy_subtree(c);
			} else {
				Vector<StringName> remove;
				for (const Attribute &a : p_dom.get(c).attributes) {
					if (!html_attribute_allowed(tag, a.name.string(), a.value)) {
						remove.push_back(a.name);
					}
				}
				for (const StringName &name : remove) {
					p_dom.remove_attribute(c, name);
				}
				sanitize_html_children(p_view, p_dom, c);
			}
		}
		c = next;
	}
}

void ViewBindings::_apply_html(HtmlView &p_view, Binding &p_binding, const Variant &p_value) {
	Dom &dom = p_view.get_dom();
	const NodeId node = p_binding.node;
	const String markup = variant_to_text(p_value);
	if (p_binding.has_last && String(p_binding.last) == markup) {
		return;
	}
	p_binding.last = markup;
	p_binding.has_last = true;
	stats.dom_writes++;
	Vector<NodeId> fresh;
	if (!markup.is_empty()) {
		if (html_parse_fragment(markup, dom, node, fresh) != OK) {
			_report(p_view, p_binding, "the markup could not be parsed.");
			return;
		}
	}
	NodeId c = dom.public_first_child(node);
	while (c != INVALID_NODE) {
		const NodeId next = dom.public_next_sibling(c);
		p_view.notify_subtree_removed(c);
		dom.destroy_subtree(c);
		c = next;
	}
	for (const NodeId n : fresh) {
		dom.append_child(node, n);
	}
	sanitize_html_children(p_view, dom, node);
	p_view.note_node_changed(node);
}

void ViewBindings::_apply_value(HtmlView &p_view, Binding &p_binding, const Variant &p_value) {
	Dom &dom = p_view.get_dom();
	const NodeId node = p_binding.node;
	static const StringName input_tag("input");
	const bool is_input = dom.get(node).tag == input_tag;
	const String type = is_input ? dom.get_attribute(node, SNAME("type")) ? dom.get_attribute(node, SNAME("type"))->strip_edges().to_lower() : String("text") : String();
	const bool is_radio = is_input && type == "radio";
	const bool is_check = is_input && type == "checkbox";
	if (p_binding.kind == K_CHECKED || is_check) {
		const bool on = truthy(p_value);
		if (p_binding.has_last && bool(p_binding.last) == on && p_view.forms.get_checked(p_view, node) == on) {
			return;
		}
		p_binding.last = on;
		p_binding.has_last = true;
		stats.dom_writes++;
		p_view.forms.set_checked(p_view, node, on);
		return;
	}
	if (is_radio) {
		// A radio in a group: checked when the model holds this radio's value.
		const String mine = p_view.forms.get_value(p_view, node);
		const bool on = variant_to_text(p_value) == mine;
		if (p_binding.has_last && bool(p_binding.last) == on && p_view.forms.get_checked(p_view, node) == on) {
			return;
		}
		p_binding.last = on;
		p_binding.has_last = true;
		stats.dom_writes++;
		p_view.forms.set_checked(p_view, node, on);
		return;
	}
	String s;
	if (p_value.get_type() == Variant::FLOAT) {
		s = String::num(double(p_value));
	} else {
		s = variant_to_text(p_value);
	}
	if (p_binding.has_last && String(p_binding.last) == s) {
		return;
	}
	p_binding.last = s;
	p_binding.has_last = true;
	stats.dom_writes++;
	p_view.forms.set_value(p_view, node, s);
}

// ---------------------------------------------------------------------------------------------------------------------
// Lists and conditionals

NodeId ViewBindings::_clone(HtmlView &p_view, NodeId p_source, NodeId p_like) {
	if (test_old_lists) {
		return _clone_by_calls(p_view, p_source, p_like);
	}
	Dom &dom = p_view.get_dom();
	if (dom.is_full()) {
		p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, INVALID_NODE, String(), vformat("the page has reached %d nodes (html_ui/limits/max_dom_nodes); no more are made from templates.", dom.get_max_nodes()), "Raise the limit, or show fewer rows at once (a bind:for over a page of items rather than all of them).");
		return INVALID_NODE;
	}
	LocalVector<NodeId> pairs;
	const NodeId clone = dom.clone_subtree(p_source, pairs);
	for (uint32_t i = 0; i + 1 < pairs.size(); i += 2) {
		p_view.components.adopt_scope(pairs[i + 1], pairs[i]);
	}
	return clone;
}

// The row's nodes one public call at a time (what a row cost before; kept for the tests, test_old_lists).
NodeId ViewBindings::_clone_by_calls(HtmlView &p_view, NodeId p_source, NodeId p_like) {
	Dom &dom = p_view.get_dom();
	if (dom.is_full()) {
		p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, INVALID_NODE, String(), vformat("the page has reached %d nodes (html_ui/limits/max_dom_nodes); no more are made from templates.", dom.get_max_nodes()), "Raise the limit, or show fewer rows at once (a bind:for over a page of items rather than all of them).");
		return INVALID_NODE;
	}
	const NodeType type = dom.get(p_source).type;
	if (type == NODE_TEXT) {
		const NodeId text = dom.create_text(dom.get(p_source).text);
		dom.get_mut(text).inert = dom.get(p_source).inert;
		dom.set_span(text, dom.get_span(p_source)); // the line of an error in it
		dom.get_mut(text).from_markup = dom.get(p_source).from_markup; // `{{ }}` in it
		return text;
	}
	if (type != NODE_ELEMENT) {
		return INVALID_NODE;
	}
	const StringName tag = dom.get(p_source).tag;
	const NodeId clone = dom.create_element(tag);
	dom.get_mut(clone).inert = dom.get(p_source).inert;
	dom.materialize_style_text(p_source);
	for (uint32_t i = 0; i < dom.get(p_source).attributes.size(); i++) {
		const Attribute a = dom.get(p_source).attributes[i];
		dom.set_attribute(clone, a.name, a.value);
	}
	dom.copy_attribute_value_spans(p_source, clone); // the line of an error in it
	p_view.components.adopt_scope(clone, p_source);
	for (NodeId c = dom.get(p_source).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		const NodeId child = _clone_by_calls(p_view, c, p_like);
		if (child != INVALID_NODE) {
			dom.append_child(clone, child);
		}
	}
	return clone;
}

ViewBindings::Row *ViewBindings::_create_row(HtmlView &p_view, Binding &p_binding, const Variant &p_item, int p_index, const Variant &p_key) {
	Dom &dom = p_view.get_dom();
	ForState &fs = *p_binding.for_state;
	Row *row = memnew(Row);
	row->key = p_key;
	if (!fs.single) {
		Scope *s = memnew(Scope);
		s->parent = p_binding.scope;
		s->item_name = fs.proto.item_name;
		s->index_names = fs.proto.index_names;
		s->item = p_item;
		s->index = p_index;
		s->path_known = fs.proto.path_known;
		s->item_path = fs.proto.item_path;
		s->source_deps = fs.proto.source_deps;
		s->wild_indexes = fs.proto.wild_indexes;
		s->wild_indexes.push_back(&s->index);
		s->for_id = p_binding.id;
		s->for_serial = p_binding.serial;
		row->scope = s;
	}
	Scope *scope = row->scope ? row->scope : p_binding.scope;
	const NodeId tmpl = fs.tmpl;
	for (uint32_t ci = 0; ci < fs.content.size(); ci++) {
		const NodeId c = fs.content[ci];
		if (!dom.is_alive(c, fs.content_generations[ci])) {
			continue;
		}
		if (dom.get(c).type == NODE_TEXT && dom.get(c).text.strip_edges().is_empty()) {
			continue; // Whitespace between the template's tags does not become part of a row.
		}
		const NodeId n = _clone(p_view, c, tmpl);
		if (n != INVALID_NODE) {
			row->nodes.push_back(n);
			row->generations.push_back(dom.get(n).generation);
			if (row->scope) {
				row_scopes[n] = row->scope;
			}
		}
	}
	LocalVector<uint32_t> created;
	for (const NodeId n : row->nodes) {
		_scan_node(p_view, n, scope, p_binding.root_node, true, &created);
	}
	// Attributes first, so a component host in the row reads them in `_ready`.
	for (const uint32_t id : created) {
		Binding *b = slots[id];
		if (b && b->kind == K_ATTR && b->dirty) {
			_process(p_view, *b);
		}
	}
	stats.rows_created++;
	return row;
}

// ---- bind:move and bind:leave ----

Vector2 ViewBindings::Slide::get_offset() const {
	return elapsed >= duration ? Vector2() : from * (1 - easing.sample(elapsed / duration));
}

static bool row_rect(HtmlView &p_view, NodeId p_node, Rect2 &r_rect) {
	NodeBoxMap::ConstIterator it = p_view.get_layout_tree().node_to_box.find(p_node);
	if (!it) {
		return false;
	}
	r_rect = p_view.get_layout_tree().boxes[it->value].border_rect;
	return true;
}

// The layout is still the one from before the change: no new one is made for this.
void ViewBindings::_note_places(HtmlView &p_view, const LocalVector<Row *> &p_rows, const String &p_how) {
	Dom &dom = p_view.get_dom();
	Slide how;
	if (!parse_roll(p_how, how.duration, how.easing) || how.duration <= 0) {
		return;
	}
	for (const Row *row : p_rows) {
		for (const NodeId n : row->nodes) {
			Rect2 rect;
			if (!dom.is_alive(n) || dom.get(n).type != NODE_ELEMENT || !row_rect(p_view, n, rect)) {
				continue;
			}
			Slide slide = how;
			slide.generation = dom.get(n).generation;
			slide.was = rect.position;
			if (const Slide *old = slides.getptr(n)) {
				if (!old->placed) {
					continue; // Changed twice before a layout: the first place counts.
				}
				slide.was += old->get_offset(); // On its way: from where it is seen.
				slide.animation = old->animation;
			}
			slides[n] = slide;
			lists_wait_for_layout = true;
		}
	}
}

// A removed row stays to be seen leaving: out of the layout, so that the others close up at once, and dead to input. False when
// there is nothing to see.
bool ViewBindings::_start_leaving(HtmlView &p_view, Row *p_row, double p_duration) {
	Dom &dom = p_view.get_dom();
	bool any = false;
	for (uint32_t i = 0; i < p_row->nodes.size(); i++) {
		const NodeId n = p_row->nodes[i];
		Rect2 rect;
		if (!dom.is_alive(n, p_row->generations[i]) || dom.get(n).type != NODE_ELEMENT || !row_rect(p_view, n, rect)) {
			if (dom.is_alive(n, p_row->generations[i])) {
				row_scopes.erase(n);
				p_view.notify_subtree_removed(n);
				dom.destroy_subtree(n);
			}
			continue;
		}
		any = true;
		row_scopes.erase(n);
		p_view.notify_subtree_removed(n); // Its bindings, focus and captures end here; only its looks go on.
		Leaving leaving;
		leaving.node = n;
		leaving.generation = dom.get(n).generation;
		leaving.was = rect;
		if (const Slide *slide = slides.getptr(n)) {
			leaving.was.position = slide->was;
			slides.erase(n);
		}
		leaving.left = p_duration;
		leavings.push_back(leaving);
		static const String yes;
		set_attribute_noting(p_view, dom, n, SNAME("inert"), &yes);
		static const String hidden = "true";
		set_attribute_noting(p_view, dom, n, SNAME("aria-hidden"), &hidden);
		set_class_present(dom, n, "leaving", true);
		const String *style = dom.get_attribute(n, SNAME("style"));
		const String placed = (style && !style->strip_edges().is_empty() ? style->strip_edges().trim_suffix(";") + "; " : String()) +
				vformat("position: absolute; box-sizing: border-box; margin: 0; left: 0; top: 0; width: %spx; height: %spx", String::num(rect.size.x, 3), String::num(rect.size.y, 3));
		set_attribute_noting(p_view, dom, n, SNAME("style"), &placed);
		p_view.note_node_changed(n);
		lists_wait_for_layout = true;
	}
	if (!any) {
		// Nothing of it is left in the page: the row itself goes as usual.
		p_row->nodes.clear();
		p_row->generations.clear();
		return false;
	}
	if (p_row->scope) {
		_drop_handler_programs();
		memdelete(p_row->scope);
	}
	memdelete(p_row);
	stats.rows_removed++;
	return true;
}

bool ViewBindings::after_layout(HtmlView &p_view) {
	// A bind:virtual list builds again when the layout gave its container another size than the window was made for.
	const bool windows_moved = unlikely(p_view.rare.is_made() && !p_view.rare->virtual_lists.is_empty()) && _virtual_after_layout(p_view);
	if (likely(!lists_wait_for_layout)) {
		return windows_moved;
	}
	lists_wait_for_layout = false;
	OwnWrites own(own_writes);
	Dom &dom = p_view.get_dom();
	bool changed = false;
	LocalVector<NodeId> gone;
	for (KeyValue<NodeId, Slide> &kv : slides) {
		Slide &slide = kv.value;
		if (slide.placed) {
			continue;
		}
		Rect2 rect;
		if (!dom.is_alive(kv.key, slide.generation) || !row_rect(p_view, kv.key, rect)) {
			gone.push_back(kv.key);
			continue;
		}
		if (slide.animation) {
			(void)p_view.get_style_engine().animation_command(dom, kv.key, slide.animation, ANIM_CANCEL);
			slide.animation = 0;
			changed = true;
		}
		slide.from = slide.was - rect.position;
		slide.placed = true;
		if (slide.from.length_squared() < 0.25) {
			gone.push_back(kv.key);
			continue;
		}
		Vector<AnimationKeyframeSpec> frames;
		const int count = CLAMP(int(slide.duration * 30), 8, 40);
		for (int i = 0; i <= count; i++) {
			Slide at = slide;
			at.elapsed = slide.duration * i / count;
			const Vector2 offset = at.get_offset();
			AnimationKeyframeSpec frame;
			frame.offset = double(i) / count;
			frame.properties.push_back({ SNAME("transform"), vformat("translate(%spx, %spx)", String::num(offset.x, 3), String::num(offset.y, 3)) });
			frames.push_back(frame);
		}
		AnimationTimingSpec timing;
		timing.duration = slide.duration * 1000;
		timing.composite = "add";
		String error;
		slide.animation = p_view.get_style_engine().create_script_animation(dom, kv.key, frames, timing, String(), error);
		changed = true;
	}
	for (const NodeId n : gone) {
		slides.erase(n);
	}
	for (Leaving &leaving : leavings) {
		Rect2 rect;
		if (leaving.placed || !dom.is_alive(leaving.node, leaving.generation) || !row_rect(p_view, leaving.node, rect)) {
			continue;
		}
		leaving.placed = true;
		const Vector2 to = leaving.was.position - rect.position;
		const String style = *dom.get_attribute(leaving.node, SNAME("style"));
		const String placed = style + vformat("; left: %spx; top: %spx", String::num(to.x, 3), String::num(to.y, 3));
		set_attribute_noting(p_view, dom, leaving.node, SNAME("style"), &placed);
		p_view.note_node_changed(leaving.node);
		changed = true;
	}
	return changed || windows_moved;
}

void ViewBindings::step_lists(HtmlView &p_view, double p_delta) {
	if (likely(slides.is_empty() && leavings.is_empty())) {
		return;
	}
	OwnWrites own(own_writes);
	Dom &dom = p_view.get_dom();
	LocalVector<NodeId> arrived;
	for (KeyValue<NodeId, Slide> &kv : slides) {
		if (kv.value.placed) {
			kv.value.elapsed += p_delta;
			if (kv.value.elapsed >= kv.value.duration) {
				arrived.push_back(kv.key);
			}
		}
	}
	for (const NodeId n : arrived) {
		slides.erase(n);
	}
	for (uint32_t i = 0; i < leavings.size();) {
		Leaving &leaving = leavings[i];
		const bool alive = dom.is_alive(leaving.node, leaving.generation);
		if (alive && leaving.placed) {
			leaving.left -= p_delta;
		}
		if (alive && leaving.left > 0) {
			i++;
			continue;
		}
		const NodeId n = leaving.node;
		leavings.remove_at(i);
		if (alive) {
			p_view.notify_subtree_removed(n);
			dom.destroy_subtree(n);
			p_view.queue_update();
		}
	}
}

void ViewBindings::_destroy_row(HtmlView &p_view, Row *p_row) {
	Dom &dom = p_view.get_dom();
	for (uint32_t i = 0; i < p_row->nodes.size(); i++) {
		const NodeId n = p_row->nodes[i];
		row_scopes.erase(n);
		if (dom.is_alive(n, p_row->generations[i])) {
			p_view.notify_subtree_removed(n);
			dom.destroy_subtree(n);
		}
	}
	if (p_row->scope) {
		_drop_handler_programs();
		memdelete(p_row->scope);
	}
	memdelete(p_row);
	stats.rows_removed++;
}

// A <select> binds its value after the rows that make its options: re-apply it when they changed.
void ViewBindings::_refresh_selects(HtmlView &p_view, NodeId p_from) {
	Dom &dom = p_view.get_dom();
	static const StringName select_tag("select");
	for (NodeId n = p_from; n != INVALID_NODE; n = dom.get(n).parent) {
		if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == select_tag) {
			if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(n)) {
				for (const uint32_t id : it->value) {
					if (slots[id] && slots[id]->kind == K_VALUE) {
						slots[id]->has_last = false;
						_mark(*slots[id]);
					}
				}
			}
			return;
		}
	}
}

// Longest increasing subsequence of p_values (entries < 0 are skipped); r_keep[i] is true for the members.
static void longest_increasing(const LocalVector<int> &p_values, LocalVector<bool> &r_keep) {
	const int n = p_values.size();
	r_keep.resize(n);
	for (int i = 0; i < n; i++) {
		r_keep[i] = false;
	}
	LocalVector<int> tails; // index into p_values of the smallest tail of an increasing run of each length
	LocalVector<int> prev;
	prev.resize(n);
	for (int i = 0; i < n; i++) {
		prev[i] = -1;
		if (p_values[i] < 0) {
			continue;
		}
		int lo = 0, hi = tails.size();
		while (lo < hi) {
			const int mid = (lo + hi) / 2;
			if (p_values[tails[mid]] < p_values[i]) {
				lo = mid + 1;
			} else {
				hi = mid;
			}
		}
		if (lo > 0) {
			prev[i] = tails[lo - 1];
		}
		if (lo == (int)tails.size()) {
			tails.push_back(i);
		} else {
			tails[lo] = i;
		}
	}
	if (tails.is_empty()) {
		return;
	}
	int k = tails[tails.size() - 1];
	while (k >= 0) {
		r_keep[k] = true;
		k = prev[k];
	}
}

// The node that stands for p_node in the tree: p_node itself, or the placeholder of a hidden bind:if element (which is out of the tree,
// its parent INVALID_NODE). A row whose root has a bind:if that is false is still in its list: it must not look dead (task 507).
NodeId ViewBindings::_placed(Dom &p_dom, NodeId p_node) {
	if (p_dom.get(p_node).parent != INVALID_NODE) {
		return p_node;
	}
	if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(p_node)) {
		for (const uint32_t id : it->value) {
			const Binding *b = slots[id];
			if (b && b->if_state && !b->if_state->present && b->node == p_node && p_dom.is_alive(b->if_state->anchor, b->if_state->anchor_generation)) {
				return b->if_state->anchor;
			}
		}
	}
	return p_node;
}

void ViewBindings::_expand_inserted(HtmlView &p_view, const LocalVector<NodeId> &p_inserted) {
	Dom &dom = p_view.get_dom();
	for (const NodeId n : p_inserted) {
		// A row with no component in it has nothing to expand and nothing new to bind: it is walked once, for its form controls.
		bool has_component = false;
		if (!ComponentRegistry::is_empty()) {
			for (NodeId e = n; e != INVALID_NODE && !has_component; e = dom.next_in_tree_order(e, n)) {
				has_component = dom.get(e).type == NODE_ELEMENT && ComponentRegistry::find(dom.get(e).tag) != nullptr;
			}
		}
		if (has_component || test_old_lists) {
			p_view.components.expand_subtree(p_view, n);
			_scan_node(p_view, n, nullptr, INVALID_NODE, false, nullptr);
		}
		for (NodeId e = n; e != INVALID_NODE; e = dom.next_in_tree_order(e, n)) {
			if (dom.get(e).type == NODE_ELEMENT) {
				static const StringName tag_input("input"), tag_button("button"), tag_select("select"), tag_textarea("textarea");
				const StringName &t = dom.get(e).tag;
				if (t == tag_input || t == tag_button || t == tag_select || t == tag_textarea) {
					p_view.note_node_changed(e);
				}
			}
		}
	}
}

void ViewBindings::_apply_for(HtmlView &p_view, Binding &p_binding, const Variant &p_source) {
	Dom &dom = p_view.get_dom();
	ForState *fsp = p_binding.for_state;
	if (!fsp) {
		return;
	}
	ForState &fs = *fsp;
	const NodeId tmpl = fs.tmpl;
	const NodeId parent = dom.get(tmpl).parent;
	if (parent == INVALID_NODE) {
		return;
	}
	if (fs.is_virtual && !fs.single) {
		_apply_for_virtual(p_view, p_binding, p_source);
		return;
	}

	// The items.
	LocalVector<Variant> items;
	if (fs.single) {
		if (truthy(p_source)) {
			items.push_back(Variant(true));
		}
	} else if (p_source.get_type() != Variant::NIL) {
		Variant iter;
		bool valid = true;
		if (p_source.iter_init(iter, valid)) {
			// No more rows can be made than the page has room for nodes (a row is at least one), so no more are read: a count
			// of 2000000000 would otherwise be a list of that many Variants before max_dom_nodes was ever asked.
			const int32_t room = dom.get_max_nodes();
			do {
				if ((int32_t)items.size() >= room) {
					{
						int line = 0, column = 0;
						p_view.source_place(p_binding.node, p_binding.attr_name, line, column);
						p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_binding.node, "bind:for", vformat("the source has more than %d items (html_ui/limits/max_dom_nodes), so only that many are read.", room), "Raise the limit, or give bind:for a page of the items rather than all of them.");
					}
					break;
				}
				items.push_back(p_source.iter_get(iter, valid));
			} while (valid && p_source.iter_next(iter, valid));
		}
		if (!valid) {
			_report(p_view, p_binding, vformat("a %s value cannot be iterated; bind:for takes an Array, a Dictionary, a number or another iterable.", Variant::get_type_name(p_source.get_type())));
			return;
		}
	}
	int count = items.size();

	// Keys.
	LocalVector<Variant> keys;
	keys.resize(count);
	bool keyed = fs.has_key && !fs.single;
	if (keyed) {
		for (int i = 0; i < count; i++) {
			fs.proto.item = items[i];
			fs.proto.index = i;
			Variant key;
			String error;
			stats.key_evaluations++;
			const Status st = _run(p_view, fs.key, p_binding.root_node, key, error, false, p_binding.id);
			if (st != ST_OK) {
				if (st == ST_ERROR) {
					_report(p_view, p_binding, vformat("bind:key failed: %s", error));
				}
				keyed = false;
				break;
			}
			keys[i] = key;
		}
		fs.proto.item = Variant();
	}
	const auto row_alive = [&](const Row *p_row) {
		bool alive = !p_row->nodes.is_empty();
		for (uint32_t j = 0; j < p_row->nodes.size() && alive; j++) {
			alive = dom.is_alive(p_row->nodes[j], p_row->generations[j]) && dom.get(_placed(dom, p_row->nodes[j])).parent == parent; // (a root a bind:if hides is out of the tree: its placeholder stands for it there, task 507)
		}
		return alive;
	};
	const auto warn_duplicate = [&](const Variant &p_key) {
		if (!fs.dup_warned) {
			fs.dup_warned = true;
			_report(p_view, p_binding, vformat("two rows have the key %s; keys must be unique, so the repeats are treated as new rows each time.", String(p_key)));
		}
	};
	typedef HashMap<Variant, Row *, HashMapHasherDefault, StringLikeVariantComparator> RowsByKey;
	LocalVector<Row *> old_rows;
	LocalVector<Row *> next_rows;
	fs.pass++;
	if (test_old_lists) {
		// The whole list through two hash maps, whatever changed.
		HashMap<Variant, int, HashMapHasherDefault, StringLikeVariantComparator> seen;
		for (int i = 0; i < count; i++) {
			if (!keyed) {
				keys[i] = Variant(int64_t(i));
				continue;
			}
			_counts().reconcile_hashes += 2; // the lookup and the insert below
			if (seen.has(keys[i])) {
				warn_duplicate(keys[i]);
				Array unique;
				unique.push_back(keys[i]);
				unique.push_back(i);
				keys[i] = unique;
			}
			seen[keys[i]] = i;
		}
		old_rows = fs.rows;
		for (uint32_t i = 0; i < old_rows.size(); i++) {
			old_rows[i]->old_pos = i;
		}
		next_rows.resize(count);
		for (int i = 0; i < count; i++) {
			next_rows[i] = nullptr;
			_counts().reconcile_hashes++;
			RowsByKey::Iterator it = fs.by_key.find(keys[i]);
			if (it && it->value->pass != fs.pass && row_alive(it->value)) {
				it->value->pass = fs.pass;
				next_rows[i] = it->value;
			}
		}
	} else {
		// Which old rows stay. The rows at the front and the back that are where they were are taken without a lookup (a list that did not
		// change, one that grew or lost an entry: nothing is hashed but the entries between), and what is left goes through by_key. A key a row
		// of this list already took, or that no row had and an earlier entry has, is a repeat (the duplicate check, with no map for the common case).
		old_rows = fs.rows;
		for (uint32_t i = 0; i < old_rows.size(); i++) {
			old_rows[i]->old_pos = i;
		}
		next_rows.resize(count);
		for (int i = 0; i < count; i++) {
			next_rows[i] = nullptr;
			if (!keyed) {
				keys[i] = Variant(int64_t(i));
			}
		}
		const int old_count = old_rows.size();
		int front = 0;
		int back_new = count;
		int back_old = old_count;
		while (front < count && front < old_count && StringLikeVariantComparator::compare(old_rows[front]->key, keys[front]) && row_alive(old_rows[front])) {
			old_rows[front]->pass = fs.pass;
			next_rows[front] = old_rows[front];
			front++;
		}
		while (back_new > front && back_old > front && StringLikeVariantComparator::compare(old_rows[back_old - 1]->key, keys[back_new - 1]) && row_alive(old_rows[back_old - 1])) {
			old_rows[back_old - 1]->pass = fs.pass;
			next_rows[back_new - 1] = old_rows[back_old - 1];
			back_new--;
			back_old--;
		}
		HashMap<Variant, int, HashMapHasherDefault, StringLikeVariantComparator> seen; // the keys no old row took
		for (int i = front; i < back_new; i++) {
			_counts().reconcile_hashes++;
			RowsByKey::Iterator it = fs.by_key.find(keys[i]);
			if (keyed) {
				bool repeat = it && it->value->pass == fs.pass;
				if (!repeat && !seen.is_empty()) {
					_counts().reconcile_hashes++;
					repeat = seen.has(keys[i]);
				}
				if (repeat) {
					warn_duplicate(keys[i]);
					Array unique;
					unique.push_back(keys[i]);
					unique.push_back(i);
					keys[i] = unique;
					_counts().reconcile_hashes++;
					it = fs.by_key.find(keys[i]);
				}
			}
			if (it && it->value->pass != fs.pass && row_alive(it->value)) {
				it->value->pass = fs.pass;
				next_rows[i] = it->value;
			} else if (keyed) {
				_counts().reconcile_hashes++;
				seen[keys[i]] = i;
			}
		}
	}

	// Where the rows are now, before anything changes (bind:move), and whether one that goes is seen leaving (bind:leave).
	const bool still = p_view.is_reduced_motion_active();
	if (const String *how = fs.has_key && !still && !old_rows.is_empty() ? dom.get_attribute(tmpl, SNAME("bind:move")) : nullptr) {
		_note_places(p_view, old_rows, *how);
	}
	double leave_time = 0;
	if (const String *how = still ? nullptr : dom.get_attribute(tmpl, SNAME("bind:leave"))) {
		CanvasItemMotion::Easing unused;
		parse_roll(*how, leave_time, unused);
	}
	// Rows whose key is gone.
	LocalVector<Row *> survivors;
	for (Row *r : old_rows) {
		if (r->pass == fs.pass) {
			survivors.push_back(r);
		} else {
			fs.by_key.erase(r->key);
			if (leave_time <= 0 || !_start_leaving(p_view, r, leave_time)) {
				_destroy_row(p_view, r);
			}
		}
	}
	// Where the rows end: the node after the last surviving row (or after the template).
	NodeId end_ref = dom.get(tmpl).next_sibling;
	if (!survivors.is_empty()) {
		Row *last = survivors[0];
		for (Row *r : survivors) {
			if (r->old_pos > last->old_pos) {
				last = r;
			}
		}
		end_ref = dom.get(_placed(dom, last->nodes[last->nodes.size() - 1])).next_sibling;
	}
	// New rows.
	bool structure_changed = !old_rows.is_empty() && survivors.size() != old_rows.size();
	bool capped = false;
	for (int i = 0; i < count; i++) {
		if (!next_rows[i]) {
			if (dom.is_full()) {
				// max_dom_nodes (dom/html_limits.h): no room for another row, so this one and the rest are not made.
				{
					int line = 0, column = 0;
					p_view.source_place(p_binding.node, p_binding.attr_name, line, column);
					p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_binding.node, "bind:for", vformat("the page has reached %d nodes (html_ui/limits/max_dom_nodes), so the list shows only the rows that fit.", dom.get_max_nodes()), "Raise the limit, or show fewer rows at once (a bind:for over a page of items rather than all of them).");
				}
				capped = true;
				continue;
			}
			Row *row = _create_row(p_view, p_binding, items[i], i, keys[i]);
			row->pass = fs.pass;
			row->old_pos = -1;
			next_rows[i] = row;
			fs.by_key[keys[i]] = row;
			structure_changed = true;
		} else if (next_rows[i]->scope) {
			Scope *s = next_rows[i]->scope;
			if (!s->item.identity_compare(items[i])) {
				s->item = items[i];
				for (const uint32_t u : s->item_users) { // (_mark_id only queues)
					_mark_id(u);
				}
			}
			if (s->index != i) {
				s->index = i;
				for (const uint32_t u : s->index_users) {
					_mark_id(u);
				}
			}
		}
	}
	if (capped) {
		LocalVector<Row *> kept;
		for (Row *r : next_rows) {
			if (r && !r->nodes.is_empty()) {
				kept.push_back(r);
			}
		}
		next_rows = kept;
		count = (int)next_rows.size();
	}
	// Placement: rows that keep their relative order stay where they are, the rest are moved or inserted.
	LocalVector<int> positions;
	positions.resize(count);
	for (int i = 0; i < count; i++) {
		positions[i] = next_rows[i]->old_pos;
		// old_pos counted the destroyed rows too; compare ranks among the survivors only, order is all that matters.
	}
	LocalVector<bool> stay;
	longest_increasing(positions, stay);
	NodeId ref = end_ref;
	LocalVector<NodeId> inserted;
	for (int i = count - 1; i >= 0; i--) {
		Row *row = next_rows[i];
		if (!stay[i]) {
			const bool is_new = row->old_pos < 0;
			for (uint32_t j = 0; j < row->nodes.size(); j++) {
				const NodeId n = _placed(dom, row->nodes[j]);
				if (dom.get(n).parent != INVALID_NODE) {
					dom.remove_child(n);
				}
				dom.insert_before(parent, n, ref);
			}
			if (is_new) {
				for (const NodeId n : row->nodes) {
					inserted.push_back(n);
				}
			} else {
				stats.rows_moved++;
				structure_changed = true;
			}
		}
		ref = _placed(dom, row->nodes[0]);
	}
	fs.rows = next_rows;
	// New rows are in the document now: expand components in them, then bind what the expansion created.
	_expand_inserted(p_view, inserted);
	if (structure_changed || !inserted.is_empty()) {
		stats.dom_writes++;
		_refresh_selects(p_view, tmpl);
		p_view.queue_update();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Virtual lists (bind:virtual, task 631)
//
// The list's container (the parent of the template) scrolls; the rows the scrollport shows, and an overscan of rows beyond each edge, are
// the only ones built. They sit between two spacers whose heights stand for the rows before and after them, so the container's scroll size
// is the whole list's. A row that leaves the window is not destroyed: it is rebound to the item that came into the window (its scope's item
// and index change, the bindings that read them are marked) and moved to its new place. Keys decide which rows stay, as in a plain list,
// but only the keys of the window are worked out.

static const int MAX_VIRTUAL_WINDOW = 2000; // rows built at most, whatever the scrollport and the overscan say
static const double MAX_VIRTUAL_HEIGHT = 16000000.0; // a float holds whole pixels exactly up to 16,777,216

ViewBindings::Binding *ViewBindings::_virtual_binding(const HtmlView &p_view, NodeId p_container) const {
	if (!p_view.rare.is_made()) {
		return nullptr;
	}
	HashMap<NodeId, uint32_t>::ConstIterator it = p_view.rare->virtual_lists.find(p_container);
	if (!it || it->value >= slots.size()) {
		return nullptr;
	}
	Binding *b = slots[it->value];
	return b && b->for_state && b->for_state->is_virtual ? b : nullptr;
}

void ViewBindings::_virtual_viewport(HtmlView &p_view, const ForState &p_state, NodeId p_container, float &r_scroll, float &r_height, bool *r_laid_out, float *r_raw_height) const {
	r_scroll = 0;
	if (HashMap<NodeId, Vector2>::Iterator it = p_view.scroll_positions.find(p_container)) {
		r_scroll = MAX(0.0f, it->value.y);
	}
	const float view_height = p_view.get_size().y;
	r_height = view_height;
	bool laid_out = false;
	const LayoutTree &tree = p_view.get_layout_tree();
	NodeBoxMap::ConstIterator box_it = tree.node_to_box.find(p_container);
	if (box_it && box_it->value < tree.boxes.size()) {
		const Box &box = tree.boxes[box_it->value];
		if (box.style && box.style->is_scroll_container()) {
			r_height = box.scrollport_rect().size.y;
			laid_out = true;
		}
	}
	if (r_laid_out) {
		*r_laid_out = laid_out;
	}
	// A container that does not scroll, or whose height follows its rows (a scroll container with height: auto), would ask for every row:
	// no more is built than four views could show.
	if (r_raw_height) {
		*r_raw_height = r_height;
	}
	if (view_height > 0) {
		r_height = MIN(r_height, view_height * (laid_out ? 4.0f : 1.0f));
	}
	r_height = MAX(r_height, p_state.row_height);
}

void ViewBindings::_virtual_window(const ForState &p_state, int p_count, float p_scroll, float p_height, int &r_first, int &r_last) {
	const double h = p_state.row_height;
	const double top = CLAMP((double)p_scroll, 0.0, MAX(0.0, p_count * h));
	// The same number of rows whatever the offset inside a row (a row of the port may be partly in view at each end), so that a scroll of one row
	// takes the row that left at one end to the other and no row is made or destroyed on the way.
	const int64_t base = (int64_t)Math::floor(top / h);
	int64_t first = base - p_state.overscan;
	int64_t last = base + (int64_t)Math::ceil(p_height / h) + 1 + p_state.overscan;
	first = CLAMP(first, (int64_t)0, (int64_t)MAX(p_count - 1, 0));
	last = CLAMP(last, first, (int64_t)p_count);
	if (last - first > MAX_VIRTUAL_WINDOW) {
		last = first + MAX_VIRTUAL_WINDOW;
	}
	r_first = (int)first;
	r_last = (int)last;
}

void ViewBindings::_virtual_set_spacer(HtmlView &p_view, NodeId p_spacer, float &r_last, float p_height) {
	if (r_last == p_height) {
		return;
	}
	r_last = p_height;
	p_view.get_style_engine().set_inline_property(p_view.get_dom(), p_spacer, SNAME("height"), String::num(p_height, 3) + "px");
	p_view.queue_update();
}

void ViewBindings::_apply_for_virtual(HtmlView &p_view, Binding &p_binding, const Variant &p_source) {
	Dom &dom = p_view.get_dom();
	ForState &fs = *p_binding.for_state;
	const NodeId tmpl = fs.tmpl;
	const NodeId parent = dom.get(tmpl).parent;

	// One list to a container: the container's scroll is what the window follows.
	HtmlView::Rare &rare = p_view.rare.make();
	HashMap<NodeId, uint32_t>::Iterator claim = rare.virtual_lists.find(parent);
	if (claim && claim->value != p_binding.id && claim->value < slots.size() && slots[claim->value] && slots[claim->value]->for_state && slots[claim->value]->for_state->is_virtual) {
		_report(p_view, p_binding, "the container already holds another bind:virtual list; each scrolling container holds one.");
		return;
	}
	rare.virtual_lists[parent] = p_binding.id;

	// The items: read by index when the source allows it (an Array or a packed array), so that a list of 100,000 costs nothing beyond its window.
	const Variant::Type type = p_source.get_type();
	const bool indexed = type == Variant::ARRAY || (type >= Variant::PACKED_BYTE_ARRAY && type <= Variant::PACKED_VECTOR4_ARRAY);
	LocalVector<Variant> all;
	bool use_all = false;
	int count = 0;
	if (indexed) {
		Variant sized = p_source; // (a packed array shares its data)
		count = (int)CLAMP((int64_t)(type == Variant::ARRAY ? Variant(int64_t(Array(sized).size())) : sized.call(SNAME("size"))), (int64_t)0, (int64_t)INT32_MAX);
	} else if (type == Variant::INT) {
		count = (int)CLAMP((int64_t)p_source, (int64_t)0, (int64_t)INT32_MAX);
	} else if (type != Variant::NIL) {
		// A Dictionary or another iterable is read through whole (no DOM is made for it, but the cost grows with the list).
		use_all = true;
		Variant iter;
		bool valid = true;
		if (p_source.iter_init(iter, valid)) {
			do {
				all.push_back(p_source.iter_get(iter, valid));
			} while (valid && p_source.iter_next(iter, valid));
		}
		if (!valid) {
			_report(p_view, p_binding, vformat("a %s value cannot be iterated; bind:for takes an Array, a Dictionary, a number or another iterable.", Variant::get_type_name(type)));
			return;
		}
		count = (int)all.size();
	}
	const auto item_at = [&](int p_i) -> Variant {
		if (use_all) {
			return all[p_i];
		}
		if (indexed) {
			bool valid = false, oob = false;
			return p_source.get_indexed(p_i, valid, oob);
		}
		return Variant(int64_t(p_i));
	};
	if (count * (double)fs.row_height > MAX_VIRTUAL_HEIGHT && !fs.warned_height) {
		fs.warned_height = true;
		_report(p_view, p_binding, vformat("%d rows of %s px are %s px high: past 16,000,000 px a float no longer holds whole pixels, so the rows far down are drawn slightly off. Page the list or make the rows shorter.", count, String::num(fs.row_height), String::num(count * (double)fs.row_height, 0)));
	}

	// The window.
	float scroll = 0, height = 0;
	_virtual_viewport(p_view, fs, parent, scroll, height);
	int first = 0, last = 0;
	_virtual_window(fs, count, scroll, height, first, last);
	fs.last_scroll = scroll;
	fs.req_first = first;
	fs.req_last = last;
	if (last - first >= MAX_VIRTUAL_WINDOW && !fs.warned_window) {
		fs.warned_window = true;
		_report(p_view, p_binding, vformat("the list's scrollport asks for %d rows or more at once; only %d are built. Give the container a height (overflow: auto) so that it scrolls.", MAX_VIRTUAL_WINDOW, MAX_VIRTUAL_WINDOW));
	}
	int n = last - first;

	// Items and keys of the window.
	LocalVector<Variant> items;
	LocalVector<Variant> keys;
	items.resize(n);
	keys.resize(n);
	for (int k = 0; k < n; k++) {
		items[k] = item_at(first + k);
	}
	bool keyed = fs.has_key;
	if (keyed) {
		for (int k = 0; k < n; k++) {
			fs.proto.item = items[k];
			fs.proto.index = first + k;
			Variant key;
			String error;
			stats.key_evaluations++;
			const Status st = _run(p_view, fs.key, p_binding.root_node, key, error, false, p_binding.id);
			if (st != ST_OK) {
				if (st == ST_ERROR) {
					_report(p_view, p_binding, vformat("bind:key failed: %s", error));
				}
				keyed = false;
				break;
			}
			keys[k] = key;
		}
		fs.proto.item = Variant();
	}
	if (!keyed) {
		for (int k = 0; k < n; k++) {
			keys[k] = Variant(int64_t(first + k));
		}
	}

	// Which rows stay: the ones whose key is still in the window.
	typedef HashMap<Variant, Row *, HashMapHasherDefault, StringLikeVariantComparator> RowsByKey;
	const auto row_alive = [&](const Row *p_row) {
		bool alive = !p_row->nodes.is_empty();
		for (uint32_t j = 0; j < p_row->nodes.size() && alive; j++) {
			alive = dom.is_alive(p_row->nodes[j], p_row->generations[j]) && dom.get(_placed(dom, p_row->nodes[j])).parent == parent;
		}
		return alive;
	};
	LocalVector<Row *> old_rows;
	old_rows = fs.rows;
	for (uint32_t i = 0; i < old_rows.size(); i++) {
		old_rows[i]->old_pos = i;
	}
	fs.pass++;
	LocalVector<Row *> next_rows;
	next_rows.resize(n);
	HashMap<Variant, int, HashMapHasherDefault, StringLikeVariantComparator> seen;
	for (int k = 0; k < n; k++) {
		next_rows[k] = nullptr;
		_counts().reconcile_hashes++;
		RowsByKey::Iterator it = fs.by_key.find(keys[k]);
		if (keyed) {
			bool repeat = it && it->value->pass == fs.pass;
			if (!repeat && !seen.is_empty()) {
				_counts().reconcile_hashes++;
				repeat = seen.has(keys[k]);
			}
			if (repeat) {
				if (!fs.dup_warned) {
					fs.dup_warned = true;
					_report(p_view, p_binding, vformat("two rows have the key %s; keys must be unique, so the repeats are treated as new rows each time.", String(keys[k])));
				}
				Array unique;
				unique.push_back(keys[k]);
				unique.push_back(first + k);
				keys[k] = unique;
				_counts().reconcile_hashes++;
				it = fs.by_key.find(keys[k]);
			}
		}
		if (it && it->value->pass != fs.pass && row_alive(it->value)) {
			it->value->pass = fs.pass;
			next_rows[k] = it->value;
		} else if (keyed) {
			_counts().reconcile_hashes++;
			seen[keys[k]] = k;
		}
	}

	// Rows with no item now: kept to be rebound, except one that holds the focus (it would show another item under the focus ring) or is gone.
	const NodeId focus = p_view.get_focused_node();
	LocalVector<Row *> spare;
	LocalVector<Row *> doomed;
	for (Row *r : old_rows) {
		if (r->pass == fs.pass) {
			continue;
		}
		bool holds_focus = false;
		for (NodeId a = focus; a != INVALID_NODE && !holds_focus; a = dom.get(a).parent) {
			for (const NodeId rn : r->nodes) {
				holds_focus = holds_focus || rn == a;
			}
		}
		if (holds_focus || !row_alive(r)) {
			doomed.push_back(r);
		} else {
			spare.push_back(r);
		}
	}

	// Rows for the items that have none: a spare one, rebound, or a new one.
	LocalVector<NodeId> inserted;
	bool capped = false;
	for (int k = 0; k < n; k++) {
		Row *row = next_rows[k];
		if (!row) {
			if (!spare.is_empty()) {
				row = spare[spare.size() - 1];
				spare.resize(spare.size() - 1);
				RowsByKey::Iterator held = fs.by_key.find(row->key);
				if (held && held->value == row) {
					fs.by_key.remove(held);
				}
				row->key = keys[k];
				row->pass = fs.pass;
				row->old_pos = -1; // it moves to its new place
				fs.by_key[keys[k]] = row;
				stats.rows_recycled++;
			} else {
				if (dom.is_full()) {
					int line = 0, column = 0;
					p_view.source_place(p_binding.node, p_binding.attr_name, line, column);
					p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_binding.node, "bind:for", vformat("the page has reached %d nodes (html_ui/limits/max_dom_nodes), so the list shows only the rows that fit.", dom.get_max_nodes()), "Raise the limit, or show fewer rows at once.");
					capped = true;
					break;
				}
				row = _create_row(p_view, p_binding, items[k], first + k, keys[k]);
				row->pass = fs.pass;
				row->old_pos = -1;
				fs.by_key[keys[k]] = row;
				for (const NodeId node : row->nodes) {
					inserted.push_back(node);
				}
				next_rows[k] = row;
				continue; // (made from this item and index)
			}
			next_rows[k] = row;
		}
		if (row->scope) {
			Scope *s = row->scope;
			if (!s->item.identity_compare(items[k])) {
				s->item = items[k];
				for (const uint32_t u : s->item_users) {
					_mark_id(u);
				}
			}
			if (s->index != first + k) {
				s->index = first + k;
				for (const uint32_t u : s->index_users) {
					_mark_id(u);
				}
			}
		}
	}
	if (capped) {
		// Rows past the one that could not be made are not placed: the ones that matched go with the rest.
		int built = 0;
		while (built < n && next_rows[built]) {
			built++;
		}
		for (int k = built; k < n; k++) {
			if (next_rows[k]) {
				next_rows[k]->pass = 0;
				doomed.push_back(next_rows[k]);
			}
		}
		next_rows.resize(built);
		n = built;
		last = first + n;
	}
	for (Row *r : spare) {
		doomed.push_back(r); // the window got smaller
	}

	// The spacers (made with the first rows), then the places.
	const auto make_spacer = [&](NodeId &r_node, uint32_t &r_generation, NodeId p_before) {
		if (dom.is_alive(r_node, r_generation) && dom.get(r_node).parent == parent) {
			return;
		}
		if (dom.is_alive(r_node, r_generation)) {
			dom.destroy_subtree(r_node);
		}
		r_node = dom.create_element(SNAME("div"));
		r_generation = dom.get(r_node).generation;
		dom.set_attribute(r_node, SNAME("style"), "display:block;flex:none;box-sizing:border-box;width:100%;height:0px;margin:0;padding:0;border:0;visibility:hidden;pointer-events:none");
		dom.set_attribute(r_node, SNAME("aria-hidden"), "true");
		dom.set_attribute(r_node, SNAME("data-virtual-spacer"), "");
		dom.insert_before(parent, r_node, p_before);
	};
	if (!(dom.is_alive(fs.top, fs.top_generation) && dom.get(fs.top).parent == parent)) {
		fs.last_top = -1;
	}
	if (!(dom.is_alive(fs.bottom, fs.bottom_generation) && dom.get(fs.bottom).parent == parent)) {
		fs.last_bottom = -1;
	}
	make_spacer(fs.top, fs.top_generation, dom.get(tmpl).next_sibling);
	make_spacer(fs.bottom, fs.bottom_generation, dom.get(fs.top).next_sibling);
	LocalVector<int> positions;
	positions.resize(n);
	for (int k = 0; k < n; k++) {
		positions[k] = next_rows[k]->old_pos;
	}
	LocalVector<bool> stay;
	longest_increasing(positions, stay);
	NodeId ref = fs.bottom;
	bool structure_changed = !doomed.is_empty();
	for (int k = n - 1; k >= 0; k--) {
		Row *row = next_rows[k];
		if (!stay[k]) {
			for (uint32_t j = 0; j < row->nodes.size(); j++) {
				const NodeId node = _placed(dom, row->nodes[j]);
				if (dom.get(node).parent != INVALID_NODE) {
					dom.remove_child(node);
				}
				dom.insert_before(parent, node, ref);
			}
			structure_changed = true;
		}
		ref = _placed(dom, row->nodes[0]);
	}
	for (Row *r : doomed) {
		RowsByKey::Iterator held = fs.by_key.find(r->key);
		if (held && held->value == r) {
			fs.by_key.remove(held);
		}
		_destroy_row(p_view, r);
	}
	fs.rows = next_rows;
	fs.first = first;
	fs.count = count;
	_virtual_set_spacer(p_view, fs.top, fs.last_top, (float)(first * (double)fs.row_height));
	_virtual_set_spacer(p_view, fs.bottom, fs.last_bottom, (float)((count - last) * (double)fs.row_height));
	_expand_inserted(p_view, inserted);
	if (structure_changed || !inserted.is_empty()) {
		stats.dom_writes++;
		_refresh_selects(p_view, tmpl);
		p_view.a11y_mark_dirty(); // the positions the rows report moved
		p_view.queue_update();
	}
}

// A scroll container's offset changed: its list builds the rows the new offset shows (when the window moved at all).
void ViewBindings::virtual_scrolled(HtmlView &p_view, NodeId p_container) {
	if (p_container == INVALID_NODE) {
		return;
	}
	Binding *b = _virtual_binding(p_view, p_container);
	if (!b || b->dirty || b->suspend > 0) {
		return;
	}
	const ForState &fs = *b->for_state;
	float scroll = 0, height = 0;
	_virtual_viewport(p_view, fs, p_container, scroll, height);
	int first = 0, last = 0;
	_virtual_window(fs, fs.count, scroll, height, first, last);
	if (first != fs.req_first || last != fs.req_last) {
		_mark(*b);
		p_view.queue_update();
	}
}

// After a layout: the scrollport may not be the size the window was made for (the first build, a resize, a scroll position the layout kept in range).
bool ViewBindings::_virtual_after_layout(HtmlView &p_view) {
	bool changed = false;
	for (const KeyValue<NodeId, uint32_t> &kv : p_view.rare->virtual_lists) {
		Binding *b = kv.value < slots.size() ? slots[kv.value] : nullptr;
		if (!b || !b->for_state || !b->for_state->is_virtual || b->dirty || b->suspend > 0) {
			continue;
		}
		ForState &fs = *b->for_state;
		float scroll = 0, height = 0;
		bool laid_out = false;
		float raw_height = 0;
		_virtual_viewport(p_view, fs, kv.key, scroll, height, &laid_out, &raw_height);
		if (!fs.warned_container && p_view.get_layout_tree().node_to_box.find(kv.key)) {
			if (!laid_out) {
				fs.warned_container = true;
				_report(p_view, *b, "the container of a bind:virtual list must scroll (overflow: auto or scroll, and a height); this one does not, so the list builds only what the view can show.");
			} else if (p_view.get_size().y > 0 && raw_height > p_view.get_size().y * 4.0f) {
				fs.warned_container = true;
				_report(p_view, *b, vformat("the container of a bind:virtual list is %s px high, over four times the view: give it a height of its own (a height: auto container grows with the list), or the list builds only what four views show.", String::num(raw_height, 0)));
			}
		}
		int first = 0, last = 0;
		_virtual_window(fs, fs.count, scroll, height, first, last);
		if (first != fs.req_first || last != fs.req_last) {
			_mark(*b);
			changed = true;
		}
	}
	if (changed) {
		p_view.queue_update();
	}
	return changed;
}

bool ViewBindings::get_virtual_position(NodeId p_row_node, int &r_position, int &r_count) const {
	HashMap<NodeId, Scope *>::ConstIterator it = row_scopes.find(p_row_node);
	if (!it || it->value->for_id >= slots.size()) {
		return false;
	}
	const Binding *b = slots[it->value->for_id];
	if (!b || b->serial != it->value->for_serial || !b->for_state || !b->for_state->is_virtual) {
		return false;
	}
	r_position = (int)it->value->index + 1;
	r_count = b->for_state->count;
	return true;
}

bool ViewBindings::get_virtual_count(const HtmlView &p_view, NodeId p_container, int &r_count) const {
	const Binding *b = _virtual_binding(p_view, p_container);
	if (!b) {
		return false;
	}
	r_count = b->for_state->count;
	return true;
}

bool ViewBindings::get_virtual_range(const HtmlView &p_view, NodeId p_container, int &r_first, int &r_last) const {
	const Binding *b = _virtual_binding(p_view, p_container);
	if (!b) {
		return false;
	}
	r_first = b->for_state->first;
	r_last = b->for_state->first + (int)b->for_state->rows.size();
	return true;
}

NodeId ViewBindings::get_virtual_row(const HtmlView &p_view, NodeId p_container, int p_index) const {
	const Binding *b = _virtual_binding(p_view, p_container);
	if (!b) {
		return INVALID_NODE;
	}
	const ForState &fs = *b->for_state;
	const int pos = p_index - fs.first;
	if (pos < 0 || pos >= (int)fs.rows.size() || fs.rows[pos]->nodes.is_empty()) {
		return INVALID_NODE;
	}
	return fs.rows[pos]->nodes[0];
}

bool ViewBindings::virtual_scroll_to(HtmlView &p_view, NodeId p_container, int p_index, const String &p_align) {
	p_view.update_now(); // the list is built and the spacers carry the whole of it
	Binding *b = _virtual_binding(p_view, p_container);
	if (!b || p_index < 0 || p_index >= b->for_state->count) {
		return false;
	}
	const ForState &fs = *b->for_state;
	float scroll = 0, height = 0;
	_virtual_viewport(p_view, fs, p_container, scroll, height);
	const double top = p_index * (double)fs.row_height;
	const double bottom = top + fs.row_height;
	double target = top;
	if (p_align == "center") {
		target = top - (height - fs.row_height) / 2;
	} else if (p_align == "end") {
		target = bottom - height;
	} else if (p_align == "nearest") {
		if (top >= scroll && bottom <= scroll + height) {
			target = scroll;
		} else if (top < scroll) {
			target = top;
		} else {
			target = bottom - height;
		}
	}
	const Vector2 current = p_view.get_node_scroll(p_container);
	p_view.scroll_node_to(p_container, Vector2(current.x, (float)MAX(0.0, target)), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	p_view.update_now(); // the window follows
	return true;
}

void ViewBindings::_suspend_subtree(HtmlView &p_view, NodeId p_root, int p_delta, uint32_t p_except) {
	Dom &dom = p_view.get_dom();
	for (NodeId n = p_root; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_root)) {
		if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(n)) {
			for (const uint32_t id : it->value) {
				Binding *b = slots[id];
				if (!b || id == p_except) {
					continue;
				}
				b->suspend += p_delta;
				if (b->suspend <= 0) {
					b->suspend = 0;
					if (b->pending) {
						b->pending = false;
						_mark(*b);
					}
				}
			}
		}
	}
}

void ViewBindings::_apply_if(HtmlView &p_view, Binding &p_binding, bool p_on) {
	Dom &dom = p_view.get_dom();
	if (p_binding.for_state) {
		_apply_for(p_view, p_binding, Variant(p_on));
		return;
	}
	IfState *st = p_binding.if_state;
	if (!st || st->present == p_on) {
		return;
	}
	const NodeId node = p_binding.node;
	stats.dom_writes++;
	if (!p_on) {
		const NodeId parent = dom.get(node).parent;
		if (parent == INVALID_NODE) {
			return;
		}
		const NodeId anchor = dom.create_comment(String());
		dom.insert_before(parent, anchor, node);
		p_view.drop_interaction(node);
		dom.remove_child(node);
		st->anchor = anchor;
		st->anchor_generation = dom.get(anchor).generation;
		st->present = false;
		anchors[anchor] = p_binding.id;
		_suspend_subtree(p_view, node, 1, p_binding.id);
	} else {
		if (!dom.is_alive(st->anchor, st->anchor_generation) || dom.get(st->anchor).parent == INVALID_NODE) {
			return;
		}
		const NodeId anchor = st->anchor;
		dom.insert_before(dom.get(anchor).parent, node, anchor);
		anchors.erase(anchor);
		dom.destroy_subtree(anchor);
		st->anchor = INVALID_NODE;
		st->present = true;
		_suspend_subtree(p_view, node, -1, p_binding.id);
		_refresh_selects(p_view, node);
	}
	p_view.queue_update();
}

// ---------------------------------------------------------------------------------------------------------------------
// Removal

void ViewBindings::_free_binding(HtmlView &p_view, Binding *p_binding, bool p_destroy_rows) {
	Binding &b = *p_binding;
	const uint32_t id = b.id;
	if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(b.node)) {
		const int idx = it->value.find(id);
		if (idx >= 0) {
			it->value.remove_at_unordered(idx);
		}
		if (it->value.is_empty()) {
			by_node.remove(it);
		}
	}
	for (const StringName &k : b.root_keys) {
		if (HashMap<StringName, HashSet<uint32_t>>::Iterator it = by_root.find(k)) {
			it->value.erase(id);
			if (it->value.is_empty()) {
				by_root.remove(it);
			}
		}
	}
	wide_bindings.erase(id);
	if (b.row_indexed && b.scope) {
		const int at = b.scope->row_bindings.find(id);
		if (at >= 0) {
			b.scope->row_bindings.remove_at_unordered(at);
		}
	}
	if (b.list_root != StringName() && list_tables.is_made()) {
		if (HashMap<StringName, LocalVector<uint32_t>>::Iterator it = list_tables->lists_by_root.find(b.list_root)) {
			const int at = it->value.find(id);
			if (at >= 0) {
				it->value.remove_at_unordered(at);
			}
			if (it->value.is_empty()) {
				list_tables->lists_by_root.remove(it);
			}
		}
	}
	_unobserve_all(p_view, b);
	for (Scope *s : b.item_scopes) {
		s->item_users.erase(id);
	}
	for (Scope *s : b.index_scopes) {
		s->index_users.erase(id);
	}
	// Take the slot out first: tearing down rows can free other bindings and look this one up.
	slots[id] = nullptr;
	free_slots.push_back(id);
	live_count--;
	b.serial = 0;
	if (b.for_state) {
		ForState *fs = b.for_state;
		b.for_state = nullptr;
		for (Row *r : fs->rows) {
			if (p_destroy_rows) {
				_destroy_row(p_view, r);
			} else {
				if (r->scope) {
					_drop_handler_programs();
					memdelete(r->scope);
				}
				memdelete(r);
			}
		}
		if (p_destroy_rows) {
			Dom &dom = p_view.get_dom();
			for (uint32_t i = 0; i < fs->content.size(); i++) {
				if (dom.is_alive(fs->content[i], fs->content_generations[i])) {
					p_view.notify_subtree_removed(fs->content[i]);
					dom.destroy_subtree(fs->content[i]);
				}
			}
		}
		if (fs->is_virtual) {
			if (p_view.rare.is_made()) {
				for (HashMap<NodeId, uint32_t>::Iterator it = p_view.rare->virtual_lists.begin(); it != p_view.rare->virtual_lists.end(); ++it) {
					if (it->value == id) {
						p_view.rare->virtual_lists.remove(it);
						break;
					}
				}
			}
			if (p_destroy_rows) {
				Dom &dom = p_view.get_dom();
				if (fs->top != INVALID_NODE && dom.is_alive(fs->top, fs->top_generation)) {
					dom.destroy_subtree(fs->top);
				}
				if (fs->bottom != INVALID_NODE && dom.is_alive(fs->bottom, fs->bottom_generation)) {
					dom.destroy_subtree(fs->bottom);
				}
			}
		}
		memdelete(fs);
	}
	if (b.if_state) {
		IfState *st = b.if_state;
		b.if_state = nullptr;
		if (!st->present) {
			Dom &dom = p_view.get_dom();
			if (st->anchor != INVALID_NODE) {
				anchors.erase(st->anchor);
				if (dom.is_alive(st->anchor, st->anchor_generation)) {
					dom.destroy_subtree(st->anchor);
				}
			}
		}
		memdelete(st);
	}
	if (b.interp) {
		memdelete(b.interp);
		b.interp = nullptr;
	}
	memdelete(p_binding);
}

void ViewBindings::subtree_removed(HtmlView &p_view, NodeId p_root) {
	if (live_count == 0 && node_models.is_empty()) {
		return;
	}
	Dom &dom = p_view.get_dom();
	if (!dom.is_alive(p_root)) {
		return;
	}
	LocalVector<NodeId> nodes;
	for (NodeId n = p_root; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_root)) {
		nodes.push_back(n);
	}
	LocalVector<uint32_t> generations;
	for (const NodeId n : nodes) {
		generations.push_back(dom.get(n).generation);
	}
	for (uint32_t i = 0; i < nodes.size(); i++) {
		const NodeId n = nodes[i];
		if (!dom.is_alive(n, generations[i])) {
			continue; // A row of a list in this subtree, destroyed while tearing the list down.
		}
		node_models.erase(n);
		if (HashMap<NodeId, uint32_t>::Iterator an = anchors.find(n)) {
			// The placeholder of a hidden bind:if element goes: so does the element.
			Binding *b = slots[an->value];
			anchors.remove(an);
			if (b) {
				const NodeId hidden = b->node;
				const uint32_t hidden_generation = b->node_generation;
				_free_binding(p_view, b, true);
				if (dom.is_alive(hidden, hidden_generation) && dom.get(hidden).parent == INVALID_NODE) {
					p_view.notify_subtree_removed(hidden);
					dom.destroy_subtree(hidden);
				}
			}
		}
		if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(n)) {
			const LocalVector<uint32_t> ids(it->value);
			for (const uint32_t id : ids) {
				Binding *b = id < slots.size() ? slots[id] : nullptr;
				if (b && b->node == n) {
					_free_binding(p_view, b, true);
				}
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Models and change propagation

void ViewBindings::set_model(HtmlView &p_view, const Variant &p_model) {
	// Observed objects belonged to the old model: forget them, they are observed again as bindings re-evaluate.
	for (uint32_t i = 0; i < slots.size(); i++) {
		if (slots[i]) {
			_unobserve_all(p_view, *slots[i]);
		}
	}
	model = p_model;
	p_view.schedule_handler_check(); // a receiver for on:* handlers (task 637)
	if (live_count > 0) {
		for (uint32_t i = 0; i < slots.size(); i++) {
			if (slots[i] && slots[i]->root_node == INVALID_NODE) {
				_mark(*slots[i]);
			}
		}
		p_view.queue_update();
	}
}

void ViewBindings::set_preview(HtmlView &p_view, bool p_preview) {
	if (preview == p_preview) {
		return;
	}
	preview = p_preview;
	sample_loaded = false;
	sample_model = Variant();
	if (live_count > 0) {
		_mark_all(false);
		p_view.queue_update();
	}
}

void ViewBindings::set_node_model(HtmlView &p_view, NodeId p_node, const Variant &p_model) {
	Dom &dom = p_view.get_dom();
	ERR_FAIL_COND(!dom.is_alive(p_node));
	if (p_model.get_type() == Variant::NIL) {
		node_models.erase(p_node);
	} else {
		node_models[p_node] = p_model;
	}
	p_view.schedule_handler_check(); // a receiver for on:* handlers (task 637)
	// Everything below it now has this root.
	for (NodeId n = dom.next_in_tree_order(p_node, p_node); n != INVALID_NODE; n = dom.next_in_tree_order(n, p_node)) {
		if (HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(n)) {
			for (const uint32_t id : it->value) {
				Binding *b = slots[id];
				if (b) {
					b->root_node = _resolve_root(p_view, n);
					b->has_last = false;
					_unobserve_all(p_view, *b);
					_mark(*b);
				}
			}
		}
	}
	p_view.queue_update();
}

Variant ViewBindings::get_node_model(NodeId p_node) const {
	HashMap<NodeId, Variant>::ConstIterator it = node_models.find(p_node);
	return it ? it->value : Variant();
}

void ViewBindings::notify_changed(HtmlView &p_view, const String &p_path, NodeId p_root, bool p_any_root) {
	if (history && history->is_enabled()) {
		history->begin(get_model(), "notify_changed", p_path);
	}
	_mark_path(parse_path_text(p_path), p_root, p_any_root, UINT32_MAX);
	p_view.queue_update();
}

void ViewBindings::notify_list_changed(HtmlView &p_view, const String &p_path, NodeId p_root) {
	if (history && history->is_enabled()) {
		history->begin(get_model(), "notify_list_changed", p_path);
	}
	const Vector<StringName> path = parse_path_text(p_path);
	_mark_path(path, p_root, path.is_empty() && p_root == INVALID_NODE, UINT32_MAX, !test_old_lists);
	p_view.queue_update();
}

void ViewBindings::notify_bound_changed(HtmlView &p_view, NodeId p_node, const String &p_attribute) {
	HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(p_node);
	if (!it) {
		return;
	}
	const StringName target = p_attribute.strip_edges().is_empty() ? StringName() : StringName(p_attribute.strip_edges());
	// _mark and _mark_path only queue, so the node's list is read in place.
	for (const uint32_t id : it->value) {
		Binding *b = id < slots.size() ? slots[id] : nullptr;
		if (!b || (b->kind != K_ATTR && b->kind != K_INTERP_ATTR) || (target != StringName() && b->target != target)) {
			continue;
		}
		_mark(*b); // it reads the value again, so the debug build's check compares with what is there now
		bool any_path = false;
		for (const BindDep &d : b->deps) {
			if (d.path.is_empty()) {
				continue;
			}
			any_path = true;
			Vector<StringName> path = d.path;
			int wild_at = 0;
			for (int i = 0; i < path.size(); i++) {
				if (path[i] == wildcard()) {
					const int64_t *index = wild_at < d.wild.size() ? d.wild[wild_at] : nullptr;
					wild_at++;
					if (index) {
						path.write[i] = StringName(itos(*index));
					}
				}
			}
			_mark_path(path, b->root_node, false, UINT32_MAX);
		}
		if (!any_path) {
			_mark_path(Vector<StringName>(), b->root_node, false, UINT32_MAX); // it reads the model as a whole (a call, `self`)
		}
	}
	p_view.queue_update();
}

void ViewBindings::tick(HtmlView &p_view) {
	if (poll && live_count > 0) {
		_mark_all(true);
	}
#ifdef DEBUG_ENABLED
	if (live_count > 0) {
		const ProjectSettings *settings = ProjectSettings::get_singleton();
		unnotified_check_on = settings && settings->has_setting("html_ui/debug/warn_unnotified_changes") ? bool(settings->get_setting("html_ui/debug/warn_unnotified_changes")) : true;
		_sample_unnotified(p_view);
	}
#endif
}

void ViewBindings::flush(HtmlView &p_view) {
	if (flushing) {
		return;
	}
	if (!has_pending()) {
		if (history) {
			history->flush_done();
		}
		return;
	}
	flushing = true;
	stats.flushes++;
	// A cycle is a binding (or a method it calls) that marks what it reads dirty again, round after round or pass after pass.
	// Both counts are capped; at the cap the rest is dropped and the first binding left over is named, once per view.
	int rounds = 0;
	bool unsettled = false;
	while (has_pending() && !unsettled) {
		if (++rounds > MAX_FLUSH_ROUNDS) {
			unsettled = true;
			break;
		}
		for (int phase = 0; phase < 3 && !unsettled; phase++) {
			int passes = 0;
			while (!queues[phase].is_empty()) {
				if (++passes > MAX_FLUSH_PASSES) {
					unsettled = true;
					break;
				}
				LocalVector<QueueEntry> work;
				work = queues[phase];
				queues[phase].clear();
				for (const QueueEntry &e : work) {
					Binding *b = _get(e.id, e.serial);
					if (b && b->dirty) {
						_process(p_view, *b);
					}
				}
				if (phase != 0) {
					break;
				}
			}
		}
	}
	if (unsettled) {
		Binding *culprit = nullptr;
		for (int phase = 0; phase < 3 && !culprit; phase++) {
			for (const QueueEntry &e : queues[phase]) {
				if (Binding *b = _get(e.id, e.serial)) {
					culprit = b;
					break;
				}
			}
		}
		if (!settled_warned) {
			settled_warned = true;
			const String message = "the data bindings did not settle: this binding, or a method it calls, keeps changing what it reads (a notify_changed() inside something a binding reads?), so the rest of the update was dropped";
			if (culprit) {
				_report(p_view, *culprit, message, true);
			} else {
				WARN_PRINT("HtmlView: " + message);
			}
		}
		for (int phase = 0; phase < 3; phase++) {
			for (const QueueEntry &e : queues[phase]) {
				if (Binding *b = _get(e.id, e.serial)) {
					b->dirty = false;
				}
			}
			queues[phase].clear();
		}
	}
	flushing = false;
	if (history) {
		history->flush_done();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Form controls: DOM to model

// The model's current value decides the type written back: an int stays an int, a float a float, a bool a bool, a string a
// string. With nothing to go by (null, or a type that is none of these) a number or range input writes an int when the text is
// a whole number and a float otherwise, a checkbox a bool, everything else a String.
static bool convert_for_model(const Variant &p_current, const String &p_text, const String &p_input_type, Variant &r_out) {
	const String text = p_text.strip_edges();
	switch (p_current.get_type()) {
		case Variant::BOOL: {
			const String l = text.to_lower();
			r_out = l == "true" || l == "1" || l == "on" || l == "yes";
			return true;
		}
		case Variant::INT: {
			if (text.is_valid_int()) {
				r_out = text.to_int();
				return true;
			}
			if (text.is_valid_float()) {
				r_out = int64_t(text.to_float());
				return true;
			}
			return false;
		}
		case Variant::FLOAT: {
			if (text.is_valid_float()) {
				r_out = text.to_float();
				return true;
			}
			return false;
		}
		case Variant::STRING_NAME: {
			r_out = StringName(p_text);
			return true;
		}
		case Variant::STRING: {
			r_out = p_text;
			return true;
		}
		default:
			break;
	}
	if (p_input_type == "number" || p_input_type == "range") {
		if (text.is_valid_int()) {
			r_out = text.to_int();
			return true;
		}
		if (text.is_valid_float()) {
			r_out = text.to_float();
			return true;
		}
		return false;
	}
	r_out = p_text;
	return true;
}

// Writes p_value to the place a chain names. A bare row variable is written into the list the row came from.
bool ViewBindings::_assign_chain(HtmlView &p_view, const Chain &p_chain, NodeId p_root, uint32_t p_binding_id, const Variant &p_value, String &r_error) {
	if (p_chain.scope && p_chain.segs.is_empty()) {
		if (p_chain.is_index) {
			r_error = "a row's index cannot be written.";
			return false;
		}
		return _assign_row_variable(p_view, p_chain.scope, p_value, r_error);
	}
	if (p_chain.segs.is_empty()) {
		const Variant m = _get_model(p_view, p_root);
		if (Object *o = m.get_validated_object()) {
			bool valid = false;
			o->set(p_chain.root, p_value, &valid);
			if (valid) {
				return true;
			}
		} else if (m.get_type() == Variant::DICTIONARY) {
			Dictionary d = m;
			d[p_chain.root] = p_value;
			return true;
		}
		r_error = "the model does not accept the value (read-only or missing property).";
		return false;
	}
	Variant parent;
	BindSeg last;
	if (_resolve_chain(p_view, p_chain, p_root, parent, r_error, false, p_binding_id, true, &last) != ST_OK) {
		if (r_error.is_empty()) {
			r_error = "the model is not available.";
		}
		return false;
	}
	bool valid = false;
	if (last.is_index) {
		parent.set(Variant(last.index), p_value, &valid);
	} else {
		parent.set_named(last.name, p_value, valid);
	}
	if (!valid) {
		r_error = "the model does not accept the value (read-only or missing property).";
	}
	return valid;
}

// `<input bind:value="name">` inside `name in names`: the value goes to names[index]. The list has to be a plain path (so it
// can be found again) holding an Array or a Packed array; a packed one is a value, so the changed copy is written back to
// its own place.
bool ViewBindings::_assign_row_variable(HtmlView &p_view, Scope *p_scope, const Variant &p_value, String &r_error) {
	Binding *fb = _get(p_scope->for_id, p_scope->for_serial);
	if (!fb || !fb->for_state || !fb->prog.ok || !fb->prog.whole) {
		r_error = "a row variable can be written only when the list is a plain path (`bind:for=\"name in names\"`); bind to a member of it, or to the list by its path.";
		return false;
	}
	const Chain &source_chain = fb->prog.chains[0];
	Variant source;
	const Status st = _resolve_chain(p_view, source_chain, fb->root_node, source, r_error, false, fb->id);
	if (st != ST_OK) {
		if (r_error.is_empty()) {
			r_error = "the list is not available.";
		}
		return false;
	}
	const int64_t index = p_scope->index;
	if (source.get_type() == Variant::ARRAY) {
		Array a = source;
		if (index < 0 || index >= a.size() || a.is_read_only()) {
			r_error = a.is_read_only() ? String("the list is read-only.") : vformat("the row's position %d is outside the list.", index);
			return false;
		}
		a[index] = p_value;
	} else if (source.get_type() >= Variant::PACKED_BYTE_ARRAY && source.get_type() <= Variant::PACKED_VECTOR4_ARRAY) {
		bool valid = false;
		source.set(Variant(index), p_value, &valid);
		if (!valid) {
			r_error = vformat("the %s does not accept the value.", Variant::get_type_name(source.get_type()));
			return false;
		}
		if (!_assign_chain(p_view, source_chain, fb->root_node, fb->id, source, r_error)) {
			return false;
		}
	} else {
		r_error = vformat("a row of a %s cannot be written; bind:for takes an Array or a Packed array for this.", Variant::get_type_name(source.get_type()));
		return false;
	}
	p_scope->item = p_value;
	for (const uint32_t u : p_scope->item_users) {
		_mark_id(u);
	}
	return true;
}

bool ViewBindings::_write_back(HtmlView &p_view, Binding &p_binding) {
	if (!p_binding.prog.ok || !p_binding.prog.whole) {
		return false;
	}
	const Chain &chain = p_binding.prog.chains[0];
	Dom &dom = p_view.get_dom();
	const NodeId node = p_binding.node;
	static const StringName input_tag("input");
	const bool is_input = dom.get(node).tag == input_tag;
	String type;
	if (is_input) {
		const String *t = dom.get_attribute(node, SNAME("type"));
		type = t ? t->strip_edges().to_lower() : String("text");
	}
	const bool is_radio = is_input && type == "radio";
	const bool is_check = is_input && type == "checkbox";

	Variant current;
	String error;
	const Status cs = _resolve_chain(p_view, chain, p_binding.root_node, current, error, false, p_binding.id);
	if (cs == ST_UNAVAILABLE) {
		return false;
	}
	Variant value;
	if (p_binding.kind == K_CHECKED || is_check) {
		value = p_view.forms.get_checked(p_view, node);
	} else if (is_radio) {
		if (!p_view.forms.get_checked(p_view, node)) {
			return false;
		}
		if (!convert_for_model(current, p_view.forms.get_value(p_view, node), type, value)) {
			return false;
		}
	} else if (!convert_for_model(current, p_view.forms.get_value(p_view, node), type, value)) {
		return false; // Half-typed or empty text in a number field: the model keeps its last good value.
	}
	if (cs == ST_OK && current.get_type() == value.get_type() && current.hash_compare(value) && p_binding.has_last) {
		return false;
	}

	// Assign through the path: the parent is read, the last step is set on it.
	if (!_assign_chain(p_view, chain, p_binding.root_node, p_binding.id, value, error)) {
		stats.errors++;
		_report(p_view, p_binding, error);
		return false;
	}
	stats.write_backs++;
	// What the DOM holds now is what the model holds: no write back to the control.
	if (p_binding.kind == K_CHECKED || is_check) {
		p_binding.last = bool(value);
	} else if (is_radio) {
		p_binding.last = true;
	} else {
		p_binding.last = value.get_type() == Variant::FLOAT ? String::num(double(value)) : variant_to_text(value);
	}
	p_binding.has_last = true;

	// Everything else that reads that path.
	Vector<StringName> path;
	if (chain.scope) {
		if (chain.scope->path_known) {
			path = chain.scope->item_path;
			if (!path.is_empty() && path[path.size() - 1] == wildcard()) {
				path.write[path.size() - 1] = StringName(itos(chain.scope->index));
			}
		} else {
			_mark_path(Vector<StringName>(), p_binding.root_node, false, p_binding.id);
			p_view.queue_update();
			return true;
		}
	} else {
		path.push_back(chain.root);
	}
	for (const BindSeg &seg : chain.segs) {
		path.push_back(seg.name);
	}
	_mark_path(path, p_binding.root_node, false, p_binding.id);
	p_view.queue_update();
	return true;
}

void ViewBindings::form_event(HtmlView &p_view, NodeId p_target) {
	if (live_count == 0) {
		return;
	}
	HashMap<NodeId, LocalVector<uint32_t>>::Iterator it = by_node.find(p_target);
	if (!it) {
		return;
	}
	const LocalVector<uint32_t> ids(it->value);
	for (const uint32_t id : ids) {
		Binding *b = id < slots.size() ? slots[id] : nullptr;
		if (b && (b->kind == K_VALUE || b->kind == K_CHECKED)) {
			_write_back(p_view, *b);
		}
	}
}

Variant ViewBindings::get_variable(HtmlView &p_view, NodeId p_node, const String &p_name, bool &r_found) {
	r_found = false;
	Scope *scope = _scope_at(p_view, p_node);
	const StringName name(p_name);
	for (Scope *s = scope; s; s = s->parent) {
		if (s->item_name == name) {
			r_found = true;
			return s->item;
		}
		if (s->index_names.has(name)) {
			r_found = true;
			return s->index;
		}
	}
	return Variant();
}

// Whether what a program found out about global names (an autoload or an engine singleton that is not on the model) still holds.
bool ViewBindings::_globals_current(const Program &p_program) const {
	for (const Chain &c : p_program.chains) {
		if (!c.scope && is_global_name(c.root) != c.global) {
			return false;
		}
	}
	return true;
}

void ViewBindings::_free_handler_programs() {
	for (KeyValue<Scope *, HashMap<String, HandlerProgram *>> &scope_entry : handler_programs) {
		for (KeyValue<String, HandlerProgram *> &e : scope_entry.value) {
			memdelete(e.value);
		}
	}
	handler_programs.clear();
	handler_program_count = 0;
	handler_programs_stale = false;
}

// Called before a row scope is deleted, and when the bindings are cleared.
void ViewBindings::_drop_handler_programs() {
	if (handler_program_count == 0 && !handler_programs_stale) {
		return;
	}
	if (handler_programs_running > 0) {
		handler_programs_stale = true; // one is running: it goes when the last one is let go
		return;
	}
	_free_handler_programs();
}

// The program of this handler text in this row scope, compiled when it is not there yet. Null: use a program of the caller's own (this
// one is running already, the table is full or being dropped), or, with r_failed, the text does not compile and r_error says why.
ViewBindings::HandlerProgram *ViewBindings::_lease_handler_program(Scope *p_scope, const String &p_text, String &r_error, bool &r_failed) {
	r_failed = false;
	HandlerProgram *entry = nullptr;
	if (HashMap<Scope *, HashMap<String, HandlerProgram *>>::Iterator sit = handler_programs.find(p_scope)) {
		if (HashMap<String, HandlerProgram *>::Iterator pit = sit->value.find(p_text)) {
			entry = pit->value;
		}
	}
	const bool existing = entry != nullptr;
	if (entry) {
		if (entry->in_use) {
			return nullptr;
		}
		if (_globals_current(entry->program)) {
			entry->in_use = true;
			handler_programs_running++;
			return entry;
		}
	} else {
		if (handler_program_count >= MAX_HANDLER_PROGRAMS) {
			_drop_handler_programs(); // a bound, so evaluations typed into a console never grow the table
			if (handler_programs_stale) {
				return nullptr;
			}
		}
		entry = memnew(HandlerProgram);
	}
	stats.handler_compiles++;
	if (!_compile(entry->program, p_text, p_scope, r_error, true, false)) {
		r_failed = true;
		if (existing) {
			handler_programs[p_scope].erase(p_text);
			handler_program_count--;
		}
		memdelete(entry);
		return nullptr;
	}
	if (!existing) {
		handler_programs[p_scope][p_text] = entry;
		handler_program_count++;
	}
	entry->in_use = true;
	handler_programs_running++;
	return entry;
}

void ViewBindings::_release_handler_program(HandlerProgram *p_entry) {
	p_entry->in_use = false;
	p_entry->program.event = Variant(); // the event is not kept alive by the table
	handler_programs_running--;
	if (handler_programs_running == 0 && handler_programs_stale) {
		_free_handler_programs();
	}
}

bool ViewBindings::evaluate_at(HtmlView &p_view, NodeId p_node, const String &p_text, Variant &r_value, String &r_error, bool &r_unavailable, const Variant *p_event, const Vector<Object *> &p_fallback_bases) {
	r_unavailable = false;
	if (!p_view.get_dom().is_alive(p_node)) {
		r_error = "the element is gone.";
		return false;
	}
	Scope *const scope = _scope_at(p_view, p_node);
	// A handler's receiver and arguments come here for every event: their programs are kept (task 721).
	struct Lease {
		ViewBindings *self;
		HandlerProgram *entry = nullptr;
		~Lease() {
			if (entry) {
				self->_release_handler_program(entry);
			}
		}
	} lease{ this };
	Program local;
	Program *program_ptr = &local;
	if (p_event && !handler_programs_stale) {
		bool failed = false;
		lease.entry = _lease_handler_program(scope, p_text, r_error, failed);
		if (failed) {
			return false;
		}
		if (lease.entry) {
			program_ptr = &lease.entry->program;
		}
	}
	if (program_ptr == &local) {
		if (p_event) {
			stats.handler_compiles++;
		}
		if (!_compile(local, p_text, scope, r_error, p_event != nullptr, false)) {
			return false;
		}
	}
	Program &program = *program_ptr;
	if (p_event) {
		program.event = *p_event;
	}
	if (program.expr.is_null() && !program.whole) {
		r_error = "the expression does not parse.";
		return false;
	}
	const NodeId root = _resolve_root(p_view, p_node);
	const Status st = _run(p_view, program, root, r_value, r_error, false, UINT32_MAX, false);
	r_unavailable = st == ST_UNAVAILABLE;
	if (st == ST_OK || p_fallback_bases.is_empty()) {
		return st == ST_OK;
	}
	// A handler: what the rows, the model and the globals do not have is looked for on each fallback base as `self` (the view,
	// then its scene owner), so `get_tree().quit()` and the scripts' own members work.
	String fallback_error;
	if (program.whole) {
		const Chain &c = program.chains[0];
		if (c.scope) {
			return false;
		}
		for (Object *base : p_fallback_bases) {
			if (!base) {
				continue;
			}
			bool valid = false;
			Variant cur = base->get(c.root, &valid);
			for (int i = 0; valid && i < c.segs.size(); i++) {
				const BindSeg &seg = c.segs[i];
				cur = seg.is_index ? cur.get(Variant(seg.index), &valid) : cur.get_named(seg.name, valid);
			}
			if (valid) {
				r_value = cur;
				r_unavailable = false;
				return true;
			}
		}
		fallback_error = vformat("'%s' is not on the model, an autoload, an engine singleton, the view or its scene owner.", String(c.root));
	} else {
		Array inputs;
		if (!_fill_inputs(p_view, program, root, inputs)) {
			return false;
		}
		for (Object *base : p_fallback_bases) {
			if (!base) {
				continue;
			}
			program.expr->set_call_filter(p_view.get_sandbox() ? &binding_call_filter : nullptr, &p_view, p_view.get_sandbox() ? &binding_utility_filter : nullptr);
			const Variant v = program.expr->execute(inputs, base, false, false);
			if (!program.expr->has_execute_failed()) {
				r_value = v;
				r_unavailable = false;
				return true;
			}
			if (fallback_error.is_empty()) {
				fallback_error = program.expr->get_error_text();
			}
		}
	}
	if (r_unavailable && !fallback_error.is_empty()) {
		// There was no model to read; what the view said is the useful message.
		r_unavailable = false;
		r_error = fallback_error;
	}
	return false;
}

Object *ViewBindings::find_model_method(HtmlView &p_view, NodeId p_node, const StringName &p_method) {
	const Dom &dom = p_view.get_dom();
	if (!dom.is_alive(p_node)) {
		return nullptr;
	}
	// The models of the elements around it, nearest first, then the view's own.
	for (NodeId n = dom.get(p_node).parent; n != INVALID_NODE; n = dom.get(n).parent) {
		HashMap<NodeId, Variant>::Iterator it = node_models.find(n);
		if (it) {
			Object *o = it->value.get_validated_object();
			if (o && o->has_method(p_method)) {
				return o;
			}
		}
	}
	Object *o = model.get_validated_object();
	return o && o->has_method(p_method) ? o : nullptr;
}

void ViewBindings::report_attribute_error(HtmlView &p_view, NodeId p_node, const StringName &p_attr, const String &p_message) {
	const Dom &dom = p_view.get_dom();
	if (!dom.is_alive(p_node)) {
		return;
	}
	int offset = -1;
	String value;
	for (uint32_t i = 0; i < dom.get(p_node).attributes.size(); i++) {
		const Attribute &a = dom.get(p_node).attributes[i];
		if (a.name == p_attr) {
			offset = dom.get_attribute_value_span(p_node, i).begin;
			value = a.value;
		}
	}
	const String text = vformat("HtmlView: %s: %s=\"%s\": %s", _where(p_view, p_node, offset, value), String(p_attr), value, p_message);
	if (preview) {
		print_verbose(text);
	} else {
		WARN_PRINT(text);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Pooling (HtmlView.from_pool(), task 625)

String ViewBindings::pool_begin(HtmlView &p_view) {
	Dom &dom = p_view.get_dom();
	pool_originals.reset();
	HashMap<uint32_t, PoolOriginal> &originals = pool_originals.make();
	for (uint32_t i = 0; i < slots.size(); i++) {
		const Binding *b = slots[i];
		if (!b) {
			continue;
		}
		PoolOriginal o;
		switch (b->kind) {
			case K_HTML:
				return "the page has a bind:html, which writes markup the pool does not take back";
			case K_VALUE:
			case K_CHECKED:
				return "the page binds a form control (bind:value or bind:checked), whose value the pool does not take back";
			case K_TEXT: {
				const NodeId first = dom.get(b->node).first_child;
				if (first != INVALID_NODE) {
					if (dom.get(first).next_sibling != INVALID_NODE || dom.get(first).type != NODE_TEXT) {
						return "an element with bind:text holds more than its text";
					}
					o.present = true;
					o.text = dom.get(first).text;
				}
			} break;
			case K_ATTR:
			case K_INTERP_ATTR: {
				if (const String *v = dom.get_attribute(b->node, b->target)) {
					o.present = true;
					o.text = *v;
				}
			} break;
			case K_CLASS:
			case K_CLASS_TOGGLE: {
				if (const String *v = dom.get_attribute(b->node, SNAME("class"))) {
					o.present = true;
					o.text = *v;
				}
			} break;
			case K_STYLE:
			case K_SHOW: {
				if (const String *v = dom.get_attribute(b->node, SNAME("style"))) {
					o.present = true;
					o.text = *v;
				}
			} break;
			case K_INTERP_TEXT: {
				o.present = true;
				o.text = dom.get(b->node).text;
			} break;
			case K_FOR:
			case K_IF:
				break;
		}
		originals[b->id] = o;
	}
	return String();
}

String ViewBindings::pool_refusal() const {
	if (!node_models.is_empty()) {
		return "a model was set on an element";
	}
	if (preview) {
		return "the bindings are in preview";
	}
	return String();
}

void ViewBindings::_pool_restore(HtmlView &p_view, Binding &p_binding, const PoolOriginal &p_original) {
	Dom &dom = p_view.get_dom();
	const NodeId node = p_binding.node;
	if (!dom.is_alive(node, p_binding.node_generation)) {
		return;
	}
	const String *text = p_original.present ? &p_original.text : nullptr;
	switch (p_binding.kind) {
		case K_TEXT: {
			const NodeId first = dom.get(node).first_child;
			const bool same = p_original.present ? (first != INVALID_NODE && dom.get(first).next_sibling == INVALID_NODE && dom.get(first).type == NODE_TEXT && dom.get(first).text == p_original.text) : first == INVALID_NODE;
			if (same) {
				break;
			}
			for (NodeId c = first; c != INVALID_NODE;) {
				const NodeId next = dom.get(c).next_sibling;
				p_view.notify_subtree_removed(c);
				c = next;
			}
			dom.set_text_content(node, p_original.present ? p_original.text : String());
			p_view.note_node_changed(node);
		} break;
		case K_ATTR:
		case K_INTERP_ATTR:
			set_attribute_noting(p_view, dom, node, p_binding.target, text);
			break;
		case K_CLASS:
		case K_CLASS_TOGGLE:
			set_attribute_noting(p_view, dom, node, SNAME("class"), text);
			break;
		case K_STYLE:
		case K_SHOW:
			set_attribute_noting(p_view, dom, node, SNAME("style"), text);
			p_view.queue_update();
			break;
		case K_INTERP_TEXT:
			if (dom.get(node).text != p_original.text) {
				dom.set_text(node, p_original.text);
				p_view.note_node_changed(dom.get(node).parent);
			}
			break;
		default:
			break;
	}
}

bool ViewBindings::pool_reset(HtmlView &p_view) {
	ERR_FAIL_COND_V(!pool_originals.is_made(), false);
	Dom &dom = p_view.get_dom();
	bool ok = true;
	// What it watched: the signals of the objects the model held, then every binding's list of them.
	for (KeyValue<ObjectID, Observed> &kv : observed) {
		Object *o = ObjectDB::get_instance(kv.key);
		if (o && kv.value.connected) {
			static const StringName changed("changed"), property_changed("property_changed");
			for (const StringName &sig : { changed, property_changed }) {
				if (o->has_signal(sig)) {
					List<Object::Connection> conns;
					o->get_signal_connection_list(sig, &conns);
					for (const Object::Connection &c : conns) {
						if (c.callable.get_object() == &p_view) {
							o->disconnect(sig, c.callable);
						}
					}
				}
			}
		}
	}
	observed.clear();
	for (uint32_t i = 0; i < slots.size(); i++) {
		if (slots[i]) {
			slots[i]->observed_refs.clear();
		}
	}
	// The rows of every list, at once (a row that was leaving goes too), and what a list made of its own template.
	for (uint32_t i = 0; i < slots.size(); i++) {
		Binding *b = slots[i];
		if (!b || !b->for_state || b->scope) {
			continue; // (the lists inside a row go with the row)
		}
		ForState &fs = *b->for_state;
		LocalVector<Row *> rows = std::move(fs.rows);
		fs.rows.clear();
		fs.by_key.clear();
		for (Row *r : rows) {
			_destroy_row(p_view, r);
		}
		fs.pass = 0;
		fs.dup_warned = false;
		fs.key_warned = false;
	}
	for (const Leaving &l : leavings) {
		if (dom.is_alive(l.node, l.generation)) {
			p_view.notify_subtree_removed(l.node);
			dom.destroy_subtree(l.node);
		}
	}
	leavings.clear();
	slides.clear();
	rolls.clear();
	lists_wait_for_layout = false;
	row_scopes.clear();
	// The elements a bind:if took out come back (their placeholder goes), before the values below are put where they were.
	for (uint32_t i = 0; i < slots.size(); i++) {
		Binding *b = slots[i];
		if (b && b->if_state && !b->if_state->present) {
			_apply_if(p_view, *b, true);
			ok = ok && b->if_state->present;
		}
	}
	// The rows' bindings are gone: the slots are as the page made them (no trailing holes, no free ones).
	while (!slots.is_empty() && !slots[slots.size() - 1]) {
		slots.resize(slots.size() - 1);
	}
	free_slots.clear();
	for (uint32_t i = 0; i < slots.size(); i++) {
		if (!slots[i]) {
			free_slots.push_back(i);
		}
	}
	HashMap<uint32_t, PoolOriginal> &originals = *pool_originals;
	for (uint32_t i = 0; i < slots.size(); i++) {
		Binding *b = slots[i];
		if (!b) {
			continue;
		}
		if (HashMap<uint32_t, PoolOriginal>::Iterator it = originals.find(b->id)) {
			_pool_restore(p_view, *b, it->value);
		} else if (b->kind != K_FOR && b->kind != K_IF) {
			ok = false; // a binding the page did not have when it was recorded
		}
		b->has_last = false;
		b->last = Variant();
		b->warned = false;
		b->pending = false;
		b->suspend = 0;
		b->applied_classes.clear();
		b->dirty = false;
		if (b->if_state) {
			b->if_state->present = true;
			b->if_state->anchor = INVALID_NODE;
		}
	}
	anchors.clear();
	// The model goes, and every binding waits for the next one as it did after the page was scanned.
	model = Variant();
	for (int i = 0; i < 3; i++) {
		queues[i].clear();
	}
	for (uint32_t i = 0; i < slots.size(); i++) {
		if (slots[i]) {
			_mark(*slots[i]);
		}
	}
	_drop_handler_programs();
	settled_warned = false;
	flushing = false;
	stats = Stats();
	p_view.schedule_handler_check();
	p_view.queue_update();
	return ok;
}

bool ViewBindings::is_interpolated(NodeId p_node, const StringName &p_attr) const {
	if (live_count == 0) {
		return false;
	}
	HashMap<NodeId, LocalVector<uint32_t>>::ConstIterator it = by_node.find(p_node);
	if (!it) {
		return false;
	}
	for (const uint32_t id : it->value) {
		const Binding *b = slots[id];
		if (b && b->interp && (p_attr.is_empty() ? b->kind == K_INTERP_TEXT : (b->kind == K_INTERP_ATTR && b->target == p_attr))) {
			return true;
		}
	}
	return false;
}
