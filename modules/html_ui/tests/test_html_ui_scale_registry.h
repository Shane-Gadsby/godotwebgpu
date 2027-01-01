/**************************************************************************/
/*  test_html_ui_scale_registry.h                                         */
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

#include "scene/gui/control.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The whole-page walks of the view (task 624): a page that has a slot, an input prompt or a <video controls> is not walked from end to end
// by each change to find them. A count of nodes visited by those scans (Dom::get_page_walk_steps()), never a time.

namespace TestHtmlUIScaleRegistry {

using namespace HtmlUI;

static String rows(int p_count) {
	String h;
	for (int i = 0; i < p_count; i++) {
		h += vformat("<div class='row' id='r%d'><span>%d</span><b></b></div>", i, i);
	}
	return h;
}

static uint64_t walk_steps_for(int p_rows, const String &p_special) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(rows(p_rows) + p_special);
	view->update_now();
	const uint64_t before = view->get_dom().get_page_walk_steps();
	for (int i = 0; i < 20; i++) {
		view->get_element_by_id("r3")->set_attribute("style", vformat("width: %dpx", 100 + i));
		view->update_now();
	}
	const uint64_t steps = view->get_dom().get_page_walk_steps() - before;
	memdelete(view);
	return steps;
}

static Vector<NodeId> registry_of(const Dom &p_dom, Dom::RegistryKind p_kind) {
	Vector<NodeId> out;
	for (NodeId n : p_dom.get_registry(p_kind)) {
		out.push_back(n);
	}
	return out;
}

// The registry against a walk of the document, which is what it replaces.
static Vector<NodeId> walk_for_registry(const Dom &p_dom, Dom::RegistryKind p_kind) {
	Vector<NodeId> out;
	for (NodeId n = p_dom.next_in_tree_order(0, 0); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, 0)) {
		const HtmlUI::Node &node = p_dom.get(n);
		if (node.type != NODE_ELEMENT) {
			continue;
		}
		const bool media = node.tag == "godot-slot" || node.tag == "video" || node.tag == "iframe" || node.tag == "lottie" || node.media_candidate;
		if ((p_kind == Dom::REGISTRY_MEDIA_SLOT && media) || (p_kind == Dom::REGISTRY_PROMPT && node.tag == "godot-input")) {
			out.push_back(n);
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][Scale][Registry] the registries list what is in the document, in tree order, and follow inserts, removals and moves") {
	Dom dom;
	html_parse_document("<html><body><div id='a'><godot-slot name='s1'></godot-slot></div><p id='b'><godot-input action='x'></godot-input></p></body></html>", dom);
	const NodeId a = dom.get_element_by_id("a");
	const NodeId b = dom.get_element_by_id("b");
	const NodeId slot1 = dom.get(a).first_child;
	const NodeId prompt1 = dom.get(b).first_child;
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT) == walk_for_registry(dom, Dom::REGISTRY_MEDIA_SLOT));
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == 1);
	CHECK(registry_of(dom, Dom::REGISTRY_PROMPT).size() == 1);
	// A slot added after, one before, and a video: tree order, not the order they were made in.
	const NodeId slot2 = dom.create_element("godot-slot");
	dom.append_child(b, slot2);
	const NodeId video = dom.create_element("video");
	dom.insert_before(a, video, slot1);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT) == walk_for_registry(dom, Dom::REGISTRY_MEDIA_SLOT));
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == 3);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT)[0] == video);
	// One that is not in the document is not listed, and is when it comes in, with what it holds.
	const NodeId box = dom.create_element("section");
	const NodeId inner = dom.create_element("lottie");
	dom.append_child(box, inner);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == 3);
	dom.append_child(a, box);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT) == walk_for_registry(dom, Dom::REGISTRY_MEDIA_SLOT));
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == 4);
	// A move and a removal.
	dom.append_child(b, slot1);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT) == walk_for_registry(dom, Dom::REGISTRY_MEDIA_SLOT));
	dom.remove_child(box);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == 3);
	dom.destroy_subtree(slot2);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT) == walk_for_registry(dom, Dom::REGISTRY_MEDIA_SLOT));
	// Prompts.
	const NodeId prompt2 = dom.create_element("godot-input");
	dom.insert_before(b, prompt2, prompt1);
	CHECK(registry_of(dom, Dom::REGISTRY_PROMPT) == walk_for_registry(dom, Dom::REGISTRY_PROMPT));
	CHECK(registry_of(dom, Dom::REGISTRY_PROMPT)[0] == prompt2);
	dom.destroy_subtree(prompt1);
	CHECK(registry_of(dom, Dom::REGISTRY_PROMPT).size() == 1);
	// An <img> that names an animation is listed from then on, even when it names something else later.
	const NodeId img = dom.create_element("img");
	dom.append_child(a, img);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT) == walk_for_registry(dom, Dom::REGISTRY_MEDIA_SLOT));
	const int before = registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size();
	dom.set_attribute(img, "src", "a.png");
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == before);
	dom.set_attribute(img, "src", "anim.JSON?x=1");
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == before + 1);
	dom.set_attribute(img, "src", "a.png");
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == before + 1);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT) == walk_for_registry(dom, Dom::REGISTRY_MEDIA_SLOT));
	// Videos: every one alive, in or out of the document, by node index.
	const NodeId loose = dom.create_element("video");
	LocalVector<NodeId> videos;
	dom.get_video_nodes(videos);
	CHECK(videos.size() == 2);
	CHECK(videos.has(video));
	CHECK(videos.has(loose));
	dom.destroy_subtree(video);
	dom.get_video_nodes(videos);
	CHECK(videos.size() == 1);
	CHECK(videos[0] == loose);
	dom.clear();
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).is_empty());
}

