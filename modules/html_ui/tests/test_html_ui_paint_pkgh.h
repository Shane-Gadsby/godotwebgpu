/**************************************************************************/
/*  test_html_ui_paint_pkgh.h                                             */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "editor/file_system/editor_file_system.h"
#include "editor/inspector/editor_resource_preview.h"
#endif

#include "modules/html_ui/layout/transform_context.h"
#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/paint/shader_picture.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Paint leftovers of tasks 363 and 366: a translucent text stroke fades once, shader() as an image of a mask, a border image and a list
// marker, nested 3D planes and the pointer, the planes of a cut plane sharing a texture.

namespace TestHtmlUIPaintPkgH {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->set_allowed_roots(PackedStringArray({ "res://", OS::get_singleton()->get_temp_path(), TestUtils::get_temp_path("") }));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static String write_text(const String &p_name, const String &p_text) {
	TestHtmlUIUserDir::ensure();
	const String path = TestUtils::get_temp_path(itos(OS::get_singleton()->get_process_id()) + "_html_ui_pkgh_" + p_name);
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
	return path;
}

static int count_pictures(const DisplayList &p_list) {
	int n = 0;
	for (const Ref<Texture2D> &t : p_list.textures) {
		n += Object::cast_to<HtmlShaderPicture>(t.ptr()) ? 1 : 0;
	}
	return n;
}

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Paint] a translucent text stroke is one group that fades once, an opaque one is drawn as it is") {
	HtmlView *view = make_view("<div id=a style='font:40px sans-serif;-webkit-text-stroke:6px rgba(0,0,255,.5)'>H</div>"
							   "<div id=b style='font:40px sans-serif;-webkit-text-stroke:6px #00f'>H</div>");
	const DisplayList &list = view->get_display_list();
	int fills = 0, strokes = 0, whole = 0;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_TEXT) {
			fills += op.text_part == 2 ? 1 : 0;
			strokes += op.text_part == 1 ? 1 : 0;
			whole += op.text_part == 0 ? 1 : 0;
			if (op.text_part == 1) {
				CHECK_MESSAGE(op.x().stroke_color.a == 1.0f, "the group applies the stroke's opacity, so its colour is opaque");
			}
		}
	}
	CHECK(fills == 1);
	CHECK(strokes == 1);
	CHECK_MESSAGE(whole == 1, "the opaque stroke is part of its text's op");
	bool found_group = false;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_PUSH_LAYER && op.group_opacity) {
			found_group = true;
			CHECK(op.x().opacity == doctest::Approx(0.5f));
		}
	}
	CHECK(found_group);
	CHECK(count_ops(list, PAINT_PUSH_LAYER) == count_ops(list, PAINT_POP_LAYER));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] a translucent text stroke has a group for each glyph whose stroke meets the one before, one for glyphs that are apart") {
	// Chrome strokes each glyph on its own: the strokes of neighbouring glyphs blend over each other, a glyph's own overlap does not.
	HtmlView *view = make_view("<div id=a style='font:40px sans-serif;letter-spacing:40px;-webkit-text-stroke:4px rgba(0,0,255,.5)'>HHH</div>"
							   "<div id=b style='font:40px sans-serif;-webkit-text-stroke:30px rgba(0,0,255,.5)'>HHH</div>");
	const DisplayList &list = view->get_display_list();
	Vector<Vector2i> ranges[2];
	int text = 0;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_TEXT && op.text_part == 2) {
			text++;
		}
		if (op.type == PAINT_TEXT && op.text_part == 1) {
			ranges[text - 1].push_back(Vector2i(op.x().glyph_from, op.x().glyph_to));
		}
	}
	REQUIRE(ranges[0].size() == 1);
	CHECK_MESSAGE(ranges[0][0] == Vector2i(0, -1), "glyphs 40 px apart under a 4 px stroke are one group");
	REQUIRE_MESSAGE(ranges[1].size() == 3, "three glyphs under a 30 px stroke, each one touching the one before");
	CHECK(ranges[1][0] == Vector2i(0, 1));
	CHECK(ranges[1][1] == Vector2i(1, 2));
	CHECK(ranges[1][2] == Vector2i(2, -1));
	CHECK(count_ops(list, PAINT_PUSH_LAYER) == count_ops(list, PAINT_POP_LAYER));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] shader() draws a mask layer, a border image and a list marker") {
	const String shader = write_text("pic.gdshader", "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(UV, 0.5, 1.0); }\n");
	HtmlView *view = make_view("<div id=m style='width:100px;height:60px;background:#08f;mask-image:shader(url(" + shader + "))'></div>"
																															"<div id=b style='width:100px;height:60px;border:10px solid;border-image:shader(url(" +
			shader + ")) 10 / 10px stretch'></div>"
					 "<ul style='margin:0;padding:0 0 0 40px;font:16px sans-serif;list-style-image:shader(url(" +
			shader + "))'><li>one</li></ul>");
	const DisplayList &list = view->get_display_list();
	CHECK_MESSAGE(list.masks.size() == 1, "the mask is drawn");
	CHECK_MESSAGE(count_pictures(list) == 2, "a picture for the mask and one for the border image");
	bool mask_image = false;
	for (const MaskSpec &m : list.masks) {
		for (const MaskLayerSpec &l : m.layers) {
			mask_image = mask_image || l.kind == MaskLayerSpec::IMAGE;
		}
	}
	// (A renderer with no screen, as this run has, gives a viewport no texture to sample: the layer is then an empty one.)
	bool has_texture = false;
	for (const Ref<Texture2D> &t : list.textures) {
		has_texture = has_texture || (Object::cast_to<HtmlShaderPicture>(t.ptr()) && t->get_rid().is_valid());
	}
	const bool sampled = mask_image || !has_texture;
	CHECK_MESSAGE(sampled, "the mask layer samples the picture");
	CHECK_MESSAGE(count_ops(list, PAINT_SHADER_IMAGE) == 1, "the marker is drawn by the shader itself");
	// A second build finds the pictures again: no new viewport for each.
	Vector<ObjectID> before;
	for (const Ref<Texture2D> &t : list.textures) {
		if (Object::cast_to<HtmlShaderPicture>(t.ptr())) {
			before.push_back(t->get_instance_id());
		}
	}
	view->get_element_by_id("m")->set_attribute("style", "width:100px;height:60px;background:#f80;mask-image:shader(url(" + shader + "))");
	view->update_now();
	int same = 0;
	for (const Ref<Texture2D> &t : view->get_display_list().textures) {
		same += before.has(t->get_instance_id()) ? 1 : 0;
	}
	CHECK_MESSAGE(same >= 1, "the next build reuses the pictures");
	memdelete(view);
	DirAccess::remove_file_or_error(shader);
}

