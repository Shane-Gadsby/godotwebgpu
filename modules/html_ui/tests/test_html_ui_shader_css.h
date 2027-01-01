/**************************************************************************/
/*  test_html_ui_shader_css.h                                             */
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
#include "core/io/image.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

#include "modules/html_ui/paint/css_shader.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_view.h"
#ifndef _3D_DISABLED
#include "modules/html_ui/view/html_view_3d.h"
#endif

// Godot shaders in CSS (task 291): shader() as a background image and a filter, `--shader-*` custom properties as uniforms, the
// html_* uniforms, animation of a uniform, the sandbox and the fallbacks.

namespace TestHtmlUIShaderCss {

using namespace HtmlUI;

static String temp_file(const String &p_name) {
	return OS::get_singleton()->get_temp_path().path_join("html_ui_shader_css_" + p_name);
}

static String write_shader(const String &p_name, const String &p_code) {
	const String path = temp_file(p_name);
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_code);
	f.unref();
	return path;
}

// Every kind of uniform the CSS side maps, and the four html_* ones.
static const char *ALL_KINDS = "shader_type canvas_item;\n"
							   "uniform float progress = 0.0;\n"
							   "uniform int count = 3;\n"
							   "uniform bool flip = false;\n"
							   "uniform vec2 offset = vec2(0.0);\n"
							   "uniform vec3 axis = vec3(0.0, 1.0, 0.0);\n"
							   "uniform vec4 weights = vec4(1.0);\n"
							   "uniform vec4 tint : source_color = vec4(1.0);\n"
							   "uniform float edge_width = 2.0;\n"
							   "uniform sampler2D noise : filter_nearest;\n"
							   "uniform vec2 html_size;\n"
							   "uniform vec4 html_box;\n"
							   "uniform float html_scale = 1.0;\n"
							   "uniform vec2 html_pointer = vec2(-1.0);\n"
							   "void fragment() { COLOR = vec4(UV, progress, 1.0); }\n";

static String make_png(const String &p_name) {
	Ref<Image> img = Image::create_empty(2, 2, false, Image::FORMAT_RGBA8);
	img->fill(Color(1, 0, 0, 1));
	const String path = temp_file(p_name);
	img->save_png(path);
	return path;
}

