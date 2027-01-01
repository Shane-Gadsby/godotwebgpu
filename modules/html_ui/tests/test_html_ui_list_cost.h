/**************************************************************************/
/*  test_html_ui_list_cost.h                                              */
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

#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_paint_chunks.h"
#include "modules/html_ui/view/html_binding.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 724: a list in which one row changed costs one row. Counts, never times: bindings looked at and tested, expressions parsed, keys hashed,
// nodes walked, then what the page does with the change (elements restyled, boxes laid out, ops and chunks built). Every step is also held
// against a view that has no paint cache (the display list must be the same) and, in the fuzz, against a page made from the model from scratch.

namespace TestHtmlUIListCost {

using namespace HtmlUI;

static const char *LIST_CSS = "body{margin:0;font:12px sans-serif}#l{width:400px}.row{height:20px;display:flex;gap:4px;background:#234;color:#eee}.row.hot{background:#a33}.row b{width:80px}.row i{width:40px}";

// Six bindings in a row (a class, an attribute, a style, two texts and an interpolation), two of them expressions that are parsed.
static const char *LIST_ROW = "<template bind:for='r in rows' bind:key='r.id'><div class='row' bind:class.hot='r.hp > 50' bind:attr.title='r.tag' bind:style.width='r.w'><b bind:text='r.name'></b><i bind:text='r.hp + 1'></i><span>{{ r.tag }}</span></div></template>";

static Dictionary make_row(int p_id) {
	Dictionary d;
	d["id"] = p_id;
	d["name"] = vformat("row %d", p_id);
	d["hp"] = 10 + (p_id * 7) % 90;
	d["tag"] = vformat("t%d", p_id);
	d["w"] = 300 + (p_id % 5);
	return d;
}

static HtmlView *make_list_view(const String &p_body, const Variant &p_model, bool p_paint_cache) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(420, 300));
	view->get_paint_cache_mut().enabled = p_paint_cache;
	view->add_stylesheet_string(LIST_CSS);
	view->set_model(p_model);
	view->load_html_string(p_body);
	view->update_now();
	return view;
}

struct Snapshot {
	int64_t evaluations = 0, key_evaluations = 0, candidates = 0, dep_tests = 0, parses = 0, hashes = 0, rows_created = 0, rows_removed = 0, rows_moved = 0;
	int64_t visits = 0, splits = 0;
};

static Snapshot snap(HtmlView *p_view) {
	const Dictionary b = p_view->get_binding_stats();
	Snapshot s;
	s.evaluations = b["evaluations"];
	s.key_evaluations = b["key_evaluations"];
	s.candidates = b["candidates"];
	s.dep_tests = b["dep_tests"];
	s.parses = b["parses"];
	s.hashes = b["reconcile_hashes"];
	s.rows_created = b["rows_created"];
	s.rows_removed = b["rows_removed"];
	s.rows_moved = b["rows_moved"];
	s.visits = (int64_t)p_view->get_dom().get_subtree_visits();
	s.splits = (int64_t)Dom::get_class_split_count();
	return s;
}

static Snapshot operator-(const Snapshot &p_a, const Snapshot &p_b) {
	Snapshot s;
	s.evaluations = p_a.evaluations - p_b.evaluations;
	s.key_evaluations = p_a.key_evaluations - p_b.key_evaluations;
	s.candidates = p_a.candidates - p_b.candidates;
	s.dep_tests = p_a.dep_tests - p_b.dep_tests;
	s.parses = p_a.parses - p_b.parses;
	s.hashes = p_a.hashes - p_b.hashes;
	s.rows_created = p_a.rows_created - p_b.rows_created;
	s.rows_removed = p_a.rows_removed - p_b.rows_removed;
	s.rows_moved = p_a.rows_moved - p_b.rows_moved;
	s.visits = p_a.visits - p_b.visits;
	s.splits = p_a.splits - p_b.splits;
	return s;
}