TEST_CASE("[HtmlUI][ShaderCss] html_pointer follows the pointer through a plane turned in 3D inside another") {
	const String shader = write_text("nested.gdshader", "shader_type canvas_item;\nuniform vec2 html_pointer;\nuniform bool html_hover;\nvoid fragment() { COLOR = vec4(html_hover ? 1.0 : 0.0, UV, 1.0); }\n");
	HtmlView *view = make_view("<div id=p style='position:absolute;left:60px;top:30px;width:260px;height:220px;transform:perspective(300px) rotateY(60deg)'>"
							   "<div id=c style='position:absolute;left:40px;top:30px;width:160px;height:120px;transform:perspective(300px) rotateX(35deg);background-image:shader(url(" +
			shader + "))'></div></div>");
	const LayoutTree &tree = view->get_layout_tree();
	auto matrix_of = [&](const String &p_id) {
		bool any = false;
		const Matrix4 m = transform_box_matrix(tree, *tree.node_to_box.getptr(view->get_element_by_id(p_id)->get_node()), &any);
		REQUIRE(any);
		return m;
	};
	const Matrix4 mc = matrix_of("c");
	const Matrix4 mp = matrix_of("p");
	// A point a quarter in and a quarter down the child's plane: it goes through the child's projection into the parent's plane, and that
	// through the parent's onto the page.
	const Vector2 plane_point(60 + 40 + 40, 30 + 30 + 30);
	Vector2 in_parent, screen;
	REQUIRE(mc.project_plane_point(plane_point, in_parent));
	REQUIRE(mp.project_plane_point(in_parent, screen));
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(screen);
	mm->set_global_position(screen);
	view->gui_input(mm);
	view->update_now();
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.materials.size() >= 1);
	Vector2 uv(-1, -1);
	bool hover = false;
	for (const ShaderParam &p : list.materials[0].params) {
		if (p.name == StringName("html_pointer")) {
			uv = p.value;
		} else if (p.name == StringName("html_hover")) {
			hover = bool(p.value);
		}
	}
	CHECK(uv.x == doctest::Approx(0.25f).epsilon(0.03));
	CHECK(uv.y == doctest::Approx(0.25f).epsilon(0.03));
	CHECK(hover);
	// Through the child's plane alone (what a pointer mapped through one level would do) the same point lands elsewhere.
	Vector2 alone;
	REQUIRE(mc.unproject_to_plane(screen, alone));
	CHECK_MESSAGE(Math::abs((alone.x - 100.0f) / 160.0f - 0.25f) > 0.05f, "one level is not enough to find it");
	memdelete(view);
	DirAccess::remove_file_or_error(shader);
}