static HtmlView *make_view(const String &p_html, const String &p_css = String(), Size2 p_size = Size2(400, 300), bool p_digest = false) {
	HtmlView *view = memnew(HtmlView);
	view->get_painter().set_record_digest(p_digest);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->set_allowed_roots(PackedStringArray({ "res://", OS::get_singleton()->get_temp_path() }));
	if (!p_css.is_empty()) {
		view->add_stylesheet_string(p_css);
	}
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static Ref<InputEventMouseMotion> pointer_at(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	return mm;
}

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

static const ShaderParam *find_param(const MaterialSpec &p_spec, const char *p_name) {
	for (int i = 0; i < p_spec.params.size(); i++) {
		if (p_spec.params[i].name == StringName(p_name)) {
			return &p_spec.params[i];
		}
	}
	return nullptr;
}

TEST_CASE("[HtmlUI][ShaderCss] shader() parses as a background image, a shorthand part and a filter") {
	TestHtmlUIStyle::Page p("<div id=a></div><div id=b></div><div id=c></div>",
			"#a { background-image: shader(url(res://fx/plasma.gdshader)) }"
			"#b { background: shader(\"res://fx/dissolve.gdshader\", progress 0.4, tint #ff8800, offset 1 2) no-repeat }"
			"#c { filter: shader(url(res://fx/wave.gdshader), amplitude 6px) }");
	CHECK(p.style("a").background_layers.size() == 1);
	CHECK(p.style("a").background_layers[0].image_kind == BackgroundLayer::IMAGE_SHADER);
	CHECK(p.style("a").background_layers[0].url == "res://fx/plasma.gdshader");
	CHECK(p.style("a").background_layers[0].shader_args.is_empty());
	const BackgroundLayer &b = p.style("b").background_layers[0];
	REQUIRE(b.image_kind == BackgroundLayer::IMAGE_SHADER);
	CHECK(b.url == "res://fx/dissolve.gdshader");
	REQUIRE(b.shader_args.size() == 3);
	CHECK(b.shader_args[0].name == StringName("progress"));
	CHECK(float(b.shader_args[0].value) == doctest::Approx(0.4f));
	CHECK(((Color)b.shader_args[1].value).is_equal_approx(Color(1, 136.0f / 255.0f, 0)));
	CHECK(b.shader_args[2].value == Variant(Vector2(1, 2)));
	CHECK(b.repeat_x == 1); // no-repeat took the other part of the shorthand
	REQUIRE(p.style("c").effects().filter.size() == 1);
	CHECK(p.style("c").effects().filter[0].kind == FilterFunction::SHADER);
	CHECK(p.style("c").effects().filter[0].url == "res://fx/wave.gdshader");
	CHECK(float(p.style("c").effects().filter[0].shader_args[0].value) == doctest::Approx(6.0f)); // a length is px
	// The computed value writes the function back.
	CHECK(p.computed("b", "background-image") == "shader(url(\"res://fx/dissolve.gdshader\"), progress 0.4, tint rgb(255, 136, 0), offset 1 2)");
	CHECK(p.computed("c", "filter") == "shader(url(\"res://fx/wave.gdshader\"), amplitude 6)");
}

TEST_CASE("[HtmlUI][ShaderCss] bad shader() values are dropped, and only an image property takes one") {
	TestHtmlUIStyle::Page p("<div id=a></div><div id=b></div><div id=c></div><div id=d></div>",
			"#a { background-image: shader() }"
			"#b { background-image: shader(12) }"
			"#c { background-image: shader(url(res://x.gdshader), 3) }"
			"#d { border-image-source: shader(url(res://x.gdshader)); list-style-image: shader(url(res://x.gdshader)); mask-image: shader(url(res://x.gdshader)), none}");
	CHECK(p.style("a").background_layers.is_empty());
	CHECK(p.style("b").background_layers.is_empty());
	CHECK(p.style("c").background_layers.is_empty());
	// A picture-only place takes one as well: its pixels are drawn by the shader into a picture (paint/shader_picture.h, task 363).
	CHECK(p.style("d").effects().border_image_source.image_kind == BackgroundLayer::IMAGE_SHADER);
	CHECK(p.style("d").inherited_text().list_style_image.image_kind == BackgroundLayer::IMAGE_SHADER);
	REQUIRE(p.style("d").mask().mask_image.size() == 2);
	CHECK(p.style("d").mask().mask_image[0].image_kind == BackgroundLayer::IMAGE_SHADER);
	CHECK(p.style("d").mask().mask_image[1].image_kind == BackgroundLayer::IMAGE_NONE);
	CHECK(p.computed("d", "list-style-image") == "shader(url(\"res://x.gdshader\"))");
	TestHtmlUIStyle::Page q("<div id=a></div>", "#a { backdrop-filter: shader(url(res://x.gdshader)) }");
	CHECK(q.style("a").effects().backdrop_filter.is_empty()); // a backdrop has no picture of the element to give a shader
}

TEST_CASE("[HtmlUI][ShaderCss] --shader-* custom properties become the uniforms, typed by the shader") {
	const String shader = write_shader("kinds.gdshader", ALL_KINDS);
	const String png = make_png("noise.png");
	HtmlView *view = make_view("<div id=a style='width:120px;height:60px;background-image:shader(url(" + shader + "));"
																												  "--shader-progress:0.25;--shader-count:7.4;--shader-flip:true;--shader-offset:3px 4px;--shader-axis:1 0 0;"
																												  "--shader-weights:0.1 0.2 0.3 0.4;--shader-tint:#00ff00;--shader-edge-width:5px;--shader-noise:url(" +
			png + ")'></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.materials.size() == 1);
	CHECK(count_ops(list, PAINT_SHADER_IMAGE) == 1);
	const MaterialSpec &m = list.materials[0];
	const ShaderParam *progress = find_param(m, "progress");
	REQUIRE(progress);
	CHECK(progress->value.get_type() == Variant::FLOAT);
	CHECK(float(progress->value) == doctest::Approx(0.25f));
	const ShaderParam *count = find_param(m, "count");
	REQUIRE(count);
	CHECK(count->value.get_type() == Variant::INT);
	CHECK(int(count->value) == 7); // 7.4 rounds
	REQUIRE(find_param(m, "flip"));
	CHECK(bool(find_param(m, "flip")->value) == true);
	REQUIRE(find_param(m, "offset"));
	CHECK(find_param(m, "offset")->value == Variant(Vector2(3, 4)));
	REQUIRE(find_param(m, "axis"));
	CHECK(find_param(m, "axis")->value == Variant(Vector3(1, 0, 0)));
	REQUIRE(find_param(m, "weights"));
	CHECK(find_param(m, "weights")->value == Variant(Vector4(0.1, 0.2, 0.3, 0.4)));
	REQUIRE(find_param(m, "tint"));
	CHECK(find_param(m, "tint")->value.get_type() == Variant::COLOR);
	CHECK(((Color)find_param(m, "tint")->value).is_equal_approx(Color(0, 1, 0)));
	REQUIRE(find_param(m, "edge_width")); // underscores are hyphens in the property
	CHECK(float(find_param(m, "edge_width")->value) == doctest::Approx(5.0f));
	REQUIRE(find_param(m, "noise"));
	CHECK(find_param(m, "noise")->value.get_type() == Variant::OBJECT);
	// The element's own: the tile is the border box here.
	REQUIRE(find_param(m, "html_size"));
	CHECK(find_param(m, "html_size")->value == Variant(Vector2(120, 60)));
	CHECK(find_param(m, "html_box")->value == Variant(Vector4(0, 0, 120, 60)));
	CHECK(float(find_param(m, "html_scale")->value) == doctest::Approx(1.0f));
	CHECK(((Vector2)find_param(m, "html_pointer")->value).x < -1000.0f); // no pointer over the view yet: far away, not hovering
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] shader() arguments win over custom properties, which win over the shader's defaults") {
	const String shader = write_shader("args.gdshader", ALL_KINDS);
	HtmlView *view = make_view("<div id=a style='width:50px;height:50px;background-image:shader(url(" + shader + "), progress 0.9);--shader-progress:0.1;--shader-count:2'></div>"
																												 "<div id=b style='width:50px;height:50px;background-image:shader(url(" +
			shader + "))'></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.materials.size() == 2);
	CHECK(float(find_param(list.materials[0], "progress")->value) == doctest::Approx(0.9f));
	CHECK(int(find_param(list.materials[0], "count")->value) == 2);
	CHECK(find_param(list.materials[1], "progress") == nullptr); // nothing set: the shader's own default stands
	CHECK(find_param(list.materials[1], "count") == nullptr);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] a property that does not fit its uniform is ignored") {
	const String shader = write_shader("misfit.gdshader", ALL_KINDS);
	HtmlView *view = make_view("<div id=a style='width:50px;height:50px;background-image:shader(url(" + shader + "));--shader-progress:#ff0000;--shader-offset:5;--shader-axis:1 2;--shader-noise:0.5'></div>");
	const MaterialSpec &m = view->get_display_list().materials[0];
	CHECK(find_param(m, "progress") == nullptr); // a colour for a float
	CHECK(find_param(m, "axis") == nullptr); // two numbers for a vec3
	CHECK(find_param(m, "noise") == nullptr); // a number for a sampler
	REQUIRE(find_param(m, "offset")); // a lone number fills a vec2
	CHECK(find_param(m, "offset")->value == Variant(Vector2(5, 5)));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] the tile, repeat and the area the shader image is clipped to") {
	const String shader = write_shader("tiles.gdshader", ALL_KINDS);
	// One tile that fills the area: drawn as it is, no clip.
	HtmlView *one = make_view("<div id=a style='width:100px;height:40px;background-image:shader(url(" + shader + "))'></div>");
	REQUIRE(count_ops(one->get_display_list(), PAINT_SHADER_IMAGE) == 1);
	for (const PaintOp &op : one->get_display_list().ops) {
		if (op.type == PAINT_SHADER_IMAGE) {
			CHECK(op.shape.rect == Rect2(0, 0, 100, 40));
		}
	}
	CHECK(count_ops(one->get_display_list(), PAINT_PUSH_CLIP) == 0);
	memdelete(one);
	// A 30x20 tile repeated over 100x40: 4 x 2 tiles, the last row and column sticking out, so clipped to the area; they share a material.
	HtmlView *rep = make_view("<div id=a style='width:100px;height:40px;background-image:shader(url(" + shader + "));background-size:30px 20px'></div>");
	CHECK(count_ops(rep->get_display_list(), PAINT_SHADER_IMAGE) == 8);
	CHECK(count_ops(rep->get_display_list(), PAINT_PUSH_CLIP) == 1);
	// (ALL_KINDS reads the pointer, so each tile has a material of its own to say where the pointer is in it.)
	REQUIRE(rep->get_display_list().materials.size() == 8);
	CHECK(find_param(rep->get_display_list().materials[0], "html_size")->value == Variant(Vector2(30, 20)));
	memdelete(rep);
	const String quiet_shader = write_shader("tiles_quiet.gdshader", "shader_type canvas_item;\nuniform vec2 html_size;\nvoid fragment() { COLOR = vec4(1.0); }\n");
	HtmlView *quiet = make_view("<div id=a style='width:100px;height:40px;background-image:shader(url(" + quiet_shader + "));background-size:30px 20px'></div>");
	CHECK(count_ops(quiet->get_display_list(), PAINT_SHADER_IMAGE) == 8);
	CHECK(quiet->get_display_list().materials.size() == 1); // a shader that does not read the pointer: the tiles share one material
	memdelete(quiet);
	// no-repeat: one tile.
	HtmlView *norep = make_view("<div id=a style='width:100px;height:40px;background:shader(url(" + shader + ")) no-repeat 10px 5px / 30px 20px'></div>");
	CHECK(count_ops(norep->get_display_list(), PAINT_SHADER_IMAGE) == 1);
	for (const PaintOp &op : norep->get_display_list().ops) {
		if (op.type == PAINT_SHADER_IMAGE) {
			CHECK(op.shape.rect == Rect2(10, 5, 30, 20));
		}
	}
	memdelete(norep);
	// A rounded box clips with its radius, and the background-clip box decides the area.
	HtmlView *round = make_view("<div id=a style='width:100px;height:40px;border-radius:12px;background-image:shader(url(" + shader + "))'></div>");
	bool rounded_clip = false;
	for (const PaintOp &op : round->get_display_list().ops) {
		rounded_clip = rounded_clip || (op.type == PAINT_PUSH_CLIP && op.shape.is_rounded());
	}
	CHECK(rounded_clip);
	memdelete(round);
}