TEST_CASE("[HtmlUI][Scale][Registry] an edit that adds or removes no slot, prompt or video leaves the registries alone, with no walk") {
	Dom dom;
	html_parse_document("<html><body><div id='a'><godot-slot name='s1'></godot-slot><godot-input action='x'></godot-input></div><ul id='u'></ul></body></html>", dom);
	CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == 1);
	CHECK(registry_of(dom, Dom::REGISTRY_PROMPT).size() == 1);
	const uint64_t before = dom.get_page_walk_steps();
	const NodeId list = dom.get_element_by_id("u");
	for (int i = 0; i < 300; i++) {
		const NodeId li = dom.create_element("li");
		dom.append_child(li, dom.create_element("span"));
		dom.append_child(list, li);
		CHECK(registry_of(dom, Dom::REGISTRY_MEDIA_SLOT).size() == 1);
		CHECK(registry_of(dom, Dom::REGISTRY_PROMPT).size() == 1);
		if (i % 3 == 0) {
			dom.destroy_subtree(dom.get(list).first_child);
		}
	}
	// What the edits walked is the subtrees they added and took out (two nodes each), never the page.
	CHECK_MESSAGE(dom.get_page_walk_steps() - before < 300 * 2 * 3, "nodes walked ", (int)(dom.get_page_walk_steps() - before));
}

// A Control in a slot is put where the slot is (8 px down: the margin of the body), from the registry, as it was by the walk: after the page grew above the slot, after a
// second slot came in, and hidden when the slot went.
TEST_CASE("[HtmlUI][Scale][Registry] a Control is placed in its godot-slot as the page changes around it") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 600));
	Control *c = memnew(Control);
	c->set_name("c");
	view->add_child(c);
	Control *d = memnew(Control);
	d->set_name("d");
	view->add_child(d);
	view->load_html_string("<div id='top' style='height: 40px'></div><godot-slot id='s1' name='c' style='display: block; width: 100px; height: 50px'></godot-slot>");
	view->update_now();
	CHECK(c->get_size() == Size2(100, 50));
	CHECK(c->get_position().y == doctest::Approx(48.0));
	CHECK(c->is_visible());
	CHECK_FALSE(d->is_visible()); // no slot names it
	view->get_element_by_id("top")->set_attribute("style", "height: 90px");
	view->update_now();
	CHECK(c->get_position().y == doctest::Approx(98.0));
	// A second slot comes in, from markup added to the page.
	view->get_element_by_id("top")->set_inner_html("<godot-slot name='d' style='display: block; width: 30px; height: 20px'></godot-slot>");
	view->update_now();
	CHECK(d->is_visible());
	CHECK(d->get_size() == Size2(30, 20));
	CHECK(d->get_position().y == doctest::Approx(8.0));
	CHECK(c->get_position().y == doctest::Approx(98.0));
	// And the first one goes.
	view->get_element_by_id("s1")->set_attribute("style", "display: none");
	view->update_now();
	CHECK_FALSE(c->is_visible());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Scale][Registry] a godot-slot is found without a walk of the page on each change") {
	const uint64_t small = walk_steps_for(250, "<godot-slot name='s'></godot-slot>");
	const uint64_t big = walk_steps_for(4000, "<godot-slot name='s'></godot-slot>");
	CHECK_MESSAGE(big <= (small < 50 ? 50 : small) * 2, "nodes walked by 20 edits of a page of 250 rows ", (int)small, ", of 4000 rows ", (int)big);
}

TEST_CASE("[HtmlUI][Scale][Registry] an input prompt is found without a walk of the page on each change") {
	const uint64_t small = walk_steps_for(250, "<godot-input action='ui_accept'></godot-input>");
	const uint64_t big = walk_steps_for(4000, "<godot-input action='ui_accept'></godot-input>");
	CHECK_MESSAGE(big <= (small < 50 ? 50 : small) * 2, "nodes walked by 20 edits of a page of 250 rows ", (int)small, ", of 4000 rows ", (int)big);
}

TEST_CASE("[HtmlUI][Scale][Registry] a <video controls> is found without a walk of the page on each change") {
	const uint64_t small = walk_steps_for(250, "<video controls></video>");
	const uint64_t big = walk_steps_for(4000, "<video controls></video>");
	CHECK_MESSAGE(big <= (small < 50 ? 50 : small) * 2, "nodes walked by 20 edits of a page of 250 rows ", (int)small, ", of 4000 rows ", (int)big);
}

} // namespace TestHtmlUIScaleRegistry