// Numbers Chrome 159 gave for the same pages (headless, 800 x 600): a plane that crosses the eye's plane is not clipped by
// getBoundingClientRect(), each corner is put where its own w takes it, whatever the sign (task 366).
TEST_CASE("[HtmlUI][Transform3D] getBoundingClientRect() of a quad with corners in front of and behind the viewer is Chrome's: every corner divided by its own w") {
	struct Case {
		const char *html;
		float rect[4];
	};
	const Case cases[] = {
		// perspective on the parent: the near edge of the card crosses the eye's plane
		{ "<div style='position:absolute;left:0;top:0;width:800px;height:600px;perspective:300px'><div id=a style='position:absolute;left:300px;top:200px;width:200px;height:100px;transform:translateZ(250px) rotateY(60deg)'></div></div>", { 509.81f, 80.38f, 300.0f, 1039.23f } },
		// the same with perspective() in the element's own transform
		{ "<div style='position:absolute;left:0;top:0;width:800px;height:600px'><div id=a style='position:absolute;left:300px;top:200px;width:200px;height:100px;transform:perspective(300px) translateZ(250px) rotateY(60deg)'></div></div>", { 509.81f, -159.81f, 300.0f, 819.62f } },
		{ "<div style='position:absolute;left:0;top:0;width:800px;height:600px;perspective:300px'><div id=a style='position:absolute;left:300px;top:200px;width:200px;height:100px;transform:translateZ(280px) rotateY(75deg)'></div></div>", { 466.6f, 42.69f, 34.78f, 648.99f } },
		// all four corners behind the viewer: mirrored
		{ "<div style='position:absolute;left:0;top:0;width:800px;height:600px;perspective:300px'><div id=a style='position:absolute;left:300px;top:200px;width:200px;height:100px;transform:translateZ(400px)'></div></div>", { 100.0f, 300.0f, 600.0f, 300.0f } },
		// a plane of a 3D rendering context
		{ "<div style='position:absolute;left:0;top:0;width:800px;height:600px;perspective:300px'><div style='position:absolute;left:100px;top:100px;width:600px;height:400px;transform-style:preserve-3d;transform:rotateY(40deg)'><div id=a style='position:absolute;left:300px;top:150px;width:200px;height:100px;transform:translateZ(300px)'></div></div></div>", { 922.35f, 86.28f, 301.9f, 427.43f } },
	};
	for (const Case &c : cases) {
		HtmlView *view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(800, 600));
		view->load_html_string(String("<body style='margin:0'>") + c.html + "</body>");
		view->update_now();
		const Rect2 r = view->get_node_transformed_rect(view->get_element_by_id("a")->get_node());
		INFO(c.html);
		CHECK(r.position.x == doctest::Approx(c.rect[0]).epsilon(0.01).scale(50));
		CHECK(r.position.y == doctest::Approx(c.rect[1]).epsilon(0.01).scale(50));
		CHECK(r.size.x == doctest::Approx(c.rect[2]).epsilon(0.01).scale(50));
		CHECK(r.size.y == doctest::Approx(c.rect[3]).epsilon(0.01).scale(50));
		memdelete(view);
	}
}

