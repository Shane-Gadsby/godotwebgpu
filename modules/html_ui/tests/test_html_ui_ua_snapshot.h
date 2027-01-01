/**************************************************************************/
/*  test_html_ui_ua_snapshot.h                                            */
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

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/style/ua_snapshot.h"
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"

// The user-agent snapshot (board task 556, style/ua_snapshot.h): the built-in sheets parsed and indexed at build time and read back at
// start-up. What it gives must be what parsing and registering the sheets gives, in every field the cascade reads, and a snapshot of
// other sheets must not be used.
//
// style/ua_snapshot.bin is made by this file's "[Write]" test case, which only does anything when GODOT_UA_SNAPSHOT_WRITE names the file
// (modules/html_ui/tests/ua_snapshot/regenerate.sh).

namespace TestHtmlUIUaSnapshot {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::Rig;
typedef StyleEngine::Impl Impl;
typedef UaSnapshot::Index Index;

static int B(bool p_b) {
	return p_b ? 1 : 0;
}

static Vector<uint8_t> stamp() {
	return StyleEngine::get_user_agent_snapshot_stamp_for_test();
}

// ---- A comparison written apart from the format: every field the cascade and the invalidation read, by name ----

static String tokens_text(const CssTokenList &p_tokens) {
	String s;
	for (const CssToken &t : p_tokens) {
		s += vformat("%d|%s|%s|%s|%d|%d|%d,%d;", (int)t.type, t.value, rtos(t.number), t.number_is_integer ? "i" : "f", t.hash_is_id ? 1 : 0, 0, t.span.begin, t.span.end);
	}
	return s;
}

static String selector_text(const Selector &p_selector);

static String list_text(const SelectorList &p_list) {
	String s = p_list.scope_root ? "root{" : "{";
	for (const Selector &sel : p_list.selectors) {
		s += selector_text(sel) + ",";
	}
	return s + "}";
}

static String selector_text(const Selector &p_selector) {
	String s = vformat("spec%d pe%d:", (int)p_selector.specificity, (int)p_selector.pseudo_element);
	for (const CompoundSelector &c : p_selector.compounds) {
		s += vformat("[c%d", (int)c.combinator);
		for (const SimpleSelector &ss : c.simple) {
			s += vformat(" (t%d op%d ci%d ps%d pe%d n=%s v=%s a%d,%d", (int)ss.type, (int)ss.attr_op, ss.case_insensitive ? 1 : 0, (int)ss.pseudo, (int)ss.pseudo_element, String(ss.name), ss.value(), (int)ss.nth_a(), (int)ss.nth_b());
			if (ss.argument()) {
				s += " arg" + list_text(*ss.argument());
			}
			s += ")";
		}
		s += "]";
	}
	return s;
}

static String declarations_text(const Vector<CssDeclaration> &p_declarations) {
	String s;
	for (const CssDeclaration &d : p_declarations) {
		s += vformat("%s:%s!%d@%d,%d@%d,%d;", String(d.name), tokens_text(d.value), d.important ? 1 : 0, d.span.begin, d.span.end, d.value_span.begin, d.value_span.end);
	}
	return s;
}

// The first difference between two parses of a sheet, or an empty string.
static String compare_sheets(const CssStyleSheetData &p_a, const CssStyleSheetData &p_b) {
	if (p_a.rules.size() != p_b.rules.size()) {
		return vformat("%d rules against %d", p_a.rules.size(), p_b.rules.size());
	}
	if (p_a.source != p_b.source || p_a.source_path != p_b.source_path || p_a.revision != p_b.revision) {
		return "source, path or revision";
	}
	if (p_a.top_level != p_b.top_level || p_a.errors != p_b.errors || p_a.error_offsets != p_b.error_offsets || p_a.dropped_rules.size() != p_b.dropped_rules.size()) {
		return "top level rules, errors or dropped rules";
	}
	for (int i = 0; i < p_a.rules.size(); i++) {
		const CssRule &a = p_a.rules[i];
		const CssRule &b = p_b.rules[i];
		const String where = vformat("rule %d", i);
		if (a.type != b.type || a.span.begin != b.span.begin || a.span.end != b.span.end || a.prelude_span.begin != b.prelude_span.begin || a.prelude_span.end != b.prelude_span.end || a.block_span.begin != b.block_span.begin || a.block_span.end != b.block_span.end) {
			return where + ": type or span";
		}
		if (list_text(a.selectors) != list_text(b.selectors)) {
			return where + ": selectors " + list_text(a.selectors) + " against " + list_text(b.selectors);
		}
		if (declarations_text(a.declarations) != declarations_text(b.declarations)) {
			return where + ": declarations";
		}
		if (a.nested_rules != b.nested_rules || a.at().child_rules != b.at().child_rules || a.at().at_name != b.at().at_name || tokens_text(a.at().prelude) != tokens_text(b.at().prelude) || a.at().layer_names != b.at().layer_names || list_text(a.at().scope_start) != list_text(b.at().scope_start) || list_text(a.at().scope_end) != list_text(b.at().scope_end) || a.at().has_scope_end != b.at().has_scope_end || a.at().import_has_layer != b.at().import_has_layer || a.at().import_layer != b.at().import_layer || a.at().keyframes.size() != b.at().keyframes.size() || a.at().name != b.at().name) {
			return where + ": at-rule fields";
		}
	}
	return String();
}

static String set_text(const DeclSet &p_set, const CssStyleSheetData *p_sheet0, const CssStyleSheetData *p_sheet1) {
	String s = vformat("sheet%d rule%d origin%d layer%d starting%d cc%d sc%d{", p_set.sheet == p_sheet0 ? 0 : (p_set.sheet == p_sheet1 ? 1 : 9), p_set.rule_index, (int)p_set.origin, p_set.layer, p_set.starting ? 1 : 0, p_set.container_conds.size(), p_set.scope_conds.size());
	for (const ExpandedDecl &e : p_set.decls) {
		s += vformat("%d/%s/%d%d%d%d/di%d/seq%d/base%d:%s;", (int)e.prop, String(e.custom), e.important ? 1 : 0, e.has_var ? 1 : 0, e.revert_layer ? 1 : 0, e.uses_cq ? 1 : 0, e.decl_index, (int)e.seq, e.base_path ? 1 : 0, tokens_text(e.value));
	}
	return s + "}";
}

static String indexed_text(const IndexedSelector &p_selector, const Vector<Selector> &p_all) {
	// (the selector pointer is told by what it points at)
	return vformat("set%d spec%d pe%d h%d/%d/%d/%d n%d mask%d %s", p_selector.set, (int)p_selector.specificity, (int)p_selector.pseudo, (int)p_selector.hashes[0], (int)p_selector.hashes[1], (int)p_selector.hashes[2], (int)p_selector.hashes[3], (int)p_selector.hash_count, (int)p_selector.native_mask, p_selector.selector ? selector_text(*p_selector.selector) : String("null"));
}

template <class M>
static String bucket_text(const M &p_map) {
	String s;
	for (const KeyValue<StringName, LocalVector<int>> &kv : p_map) {
		s += String(kv.key) + "=";
		for (int v : kv.value) {
			s += itos(v) + ",";
		}
		s += ";";
	}
	return s;
}

static String name_set_text(const HashSet<StringName> &p_set) {
	String s;
	for (const StringName &n : p_set) {
		s += String(n) + ",";
	}
	return s;
}

static void index_text(const Index &u, const CssStyleSheetData *p_sheet0, const CssStyleSheetData *p_sheet1, Vector<String> &r_lines) {
	r_lines.clear();
	Vector<Selector> none;
	for (int i = 0; i < (int)u.rules.sets.size(); i++) {
		r_lines.push_back(vformat("set %d: ", i) + set_text(u.rules.sets[i], p_sheet0, p_sheet1));
	}
	for (int i = 0; i < (int)u.rules.selectors.size(); i++) {
		r_lines.push_back(vformat("selector %d: ", i) + indexed_text(u.rules.selectors[i], none));
	}
	for (int i = 0; i < (int)u.rules.empty_sets.size(); i++) {
		r_lines.push_back(vformat("empty set %d: ", i) + set_text(u.rules.empty_sets[i], p_sheet0, p_sheet1));
	}
	for (int i = 0; i < (int)u.rules.empty_selectors.size(); i++) {
		r_lines.push_back(vformat("empty selector %d: ", i) + indexed_text(u.rules.empty_selectors[i], none));
	}
	r_lines.push_back("by_id " + bucket_text(u.rules.by_id));
	r_lines.push_back("by_class " + bucket_text(u.rules.by_class));
	r_lines.push_back("by_tag " + bucket_text(u.rules.by_tag));
	String universal;
	for (int v : u.rules.universal) {
		universal += itos(v) + ",";
	}
	r_lines.push_back("universal " + universal);
	for (int p = 0; p < PSEUDO_ELEMENT_COUNT; p++) {
		String s;
		for (int v : u.rules.pseudo_selectors[p]) {
			s += itos(v) + ",";
		}
		r_lines.push_back(vformat("pseudo %d: ", p) + s + (u.has_pseudo_rules[p] ? " has" : ""));
	}
	String important;
	for (int i = 0; i < CSS_PROP_COUNT; i++) {
		important += u.important_props[i] ? itos(i) + "," : "";
	}
	r_lines.push_back(vformat("flags and%d fromend%d nonsubj%d inherit%d known%d attr%d starting%d cq%d customcq%d logical%d seq%d", B(u.has_ancestor_deps), B(u.has_structural_from_end), B(u.has_structural_nonsubject), B(u.has_inherit_keyword), (int)u.inherit_known, B(u.has_attr_function), B(u.has_starting_rules), B(u.has_cq_units), B(u.custom_cq), B(u.important_logical), (int)u.next_seq));
	r_lines.push_back("important " + important);
	r_lines.push_back(vformat("fp ok%d state%d classes[%s] ids[%s]", B(u.fp_ok), (int)u.fp_state_mask, name_set_text(u.fp_classes), name_set_text(u.fp_ids)));
	for (int i = 0; i < (int)u.fp_leaves.size(); i++) {
		const Impl::FpLeaf &l = u.fp_leaves[i];
		String classes;
		for (const StringName &c : l.classes) {
			classes += String(c) + ",";
		}
		// The simple selector is told by its value, and a leaf's key must be found under that leaf's number.
		const SimpleSelector &ss = *l.simple;
		r_lines.push_back(vformat("leaf %d: tag=%s id=%s classes=%s t%d op%d ps%d n=%s v=%s a%d,%d arg%d key%d", i, String(l.tag), String(l.id), classes, (int)ss.type, (int)ss.attr_op, (int)ss.pseudo, String(ss.name), ss.value(), (int)ss.nth_a(), (int)ss.nth_b(), ss.argument() ? (int)ss.argument()->selectors.size() : -1, u.fp_leaf_index.has(Impl::fp_leaf_key(ss, l)) ? u.fp_leaf_index[Impl::fp_leaf_key(ss, l)] : -1));
	}
	r_lines.push_back(vformat("fp leaf index %d", (int)u.fp_leaf_index.size()));
	r_lines.push_back("fp by tag " + bucket_text(u.fp_leaves_by_tag));
	r_lines.push_back("fp by attribute " + bucket_text(u.fp_leaves_by_attribute));
	String any;
	for (int v : u.fp_leaves_any) {
		any += itos(v) + ",";
	}
	r_lines.push_back("fp any " + any);
	for (const char *which : { "class", "id", "attr" }) {
		const HashMap<StringName, uint8_t> &m = which[0] == 'c' ? u.inv_class : (which[1] == 'd' ? u.inv_id : u.inv_attr);
		String s;
		for (const KeyValue<StringName, uint8_t> &kv : m) {
			s += String(kv.key) + "=" + itos(kv.value) + ",";
		}
		r_lines.push_back(String("inv ") + which + " " + s);
	}
	r_lines.push_back(vformat("inv any %d/%d/%d union %d/%d state %d/%d", (int)u.inv_class_any, (int)u.inv_id_any, (int)u.inv_attr_any, (int)u.inv_class_union, (int)u.inv_id_union, (int)u.inv_state_descendants, (int)u.inv_state_siblings));
	for (int i = 0; i < (int)u.state_sets.size(); i++) {
		const Impl::StateInvalidationSet &s = u.state_sets[i];
		r_lines.push_back(vformat("state set %d: bits%d flags%d empty%d key%d/%s %s", i, (int)s.bits, (int)s.flags, B(s.compound_empty), (int)s.key_type, String(s.key_name), selector_text(s.compound)));
	}
	for (int i = 0; i < (int)u.has_entries.size(); i++) {
		const Impl::HasEntry &h = u.has_entries[i];
		String s = vformat("has %d: flags%d wide%d sib%d key%d/%s", i, (int)h.flags, B(h.wide), B(h.sibling_args), (int)h.key_type, String(h.key_name));
		for (const Impl::HasRelative &r : h.relatives) {
			s += " [";
			for (const Impl::HasCompound &c : r.compounds) {
				s += vformat("(c[%s] i[%s] a[%s] bits%d %d%d%d%d comb%d)", name_set_text(c.classes), name_set_text(c.ids), name_set_text(c.attrs), (int)c.state_bits, B(c.any_class), B(c.any_id), B(c.any_attr), B(c.wide), (int)c.combinator);
			}
			s += "]";
		}
		r_lines.push_back(s);
	}
	r_lines.push_back(vformat("has selectors %d", B(u.has_has_selectors)));
}

// The first difference between two indexes, or an empty string.
static String compare_indexes(const Index &p_a, const CssStyleSheetData *p_a0, const CssStyleSheetData *p_a1, const Index &p_b, const CssStyleSheetData *p_b0, const CssStyleSheetData *p_b1) {
	Vector<String> a, b;
	index_text(p_a, p_a0, p_a1, a);
	index_text(p_b, p_b0, p_b1, b);
	if (a.size() != b.size()) {
		return vformat("%d against %d lines", a.size(), b.size());
	}
	for (int i = 0; i < a.size(); i++) {
		if (a[i] != b[i]) {
			return vformat("%s\n   against %s", a[i].left(400), b[i].left(400));
		}
	}
	return String();
}

// A parse and registration of the sheets, apart from the shared ones.
struct Parsed {
	CssStyleSheetData standard, quirks;
	Index *standard_index = nullptr;
	Index *quirks_index = nullptr;
	Parsed() {
		css_parse_stylesheet(StyleEngine::get_user_agent_source_for_test(false), standard);
		css_parse_stylesheet(StyleEngine::get_user_agent_source_for_test(true), quirks);
		standard_index = Impl::build_ua_index_of(false, &standard, nullptr);
		quirks_index = Impl::build_ua_index_of(true, &standard, &quirks);
	}
	~Parsed() {
		if (standard_index) {
			memdelete(standard_index);
		}
		if (quirks_index) {
			memdelete(quirks_index);
		}
	}
};

// What the snapshot reads back to.
struct Read {
	CssStyleSheetData standard, quirks;
	Index *standard_index = nullptr;
	Index *quirks_index = nullptr;
	bool ok = false;
	Read(const Vector<uint8_t> &p_bytes) {
		const Vector<uint8_t> s = stamp();
		ok = UaSnapshot::read_standard(p_bytes.ptr(), p_bytes.size(), s.ptr(), StyleEngine::get_user_agent_source_for_test(false), standard, standard_index) && UaSnapshot::read_quirks(p_bytes.ptr(), p_bytes.size(), s.ptr(), StyleEngine::get_user_agent_source_for_test(true), standard, *standard_index, quirks, quirks_index);
	}
	~Read() {
		if (standard_index) {
			memdelete(standard_index);
		}
		if (quirks_index) {
			memdelete(quirks_index);
		}
	}
};

TEST_CASE("[HtmlUI][UaSnapshot][Write] writes style/ua_snapshot.bin when GODOT_UA_SNAPSHOT_WRITE names it") {
	const String path = OS::get_singleton()->get_environment("GODOT_UA_SNAPSHOT_WRITE");
	if (path.is_empty()) {
		return;
	}
	const Vector<uint8_t> bytes = StyleEngine::build_user_agent_snapshot_for_test();
	REQUIRE(bytes.size() > 0);
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_buffer(bytes.ptr(), bytes.size());
	print_line(vformat("wrote %d bytes to %s", bytes.size(), path));
}

TEST_CASE("[HtmlUI][UaSnapshot] the embedded snapshot is the one the sheets make now") {
	const Vector<uint8_t> embedded = StyleEngine::get_user_agent_snapshot_for_test();
	const Vector<uint8_t> fresh = StyleEngine::build_user_agent_snapshot_for_test();
	REQUIRE_MESSAGE(fresh.size() > 0, "a snapshot is made from the sheets");
	CHECK_MESSAGE(embedded.size() > 0, "style/ua_snapshot.bin is missing or stale: run modules/html_ui/tests/ua_snapshot/regenerate.sh");
	CHECK_MESSAGE(embedded == fresh, "style/ua_snapshot.bin is not what the sheets, the parser and the style engine make now: run modules/html_ui/tests/ua_snapshot/regenerate.sh");
}

TEST_CASE("[HtmlUI][UaSnapshot] the sheets and indexes it reads back are the parse's, rule by rule") {
	const Vector<uint8_t> bytes = StyleEngine::build_user_agent_snapshot_for_test();
	REQUIRE(bytes.size() > 0);
	Parsed parsed;
	Read read(bytes);
	REQUIRE(read.ok);
	REQUIRE(parsed.standard_index);
	REQUIRE(read.standard_index);
	CHECK(parsed.standard.rules.size() > 300);
	CHECK(parsed.standard_index->rules.sets.size() > 300);
	const String sheet_diff = compare_sheets(parsed.standard, read.standard);
	CHECK_MESSAGE(sheet_diff.is_empty(), "standard sheet: ", sheet_diff);
	const String quirks_sheet_diff = compare_sheets(parsed.quirks, read.quirks);
	CHECK_MESSAGE(quirks_sheet_diff.is_empty(), "quirks sheet: ", quirks_sheet_diff);
	const String index_diff = compare_indexes(*parsed.standard_index, &parsed.standard, nullptr, *read.standard_index, &read.standard, nullptr);
	CHECK_MESSAGE(index_diff.is_empty(), "standard index: ", index_diff);
	const String quirks_index_diff = compare_indexes(*parsed.quirks_index, &parsed.standard, &parsed.quirks, *read.quirks_index, &read.standard, &read.quirks);
	CHECK_MESSAGE(quirks_index_diff.is_empty(), "quirks index: ", quirks_index_diff);
	// The pointers point into the sheets that were read, not into the ones that were parsed.
	for (const IndexedSelector &s : read.standard_index->rules.selectors) {
		const CssRule &rule = read.standard.rules[read.standard_index->rules.sets[s.set].rule_index];
		bool inside = false;
		for (const Selector &candidate : rule.selectors.selectors) {
			inside = inside || &candidate == s.selector;
		}
		CHECK(inside);
	}
}

TEST_CASE("[HtmlUI][UaSnapshot] the comparison fails when a rule, a selector or the index changes") {
	const Vector<uint8_t> bytes = StyleEngine::get_user_agent_snapshot_for_test().size() ? StyleEngine::get_user_agent_snapshot_for_test() : StyleEngine::build_user_agent_snapshot_for_test();
	Parsed parsed;
	SUBCASE("a declaration's value") {
		Read read(bytes);
		REQUIRE(read.ok);
		read.standard_index->rules.sets[40].decls[0].value.write[0].number += 1;
		CHECK(!compare_indexes(*parsed.standard_index, &parsed.standard, nullptr, *read.standard_index, &read.standard, nullptr).is_empty());
	}
	SUBCASE("a sequence number") {
		Read read(bytes);
		REQUIRE(read.ok);
		read.standard_index->rules.sets[40].decls[0].seq++;
		CHECK(!compare_indexes(*parsed.standard_index, &parsed.standard, nullptr, *read.standard_index, &read.standard, nullptr).is_empty());
	}
	SUBCASE("a specificity") {
		Read read(bytes);
		REQUIRE(read.ok);
		read.standard_index->rules.selectors[40].specificity++;
		CHECK(!compare_indexes(*parsed.standard_index, &parsed.standard, nullptr, *read.standard_index, &read.standard, nullptr).is_empty());
	}
	SUBCASE("a rule's order in a bucket") {
		Read read(bytes);
		REQUIRE(read.ok);
		LocalVector<int> *bucket = nullptr;
		for (KeyValue<StringName, LocalVector<int>> &kv : read.standard_index->rules.by_tag) {
			if (kv.value.size() > 1 && !bucket) {
				bucket = &kv.value;
			}
		}
		REQUIRE(bucket);
		SWAP((*bucket)[0], (*bucket)[1]);
		CHECK(!compare_indexes(*parsed.standard_index, &parsed.standard, nullptr, *read.standard_index, &read.standard, nullptr).is_empty());
	}
	SUBCASE("a selector of the sheet") {
		Read read(bytes);
		REQUIRE(read.ok);
		read.standard.rules.write[30].selectors.selectors.write[0].specificity++;
		CHECK(!compare_sheets(parsed.standard, read.standard).is_empty());
	}
	SUBCASE("a flag of the index") {
		Read read(bytes);
		REQUIRE(read.ok);
		read.standard_index->has_ancestor_deps = !read.standard_index->has_ancestor_deps;
		CHECK(!compare_indexes(*parsed.standard_index, &parsed.standard, nullptr, *read.standard_index, &read.standard, nullptr).is_empty());
	}
	SUBCASE("a sharing leaf") {
		Read read(bytes);
		REQUIRE(read.ok);
		REQUIRE(read.standard_index->fp_leaves.size() > 0);
		read.standard_index->fp_leaves[0].tag = StringName("zzz");
		CHECK(!compare_indexes(*parsed.standard_index, &parsed.standard, nullptr, *read.standard_index, &read.standard, nullptr).is_empty());
	}
	SUBCASE("a rule in the sheet's text") {
		// (the other half: a snapshot of sheets that are not these is not read)
		Vector<uint8_t> other = bytes;
		other.write[0] ^= 1; // the stamp
		CssStyleSheetData sheet;
		Index *index = nullptr;
		const Vector<uint8_t> s = stamp();
		CHECK(!UaSnapshot::read_standard(other.ptr(), other.size(), s.ptr(), StyleEngine::get_user_agent_source_for_test(false), sheet, index));
		CHECK(index == nullptr);
	}
}

TEST_CASE("[HtmlUI][UaSnapshot] the embedded sheet text carries no comments") {
	// Every export template holds this text; the file's comments are left out at build time (css_properties_gen.py, embedded_css()).
	const String source = StyleEngine::get_user_agent_source_for_test(false);
	CHECK(source.contains("display"));
	CHECK(!source.contains("/*"));
}

TEST_CASE("[HtmlUI][UaSnapshot] damaged bytes are refused or read, never crash") {
	const Vector<uint8_t> bytes = StyleEngine::build_user_agent_snapshot_for_test();
	REQUIRE(bytes.size() > 100);
	const Vector<uint8_t> s = stamp();
	const String source = StyleEngine::get_user_agent_source_for_test(false);
	for (size_t length : { (size_t)0, (size_t)10, (size_t)40, (size_t)80, (size_t)(bytes.size() / 2), (size_t)(bytes.size() - 1) }) {
		CssStyleSheetData sheet;
		Index *index = nullptr;
		CHECK(!UaSnapshot::read_standard(bytes.ptr(), length, s.ptr(), source, sheet, index));
		CHECK(index == nullptr);
	}
	uint32_t state = 12345;
	for (int i = 0; i < 300; i++) {
		state = state * 1664525u + 1013904223u;
		Vector<uint8_t> damaged = bytes;
		// (past the head: the head's checks are the ones above)
		damaged.write[60 + (state >> 8) % (bytes.size() - 60)] ^= (uint8_t)(1 + (state & 0x7f));
		CssStyleSheetData sheet;
		Index *index = nullptr;
		UaSnapshot::read_standard(damaged.ptr(), damaged.size(), s.ptr(), source, sheet, index);
		if (index) {
			memdelete(index);
		}
	}
}

// ---- Through the engine ----

static String page_html() {
	return "<div style='font-size: 30px; color: #345678'><h1 id='h'>t</h1><h2>t</h2><p class='a' id='p'>x <b>b</b> <i>i</i> <a href='#' id='lnk'>l</a> <code>c</code></p>"
		   "<ul><li>1</li><li>2<ol><li>3</li></ol></li></ul><dl><dt>a</dt><dd>b</dd></dl><pre>pre</pre><blockquote>q</blockquote><hr>"
		   "<table id='t'><thead><tr><th>h</th></tr></thead><tbody><tr><td id='td'>c</td></tr></tbody></table>"
		   "<form id='f'><input id='in' type='text'><input type='checkbox' id='cb'><label>l</label><button id='b'>b</button><select><option>o</option></select><textarea>t</textarea>"
		   "<fieldset><legend>l</legend></fieldset><progress></progress><meter></meter></form>"
		   "<details id='d'><summary>s</summary>body</details><img src='x.png' align='left' id='im' width='10' height='10'><video id='v' controls></video><button disabled id='bd'>d</button></div>";
}

// Every computed value of every element of the page, and the rules the inspector lists for it, as text.
static String page_dump(bool p_quirks) {
	Rig rig(page_html(), "p { color: #123456; } .a { width: 7px; } h1 { margin: 5px } td:hover { color: red } input:checked + label { color: blue }", true);
	rig.engine.set_quirks_mode(p_quirks);
	rig.update(true);
	rig.dom.set_state(rig.dom.get_element_by_id("td"), STATE_HOVER, true);
	rig.dom.set_attribute(rig.dom.get_element_by_id("cb"), "checked", "");
	rig.update();
	String dump;
	const Vector<StringName> props = TestHtmlUIStyleSharing::compared_properties();
	for (uint32_t i = 0; i < rig.dom.size(); i++) {
		if (!rig.dom.is_alive(i) || rig.dom.get(i).type != NODE_ELEMENT) {
			continue;
		}
		dump += vformat("node %d <%s>\n", (int)i, String(rig.dom.get(i).tag));
		for (const StringName &p : props) {
			dump += "  " + String(p) + ": " + rig.engine.get_computed_value_text(rig.dom, rig.result, i, p) + "\n";
		}
		for (const MatchedRule &m : rig.engine.get_matched_rules(rig.dom, i)) {
			dump += vformat("  rule %d spec %d origin %d decls %d\n", m.rule_index, (int)m.specificity, (int)m.origin, m.declaration_count);
		}
	}
	return dump;
}

TEST_CASE("[HtmlUI][UaSnapshot] a page is styled the same from the snapshot as from the parse") {
	StyleEngine::release_shared_sheets();
	StyleEngine::set_user_agent_snapshot_disabled_for_test(false);
	const bool embedded = StyleEngine::get_user_agent_snapshot_for_test().size() > 0;
	const String snapshot_standard = page_dump(false);
	const String snapshot_quirks = page_dump(true);
	CHECK_MESSAGE(StyleEngine::user_agent_snapshot_loaded_for_test() == embedded, "the shared sheets come out of the snapshot when there is one");
	StyleEngine::release_shared_sheets();
	StyleEngine::set_user_agent_snapshot_disabled_for_test(true);
	const String parsed_standard = page_dump(false);
	const String parsed_quirks = page_dump(true);
	CHECK_MESSAGE(!StyleEngine::user_agent_snapshot_loaded_for_test(), "the switch makes the sheets be parsed");
	StyleEngine::release_shared_sheets();
	StyleEngine::set_user_agent_snapshot_disabled_for_test(false);
	CHECK(snapshot_standard.length() > 10000);
	CHECK_MESSAGE(snapshot_standard == parsed_standard, "standard mode differs");
	CHECK_MESSAGE(snapshot_quirks == parsed_quirks, "quirks mode differs");
}

} // namespace TestHtmlUIUaSnapshot