struct StepCost {
	Snapshot bind;
	int64_t restyled = 0;
	int64_t relaid = 0;
	int64_t chunks = 0;
	int64_t ops = 0;
	String describe() const {
		return vformat("evaluations %d, candidates %d, dep tests %d, parses %d, key hashes %d, key evaluations %d, rows made %d removed %d moved %d, node visits %d, class splits %d | restyled %d, relaid %d, chunks %d, ops %d",
				bind.evaluations, bind.candidates, bind.dep_tests, bind.parses, bind.hashes, bind.key_evaluations, bind.rows_created, bind.rows_removed, bind.rows_moved, bind.visits, bind.splits, restyled, relaid, chunks, ops);
	}
};

// A page with a list in it: a view with a paint cache (the one that is counted), one with none (the reference), both on the same model.
struct ListPage {
	Dictionary model;
	Array rows;
	HtmlView *inc = nullptr;
	HtmlView *fresh = nullptr;
	ListPage(int p_rows, const String &p_extra_body = String()) {
		for (int i = 0; i < p_rows; i++) {
			rows.push_back(make_row(i));
		}
		model["rows"] = rows;
		const String body = "<div id='l'>" + String(LIST_ROW) + "</div>" + p_extra_body;
		inc = make_list_view(body, model, true);
		fresh = make_list_view(body, model, false);
	}
	~ListPage() {
		memdelete(fresh);
		memdelete(inc);
	}
	// What the page does for one change: the same call on both views, one update each, then the counts of the first.
	StepCost step(const String &p_label, const std::function<void(HtmlView *)> &p_notify) {
		const Snapshot before = snap(inc);
		p_notify(inc);
		p_notify(fresh);
		inc->update_now();
		fresh->update_now();
		StepCost c;
		c.bind = snap(inc) - before;
		const Dictionary u = inc->get_update_stats();
		c.restyled = u["restyled_elements"];
		c.relaid = u["relaid_boxes"];
		c.chunks = inc->get_paint_cache().chunks_rebuilt;
		c.ops = inc->get_paint_cache().ops_rebuilt;
		TestHtmlUIPaintChunks::check_equiv(inc, fresh, p_label);
		CHECK_MESSAGE(inc->query_selector("#l")->get_inner_html() == fresh->query_selector("#l")->get_inner_html(), p_label, ": the rows differ from the reference view's");
		MESSAGE(p_label, ": ", c.describe());
		return c;
	}
};

TEST_CASE("[HtmlUI][Binding][Perf][Counts][Lists] a change to one field of one row of 2,000 costs the bindings of that row") {
	for (int old = 1; old >= 0; old--) {
		ViewBindings::test_old_lists = old == 1;
		{
			ListPage page(2000);
			const String way = old ? String("the old way") : String("now");
			MESSAGE(way, ": the page has ", int64_t(page.inc->get_binding_stats()["bindings"]), " bindings, ", int64_t(page.inc->get_update_stats()["boxes"]), " boxes");
			const StepCost near_row = page.step(vformat("[old=%d] a name changes in row 5", old), [&](HtmlView *v) {
				Dictionary d = page.rows[5];
				d["name"] = "renamed";
				v->notify_changed("rows.5.name");
			});
			const StepCost far_row = page.step(vformat("[old=%d] a hit point value changes in row 1500, out of sight", old), [&](HtmlView *v) {
				Dictionary d = page.rows[1500];
				d["hp"] = 77;
				v->notify_changed("rows[1500].hp");
			});
			if (old == 0) {
				CHECK_MESSAGE(near_row.bind.evaluations == 1, "evaluations: ", near_row.bind.evaluations);
				CHECK_MESSAGE(near_row.bind.candidates <= 8, "bindings looked at (the six of the row and the list's own): ", near_row.bind.candidates);
				CHECK_MESSAGE(near_row.bind.dep_tests <= 8, "dependencies tested: ", near_row.bind.dep_tests);
				CHECK_MESSAGE(far_row.bind.evaluations == 2, "evaluations of hp (the class and the number): ", far_row.bind.evaluations);
				CHECK_MESSAGE(far_row.bind.candidates <= 8, "bindings looked at: ", far_row.bind.candidates);
				CHECK_MESSAGE(far_row.bind.dep_tests <= 8, "dependencies tested: ", far_row.bind.dep_tests);
				CHECK_MESSAGE(near_row.restyled <= 3, "restyled: ", near_row.restyled);
				CHECK_MESSAGE(near_row.relaid <= 6, "relaid: ", near_row.relaid);
			} else {
				// Proof that the counts can fail: every binding of every row was a candidate.
				CHECK_MESSAGE(near_row.bind.candidates >= 12000, "the old way looked at ", near_row.bind.candidates);
			}
		}
		ViewBindings::test_old_lists = false;
	}
}