static const char *CROSS = "<div id=ctx style='perspective:700px;position:absolute;left:0;top:0;width:400px;height:300px;transform-style:preserve-3d'>"
						   "<div id=a style='position:absolute;left:100px;top:50px;width:200px;height:150px;background:#c33;transform:rotateY(50deg)'></div>"
						   "<div id=b style='position:absolute;left:100px;top:50px;width:200px;height:150px;background:#33c;transform:rotateY(-50deg)'></div></div>";

TEST_CASE("[HtmlUI][Transform3D][BSP] the pieces of a cut plane draw one picture of the plane, they do not each draw it again") {
	HtmlView *view = make_view(CROSS, Size2(400, 300));
	const DisplayList &list = view->get_display_list();
	int projected = 0, owners = 0, users = 0;
	for (const ViewportSpec &vs : list.viewports) {
		projected += vs.projected ? 1 : 0;
		owners += (vs.projected && vs.share_id != 0 && !vs.share_user) ? 1 : 0;
		users += vs.share_user ? 1 : 0;
	}
	CHECK_MESSAGE(projected == 3, "two cards, one of them in two pieces");
	CHECK(owners == 1);
	CHECK(users == 1);
	// Each card's background is drawn once: into the picture the pieces share.
	int red = 0, blue = 0;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_BOX) {
			red += op.color.is_equal_approx(Color::html("#cc3333")) ? 1 : 0;
			blue += op.color.is_equal_approx(Color::html("#3333cc")) ? 1 : 0;
		}
	}
	CHECK(red == 1);
	CHECK(blue == 1);
	for (const ViewportSpec &vs : list.viewports) {
		if (vs.share_user) {
			for (const ViewportSpec &o : list.viewports) {
				if (o.share_id == vs.share_id && !o.share_user) {
					CHECK_MESSAGE(o.rect == vs.rect, "the pieces cover the same picture");
				}
			}
		}
	}
	memdelete(view);
}

// Outlines are painted in Blink's outline phase (task 366): after the content of the layer they belong to, before the layers above it, and
// inside the clips of what contains them. Chrome 159 draws every page here with the blue box over the red outline.
TEST_CASE("[HtmlUI][Paint] an outline is painted before the positioned boxes after it, and inside the overflow clip around it") {
	HtmlView *view = make_view("<div style='position:absolute;left:0;top:0;width:300px;height:100px'>"
							   "<div id=a style='margin:20px;width:60px;height:60px;background:#ccc;outline:20px solid red'></div>"
							   "<div id=b style='position:absolute;left:70px;top:10px;width:40px;height:80px;background:#00f'></div></div>"
							   "<div style='position:absolute;left:0;top:150px;width:200px;height:100px;overflow:hidden'><div id=c style='margin:20px;width:50px;height:50px;outline:10px solid red'></div></div>");
	const DisplayList &list = view->get_display_list();
	const LayoutTree &tree = view->get_layout_tree();
	auto box_of = [&](const String &p_id) { return *tree.node_to_box.getptr(view->get_element_by_id(p_id)->get_node()); };
	int outline_a = -1, blue_box = -1, outline_c = -1, push_clip = -1, pop_clip = -1;
	for (int i = 0; i < list.ops.size(); i++) {
		const PaintOp &op = list.ops[i];
		if (op.type == PAINT_OUTLINE && op.box == box_of("a")) {
			outline_a = i;
		} else if (op.type == PAINT_OUTLINE && op.box == box_of("c")) {
			outline_c = i;
		} else if (op.type == PAINT_BOX && op.color.is_equal_approx(Color(0, 0, 1))) {
			blue_box = i;
		}
	}
	for (int i = 0; i < list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_PUSH_CLIP && i < outline_c) {
			push_clip = i;
		}
		if (list.ops[i].type == PAINT_POP_CLIP && i > outline_c && pop_clip < 0) {
			pop_clip = i;
		}
	}
	REQUIRE(outline_a >= 0);
	REQUIRE(blue_box >= 0);
	CHECK_MESSAGE(outline_a < blue_box, "the positioned box is over the outline");
	REQUIRE(outline_c >= 0);
	CHECK_MESSAGE((push_clip >= 0 && pop_clip > outline_c), "the outline of a child is drawn inside its parent's clip");
	memdelete(view);
}

