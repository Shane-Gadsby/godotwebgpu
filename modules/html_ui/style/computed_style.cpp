/**************************************************************************/
/*  computed_style.cpp                                                    */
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

#include "computed_style.h"

#include "css_values.h"

namespace HtmlUI {

float Length::resolve(float p_basis) const {
	if (kind != FIXED) {
		return 0.0f;
	}
	float r = 0.0f;
	if (calc.is_valid()) {
		r = Object::cast_to<CalcNode>(calc.ptr())->eval(p_basis);
	} else {
		r = px;
		if (p_basis >= 0.0f && percent != 0.0f) {
			r += percent * p_basis / 100.0f;
		}
	}
	return r != r ? 0.0f : CLAMP(r, -CSS_MAX_LENGTH, CSS_MAX_LENGTH); // NaN is 0, infinity is the largest length
}

static bool custom_tokens_same(const CssTokenList &a, const CssTokenList &b) {
	if (a.size() != b.size()) {
		return false;
	}
	for (int i = 0; i < a.size(); i++) {
		if (a[i].type != b[i].type || a[i].number != b[i].number || a[i].value != b[i].value) {
			return false;
		}
	}
	return true;
}

void CustomPropertyMap::set(const StringName &p_name, const CssTokenList &p_value) {
	hashes_valid = false;
	values[p_name] = p_value;
	if (!hidden.is_empty()) {
		hidden.erase(p_name);
	}
}

void CustomPropertyMap::erase(const StringName &p_name) {
	hashes_valid = false;
	values.erase(p_name);
	if (parent.is_valid() && parent->has(p_name)) {
		hidden.insert(p_name);
	}
}

int CustomPropertyMap::size() const {
	if (parent.is_null()) {
		return values.size();
	}
	int n = 0;
	for_each([&](const StringName &, const CssTokenList &) { n++; });
	return n;
}

void CustomPropertyMap::flatten(HashMap<StringName, CssTokenList> &r_out) const {
	r_out.clear();
	for_each([&](const StringName &p_name, const CssTokenList &p_value) { r_out[p_name] = p_value; });
}

Ref<CustomPropertyMap> CustomPropertyMap::make_over(const Ref<CustomPropertyMap> &p_parent, bool p_chain) {
	Ref<CustomPropertyMap> m;
	m.instantiate();
	if (p_parent.is_null()) {
		return m;
	}
	if (p_chain && p_parent->depth < MAX_DEPTH) {
		m->parent = p_parent;
		m->depth = p_parent->depth + 1;
	} else {
		p_parent->flatten(m->values);
	}
	return m;
}

static uint64_t custom_entry_hash(const StringName &p_name, const CssTokenList &p_value) {
	uint64_t h = uint64_t(p_name.hash()) * 0x9E3779B97F4A7C15ull;
	for (int i = 0; i < p_value.size(); i++) {
		const CssToken &t = p_value[i];
		h = (h ^ (uint64_t(t.type) + 0x7F4A7C15ull)) * 0x100000001B3ull;
		h = (h ^ uint64_t(hash_murmur3_one_double(double(t.number)))) * 0x100000001B3ull;
		h = (h ^ uint64_t(t.value.hash())) * 0x100000001B3ull;
	}
	return h ^ (h >> 29);
}

static bool custom_name_is_shader(const StringName &p_name) {
	return String(p_name).begins_with("--shader-");
}

void CustomPropertyMap::set_canonical() {
	if (parent.is_valid()) {
		LocalVector<StringName> same;
		for (const KeyValue<StringName, CssTokenList> &kv : values) {
			const CssTokenList *above = parent->get(kv.key);
			if (above && custom_tokens_same(*above, kv.value)) {
				same.push_back(kv.key);
			}
		}
		for (const StringName &n : same) {
			values.erase(n);
		}
		if (!hidden.is_empty()) {
			same.clear();
			for (const StringName &n : hidden) {
				if (!parent->has(n)) {
					same.push_back(n);
				}
			}
			for (const StringName &n : same) {
				hidden.erase(n);
			}
		}
	}
	content_hash = 0;
	shader_hash = 0;
	if (parent.is_valid() && parent->hashes_valid) {
		// What the parent says, less what this map takes from it, and what it puts in place.
		content_hash = parent->content_hash;
		shader_hash = parent->shader_hash;
		const auto flip = [&](const StringName &p_name, const CssTokenList &p_value) {
			const uint64_t h = custom_entry_hash(p_name, p_value);
			content_hash ^= h;
			if (custom_name_is_shader(p_name)) {
				shader_hash ^= h;
			}
		};
		for (const KeyValue<StringName, CssTokenList> &kv : values) {
			if (const CssTokenList *above = parent->get(kv.key)) {
				flip(kv.key, *above);
			}
			flip(kv.key, kv.value);
		}
		for (const StringName &n : hidden) {
			if (const CssTokenList *above = parent->get(n)) {
				flip(n, *above);
			}
		}
	} else {
		for_each([&](const StringName &p_name, const CssTokenList &p_value) {
			const uint64_t h = custom_entry_hash(p_name, p_value);
			content_hash ^= h;
			if (custom_name_is_shader(p_name)) {
				shader_hash ^= h;
			}
		});
	}
	hashes_valid = true;
}

bool CustomPropertyMap::equal(const CustomPropertyMap *p_a, const CustomPropertyMap *p_b) {
	if (p_a == p_b) {
		return true;
	}
	if (!p_a || !p_b) {
		return (!p_a || p_a->is_empty()) && (!p_b || p_b->is_empty());
	}
	if (p_a->hashes_valid && p_b->hashes_valid) {
		if (p_a->content_hash != p_b->content_hash) {
			return false; // (the same map says the same hash: this is the answer for two maps that differ)
		}
		if (p_a->parent.ptr() == p_b && p_a->parent.is_valid()) {
			return p_a->adds_nothing(); // trimmed: what it holds differs from its parent's
		}
		if (p_b->parent.ptr() == p_a && p_b->parent.is_valid()) {
			return p_b->adds_nothing();
		}
	}
	if (p_a->parent.ptr() == p_b->parent.ptr() && p_a->parent.is_valid()) {
		// Two maps over the same parent, trimmed: the same when what they add is the same.
		if (p_a->values.size() != p_b->values.size() || p_a->hidden.size() != p_b->hidden.size()) {
			return false;
		}
		for (const KeyValue<StringName, CssTokenList> &kv : p_a->values) {
			const CssTokenList *o = p_b->values.getptr(kv.key);
			if (!o || !custom_tokens_same(kv.value, *o)) {
				return false;
			}
		}
		for (const StringName &n : p_a->hidden) {
			if (!p_b->hidden.has(n)) {
				return false;
			}
		}
		return true;
	}
	if (p_a->parent.ptr() == p_b && p_a->adds_nothing()) {
		return true;
	}
	if (p_b->parent.ptr() == p_a && p_b->adds_nothing()) {
		return true;
	}
	if (p_a->size() != p_b->size()) {
		return false;
	}
	bool same = true;
	p_a->for_each([&](const StringName &p_name, const CssTokenList &p_value) {
		if (!same) {
			return;
		}
		const CssTokenList *o = p_b->get(p_name);
		same = o && custom_tokens_same(p_value, *o);
	});
	return same;
}

const MotionStyle &ComputedStyle::motion() const {
	static const MotionStyle initial;
	return motion_box.is_valid() ? motion_box->style : initial;
}

MotionStyle &ComputedStyle::motion_mut() {
	if (motion_box.is_null()) {
		motion_box.instantiate();
	} else if (motion_box->get_reference_count() > 1) {
		Ref<MotionStyleBox> own;
		own.instantiate();
		own->style = motion_box->style;
		motion_box = own;
	}
	return motion_box->style;
}

const RareStyle &rare_style_initial() {
	static const RareStyle initial;
	return initial;
}

const RareStyle &ComputedStyle::rare() const {
	return rare_box.is_valid() ? rare_box->style : rare_style_initial();
}

RareStyle &ComputedStyle::rare_mut() {
	if (rare_box.is_null()) {
		rare_box.instantiate();
	} else if (rare_box->get_reference_count() > 1) {
		Ref<RareStyleBox> own;
		own.instantiate();
		own->style = rare_box->style;
		rare_box = own;
	}
	return rare_box->style;
}

bool Length::operator==(const Length &p_other) const {
	if (kind != p_other.kind || px != p_other.px || percent != p_other.percent) {
		return false;
	}
	if (calc.is_valid() != p_other.calc.is_valid()) {
		return false;
	}
	if (calc.is_valid()) {
		return CalcNode::equal(Object::cast_to<CalcNode>(calc.ptr()), Object::cast_to<CalcNode>(p_other.calc.ptr()));
	}
	return true;
}

float ComputedStyle::computed_line_height() const {
	switch (line_height.kind) {
		case LineHeight::LENGTH:
			return line_height.value;
		case LineHeight::NUMBER:
			return line_height.value * font_size;
		default: {
			FontMetrics m = css_get_font_metrics(*this, 0);
			return m.ascent + m.descent + m.line_gap;
		}
	}
}

// ---- The style pool ----

int32_t StylePool::_take_id() {
	if (!free_ids.is_empty()) {
		const int32_t id = free_ids[free_ids.size() - 1];
		free_ids.resize(free_ids.size() - 1);
		return id;
	}
	entries.push_back(Entry());
	return (int32_t)entries.size() - 1;
}

int32_t StylePool::add(const ComputedStyle &p_style) {
	const int32_t id = _take_id();
	Entry &e = entries[id];
	e = Entry();
	e.style = memnew(ComputedStyle(p_style));
	e.refs = 1;
	return id;
}

int32_t StylePool::add(ComputedStyle &&p_style) {
	const int32_t id = _take_id();
	Entry &e = entries[id];
	e = Entry();
	e.style = memnew(ComputedStyle(std::move(p_style)));
	e.refs = 1;
	return id;
}

int32_t StylePool::add_donor(const ComputedStyle &p_style, uint64_t p_key) {
	const int32_t id = add(p_style);
	entries[id].refs = 0;
	entries[id].donor = true;
	entries[id].share_key = p_key;
	return id;
}

void StylePool::make_donor(int32_t p_slot, uint64_t p_key) {
	ERR_FAIL_COND(!has_slot(p_slot));
	entries[p_slot].donor = true;
	entries[p_slot].share_key = p_key;
}

void StylePool::drop_donor(int32_t p_slot) {
	if (!has_slot(p_slot) || !entries[p_slot].donor) {
		return;
	}
	Entry &e = entries[p_slot];
	e.donor = false;
	e.share_key = 0;
	if (e.refs == 0 && !e.parked) {
		e.parked = true;
		parked_ids.push_back(p_slot);
	}
}

int32_t StylePool::orphan_count() const {
	int32_t n = 0;
	for (const Entry &e : entries) {
		n += (e.style && e.donor && e.refs == 0) ? 1 : 0;
	}
	return n;
}

void StylePool::retain(int32_t p_slot) {
	ERR_FAIL_COND(!has_slot(p_slot) || entries[p_slot].parked);
	entries[p_slot].refs++;
}

void StylePool::release(int32_t p_slot) {
	ERR_FAIL_COND(!has_slot(p_slot));
	Entry &e = entries[p_slot];
	ERR_FAIL_COND(e.refs == 0);
	e.refs--;
	if (e.refs == 0 && !e.donor && !e.parked) {
		e.parked = true;
		parked_ids.push_back(p_slot);
	}
}

ComputedStyle &StylePool::write(int32_t p_slot) {
	Entry &e = entries[p_slot];
	DEV_ASSERT(e.refs <= 1 && !e.donor);
	return *e.style;
}

void StylePool::end_frame() {
	for (const int32_t id : parked_ids) {
		Entry &e = entries[id];
		if (e.parked && e.refs == 0 && !e.donor) {
			memdelete(e.style);
			e = Entry();
			free_ids.push_back(id);
		}
	}
	parked_ids.clear();
}

void StylePool::clear() {
	for (Entry &e : entries) {
		if (e.style) {
			memdelete(e.style);
		}
	}
	entries.clear();
	free_ids.clear();
	parked_ids.clear();
	epoch_value++;
}

void StylePool::move_all_to(StylePool &r_other) {
	r_other.clear();
	r_other.entries = std::move(entries);
	r_other.free_ids = std::move(free_ids);
	r_other.parked_ids = std::move(parked_ids);
	entries.clear();
	free_ids.clear();
	parked_ids.clear();
	epoch_value++;
}

// ---- Writes and moves ----

static void _log_move(StyleResult &p_result, NodeId p_node, const ComputedStyle *p_from) {
	if (p_result.moves.size() >= 65536) {
		// Nobody has taken the log for a long time: drop it, and a consumer behind it starts over.
		p_result.moves_base += p_result.moves.size();
		p_result.moves.clear();
	}
	StyleMove m;
	m.node = p_node;
	m.from = p_from;
	p_result.moves.push_back(m);
}

void StyleResult::move_to_slot(Dom &p_dom, NodeId p_node, int32_t p_slot) {
	Node &n = p_dom.get_mut(p_node);
	const int32_t old = n.style_index;
	if (old == p_slot) {
		return;
	}
	n.style_index = p_slot;
	if (old >= 0 && styles.has_slot(old)) {
		_log_move(*this, p_node, &styles[old]);
		styles.release(old);
	}
}

void StyleResult::drop_style(Dom &p_dom, NodeId p_node) {
	Node &n = p_dom.get_mut(p_node);
	const int32_t old = n.style_index;
	n.style_index = -1;
	if (old >= 0 && styles.has_slot(old)) {
		styles.release(old);
	}
}

ComputedStyle *StyleResult::writable(Dom &p_dom, NodeId p_node) {
	if (!p_dom.is_alive(p_node)) {
		return nullptr;
	}
	const int32_t slot = p_dom.get(p_node).style_index;
	if (!styles.has_slot(slot)) {
		return nullptr;
	}
	if (styles.refs(slot) <= 1 && !styles.is_donor(slot)) {
		return &styles.write(slot);
	}
	// Shared, or handed out by the sharing table: the element takes a copy of its own (with what the engine keeps per slot), the others
	// keep the slot as it is.
	const StylePool::Entry old = styles.entry(slot);
	const int32_t copy = styles.add(*old.style);
	styles.klass(copy) = old.klass;
	styles.keyword(copy) = old.keyword;
	styles.uses_customs(copy) = old.uses_customs;
	styles.reads_viewport(copy) = old.reads_viewport;
	move_to_slot(p_dom, p_node, copy);
	return &styles.write(copy);
}

void StyleResult::clear_styles(StylePool *r_keep_old) {
	if (r_keep_old) {
		styles.move_all_to(*r_keep_old);
	} else {
		styles.clear();
	}
	moves_base += moves.size();
	moves.clear();
}

void StyleResult::end_frame() {
	styles.end_frame();
	moves_base += moves.size();
	moves.clear();
}

const ComputedStyle *StyleResult::get(const Dom &p_dom, NodeId p_node) const {
	NodeId id = p_node;
	while (id != INVALID_NODE && p_dom.is_alive(id)) {
		const Node &n = p_dom.get(id);
		if (n.type == NODE_ELEMENT) {
			return styles.get_or_null(n.style_index);
		}
		id = n.parent;
	}
	return nullptr;
}

const ComputedStyle *StyleResult::viewport_style(const Dom &p_dom) const {
	const ComputedStyle *root = get(p_dom, p_dom.get_document_element());
	if (!root) {
		return nullptr;
	}
	const NodeId body = p_dom.get_body();
	if (body != INVALID_NODE) {
		const ComputedStyle *bs = get(p_dom, body);
		if (bs && bs->overflow_propagated) {
			return bs;
		}
	}
	return root;
}

const ComputedStyle *StyleResult::get_pseudo(NodeId p_element, PseudoElement p_which) const {
	const int32_t *idx = pseudo_index.getptr((uint64_t(p_element) << 8) | uint64_t(p_which));
	if (!idx || *idx < 0 || *idx >= pseudo_styles.size()) {
		return nullptr;
	}
	int32_t s = pseudo_styles[*idx].style_index;
	return styles.get_or_null(s);
}

void css_font_variant_features(const FontVariant &p_variant, Dictionary &r_features) {
	// font-variant-caps
	switch (p_variant.caps) {
		case 1:
			r_features["smcp"] = 1;
			break;
		case 2:
			r_features["smcp"] = 1;
			r_features["c2sc"] = 1;
			break;
		case 3:
			r_features["pcap"] = 1;
			break;
		case 4:
			r_features["pcap"] = 1;
			r_features["c2pc"] = 1;
			break;
		case 5:
			r_features["unic"] = 1;
			break;
		case 6:
			r_features["titl"] = 1;
			break;
		default:
			break;
	}
	// font-variant-position
	if (p_variant.position == 1) {
		r_features["subs"] = 1;
	} else if (p_variant.position == 2) {
		r_features["sups"] = 1;
	}
	// font-variant-ligatures: bits of css_keyword_tables.h's LIG_*.
	const uint16_t lig = p_variant.ligatures;
	if (lig & 1) { // none
		r_features["liga"] = 0;
		r_features["clig"] = 0;
		r_features["dlig"] = 0;
		r_features["hlig"] = 0;
		r_features["calt"] = 0;
	}
	if (lig & 2) {
		r_features["liga"] = 1;
		r_features["clig"] = 1;
	}
	if (lig & 4) {
		r_features["liga"] = 0;
		r_features["clig"] = 0;
	}
	if (lig & 8) {
		r_features["dlig"] = 1;
	}
	if (lig & 16) {
		r_features["dlig"] = 0;
	}
	if (lig & 32) {
		r_features["hlig"] = 1;
	}
	if (lig & 64) {
		r_features["hlig"] = 0;
	}
	if (lig & 128) {
		r_features["calt"] = 1;
	}
	if (lig & 256) {
		r_features["calt"] = 0;
	}
	// font-variant-numeric
	const uint16_t num = p_variant.numeric;
	static const char *const num_tags[8] = { "lnum", "onum", "pnum", "tnum", "frac", "afrc", "ordn", "zero" };
	for (int i = 0; i < 8; i++) {
		if (num & (1 << i)) {
			r_features[num_tags[i]] = 1;
		}
	}
	// font-variant-east-asian
	const uint16_t ea = p_variant.east_asian;
	static const char *const ea_tags[9] = { "jp78", "jp83", "jp90", "jp04", "smpl", "trad", "fwid", "pwid", "ruby" };
	for (int i = 0; i < 9; i++) {
		if (ea & (1 << i)) {
			r_features[ea_tags[i]] = 1;
		}
	}
}

} // namespace HtmlUI