TEST_CASE("[HtmlUI][ShaderCss] a shader image paints, and a changed uniform is set in place") {
	const String shader = write_shader("paint.gdshader", ALL_KINDS);
	HtmlView *view = make_view("<div id=a style='width:100px;height:40px;background-image:shader(url(" + shader + "));--shader-progress:0.2'></div><p>text</p>", String(), Size2(400, 300), true);
	CHECK(view->get_painter().get_item_count() > 1);
	view->get_element_by_id("a")->set_style("--shader-progress", "0.8");
	view->update_now();
	const CanvasPainter::Stats &stats = view->get_painter().get_stats();
	CHECK_MESSAGE(stats.created == 0, "nothing is recorded again for a uniform that changed, got ", stats.created);
	CHECK(stats.freed == 0);
	CHECK(float(find_param(view->get_display_list().materials[0], "progress")->value) == doctest::Approx(0.8f));
	String error;
	CHECK(view->get_painter().check_integrity(error));
	// A different tile size is a different item.
	view->get_element_by_id("a")->set_style("width", "60px");
	view->update_now();
	CHECK(view->get_painter().get_stats().created > 0);
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] a material around content that needs a canvas group of its own holds a viewport") {
	const String shader = write_shader("nested.gdshader", "shader_type canvas_item;\nuniform sampler2D screen_texture : hint_screen_texture, filter_linear;\nvoid fragment() { COLOR = texture(screen_texture, SCREEN_UV); }\n");
	HtmlView *view = make_view("<div style='width:80px;height:50px;-godot-material:url(" + shader + ")'><div style='width:40px;height:20px;mask-image:linear-gradient(#000,transparent)'></div></div>");
	// The material's group holds a viewport (a group cannot hold another), and the mask group is drawn inside that.
	String trace;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_PUSH_LAYER) {
			trace += op.resource_index >= 0 ? "S" : (op.x().viewport_index >= 0 ? "V" : (op.x().mask_index >= 0 ? "M" : ""));
		}
	}
	CHECK(trace == "SVM");
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] a filter shader layer takes the element, its margin and the html_* uniforms") {
	const String shader = write_shader("filter.gdshader", "shader_type canvas_item;\nuniform sampler2D screen_texture : hint_screen_texture, filter_linear;\nuniform float amount = 0.0;\nuniform vec2 html_size;\nuniform vec4 html_box;\nvoid fragment() { COLOR = texture(screen_texture, SCREEN_UV) * (1.0 + amount); }\n");
	HtmlView *view = make_view("<div id=a style='width:80px;height:30px;background:#333;filter:shader(url(" + shader + "), amount 0.5);-godot-material-margin:10px'>x</div>"
																													   "<div id=b style='width:80px;height:30px;background:#333;filter:url(" +
			shader + ");--shader-amount:0.25'>y</div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.materials.size() == 2);
	CHECK(float(find_param(list.materials[0], "amount")->value) == doctest::Approx(0.5f));
	CHECK(find_param(list.materials[0], "html_size")->value == Variant(Vector2(100, 50))); // what UV spans: the box and 10px round it
	CHECK(find_param(list.materials[0], "html_box")->value == Variant(Vector4(10, 10, 80, 30)));
	CHECK(float(find_param(list.materials[1], "amount")->value) == doctest::Approx(0.25f)); // a lone url() is the same, its properties too
	int layers = 0;
	for (const PaintOp &op : list.ops) {
		layers += (op.type == PAINT_PUSH_LAYER && op.resource_index >= 0) ? 1 : 0;
	}
	CHECK(layers == 2);
	// -godot-material takes a .gdshader too.
	HtmlView *mat = make_view("<div id=a style='width:80px;height:30px;-godot-material:url(" + shader + ");--shader-amount:0.75'>x</div>");
	REQUIRE(mat->get_display_list().materials.size() == 1);
	CHECK(float(find_param(mat->get_display_list().materials[0], "amount")->value) == doctest::Approx(0.75f));
	memdelete(mat);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] a shader beside other filter functions is a step of a chain, each step a picture of its own") {
	const String shader = write_shader("list.gdshader", ALL_KINDS);
	HtmlView *view = make_view("<div id=a style='width:80px;height:30px;background:#333;filter:blur(2px) shader(url(" + shader + "))'>x</div>");
	const DisplayList &list = view->get_display_list();
	CHECK(list.materials.size() == 1);
	REQUIRE(list.viewports.size() == 1);
	REQUIRE(list.viewports[0].stages.size() == 2);
	CHECK(list.viewports[0].stages[0].filter >= 0); // the blur
	CHECK(list.viewports[0].stages[1].material >= 0); // then the shader, whose picture is the page's
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] one Shader and one material for every element that names the file") {
	const String shader = write_shader("shared.gdshader", ALL_KINDS);
	String html;
	for (int i = 0; i < 20; i++) {
		html += "<div style='width:40px;height:10px;background-image:shader(url(" + shader + "));--shader-progress:" + String::num(i / 20.0) + "'></div>";
	}
	HtmlView *view = make_view(html);
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.materials.size() == 20);
	const Ref<ShaderMaterial> first = list.materials[0].material;
	for (const MaterialSpec &spec : list.materials) {
		CHECK(spec.material == first);
	}
	memdelete(view);
}