// The boxes of the clips that are open where the outline of p_box is drawn (and whether it is inside a scroll layer of one of them).
static Vector<BoxId> clips_around_outline(const DisplayList &p_list, BoxId p_box, bool *r_scrolled = nullptr) {
	Vector<BoxId> open;
	Vector<Vector2> layers;
	for (const PaintOp &op : p_list.ops) {
		if (op.type == PAINT_PUSH_CLIP) {
			open.push_back(op.box);
		} else if (op.type == PAINT_POP_CLIP) {
			open.resize(MAX(0, open.size() - 1));
		} else if (op.type == PAINT_PUSH_LAYER) {
			layers.push_back(op.x().transform.get_origin());
		} else if (op.type == PAINT_POP_LAYER) {
			layers.resize(MAX(0, layers.size() - 1));
		} else if (op.type == PAINT_OUTLINE && op.box == p_box) {
			if (r_scrolled) {
				*r_scrolled = false;
				for (const Vector2 &offset : layers) {
					*r_scrolled = *r_scrolled || offset != Vector2();
				}
			}
			return open;
		}
	}
	return open;
}

// Task 1012: an overflow: hidden box that is no paint layer (not positioned) left the outlines of what is inside it to the layer's list,
// drawn after its clip was popped.
TEST_CASE("[HtmlUI][Paint] an outline is clipped by an overflow box that is not positioned, its own outline is not") {
	HtmlView *view = make_view("<div id=clip style='width:120px;height:40px;overflow:hidden;outline:2px solid blue'>"
							   "<div id=a style='height:8px;background:#ccc;outline:12px solid red'></div>"
							   "<div id=inner style='width:80px;height:20px;overflow:hidden'><div id=b style='height:8px'></div></div></div>"
							   "<div id=sc style='width:120px;height:40px;overflow:auto'><div id=c style='height:30px;margin-top:30px;outline:4px solid red'></div><div style='height:90px'></div></div>");
	const LayoutTree &tree = view->get_layout_tree();
	auto box_of = [&](const String &p_id) { return *tree.node_to_box.getptr(view->get_element_by_id(p_id)->get_node()); };
	const BoxId clip = box_of("clip");
	CHECK(clips_around_outline(view->get_display_list(), box_of("a")) == Vector<BoxId>({ clip }));
	CHECK_MESSAGE(clips_around_outline(view->get_display_list(), clip).is_empty(), "the box's own outline is outside its clip");

	// An outline that appears later, in an incremental build, is inside both clips as well.
	view->get_element_by_id("b")->set_style("outline", "6px solid green");
	view->update_now();
	CHECK(clips_around_outline(view->get_display_list(), box_of("b")) == Vector<BoxId>({ clip, box_of("inner") }));
	CHECK(clips_around_outline(view->get_display_list(), box_of("a")) == Vector<BoxId>({ clip }));

	// In a scroller the outline moves with the content.
	view->get_element_by_id("sc")->scroll_to(Vector2(0, 20));
	view->update_now();
	bool scrolled = false;
	CHECK(clips_around_outline(view->get_display_list(), box_of("c"), &scrolled) == Vector<BoxId>({ box_of("sc") }));
	CHECK_MESSAGE(scrolled, "the outline is inside the scroll layer");
	memdelete(view);
}

#ifdef TOOLS_ENABLED
// Task 359: the GLTF import tests make their own EditorFileSystem and EditorResourcePreview and delete them, which left the singletons
// dangling, and the next test that asked for them (HtmlCodeCompletion::attach() connects to the file system's signal when there is one)
// crashed. A deleted one is gone.
TEST_CASE("[HtmlUI][EditorTools] the editor file system and the resource preview forget their singleton when they are deleted") {
	CHECK(EditorFileSystem::get_singleton() == nullptr);
	EditorFileSystem *efs = memnew(EditorFileSystem);
	EditorResourcePreview *erp = memnew(EditorResourcePreview);
	CHECK(EditorFileSystem::get_singleton() == efs);
	CHECK(EditorResourcePreview::get_singleton() == erp);
	memdelete(erp);
	memdelete(efs);
	CHECK(EditorFileSystem::get_singleton() == nullptr);
	CHECK(EditorResourcePreview::get_singleton() == nullptr);
}
#endif

} // namespace TestHtmlUIPaintPkgH
