/**************************************************************************/
/*  test_html_ui_scale_ids.h                                              */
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

#include "core/math/random_pcg.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"

// get_element_by_id() (task 624): the index of ids is kept up to date by an insert, a removal and a change of id, not thrown away and
// walked again after each of them. A count of nodes walked to build it (Dom::get_id_index_walk_steps()), and the answers against a walk.

namespace TestHtmlUIScaleIds {

using namespace HtmlUI;

static String rows(int p_count) {
	String h = "<ul id='list'>";
	for (int i = 0; i < p_count; i++) {
		h += vformat("<li id='r%d'><span>x</span></li>", i);
	}
	return h + "</ul>";
}

// The first element in tree order with the id, found by walking the whole document: what the index must answer.
static NodeId walk_for_id(const Dom &p_dom, const String &p_id) {
	for (NodeId n = 0; n != INVALID_NODE; n = p_dom.next_in_tree_order(n, 0)) {
		const HtmlUI::Node &node = p_dom.get(n);
		if (node.type == NODE_ELEMENT && !node.id.is_empty() && String(node.id) == p_id) {
			return n;
		}
	}
	return INVALID_NODE;
}

static uint64_t walk_steps_for(int p_count) {
	Dom dom;
	html_parse_document("<html><body>" + rows(p_count) + "</body></html>", dom);
	const NodeId list = dom.get_element_by_id("list");
	CHECK(list != INVALID_NODE);
	// 40 edits, each followed by a question about the id of the node it touched, and about one far away.
	for (int i = 0; i < 40; i++) {
		const NodeId li = dom.create_element("li");
		dom.set_attribute(li, "id", vformat("n%d", i));
		dom.append_child(list, li);
		CHECK(dom.get_element_by_id(vformat("n%d", i)) == li);
		CHECK(dom.get_element_by_id("r5") != INVALID_NODE);
		dom.destroy_subtree(dom.get_element_by_id(vformat("r%d", i + 10)));
		CHECK(dom.get_element_by_id(vformat("r%d", i + 10)) == INVALID_NODE);
	}
	return dom.get_id_index_walk_steps();
}

TEST_CASE("[HtmlUI][Scale][Ids] an insert and a removal do not make the next get_element_by_id() walk the whole page again") {
	const uint64_t small = walk_steps_for(250);
	const uint64_t big = walk_steps_for(4000);
	// One walk to build the index: 16 times the nodes is 16 times the steps. A rebuild after every edit is 80 times more.
	CHECK_MESSAGE(big <= small * 20, "nodes walked for 250 rows ", (int)small, ", for 4000 ", (int)big);
	CHECK_MESSAGE(big < 4000 * 2 * 3, "about one walk of the page (8,000 nodes): ", (int)big);
}

TEST_CASE("[HtmlUI][Scale][Ids] duplicates, detached subtrees, a changed or removed id and a clear") {
	Dom dom;
	html_parse_document("<html><body><div id='a'><p id='x'></p></div><div id='b'><p id='x'></p></div></body></html>", dom);
	const NodeId first = dom.get(dom.get_element_by_id("a")).first_child;
	const NodeId second = dom.get(dom.get_element_by_id("b")).first_child;
	CHECK(dom.get_element_by_id("x") == first); // the first in tree order
	// The first leaves: the second answers. It comes back in front of it: the first again.
	dom.remove_child(first);
	CHECK(dom.get_element_by_id("x") == second);
	dom.insert_before(dom.get_element_by_id("b"), first, second);
	CHECK(dom.get_element_by_id("x") == first);
	// Moved after it, the order of the two is the other way round.
	dom.append_child(dom.get_element_by_id("b"), first);
	CHECK(dom.get_element_by_id("x") == second);
	// A subtree that is not in the document has no ids in it, whatever is added to it, and takes them along when it is attached.
	const NodeId box = dom.create_element("section");
	dom.set_attribute(box, "id", "box");
	const NodeId inner = dom.create_element("em");
	dom.set_attribute(inner, "id", "inner");
	dom.append_child(box, inner);
	CHECK(dom.get_element_by_id("box") == INVALID_NODE);
	CHECK(dom.get_element_by_id("inner") == INVALID_NODE);
	dom.append_child(dom.get_element_by_id("a"), box);
	CHECK(dom.get_element_by_id("box") == box);
	CHECK(dom.get_element_by_id("inner") == inner);
	const NodeId late = dom.create_element("em");
	dom.set_attribute(late, "id", "late");
	dom.append_child(box, late);
	CHECK(dom.get_element_by_id("late") == late);
	// A change of the id and the removal of the attribute.
	dom.set_attribute(inner, "id", "inner2");
	CHECK(dom.get_element_by_id("inner") == INVALID_NODE);
	CHECK(dom.get_element_by_id("inner2") == inner);
	dom.remove_attribute(inner, "id");
	CHECK(dom.get_element_by_id("inner2") == INVALID_NODE);
	dom.set_attribute(inner, "id", "late"); // a duplicate of a later one: tree order decides
	CHECK(dom.get_element_by_id("late") == inner);
	dom.destroy_subtree(inner);
	CHECK(dom.get_element_by_id("late") == late);
	// A detached subtree's id change is not seen until it is attached.
	dom.remove_child(box);
	dom.set_attribute(late, "id", "later");
	CHECK(dom.get_element_by_id("later") == INVALID_NODE);
	CHECK(dom.get_element_by_id("late") == INVALID_NODE);
	dom.append_child(dom.get_element_by_id("b"), box);
	CHECK(dom.get_element_by_id("later") == late);
	dom.clear();
	CHECK(dom.get_element_by_id("a") == INVALID_NODE);
	CHECK(dom.get_element_by_id("later") == INVALID_NODE);
}

// Random edits (inserts of small subtrees, moves, removals, destroys, id changes, ids repeated on purpose), the answers checked against a walk.
TEST_CASE("[HtmlUI][Scale][Ids] random edits: every answer is the first element with the id in tree order") {
	RandomPCG rng(6240);
	Dom dom;
	html_parse_document("<html><body><div id='root'></div></body></html>", dom);
	LocalVector<NodeId> made;
	const NodeId root = dom.get_element_by_id("root");
	made.push_back(root);
	auto pick_id = [&]() { return vformat("k%d", (int)(rng.rand() % 12)); };
	for (int step = 0; step < 600; step++) {
		const int op = rng.rand() % 6;
		const NodeId target = made[rng.rand() % made.size()];
		if (!dom.is_alive(target)) {
			continue;
		}
		if (op == 0 || op == 1) {
			const NodeId e = dom.create_element("div");
			if (rng.rand() % 4 != 0) {
				dom.set_attribute(e, "id", pick_id());
			}
			if (rng.rand() % 2 == 0) {
				const NodeId child = dom.create_element("span");
				dom.set_attribute(child, "id", pick_id());
				dom.append_child(e, child);
				made.push_back(child);
			}
			made.push_back(e);
			if (dom.get(target).type == NODE_ELEMENT) {
				const NodeId first = dom.get(target).first_child;
				dom.insert_before(target, e, (op == 1 && first != INVALID_NODE && first != e) ? first : INVALID_NODE);
			}
		} else if (op == 2 && target != root) {
			dom.remove_child(target);
		} else if (op == 3 && target != root && rng.rand() % 3 == 0) {
			dom.destroy_subtree(target);
		} else if (op == 4 && dom.get(target).type == NODE_ELEMENT) {
			if (rng.rand() % 3 == 0) {
				dom.remove_attribute(target, "id");
			} else {
				dom.set_attribute(target, "id", pick_id());
			}
		} else if (op == 5 && target != root) {
			// A move under another node that is not inside it.
			const NodeId to = made[rng.rand() % made.size()];
			if (dom.is_alive(to) && to != target && dom.get(to).type == NODE_ELEMENT && !dom.is_inclusive_ancestor(target, to)) {
				dom.append_child(to, target);
			}
		}
		for (int k = 0; k < 12; k += 5) {
			const String id = vformat("k%d", k);
			CHECK_MESSAGE(dom.get_element_by_id(StringName(id)) == walk_for_id(dom, id), "step ", step, " id ", id);
		}
		if (step % 25 == 0) {
			for (int k = 0; k < 12; k++) {
				const String id = vformat("k%d", k);
				CHECK_MESSAGE(dom.get_element_by_id(StringName(id)) == walk_for_id(dom, id), "step ", step, " id ", id);
			}
		}
	}
}

} // namespace TestHtmlUIScaleIds