static const char *POINTER_SHADER = "shader_type canvas_item;\nuniform vec2 html_pointer;\nuniform bool html_hover;\nuniform vec2 html_size;\nvoid fragment() { COLOR = vec4(html_hover ? 1.0 : 0.0, UV, 1.0); }\n";

TEST_CASE("[HtmlUI][ShaderCss] html_pointer and html_hover follow the pointer, set in place") {
	const String shader = write_shader("pointer.gdshader", POINTER_SHADER);
	const String plain = write_shader("nopointer.gdshader", "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(1.0); }\n");
	// The second box has the shader's pointer and sits where the page is translated and scaled: the pointer is mapped back through it.
	HtmlView *view = make_view("<div id=a style='position:absolute;left:20px;top:10px;width:100px;height:40px;background-image:shader(url(" + shader + "))'></div>"
																																					   "<div id=b style='position:absolute;left:200px;top:100px;width:100px;height:40px;transform:translate(10px,20px) scale(2);transform-origin:0 0;filter:url(" +
					shader + ");-godot-material-margin:0px'>x</div>"
							 "<div id=c style='position:absolute;left:0;top:200px;width:50px;height:20px;background-image:shader(url(" +
					plain + "))'></div>",
			String(), Size2(400, 300), true);
	CHECK(view->get_display_list().uses_pointer);
	view->gui_input(pointer_at(Vector2(70, 30))); // the middle of a: UV (0.5, 0.5)
	view->update_now();
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.materials.size() == 3);
	CHECK(find_param(list.materials[0], "html_pointer")->value == Variant(Vector2(0.5f, 0.5f)));
	CHECK(bool(find_param(list.materials[0], "html_hover")->value) == true);
	// b is drawn at 210,120 and twice its size (200 x 80 on screen): its middle is the pointer at (310, 160).
	view->gui_input(pointer_at(Vector2(310, 160)));
	view->update_now();
	CHECK(((Vector2)find_param(view->get_display_list().materials[1], "html_pointer")->value).is_equal_approx(Vector2(0.5f, 0.5f)));
	CHECK(bool(find_param(view->get_display_list().materials[1], "html_hover")->value) == true);
	CHECK(bool(find_param(view->get_display_list().materials[0], "html_hover")->value) == false); // a is not under it any more
	CHECK(((Vector2)find_param(view->get_display_list().materials[0], "html_pointer")->value).x > 1.0f);
	// Nothing is recorded again for it: the uniform changes in place.
	view->gui_input(pointer_at(Vector2(312, 162)));
	view->update_now();
	CHECK(view->get_painter().get_stats().created == 0);
	// A shader that does not read the pointer does not ask for the page to be built for it.
	HtmlView *quiet = make_view("<div style='width:50px;height:20px;background-image:shader(url(" + plain + "))'></div>");
	CHECK_FALSE(quiet->get_display_list().uses_pointer);
	memdelete(quiet);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] a shader that is missing, is not canvas_item or does not compile is skipped") {
	const String missing = temp_file("nothere.gdshader");
	const String spatial = write_shader("spatial.gdshader", "shader_type spatial;\nvoid fragment() { ALBEDO = vec3(1.0); }\n");
	const String broken = write_shader("broken.gdshader", "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(undefined_name); }\n");
	for (const String &path : Vector<String>({ missing, spatial, broken })) {
		ERR_PRINT_OFF;
		HtmlView *view = make_view("<div id=a style='width:100px;height:40px;background-color:#123456;background-image:shader(url(" + path + "))'>t</div>"
																																			 "<div id=b style='width:100px;height:40px;background:#654321;filter:shader(url(" +
				path + "))'>u</div>");
		ERR_PRINT_ON;
		CHECK_MESSAGE(count_ops(view->get_display_list(), PAINT_SHADER_IMAGE) == 0, path);
		CHECK_MESSAGE(view->get_display_list().materials.is_empty(), path);
		int layers = 0;
		for (const PaintOp &op : view->get_display_list().ops) {
			layers += op.type == PAINT_PUSH_LAYER ? 1 : 0;
		}
		CHECK_MESSAGE(layers == 0, path); // the element is drawn as if it had no shader
		bool box_drawn = false;
		for (const PaintOp &op : view->get_display_list().ops) {
			box_drawn = box_drawn || (op.type == PAINT_BOX && op.color.a > 0.0f);
		}
		CHECK_MESSAGE(box_drawn, path);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][ShaderCss] a sandboxed page or a path outside the roots gets no shader") {
	const String shader = write_shader("sandbox.gdshader", ALL_KINDS);
	const String html = "<div id=a style='width:100px;height:40px;background-image:shader(url(" + shader + "))'></div>";
	HtmlView *open = make_view(html);
	CHECK(count_ops(open->get_display_list(), PAINT_SHADER_IMAGE) == 1);
	memdelete(open);
	ERR_PRINT_OFF;
	HtmlView *sandboxed = memnew(HtmlView);
	sandboxed->set_sandbox(true);
	sandboxed->set_allowed_roots(PackedStringArray({ OS::get_singleton()->get_temp_path() }));
	sandboxed->set_content_minimum_size(false);
	sandboxed->set_size(Size2(400, 300));
	sandboxed->load_html_string("<body style='margin:0'>" + html + "</body>");
	sandboxed->update_now();
	CHECK(count_ops(sandboxed->get_display_list(), PAINT_SHADER_IMAGE) == 0);
	memdelete(sandboxed);
	HtmlView *outside = memnew(HtmlView);
	outside->set_allowed_roots(PackedStringArray({ "res://mods/x/" }));
	outside->set_content_minimum_size(false);
	outside->set_size(Size2(400, 300));
	outside->load_html_string("<body style='margin:0'>" + html + "</body>");
	outside->update_now();
	CHECK(count_ops(outside->get_display_list(), PAINT_SHADER_IMAGE) == 0);
	memdelete(outside);
	ERR_PRINT_ON;
}

