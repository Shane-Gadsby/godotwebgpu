/**************************************************************************/
/*  test_html_ui_paint_leftovers.h                                        */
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

#include "core/crypto/crypto_core.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/os/os.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/html_ui/layout/transform_context.h"
#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/paint/svg_raster.h"
#include "modules/html_ui/style/transform_matrix.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The paint leftovers of tasks 327, 306 and 345: a backdrop-filter inside a rounded overflow clip, masks that name an element of another
// SVG file, more image layers in a mask than it has samplers, sliced gradients in mask-border, mask-repeat: space on gradients,
// text-overflow keeping the first glyph, shader() backgrounds that script and the pointer reach. How they look is the pixel harness's job.

namespace TestHtmlUIPaintLeftovers {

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

static String temp_path(const String &p_name) {
	return TestUtils::get_temp_path(itos(OS::get_singleton()->get_process_id()) + "_html_ui_paint_" + p_name);
}

static String write_text(const String &p_name, const String &p_text) {
	const String path = temp_path(p_name);
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
	return path;
}

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

static String png_url(const Color &p_color) {
	Ref<Image> image = Image::create_empty(6, 4, false, Image::FORMAT_RGBA8);
	image->fill(p_color);
	const Vector<uint8_t> png = image->save_png_to_buffer();
	return "data:image/png;base64," + CryptoCore::b64_encode_str(png.ptr(), png.size());
}

TEST_CASE("[HtmlUI][Clip] a backdrop-filter inside a rounded overflow clip is painted, one inside an opacity layer is its own root") {
	HtmlView *view = make_view("<div style='position:relative;width:200px;height:100px;overflow:hidden;border-radius:20px'>"
							   "<div style='position:absolute;left:10px;top:10px;width:80px;height:60px;backdrop-filter:blur(4px)'></div></div>");
	// The clip is a canvas group, and the backdrop pass goes inside it: Chrome does not make a backdrop root of an overflow clip.
	CHECK(count_ops(view->get_display_list(), PAINT_BACKDROP_FILTER) == 1);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);

	// Two clips in a row are two groups of the one kind: still painted.
	view = make_view("<div style='position:relative;width:200px;height:100px;overflow:hidden;border-radius:20px'>"
					 "<div style='position:relative;width:150px;height:80px;overflow:hidden;border-radius:10px'>"
					 "<div style='position:absolute;left:10px;top:10px;width:80px;height:60px;backdrop-filter:blur(4px)'></div></div></div>");
	CHECK(count_ops(view->get_display_list(), PAINT_BACKDROP_FILTER) == 1);
	memdelete(view);

	// A clip-path polygon is a backdrop root in Chrome (a group the pass cannot read through): left out as before.
	view = make_view("<div style='position:relative;width:200px;height:100px;clip-path:polygon(0 0,100% 0,50% 100%)'>"
					 "<div style='position:absolute;left:10px;top:10px;width:80px;height:60px;backdrop-filter:blur(4px)'></div></div>");
	String error2;
	CHECK(view->get_painter().check_integrity(error2));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Mask] svg_external_reference writes another file's mask or clipPath under a root of its own") {
	const String svg = "<?xml version='1.0'?><svg xmlns='http://www.w3.org/2000/svg' width='10' height='10' viewBox='0 0 10 10'>"
					   "<defs><mask id='m'><rect width='100' height='100' fill='#fff'/></mask>"
					   "<mask id='am' mask-type='alpha' maskContentUnits='objectBoundingBox'><rect width='1' height='1'/></mask>"
					   "<clipPath id='c'><circle cx='50' cy='50' r='30'/></clipPath></defs><rect id='r' width='4' height='4'/></svg>";
	const String mask = svg_external_reference(svg, "m", true, Vector2(80, 60));
	CHECK(mask.begins_with("<svg "));
	CHECK(mask.contains("width=\"80\" height=\"60\" viewBox=\"0 0 80 60\""));
	CHECK(mask.contains("<mask id='m'>"));
	CHECK(mask.contains("mask=\"url(#m)\""));
	CHECK_FALSE(mask.contains("viewBox='0 0 10 10'")); // the file's own root is not the one used
	const String alpha = svg_external_reference(svg, "am", true, Vector2(80, 60));
	CHECK_FALSE(alpha.contains("<mask id='am'")); // the renderer reads every <mask> as luminance: an alpha mask is the group it holds
	CHECK(alpha.contains("<g transform=\"scale(80 60)\"><rect width='1' height='1'/></g>"));
	CHECK(alpha.contains("<mask id='m'>")); // what else the file defines stays in <defs>
	CHECK(svg_external_reference(svg, "c", false, Vector2(80, 60)).contains("clip-path=\"url(#c)\""));
	CHECK(svg_external_reference(svg, "c", true, Vector2(80, 60)).is_empty()); // a clipPath is not a mask
	CHECK(svg_external_reference(svg, "r", true, Vector2(80, 60)).is_empty()); // neither is a rect
	CHECK(svg_external_reference(svg, "nothing", true, Vector2(80, 60)).is_empty());
	CHECK(svg_external_reference("<svg xmlns='http://www.w3.org/2000/svg'", "m", true, Vector2(80, 60)).is_empty());
}