TEST_CASE("[HtmlUI][Binding][Perf][Counts][Lists] a row that comes, goes or moves in a list of 2,000 costs that row, however the list is told") {
	int64_t old_evaluations = 0;
	int64_t old_hashes = 0;
	int64_t old_visits = 0;
	int64_t old_parses = 0;
	for (int old = 1; old >= 0; old--) {
		ViewBindings::test_old_lists = old == 1;
		{
			ListPage page(2000, "<p id='n' bind:text='rows.size()'></p>");
			CHECK(page.inc->get_element_by_id("n")->get_text_content() == "2000");
			const int64_t parses_to_load = int64_t(page.inc->get_binding_stats()["parses"]);
			const String way = old ? String("the old way") : String("now");
			MESSAGE(way, ": ", parses_to_load, " expressions parsed to load the page");
			if (old == 0) {
				CHECK_MESSAGE(parses_to_load <= 6, "expressions parsed to load 2,000 rows: ", parses_to_load);
			} else {
				CHECK_MESSAGE(parses_to_load >= 4000, "the old way parsed ", parses_to_load);
			}
			const StepCost append = page.step(vformat("[old=%d] a row is added at the end (notify_list_changed)", old), [&](HtmlView *v) {
				if (v == page.inc) {
					page.rows.push_back(make_row(5000));
				}
				v->notify_list_changed("rows");
			});
			CHECK(page.inc->get_element_by_id("n")->get_text_content() == "2001");
			const StepCost insert = page.step(vformat("[old=%d] a row is added in the middle", old), [&](HtmlView *v) {
				if (v == page.inc) {
					page.rows.insert(1000, make_row(5001));
				}
				v->notify_list_changed("rows");
			});
			const StepCost remove = page.step(vformat("[old=%d] a row is taken out of the middle", old), [&](HtmlView *v) {
				if (v == page.inc) {
					page.rows.remove_at(700);
				}
				v->notify_list_changed("rows");
			});
			const StepCost front = page.step(vformat("[old=%d] a row is added at the front", old), [&](HtmlView *v) {
				if (v == page.inc) {
					page.rows.insert(0, make_row(5002));
				}
				v->notify_list_changed("rows");
			});
			const StepCost told_the_old_way = page.step(vformat("[old=%d] a row is added at the end and the list is told with notify_changed", old), [&](HtmlView *v) {
				if (v == page.inc) {
					page.rows.push_back(make_row(5003));
				}
				v->notify_changed("rows");
			});
			CHECK(page.inc->get_element_by_id("n")->get_text_content() == "2003");
			if (old == 0) {
				for (const StepCost *c : { &append, &insert, &remove, &front }) {
					CHECK_MESSAGE(c->bind.evaluations <= 8, "evaluations: ", c->bind.evaluations);
					CHECK_MESSAGE(c->bind.candidates <= 12, "bindings looked at: ", c->bind.candidates);
					CHECK_MESSAGE(c->bind.parses == 0, "expressions parsed: ", c->bind.parses);
					CHECK_MESSAGE(c->bind.hashes <= 12, "keys hashed: ", c->bind.hashes);
				}
				CHECK_MESSAGE(append.bind.rows_created == 1, "rows made: ", append.bind.rows_created);
				CHECK_MESSAGE(insert.bind.rows_moved == 0, "rows moved by an insert: ", insert.bind.rows_moved);
				CHECK_MESSAGE(append.bind.visits <= 16, "nodes the dirty marking walked for one row, in both views: ", append.bind.visits);
				CHECK_MESSAGE(append.bind.splits <= 2, "class values split for one row: ", append.bind.splits);
				// Told the old way, the list may have changed anywhere in the rows: they are all asked, as they were.
				CHECK_MESSAGE(told_the_old_way.bind.evaluations >= 12000, "evaluations when told with notify_changed: ", told_the_old_way.bind.evaluations);
				CHECK_MESSAGE(append.relaid <= 40, "boxes laid out for one row: ", append.relaid);
			} else {
				old_evaluations = append.bind.evaluations;
				old_hashes = append.bind.hashes;
				old_visits = append.bind.visits;
				old_parses = append.bind.parses;
			}
		}
		ViewBindings::test_old_lists = false;
	}
	// Proof that the counts can fail: the old way did all of this for one new row.
	CHECK_MESSAGE(old_evaluations >= 12000, "the old way evaluated ", old_evaluations);
	CHECK_MESSAGE(old_hashes >= 6000, "the old way hashed ", old_hashes);
	CHECK_MESSAGE(old_visits >= 20, "the old way walked ", old_visits);
	CHECK_MESSAGE(old_parses >= 2, "the old way parsed ", old_parses);
}