static void tick(TestHtmlUIStyle::Page &p, double p_time) {
	p.engine.animate(p.dom, p.result, p_time);
	p.update();
}

TEST_CASE("[HtmlUI][ShaderCss] a --shader-* property animates without an @property rule") {
	TestHtmlUIStyle::Page p("<div id=a></div>", "#a { --shader-progress: 0; --shader-tint: #000000; --shader-size: 10px 4px; --shader-name: a; transition: --shader-progress 1s linear, --shader-tint 1s linear, --shader-size 1s linear, --shader-name 1s linear } #a.on { --shader-progress: 1; --shader-tint: #ff0000; --shader-size: 20px 8px; --shader-name: b }");
	tick(p, 0.0);
	p.set_attr("a", "class", "on");
	CHECK(p.engine.has_active_animations());
	tick(p, 0.25);
	CHECK(p.computed("a", "--shader-progress") == "0.25");
	CHECK(p.computed("a", "--shader-tint") == "rgb(63.75 0 0)");
	CHECK(p.computed("a", "--shader-size") == "12.5px 5px"); // a list of lengths blends too
	tick(p, 0.5);
	CHECK(p.computed("a", "--shader-progress") == "0.5");
	CHECK(p.computed("a", "--shader-name") == "b"); // not a number or a colour: it flips halfway
	tick(p, 1.5);
	CHECK(p.computed("a", "--shader-progress") == "1");
	CHECK_FALSE(p.engine.has_active_animations());
	// @keyframes of a uniform.
	TestHtmlUIStyle::Page k("<div id=a></div>", "@keyframes sweep { from { --shader-progress: 0 } to { --shader-progress: 10 } } #a { animation: sweep 2s linear }");
	tick(k, 0.0);
	tick(k, 1.0);
	CHECK(k.computed("a", "--shader-progress") == "5");
	// A registered property keeps its own syntax.
	TestHtmlUIStyle::Page r("<div id=a></div>", "@property --shader-amount { syntax: '<percentage>'; inherits: true; initial-value: 0% } #a { transition: --shader-amount 1s linear } #a.on { --shader-amount: 100% }");
	tick(r, 0.0);
	r.set_attr("a", "class", "on");
	tick(r, 0.5);
	CHECK(r.computed("a", "--shader-amount") == "50%");
}