TEST_CASE("[HtmlUI][Mask] mask-image: url(file.svg#id) uses the mask of that file") {
	const String file = write_text("mask.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><defs><mask id='m'><rect width='100' height='100' fill='#fff'/></mask></defs></svg>");
	HtmlView *view = make_view("<div id=a style='width:100px;height:100px;mask-image:url(" + file + "#m)'></div>"
																									"<div id=b style='width:100px;height:100px;mask-image:url(" +
			file + "#nothing)'></div>"
				   "<div id=c style='width:100px;height:100px;mask-image:url(" +
			temp_path("no_such_file.svg") + "#m)'></div>");
	const DisplayList &list = view->get_display_list();
	// b: a file that reads but has no such mask: Chrome leaves the mask out (no mask here). c: a file that does not read masks everything
	// out, as an image that does not load.
	REQUIRE(list.masks.size() == 2);
	REQUIRE(list.masks[0].layers.size() == 1);
	CHECK(list.masks[0].layers[0].kind == MaskLayerSpec::IMAGE);
	CHECK(list.masks[0].layers[0].tile == Rect2(0, 0, 100, 100));
	CHECK(list.masks[1].layers[0].kind == MaskLayerSpec::NONE);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
	DirAccess::remove_file_or_error(file);
}

TEST_CASE("[HtmlUI][Mask] more image layers than the mask has samplers are packed into one picture") {
	String layers;
	for (int i = 0; i < 6; i++) {
		layers += String(i ? "," : "") + "url(" + png_url(Color(i / 5.0f, 1.0f - i / 5.0f, 0.5f, 1.0f)) + ")";
	}
	HtmlView *view = make_view("<div id=a style='width:100px;height:100px;mask-image:" + layers + ";mask-composite:add;mask-size:20px 20px;mask-repeat:no-repeat;mask-position:0 0,20px 0,40px 0,60px 0,0 20px,20px 20px'></div>"
																								  "<div id=b style='width:100px;height:100px;mask-image:url(" +
			png_url(Color(1, 0, 0)) + "),url(" + png_url(Color(0, 1, 0)) + ")'></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.masks.size() == 2);
	const MaskSpec &a = list.masks[0];
	REQUIRE(a.layers.size() == 6);
	HashSet<uint64_t> textures;
	HashSet<Vector2i> places;
	for (const MaskLayerSpec &l : a.layers) {
		CHECK(l.kind == MaskLayerSpec::IMAGE);
		textures.insert(l.texture.get_id());
		places.insert(Vector2i(l.region.position));
		CHECK(l.region.size == Vector2(6, 4));
	}
	CHECK(textures.size() == 1); // one picture, which the six layers read different parts of
	CHECK(places.size() == 6);
	// Two layers are two textures: nothing is packed.
	HashSet<uint64_t> plain;
	for (const MaskLayerSpec &l : list.masks[1].layers) {
		plain.insert(l.texture.get_id());
		CHECK(l.region.position == Vector2(0, 0));
	}
	CHECK(plain.size() == 2);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Mask] mask-repeat: space reaches gradient layers, and a sliced mask-border gradient is a picture") {
	HtmlView *view = make_view("<div id=a style='width:100px;height:100px;mask-image:linear-gradient(#000,#000);mask-size:30px 30px;mask-repeat:space'></div>"
							   "<div id=b style='width:100px;height:60px;-webkit-mask-box-image:linear-gradient(#000,transparent) 3'></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.masks.size() == 2);
	REQUIRE(list.masks[0].layers.size() == 1);
	CHECK(list.masks[0].layers[0].kind == MaskLayerSpec::GRADIENT);
	CHECK(list.masks[0].layers[0].period == Vector2(35, 35)); // three 30 px tiles in 100 px: gaps of 5
	// The gradient is rasterised over the border image area and cut like an image.
	REQUIRE(list.masks[1].layers.size() == 1);
	CHECK(list.masks[1].layers[0].kind == MaskLayerSpec::IMAGE);
	CHECK(list.masks[1].layers[0].image_size == Vector2(100, 60));
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint] html_rasterise_gradient colours a picture the way the shader does") {
	Gradient g;
	g.kind = Gradient::LINEAR;
	g.angle_deg = 90.0f; // to the right
	ColorStop a, b;
	a.position = Length::make(Length::AUTO);
	b.position = Length::make(Length::AUTO);
	a.color = Color(1, 0, 0, 1);
	b.color = Color(0, 0, 1, 1);
	g.stops.push_back(a);
	g.stops.push_back(b);
	Ref<Image> image = html_ui_rasterise_gradient(g, Vector2(100, 20), Vector2i(100, 4));
	REQUIRE(image.is_valid());
	CHECK(image->get_size() == Vector2i(100, 4));
	const Color left = image->get_pixel(0, 1), mid = image->get_pixel(50, 1), right = image->get_pixel(99, 1);
	CHECK(left.r > 0.97f);
	CHECK(left.b < 0.03f);
	CHECK(mid.r == doctest::Approx(0.5f).epsilon(0.03));
	CHECK(mid.b == doctest::Approx(0.5f).epsilon(0.03));
	CHECK(right.b > 0.97f);
	CHECK(image->get_pixel(50, 0) == image->get_pixel(50, 3)); // across the gradient line it does not change
}