// The rows of a list a page keeps changing, told in every way a script can: the page after each change is the page a fresh view makes of the
// same model. Nested lists, an unkeyed list, a reader of the index and of a position, and the whole list (`rows.size()`).
static const char *FUZZ_BODY = "<div id='L'><template bind:for='r, i in rows' bind:key='r.id'><div class='row' bind:class.hot='r.hp > 50' bind:attr.title='r.name'><b bind:text='r.name'></b><em bind:text='str(i) + \":\" + str(index)'></em>"
							   "<ul><template bind:for='t in r.tags'><li bind:text='t + r.name'></li></template></ul></div></template></div>"
							   "<p id='first' bind:text='rows.size() > 0 ? rows[0].name + str(rows.size()) : \"none\"'></p>"
							   "<div id='U'><template bind:for='u in plain'><span bind:text='u'></span></template></div>";

static String fuzz_signature(HtmlView *p_view) {
	return p_view->query_selector("#L")->get_inner_html() + "|" + p_view->query_selector("#first")->get_inner_html() + "|" + p_view->query_selector("#U")->get_inner_html();
}

TEST_CASE("[HtmlUI][Binding][Lists] a list told in any way it can be is the list a fresh view makes of the same model") {
	for (int old = 0; old < 2; old++) {
		ViewBindings::test_old_lists = old == 1;
		Dictionary model;
		Array rows;
		Array plain;
		int next_id = 0;
		const auto make = [&]() {
			Dictionary d;
			d["id"] = next_id;
			d["name"] = vformat("n%d", next_id);
			d["hp"] = (next_id * 37) % 100;
			Array tags;
			for (int t = 0; t < next_id % 3; t++) {
				tags.push_back(vformat("g%d", t));
			}
			d["tags"] = tags;
			next_id++;
			return d;
		};
		for (int i = 0; i < 12; i++) {
			rows.push_back(make());
		}
		for (int i = 0; i < 4; i++) {
			plain.push_back(vformat("u%d", i));
		}
		model["rows"] = rows;
		model["plain"] = plain;
		HtmlView *view = make_list_view(FUZZ_BODY, model, false);
		uint32_t seed = 12345u;
		const auto rnd = [&](int p_n) {
			seed = seed * 1664525u + 1013904223u;
			return (int)((seed >> 8) % (uint32_t)p_n);
		};
		for (int step = 0; step < 160; step++) {
			String what;
			const int op = rnd(11);
			const int n = rows.size();
			const bool membership_call = rnd(2) == 0;
			if (op == 0 && n > 0) {
				const int i = rnd(n);
				Dictionary d = rows[i];
				d["name"] = vformat("m%d_%d", step, i);
				view->notify_changed(vformat("rows[%d].name", i));
				what = "a name";
			} else if (op == 1 && n > 0) {
				const int i = rnd(n);
				Dictionary d = rows[i];
				Array tags = d["tags"];
				tags.push_back(vformat("x%d", step));
				view->notify_changed(vformat("rows[%d].tags", i));
				what = "a tag comes";
			} else if (op == 2 && n > 0) {
				const int i = rnd(n);
				Dictionary d = rows[i];
				Array tags = d["tags"];
				if (!tags.is_empty()) {
					const int j = rnd(tags.size());
					tags[j] = vformat("y%d", step);
					view->notify_changed(vformat("rows[%d].tags[%d]", i, j));
				}
				what = "a tag is rewritten";
			} else if (op == 3) {
				rows.push_back(make());
				membership_call ? view->notify_list_changed("rows") : view->notify_changed("rows");
				what = "append";
			} else if (op == 4) {
				rows.insert(rnd(n + 1), make());
				membership_call ? view->notify_list_changed("rows") : view->notify_changed("rows");
				what = "insert";
			} else if (op == 5 && n > 1) {
				rows.remove_at(rnd(n));
				membership_call ? view->notify_list_changed("rows") : view->notify_changed("rows");
				what = "remove";
			} else if (op == 6 && n > 1) {
				const int a = rnd(n);
				const int b = rnd(n);
				const Variant t = rows[a];
				rows[a] = rows[b];
				rows[b] = t;
				membership_call ? view->notify_list_changed("rows") : view->notify_changed("rows");
				what = "swap";
			} else if (op == 7 && n > 2) {
				const int a = rnd(n);
				const Variant t = rows[a];
				rows.remove_at(a);
				rows.insert(rnd(n), t);
				membership_call ? view->notify_list_changed("rows") : view->notify_changed("rows");
				what = "move";
			} else if (op == 8) {
				plain.insert(rnd(plain.size() + 1), vformat("p%d", step));
				view->notify_changed("plain");
				what = "unkeyed insert";
			} else if (op == 9 && plain.size() > 0) {
				plain.remove_at(rnd(plain.size()));
				view->notify_changed("plain");
				what = "unkeyed remove";
			} else if (op == 10 && n > 0) {
				const int i = rnd(n);
				Dictionary d = rows[i];
				d["hp"] = rnd(100);
				view->notify_changed(vformat("rows[%d].hp", i));
				what = "hit points";
			} else {
				continue;
			}
			view->update_now();
			HtmlView *fresh = make_list_view(FUZZ_BODY, model, false);
			CHECK_MESSAGE(fuzz_signature(view) == fuzz_signature(fresh), vformat("old=%d step %d (%s) differs from a fresh view", old, step, what));
			memdelete(fresh);
		}
		memdelete(view);
		ViewBindings::test_old_lists = false;
	}
}