TEST_CASE("[HtmlUI][ShaderCss] a scroll-driven animation of a uniform reaches the shader") {
	const String shader = write_shader("scroll.gdshader", ALL_KINDS);
	HtmlView *view = make_view("<style>body{margin:0} @keyframes sweep { from { --shader-progress: 0 } to { --shader-progress: 1 } }"
							   "#wrap{timeline-scope:--pane} #pane{overflow-y:auto;height:100px;scroll-timeline:--pane y}"
							   "#fx{width:60px;height:30px;animation:sweep linear both;animation-timeline:--pane;background-image:shader(url(" +
					shader + "))}</style>"
							 "<div id='wrap'><div id='pane'><div style='height:300px'></div></div><div id='fx'></div></div>",
			String(), Size2(300, 400));
	auto settle = [&]() {
		for (int i = 0; i < 3; i++) {
			view->process_frame_for_test(0.016);
		}
	};
	settle();
	CHECK(float(find_param(view->get_display_list().materials[0], "progress")->value) == doctest::Approx(0.0f));
	view->get_element_by_id("pane")->scroll_to(Vector2(0, 100), HtmlView::SCROLL_BEHAVIOR_INSTANT); // half of the 200 px it can scroll
	settle();
	CHECK(float(find_param(view->get_display_list().materials[0], "progress")->value) == doctest::Approx(0.5f));
	view->get_element_by_id("pane")->scroll_to(Vector2(0, 200), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	settle();
	CHECK(float(find_param(view->get_display_list().materials[0], "progress")->value) == doctest::Approx(1.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] :hover of an element moves a uniform through a transition") {
	const String shader = write_shader("hover.gdshader", ALL_KINDS);
	HtmlView *view = make_view("<style>body{margin:0} #a{width:100px;height:40px;--shader-progress:0;transition:--shader-progress 1s linear;background-image:shader(url(" + shader + "))} #a:hover{--shader-progress:1}</style><div id=a></div>");
	view->process_frame_for_test(0.0);
	CHECK(float(find_param(view->get_display_list().materials[0], "progress")->value) == doctest::Approx(0.0f));
	view->gui_input(pointer_at(Vector2(50, 20)));
	view->process_frame_for_test(0.01);
	view->process_frame_for_test(0.5);
	const float half = find_param(view->get_display_list().materials[0], "progress")->value;
	CHECK(half > 0.3f);
	CHECK(half < 0.7f);
	view->process_frame_for_test(1.0);
	CHECK(float(find_param(view->get_display_list().materials[0], "progress")->value) == doctest::Approx(1.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ShaderCss] an animating uniform reaches the shader every frame without recording again") {
	const String shader = write_shader("anim.gdshader", ALL_KINDS);
	HtmlView *view = make_view("<div id=a style='width:100px;height:40px;background-image:shader(url(" + shader + "));--shader-progress:0;transition:--shader-progress 1s linear'></div><p>text</p>", String(), Size2(400, 300), true);
	view->process_frame_for_test(0.0);
	view->get_element_by_id("a")->set_style("--shader-progress", "1");
	view->process_frame_for_test(0.01);
	int updates = 0;
	float last = -1.0f;
	for (int i = 0; i < 5; i++) {
		view->process_frame_for_test(0.2);
		const float v = find_param(view->get_display_list().materials[0], "progress")->value;
		CHECK(v > last);
		last = v;
		CHECK(view->get_painter().get_stats().created == 0);
		updates++;
	}
	CHECK(updates == 5);
	CHECK(last == doctest::Approx(1.0f).epsilon(0.05));
	memdelete(view);
}

#ifndef _3D_DISABLED
// A world panel draws only when its page painted: a shader that reads TIME has to keep it drawing, a still one must not.
static uint64_t panel_redraws_over_frames(const String &p_shader_path) {
	HtmlView3D *panel = memnew(HtmlView3D);
	panel->set_size(Vector2(2, 1));
	panel->set_resolution(Vector2i(400, 200));
	SceneTree::get_singleton()->get_root()->add_child(panel);
	panel->get_view()->set_manual_clock(true);
	panel->get_view()->set_allowed_roots(PackedStringArray({ OS::get_singleton()->get_temp_path() }));
	panel->load_html_string("<body style='margin:0'><div style='width:100px;height:50px;background-image:shader(url(" + p_shader_path + "))'></div></body>");
	panel->get_view()->update_now();
	panel->set_on_screen_for_test(true);
	for (int i = 0; i < 4; i++) {
		panel->get_view()->process_frame_for_test(0.016);
		panel->notification(::Node::NOTIFICATION_INTERNAL_PROCESS);
	}
	const uint64_t settled = panel->get_redraw_count();
	for (int i = 0; i < 10; i++) {
		panel->get_view()->process_frame_for_test(0.016);
		panel->notification(::Node::NOTIFICATION_INTERNAL_PROCESS);
	}
	const uint64_t redraws = panel->get_redraw_count() - settled;
	SceneTree::get_singleton()->get_root()->remove_child(panel);
	memdelete(panel);
	return redraws;
}

TEST_CASE("[HtmlUI][ShaderCss][World][SceneTree] a world panel keeps redrawing for a shader that reads TIME") {
	const String moving = write_shader("time.gdshader", "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(vec3(sin(TIME)), 1.0); }\n");
	const String still = write_shader("still.gdshader", "shader_type canvas_item;\n// no clock here\nvoid fragment() { COLOR = vec4(UV, 0.0, 1.0); }\n");
	CHECK(panel_redraws_over_frames(moving) >= 8);
	CHECK(panel_redraws_over_frames(still) == 0);
}
#endif // _3D_DISABLED

} // namespace TestHtmlUIShaderCss