TEST_CASE("[HtmlUI][Leftovers] text-overflow: ellipsis keeps the first glyph of a line that cannot hold it, as Chrome does") {
	HtmlView *view = make_view("<style>div{position:absolute;overflow:hidden;white-space:nowrap;text-overflow:ellipsis;font:24px sans-serif}</style>"
							   "<div id=a style='left:0;top:0;width:3px'>Hello world</div>"
							   "<div id=b style='left:0;top:40px;width:3px;direction:rtl'>Hello world</div>"
							   "<div id=c style='left:0;top:80px;width:200px'>Hello</div>");
	auto fragments = [&](const String &p_id, int &r_plain, int &r_ellipsis) {
		Ref<HtmlElement> e = view->get_element_by_id(p_id);
		REQUIRE(e.is_valid());
		const LayoutTree &t = view->get_layout_tree();
		r_plain = r_ellipsis = 0;
		LocalVector<BoxId> todo;
		todo.push_back(*t.node_to_box.getptr(e->get_node()));
		while (!todo.is_empty()) {
			const BoxId id = todo[todo.size() - 1];
			todo.remove_at(todo.size() - 1);
			for (const TextFragment &f : t.boxes[id].text_fragments) {
				// A cut line's text is the fragment that carries the ellipsis (what is drawn after it).
				if (f.ellipsis) {
					r_ellipsis += f.text_end > f.text_start && f.rect.size.x > 0.0f ? 1 : 0;
				} else if (f.rect.size.x > 0.0f) {
					r_plain++;
				}
			}
			for (BoxId c = t.boxes[id].first_child; c != INVALID_BOX; c = t.boxes[c].next_sibling) {
				todo.push_back(c);
			}
		}
	};
	int plain, ellipsis;
	fragments("a", plain, ellipsis);
	CHECK_MESSAGE(ellipsis == 1, "the first glyph stays, with the ellipsis after it, however narrow the box");
	CHECK(plain == 0);
	fragments("b", plain, ellipsis);
	CHECK(ellipsis == 1);
	CHECK(plain == 0);
	fragments("c", plain, ellipsis);
	CHECK(plain == 1);
	CHECK(ellipsis == 0); // it fits
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] script parameters reach shader() backgrounds, and each repeated tile reads the pointer against itself") {
	const String shader = write_text("bg.gdshader", "shader_type canvas_item;\nuniform float amount = 0.0;\nuniform vec2 html_pointer;\nuniform bool html_hover;\nvoid fragment() { COLOR = vec4(amount, html_hover ? 1.0 : 0.0, UV); }\n");
	HtmlView *view = make_view("<div id=a style='width:100px;height:40px;background-image:shader(url(" + shader + "));background-size:50px 40px;background-repeat:repeat-x'></div>");
	REQUIRE(view->get_display_list().uses_pointer);
	view->get_element_by_id("a")->set_shader_parameter("amount", 0.75f);
	view->update_now();
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.materials.size() >= 1);
	bool found = false;
	for (const ShaderParam &p : list.materials[0].params) {
		if (p.name == StringName("amount")) {
			found = true;
			CHECK(float(p.value) == doctest::Approx(0.75f));
		}
	}
	CHECK_MESSAGE(found, "the script's value is among the first tile's uniforms");
	// The pointer is over the second tile (x 50 to 100), a quarter of the way in: its own spec says so, the first tile's does not.
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(Vector2(62.5f, 20));
	mm->set_global_position(Vector2(62.5f, 20));
	view->gui_input(mm);
	view->update_now();
	REQUIRE(view->get_display_list().materials.size() == 2);
	auto hover = [&](int p_index) {
		for (const ShaderParam &p : view->get_display_list().materials[p_index].params) {
			if (p.name == StringName("html_hover")) {
				return bool(p.value);
			}
		}
		return false;
	};
	CHECK_FALSE(hover(0));
	CHECK(hover(1));
	memdelete(view);
	DirAccess::remove_file_or_error(shader);
}