// DOM-5: a row is copied by the DOM itself (one walk, no per-call bookkeeping). What it copies is what the calls copied: the attributes in their
// order, the id, the classes, the text, a comment left out, and an image's src.
TEST_CASE("[HtmlUI][Binding][Lists] a row cloned by the DOM is the row cloned by its calls") {
	const String png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAwAAAAMCAYAAABWdVznAAAAJklEQVR4nGNkYGD4z0ACYCJFMX00sGARY0Tjo/hxEPqBkWHoxwMAiWwDF2pfmbUAAAAASUVORK5CYII=";
	const String body = "<div id='L'><template bind:for='r in rows' bind:key='r.id'><div class='x y' data-k='v' style='color:red;width:10px' bind:attr.title='r.name'><!-- a comment -->"
						"<img src='" +
			png + "' alt='a'><span class='z' id='in'>text <b>bold</b> {{ r.name }}</span><input value='v' disabled><p>one</p><p>two</p></div></template></div>";
	String html[2];
	String computed[2];
	for (int old = 0; old < 2; old++) {
		ViewBindings::test_old_lists = old == 1;
		Dictionary model;
		Array rows;
		for (int i = 0; i < 5; i++) {
			rows.push_back(make_row(i));
		}
		model["rows"] = rows;
		HtmlView *view = make_list_view(body, model, false);
		rows.push_back(make_row(9));
		view->notify_list_changed("rows");
		view->update_now();
		html[old] = view->query_selector("#L")->get_inner_html();
		computed[old] = vformat("%d %d %d", view->query_selector_all(".z").size(), view->query_selector_all("p").size(), view->query_selector_all("img").size());
		memdelete(view);
		ViewBindings::test_old_lists = false;
	}
	CHECK(html[0] == html[1]);
	CHECK(computed[0] == computed[1]);
	CHECK_MESSAGE(computed[0] == "6 12 6", "what a clone holds: ", computed[0]);
}

} // namespace TestHtmlUIListCost
