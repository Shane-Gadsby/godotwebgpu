/**************************************************************************/
/*  test_html_ui_canvas_inherit.h                                         */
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
#include "scene/resources/material.h"
#include "tests/test_macros.h"

#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/view/html_view.h"

// Task 643 (audit 34): the page is drawn into canvas items below the view's own. The canvas renderer inherits the visibility layer and the
// modulate down the item tree but not the light mask or the material, so the painter hands them on: the light mask to every item it makes, the
// material (the view's own, or its parent's with use_parent_material) to a canvas group that draws the page's own viewport. The pictures, on the three
// renderers, are checked by tests/canvas_inherit.

namespace TestHtmlUICanvasInherit {

using namespace HtmlUI;

static const char *PAGE = "<body style='margin:0'><div style='width:200px;height:100px;background:#c33'><p style='margin:0;color:#fff'>text</p>"
						  "<div style='width:60px;height:30px;border-radius:12px;overflow:hidden;background:#36c'><i style='display:block;height:50px;background:#fc0'></i></div></div></body>";

static HtmlView *make_view() {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string(PAGE);
	view->update_now();
	return view;
}

static Ref<ShaderMaterial> make_material() {
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type canvas_item;\nvoid fragment() { COLOR = vec4(COLOR.bgr, COLOR.a); }\n");
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(shader);
	return material;
}

TEST_CASE("[HtmlUI][CanvasInherit] the view's light mask reaches every item of the page") {
	HtmlView *view = make_view();
	CHECK(view->get_painter().get_item_count() > 1);
	CHECK(view->get_painter().count_stale_light_masks() == 0);

	view->set_light_mask(2);
	view->sync_canvas_item_state_for_test();
	CHECK(view->get_painter().get_light_mask() == 2);
	CHECK_MESSAGE(view->get_painter().count_stale_light_masks() == 0, "the items the page already has");

	// A page made after the mask was set (an element added, a rounded clip that becomes a group) makes items with the mask too.
	view->load_html_string(PAGE);
	view->update_now();
	CHECK(view->get_painter().get_item_count() > 1);
	CHECK_MESSAGE(view->get_painter().count_stale_light_masks() == 0, "the items it makes later");

	view->set_light_mask(1);
	view->sync_canvas_item_state_for_test();
	CHECK(view->get_painter().get_light_mask() == 1);
	CHECK(view->get_painter().count_stale_light_masks() == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][CanvasInherit] the view's material makes the page the picture of a viewport, drawn through a group that has it") {
	HtmlView *view = make_view();
	CHECK(!view->get_painter().is_root_group());
	int clip = 0, layer = 0, faded = 0, viewports = 0, shader_clips = 0, folded = 0;
	view->get_painter().count_groups(clip, layer, faded, viewports, shader_clips, folded);
	const int plain_groups = clip + layer + faded + viewports;

	Ref<ShaderMaterial> material = make_material();
	view->set_material(material);
	view->sync_canvas_item_state_for_test();
	view->update_now();
	CHECK(view->get_painter().get_page_material() == material->get_rid());
	CHECK(view->get_painter().is_root_group());
	view->get_painter().count_groups(clip, layer, faded, viewports, shader_clips, folded);
	// The page is a viewport of its own, drawn through a group: a rounded clip below it is a group, not a shader (it is not drawn in the world's space).
	CHECK_MESSAGE(clip + layer + faded + viewports == plain_groups + 2, "two groups more: the page's and its rounded clip");
	CHECK(shader_clips == 0);
	CHECK(view->get_painter().get_item_count() > 1);

	// Another material keeps the group.
	Ref<ShaderMaterial> other = make_material();
	view->set_material(other);
	view->sync_canvas_item_state_for_test();
	CHECK(view->get_painter().get_page_material() == other->get_rid());
	CHECK(view->get_painter().is_root_group());

	// No material: the page is plain again, with no offscreen pass.
	view->set_material(Ref<Material>());
	view->sync_canvas_item_state_for_test();
	view->update_now();
	CHECK(!view->get_painter().get_page_material().is_valid());
	CHECK(!view->get_painter().is_root_group());
	view->get_painter().count_groups(clip, layer, faded, viewports, shader_clips, folded);
	CHECK(clip + layer + faded + viewports == plain_groups);
	CHECK(view->get_painter().get_item_count() > 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][CanvasInherit] use_parent_material takes the material of the parent the way the renderer does") {
	Control *grand = memnew(Control);
	Control *parent = memnew(Control);
	grand->add_child(parent);
	HtmlView *view = make_view();
	parent->add_child(view);

	Ref<ShaderMaterial> material = make_material();
	parent->set_material(material);
	view->sync_canvas_item_state_for_test();
	CHECK_MESSAGE(!view->get_painter().get_page_material().is_valid(), "a view that does not use its parent's material has none");

	view->set_use_parent_material(true);
	view->sync_canvas_item_state_for_test();
	view->update_now();
	CHECK(view->get_painter().get_page_material() == material->get_rid());
	CHECK(view->get_painter().is_root_group());

	// The parent uses its own parent's: the chain is followed to the first one that does not.
	Ref<ShaderMaterial> top = make_material();
	grand->set_material(top);
	parent->set_use_parent_material(true);
	view->sync_canvas_item_state_for_test();
	CHECK(view->get_painter().get_page_material() == top->get_rid());

	// A parent with nothing to give gives nothing.
	grand->set_material(Ref<Material>());
	view->sync_canvas_item_state_for_test();
	view->update_now();
	CHECK(!view->get_painter().get_page_material().is_valid());
	CHECK(!view->get_painter().is_root_group());
	memdelete(grand);
}

} // namespace TestHtmlUICanvasInherit
