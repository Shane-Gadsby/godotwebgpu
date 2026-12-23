/**************************************************************************/
/*  test_html_ui_ambient.h                                                */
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

#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 717 (PNT-4, PNT-16): a rounded clip with only runs in it, and a filter of colour functions that cannot clamp, are drawn by the shader of the
// runs below them and make no canvas group. Each test is a count of the groups the retained tree holds, taken with the old way (the switch off) and
// the new in one process; the pictures are compared on the GPU by tests/gpu_paint.

namespace TestHtmlUIAmbient {

using namespace HtmlUI;

struct Groups {
	int clip = 0;
	int layer = 0;
	int faded = 0;
	int viewports = 0;
	int shader_clips = 0;
	int folded = 0;
};

static Groups groups_of(HtmlView *p_view) {
	Groups g;
	p_view->get_painter().count_groups(g.clip, g.layer, g.faded, g.viewports, g.shader_clips, g.folded);
	return g;
}

static HtmlView *make_view(const String &p_html, bool p_ambient, bool p_digest = false) {
	HtmlView *view = memnew(HtmlView);
	view->get_painter().set_record_digest(p_digest);
	view->get_painter().set_shader_clips(p_ambient);
	view->get_painter().set_fold_filters(p_ambient);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static const char *CLIP_PAGE = "<div id=c style='width:200px;height:120px;border-radius:24px;overflow:hidden;background:#246'>"
							   "<div id=r style='margin:12px;padding:8px;background:#fc0;color:#000'>a row of text</div>"
							   "<div style='margin:12px;height:40px;background:#08f'></div></div>";

TEST_CASE("[HtmlUI][Ambient] a rounded clip with only runs in it makes no canvas group (PNT-4)") {
	HtmlView *group = make_view(CLIP_PAGE, false);
	const Groups before = groups_of(group);
	CHECK_MESSAGE(before.clip == 1, "the switch off: the rounded clip is a canvas group, an offscreen pass in every frame");
	CHECK(before.shader_clips == 0);
	memdelete(group);

	HtmlView *shader = make_view(CLIP_PAGE, true);
	const Groups after = groups_of(shader);
	MESSAGE(vformat("canvas groups of a rounded clip: %d -> %d, clips drawn by shader %d", before.clip, after.clip, after.shader_clips));
	CHECK(after.clip == 0);
	CHECK(after.shader_clips == 1);
	CHECK(shader->get_painter().get_stats().shader_clips == 1);
	memdelete(shader);
}

TEST_CASE("[HtmlUI][Ambient] a clip that holds a layer of its own stays a group, and one that comes to hold it becomes one") {
	// A blur is a canvas group, and a group does not nest in the clip's shader: the clip keeps its group.
	HtmlView *view = make_view(CLIP_PAGE, true);
	CHECK(groups_of(view).shader_clips == 1);
	view->get_element_by_id("r")->set_style("filter", "blur(2px)");
	view->update_now();
	Groups g = groups_of(view);
	CHECK_MESSAGE(g.clip == 1, "the clip is a group again");
	CHECK(g.shader_clips == 0);
	view->get_element_by_id("r")->set_style("filter", "none");
	view->update_now();
	g = groups_of(view);
	CHECK_MESSAGE(g.clip == 0, "and a shader's again when the blur goes");
	CHECK(g.shader_clips == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Ambient] a clip drawn by shader is the same page, recorded in place or from nothing") {
	HtmlView *a = make_view(CLIP_PAGE, true, true);
	a->get_element_by_id("r")->set_style("background", "#0cf");
	a->update_now();
	a->get_element_by_id("c")->set_style("width", "220px");
	a->update_now();
	HtmlView *b = make_view(CLIP_PAGE, true, true);
	b->get_element_by_id("r")->set_style("background", "#0cf");
	b->get_element_by_id("c")->set_style("width", "220px");
	b->update_now();
	String error;
	CHECK_MESSAGE(a->get_painter().check_integrity(error), error);
	CHECK(groups_of(a).shader_clips == 1);
	CHECK(groups_of(b).shader_clips == 1);
	CHECK_MESSAGE(a->get_painter().get_recorded_digest() == b->get_painter().get_recorded_digest(), "what was recorded is the same");
	memdelete(a);
	memdelete(b);
}

TEST_CASE("[HtmlUI][Ambient] a clip whose view is not the painter's parent is a group (a transition's snapshot)") {
	HtmlView *view = make_view(CLIP_PAGE, true);
	CHECK(groups_of(view).shader_clips == 1);
	view->get_painter().set_world(Transform2D(), false);
	view->update_now();
	CHECK_MESSAGE(groups_of(view).clip == 0, "nothing is drawn until the next replay");
	view->get_element_by_id("r")->set_style("background", "#0cf");
	view->get_painter().set_world(Transform2D(), false);
	view->update_now(); // the view says the world is valid again at its replay
	CHECK(groups_of(view).shader_clips == 1);
	memdelete(view);
}

static const char *FILTER_PAGE = "<div id=f style='position:relative;width:160px;height:60px;background:#e23;color:#fff;padding:10px;box-sizing:border-box;filter:grayscale(1)'>disabled</div>";

TEST_CASE("[HtmlUI][Ambient] a filter of colour functions that cannot clamp makes no canvas group (PNT-16)") {
	HtmlView *group = make_view(FILTER_PAGE, false);
	const Groups before = groups_of(group);
	CHECK_MESSAGE(before.layer == 1, "the switch off: the filter is a canvas group");
	memdelete(group);
	HtmlView *shader = make_view(FILTER_PAGE, true);
	const Groups after = groups_of(shader);
	MESSAGE(vformat("canvas groups of a grayscale filter: %d -> %d, folded %d", before.layer, after.layer, after.folded));
	CHECK(after.layer == 0);
	CHECK(after.folded == 1);
	// What a group would clamp stays a group: brightness above 1 and a hue rotation leave the colour cube.
	const char *clamps[] = { "brightness(1.4)", "hue-rotate(90deg)", "sepia(1)", "saturate(2)", "grayscale(1) blur(1px)", "drop-shadow(2px 2px 0 #000)" };
	for (const char *f : clamps) {
		shader->get_element_by_id("f")->set_style("filter", f);
		shader->update_now();
		const Groups g = groups_of(shader);
		CHECK_MESSAGE(g.layer == 1, vformat("%s is a canvas group", f));
		CHECK_MESSAGE(g.folded == 0, vformat("%s is not folded", f));
	}
	const char *folds[] = { "brightness(0.5)", "grayscale(0.4)", "saturate(0.3)", "contrast(0.6)", "invert(1)", "grayscale(1) brightness(0.8)" };
	for (const char *f : folds) {
		shader->get_element_by_id("f")->set_style("filter", f);
		shader->update_now();
		const Groups g = groups_of(shader);
		CHECK_MESSAGE(g.layer == 0, vformat("%s needs no canvas group", f));
		CHECK_MESSAGE(g.folded == 1, vformat("%s is folded", f));
	}
	memdelete(shader);
}

TEST_CASE("[HtmlUI][Ambient] a folded filter that changes a number records nothing, and is the same page as one made from nothing") {
	HtmlView *a = make_view(FILTER_PAGE, true, true);
	a->get_element_by_id("f")->set_style("filter", "grayscale(0.5)");
	a->update_now();
	const int created = a->get_painter().get_stats().created;
	const bool full = a->get_painter().get_stats().full;
	a->get_element_by_id("f")->set_style("filter", "grayscale(0.6)");
	a->update_now();
	const int created_again = a->get_painter().get_stats().created;
	MESSAGE(vformat("items recorded: %d for the first change, %d for the next", created, created_again));
	CHECK(!full);
	CHECK_MESSAGE(created_again == 0, "a fade of the filter sends a matrix, not a canvas item");
	HtmlView *b = make_view(FILTER_PAGE, true, true);
	b->get_element_by_id("f")->set_style("filter", "grayscale(0.6)");
	b->update_now();
	CHECK(groups_of(a).folded == 1);
	CHECK(a->get_painter().get_recorded_digest() == b->get_painter().get_recorded_digest());
	String error;
	CHECK_MESSAGE(a->get_painter().check_integrity(error), error);
	// With the group the same change costs the same: nothing recorded either, so the count that tells the two apart is the groups.
	memdelete(a);
	memdelete(b);
}

} // namespace TestHtmlUIAmbient