TEST_CASE("[HtmlUI][ShaderCss] html_pointer follows the pointer onto a plane turned in 3D") {
	const String shader = write_text("pointer3d.gdshader", "shader_type canvas_item;\nuniform vec2 html_pointer;\nuniform bool html_hover;\nvoid fragment() { COLOR = vec4(html_hover ? 1.0 : 0.0, UV, 1.0); }\n");
	HtmlView *view = make_view("<div id=a style='position:absolute;left:100px;top:50px;width:120px;height:80px;transform:perspective(300px) rotateY(50deg);background-image:shader(url(" + shader + "))'></div>"
																																																	"<div id=b style='position:absolute;left:100px;top:200px;width:120px;height:80px;transform:perspective(300px) rotateY(50deg);filter:url(" +
			shader + ");-godot-material-margin:0px'>x</div>");
	const LayoutTree &tree = view->get_layout_tree();
	auto pointer_uv = [&](const String &p_id, const Vector2 &p_plane_point, bool &r_hover) {
		bool any = false;
		const Matrix4 m = transform_box_matrix(tree, *tree.node_to_box.getptr(view->get_element_by_id(p_id)->get_node()), &any);
		REQUIRE(any);
		Vector2 screen;
		REQUIRE(m.project_plane_point(p_plane_point, screen));
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_position(screen);
		mm->set_global_position(screen);
		view->gui_input(mm);
		view->update_now();
		const DisplayList &list = view->get_display_list();
		const int index = p_id == "a" ? 0 : 1;
		REQUIRE((int)list.materials.size() > index);
		Vector2 uv(-1, -1);
		for (const ShaderParam &p : list.materials[index].params) {
			if (p.name == StringName("html_pointer")) {
				uv = p.value;
			} else if (p.name == StringName("html_hover")) {
				r_hover = bool(p.value);
			}
		}
		return uv;
	};
	// A quarter of the way across the plane is where a perspective-turned plane puts it on screen, not a quarter of the way across the
	// picture: the pointer is mapped back through the projection.
	bool hover = false;
	Vector2 uv = pointer_uv("a", Vector2(100 + 30, 50 + 20), hover);
	CHECK(uv.x == doctest::Approx(0.25f).epsilon(0.02));
	CHECK(uv.y == doctest::Approx(0.25f).epsilon(0.02));
	CHECK(hover);
	uv = pointer_uv("a", Vector2(100 + 90, 50 + 60), hover);
	CHECK(uv.x == doctest::Approx(0.75f).epsilon(0.02));
	CHECK(uv.y == doctest::Approx(0.75f).epsilon(0.02));
	// The same for a shader that is the element's own filter layer.
	uv = pointer_uv("b", Vector2(100 + 30, 200 + 40), hover);
	CHECK(uv.x == doctest::Approx(0.25f).epsilon(0.02));
	CHECK(uv.y == doctest::Approx(0.5f).epsilon(0.02));
	CHECK(hover);
	memdelete(view);
	DirAccess::remove_file_or_error(shader);
}

} // namespace TestHtmlUIPaintLeftovers
