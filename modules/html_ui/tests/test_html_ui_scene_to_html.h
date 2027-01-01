/**************************************************************************/
/*  test_html_ui_scene_to_html.h                                          */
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

// Editor tooling (modules/html_ui/editor): not in an export template, whose tests (dev_mode) would not link.
#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/scene_to_html.h"
#include "modules/html_ui/editor/theme_to_stylesheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The scene converter (task 663): a .tscn of Controls into a page, a style sheet and a script stub. The output is checked as text (the
// rules each mapping writes), and by layout: the converted page is laid out by HtmlView at one window size and every box is compared with
// the Control the node is in the engine's own layout.

namespace TestHtmlUISceneToHtml {

using HtmlUI::ThemeToStylesheet;

static String out_dir(const String &p_name) {
	const String dir = OS::get_singleton()->get_user_data_dir().path_join("html_ui_scene_to_html").path_join(p_name);
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

static String write_scene(const String &p_name, const String &p_tscn) {
	const String path = out_dir(p_name).path_join(p_name + ".tscn");
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_tscn);
	return path;
}

static HtmlSceneConverter::Result convert(const String &p_name, const String &p_tscn, bool p_theme = true) {
	const String scene = write_scene(p_name, p_tscn);
	HtmlSceneConverter::Options options;
	options.include_theme = p_theme;
	const HtmlSceneConverter::Result r = HtmlSceneConverter::convert(scene, out_dir(p_name).path_join("page"), options);
	REQUIRE(r.error == OK);
	return r;
}

static bool has_unsupported(const HtmlSceneConverter::Result &p_result, const String &p_text) {
	for (const HtmlSceneConverter::Note &n : p_result.unsupported) {
		if (n.text.contains(p_text) || n.node.contains(p_text)) {
			return true;
		}
	}
	return false;
}

// The page with its style sheets inline (a sheet in the user folder is outside the folders a page may read from).
static HtmlView *load_page(const HtmlSceneConverter::Result &p_result, Size2 p_size) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	String html = p_result.html;
	if (!p_result.theme_path.is_empty()) {
		html = html.replace("<link rel=\"stylesheet\" href=\"" + p_result.theme_path.get_file() + "\">", "<style>" + FileAccess::get_file_as_string(p_result.theme_path) + "</style>");
	}
	html = html.replace("<link rel=\"stylesheet\" href=\"" + p_result.css_path.get_file() + "\">", "<style>" + p_result.css + "</style>");
	view->load_html_string(html);
	view->update_now();
	return view;
}

// ---- Fixtures ----

static const char *MENU = R"([gd_scene format=3]

[node name="Menu" type="Control"]
layout_mode = 3
anchors_preset = 15
anchor_right = 1.0
anchor_bottom = 1.0
grow_horizontal = 2
grow_vertical = 2

[node name="Box" type="Panel" parent="."]
layout_mode = 1
anchors_preset = 8
anchor_left = 0.5
anchor_top = 0.5
anchor_right = 0.5
anchor_bottom = 0.5
offset_left = -200.0
offset_top = -150.0
offset_right = 200.0
offset_bottom = 150.0
grow_horizontal = 2
grow_vertical = 2

[node name="Margin" type="MarginContainer" parent="Box"]
layout_mode = 1
anchors_preset = 15
anchor_right = 1.0
anchor_bottom = 1.0
theme_override_constants/margin_left = 20
theme_override_constants/margin_top = 16
theme_override_constants/margin_right = 24
theme_override_constants/margin_bottom = 12

[node name="Column" type="VBoxContainer" parent="Box/Margin"]
layout_mode = 2
theme_override_constants/separation = 10

[node name="Title" type="Label" parent="Box/Margin/Column"]
layout_mode = 2
theme_override_colors/font_color = Color(1, 0, 0, 1)
theme_override_font_sizes/font_size = 24
text = "Main Menu & <more>"
horizontal_alignment = 1

[node name="Name" type="LineEdit" parent="Box/Margin/Column"]
custom_minimum_size = Vector2(0, 32)
layout_mode = 2
placeholder_text = "Your name"
max_length = 12

[node name="Remember" type="CheckBox" parent="Box/Margin/Column"]
layout_mode = 2
button_pressed = true
text = "Remember me"

[node name="Volume" type="ProgressBar" parent="Box/Margin/Column"]
custom_minimum_size = Vector2(0, 20)
layout_mode = 2
value = 40.0

[node name="Buttons" type="HBoxContainer" parent="Box/Margin/Column"]
layout_mode = 2
theme_override_constants/separation = 8

[node name="Start" type="Button" parent="Box/Margin/Column/Buttons"]
custom_minimum_size = Vector2(0, 40)
layout_mode = 2
size_flags_horizontal = 3
text = "Start"

[node name="Quit" type="Button" parent="Box/Margin/Column/Buttons"]
custom_minimum_size = Vector2(0, 40)
layout_mode = 2
size_flags_horizontal = 3
size_flags_stretch_ratio = 2.0
disabled = true
text = "Quit"

[connection signal="text_changed" from="Box/Margin/Column/Name" to="." method="_on_name_text_changed"]
[connection signal="toggled" from="Box/Margin/Column/Remember" to="." method="_on_remember_toggled"]
[connection signal="pressed" from="Box/Margin/Column/Buttons/Start" to="." method="_on_start_pressed"]
[connection signal="pressed" from="Box/Margin/Column/Buttons/Quit" to="." method="_on_quit_pressed"]
[connection signal="gui_input" from="Box/Margin/Column/Buttons/Quit" to="." method="_on_quit_gui_input"]
)";

static const char *MIXED = R"([gd_scene format=3]

[node name="Root" type="Control"]
layout_mode = 3
anchors_preset = 15
anchor_right = 1.0
anchor_bottom = 1.0

[node name="Rich" type="RichTextLabel" parent="."]
layout_mode = 0
offset_right = 300.0
offset_bottom = 60.0
bbcode_enabled = true
text = "[center][b]Bold[/b] and [color=#ff0000]red[/color][/center]
[url=https://example.com]a link[/url]"

[node name="Tabs" type="AspectRatioContainer" parent="."]
layout_mode = 0
offset_top = 70.0
offset_right = 200.0
offset_bottom = 170.0

[node name="Inside" type="Label" parent="Tabs"]
layout_mode = 2
text = "in a tab"

[node name="Timer" type="Timer" parent="."]

[node name="Sprite" type="Node" parent="."]

[node name="Child" type="Node" parent="Sprite"]

[node name="Hidden" type="ColorRect" parent="."]
visible = false
layout_mode = 0
offset_right = 10.0
offset_bottom = 10.0
color = Color(1, 0, 0, 0.5)
rotation = 0.5

[node name="Grid" type="GridContainer" parent="."]
layout_mode = 0
offset_top = 200.0
offset_right = 200.0
offset_bottom = 300.0
columns = 2

[node name="A" type="Label" parent="Grid"]
layout_mode = 2
text = "One"

[node name="B" type="LineEdit" parent="Grid"]
layout_mode = 2
size_flags_horizontal = 3
text = "x"

[node name="C" type="Label" parent="Grid"]
layout_mode = 2
text = "Two"

[node name="D" type="HSlider" parent="Grid"]
layout_mode = 2
size_flags_horizontal = 3
value = 30.0

[node name="Pick" type="OptionButton" parent="."]
layout_mode = 0
offset_top = 320.0
offset_right = 100.0
offset_bottom = 350.0
item_count = 2
popup/item_0/text = "Small"
popup/item_0/id = 0
popup/item_1/text = "Large"
popup/item_1/id = 1
)";

// Boxes only, with the sizes written down, so that the page and the engine have nothing to disagree about but the layout rules.
static const char *LAYOUT = R"([gd_scene format=3]

[node name="Root" type="Control"]
layout_mode = 3
anchors_preset = 15
anchor_right = 1.0
anchor_bottom = 1.0

[node name="Middle" type="ColorRect" parent="."]
layout_mode = 1
anchors_preset = -1
anchor_left = 0.25
anchor_top = 0.25
anchor_right = 0.75
anchor_bottom = 0.75
offset_left = 10.0
offset_top = 10.0
offset_right = -10.0
offset_bottom = -10.0

[node name="Corner" type="ColorRect" parent="."]
layout_mode = 1
anchors_preset = 3
anchor_left = 1.0
anchor_top = 1.0
anchor_right = 1.0
anchor_bottom = 1.0
offset_left = -120.0
offset_top = -60.0
offset_right = -20.0
offset_bottom = -20.0
grow_horizontal = 0
grow_vertical = 0

[node name="Stack" type="VBoxContainer" parent="."]
layout_mode = 0
offset_left = 20.0
offset_top = 20.0
offset_right = 220.0
offset_bottom = 420.0
theme_override_constants/separation = 6

[node name="A" type="ColorRect" parent="Stack"]
custom_minimum_size = Vector2(100, 30)
layout_mode = 2

[node name="B" type="ColorRect" parent="Stack"]
custom_minimum_size = Vector2(120, 40)
layout_mode = 2

[node name="C" type="ColorRect" parent="Stack"]
custom_minimum_size = Vector2(80, 50)
layout_mode = 2
size_flags_horizontal = 4

[node name="D" type="ColorRect" parent="Stack"]
custom_minimum_size = Vector2(60, 20)
layout_mode = 2
size_flags_vertical = 3

[node name="E" type="ColorRect" parent="Stack"]
custom_minimum_size = Vector2(50, 20)
layout_mode = 2
size_flags_horizontal = 8
size_flags_vertical = 3
size_flags_stretch_ratio = 2.0

[node name="Row" type="HBoxContainer" parent="."]
layout_mode = 1
anchors_preset = 10
anchor_right = 1.0
offset_left = 260.0
offset_top = 20.0
offset_right = -20.0
offset_bottom = 80.0
grow_horizontal = 2
theme_override_constants/separation = 10

[node name="R1" type="ColorRect" parent="Row"]
custom_minimum_size = Vector2(50, 0)
layout_mode = 2
size_flags_horizontal = 3

[node name="R2" type="ColorRect" parent="Row"]
custom_minimum_size = Vector2(50, 0)
layout_mode = 2
size_flags_horizontal = 3
size_flags_stretch_ratio = 2.0

[node name="R3" type="ColorRect" parent="Row"]
custom_minimum_size = Vector2(80, 30)
layout_mode = 2
size_flags_vertical = 8

[node name="Grid" type="GridContainer" parent="."]
layout_mode = 0
offset_left = 260.0
offset_top = 120.0
offset_right = 560.0
offset_bottom = 320.0
theme_override_constants/h_separation = 5
theme_override_constants/v_separation = 3
columns = 3

[node name="G1" type="ColorRect" parent="Grid"]
custom_minimum_size = Vector2(40, 20)
layout_mode = 2

[node name="G2" type="ColorRect" parent="Grid"]
custom_minimum_size = Vector2(60, 20)
layout_mode = 2

[node name="G3" type="ColorRect" parent="Grid"]
custom_minimum_size = Vector2(30, 25)
layout_mode = 2

[node name="G4" type="ColorRect" parent="Grid"]
custom_minimum_size = Vector2(50, 30)
layout_mode = 2
size_flags_horizontal = 4

[node name="G5" type="ColorRect" parent="Grid"]
custom_minimum_size = Vector2(20, 20)
layout_mode = 2

[node name="G6" type="ColorRect" parent="Grid"]
custom_minimum_size = Vector2(70, 20)
layout_mode = 2
size_flags_horizontal = 3

[node name="G7" type="ColorRect" parent="Grid"]
custom_minimum_size = Vector2(35, 22)
layout_mode = 2

[node name="Margin" type="MarginContainer" parent="."]
layout_mode = 0
offset_left = 580.0
offset_top = 120.0
offset_right = 780.0
offset_bottom = 320.0
theme_override_constants/margin_left = 10
theme_override_constants/margin_top = 20
theme_override_constants/margin_right = 30
theme_override_constants/margin_bottom = 40

[node name="Inner" type="ColorRect" parent="Margin"]
custom_minimum_size = Vector2(10, 10)
layout_mode = 2

[node name="Centered" type="CenterContainer" parent="."]
layout_mode = 0
offset_left = 260.0
offset_top = 340.0
offset_right = 560.0
offset_bottom = 480.0

[node name="Pill" type="ColorRect" parent="Centered"]
custom_minimum_size = Vector2(100, 40)
layout_mode = 2

[node name="Holder" type="PanelContainer" parent="."]
layout_mode = 0
offset_left = 580.0
offset_top = 340.0
offset_right = 780.0
offset_bottom = 480.0

[node name="InPanel" type="ColorRect" parent="Holder"]
custom_minimum_size = Vector2(30, 30)
layout_mode = 2
)";

// ---- Tests ----

static const char *LOOKS = R"([gd_scene format=3]

[sub_resource type="StyleBoxFlat" id="n"]
bg_color = Color(1, 0, 0, 1)
border_width_left = 3
border_width_top = 3
border_width_right = 3
border_width_bottom = 3
border_color = Color(0, 1, 0, 1)
corner_radius_top_left = 6
corner_radius_top_right = 6
corner_radius_bottom_right = 6
corner_radius_bottom_left = 6
content_margin_left = 10.0
content_margin_right = 10.0

[sub_resource type="StyleBoxFlat" id="h"]
bg_color = Color(0, 0, 1, 1)

[sub_resource type="Theme" id="t"]
Button/font_sizes/font_size = 30
Button/styles/hover = SubResource("h")
Button/styles/normal = SubResource("n")

[node name="Root" type="Control"]
layout_mode = 3
anchors_preset = 15
anchor_right = 1.0
anchor_bottom = 1.0

[node name="Branch" type="VBoxContainer" parent="."]
layout_mode = 0
theme = SubResource("t")

[node name="Themed" type="Button" parent="Branch"]
layout_mode = 2
text = "Go"

[node name="Plain" type="Button" parent="."]
layout_mode = 0
offset_top = 200.0
offset_right = 80.0
offset_bottom = 230.0
text = "Plain"

[node name="Log" type="RichTextLabel" parent="."]
layout_mode = 0
offset_top = 260.0
offset_right = 200.0
offset_bottom = 300.0
bbcode_enabled = true
text = "[b]bold[/b] [i]slanted[/i]"
)";

// Every case that instantiates a scene (the converter instantiates it, and a Control needs the engine's default theme and fallback font) is
// tagged [SceneTree]. The test runner finalizes ThemeDB after every case that runs, whatever its tags, and rebuilds it only for a [SceneTree] or
// [Editor] case: an untagged case after any other case finds no default theme, and the first Label (or any Control that reads a theme font)
// crashes inside PackedScene::instantiate. The first case of a run passes untagged only because ThemeDB is still the one the engine made at
// start (task 785). A case with no node in it (the BBCode one) needs no tag.

TEST_CASE("[HtmlUI][EditorTools][SceneToHtml][SceneTree] a menu scene becomes a page, a style sheet and a script stub") {
	const HtmlSceneConverter::Result r = convert("menu", MENU);
	CHECK(r.node_count == 11);
	CHECK(r.html_path.ends_with("menu.html"));
	CHECK(FileAccess::exists(r.html_path));
	CHECK(FileAccess::exists(r.css_path));
	CHECK(FileAccess::exists(r.script_path));
	CHECK(FileAccess::exists(r.theme_path));
	// Elements and their kinds.
	CHECK(r.html.contains("<button id=\"Start\" class=\"Button\" type=\"button\" on:click=\"_on_start_pressed\">Start</button>"));
	CHECK(r.html.contains("<button id=\"Quit\" class=\"Button\" type=\"button\" disabled on:click=\"_on_quit_pressed\">Quit</button>"));
	// Every Label of the scene has one look, so it is the class `.Label`; the overrides of the title are in it.
	CHECK(r.html.contains("<span id=\"Title\" class=\"Label\">Main Menu &amp; &lt;more&gt;</span>"));
	CHECK(r.html.contains("placeholder=\"Your name\""));
	CHECK(r.html.contains("maxlength=\"12\""));
	CHECK(r.html.contains("on:input=\"_on_name_text_changed\""));
	CHECK(r.html.contains("<label id=\"Remember\" class=\"CheckBox\"><input on:change=\"_on_remember_toggled\" type=\"checkbox\" id=\"Remember_input\" checked>Remember me</label>"));
	// A progress bar is a box with a fill and the percentage text, as the control draws it, not the browser's <progress>.
	CHECK(r.html.contains("<div id=\"Volume\" class=\"ProgressBar\" role=\"progressbar\" aria-valuemin=\"0\" aria-valuemax=\"100\" aria-valuenow=\"40\">"));
	CHECK(r.html.contains("<div class=\"fill\" style=\"left: 0; top: 0; height: 100%; width: calc(40% + 2.4px)\"></div><span class=\"percentage\">40%</span>"));
	CHECK(r.html.contains("<link rel=\"stylesheet\" href=\"menu_theme.css\">"));
	// The theme: the types the scene uses as classes, items as states, a node's overrides as a class of their own.
	const String theme = FileAccess::get_file_as_string(r.theme_path);
	CHECK(theme.contains(".Button:hover {"));
	CHECK(theme.contains(".LineEdit:focus {"));
	CHECK(theme.contains(".Label {\n\tfont-family: "));
	CHECK(theme.contains("\tfont-size: 24px;\n"));
	CHECK(theme.contains("\tcolor: #ff0000;\n"));
	CHECK(!theme.contains("Button[item="));
	CHECK(!theme.contains("--godot-"));
	// The rules: anchors, containers, size flags.
	CHECK(r.css.contains("#Menu {"));
	CHECK(r.css.contains("\tleft: 0;\n\ttop: 0;\n\twidth: 100%;\n\theight: 100%;"));
	CHECK(r.css.contains("left: calc(50% - 200px)"));
	CHECK(r.css.contains("top: calc(50% - 150px)"));
	CHECK(r.css.contains("width: 400px"));
	CHECK(r.css.contains("padding: 16px 24px 12px 20px"));
	CHECK(r.css.contains("display: flex;\n\tflex-direction: column;\n\tgap: 10px"));
	CHECK(r.css.contains("flex: 1 0 0;"));
	CHECK(r.css.contains("flex: 2 0 0;"));
	CHECK(r.css.contains("min-height: 40px"));
	// The stub has one method per distinct handler.
	CHECK(r.script.contains("extends HtmlView"));
	CHECK(r.script.contains("func _on_start_pressed(_event: HtmlEvent) -> void:"));
	CHECK(r.script.contains("func _on_remember_toggled(_event: HtmlEvent) -> void:"));
	CHECK(r.script.contains("document = load("));
	// A signal with no page event is reported, not dropped.
	CHECK(has_unsupported(r, "gui_input"));
	CHECK(!r.script.contains("_on_quit_gui_input"));
	// The page loads without a warning, and its handlers find the stub's methods' names.
	HtmlView *view = load_page(r, Size2(800, 600));
	CHECK(view->get_css_warnings().is_empty());
	CHECK(view->get_element_by_id("Start").is_valid());
	CHECK(view->get_element_by_id("Remember_input").is_valid());
	memdelete(view);
}

TEST_CASE("[HtmlUI][EditorTools][SceneToHtml][SceneTree] what has no mapping is a commented placeholder and a note, never dropped") {
	const HtmlSceneConverter::Result r = convert("mixed", MIXED, false);
	// A Control with no mapping: a box with its children inside.
	CHECK(r.html.contains("<!-- AspectRatioContainer \"Tabs\" has no HTML mapping yet -->"));
	CHECK(r.html.contains("id=\"Inside\""));
	CHECK(has_unsupported(r, "Tabs"));
	// Nodes that are not Controls, and what is below them.
	CHECK(r.html.contains("<!-- Timer \"Timer\" is not a Control: not converted -->"));
	CHECK(r.html.contains("<!-- Node \"Sprite\" is not a Control: not converted (nor its 1 nodes below) -->"));
	CHECK(has_unsupported(r, "Timer"));
	CHECK(has_unsupported(r, "Sprite"));
	CHECK(!r.html.contains("id=\"Child\""));
	// Every node is counted: 14 in the scene.
	CHECK(r.node_count == 14);
	// A hidden node stays, hidden, with its alpha and rotation; its tint is not applied and says so.
	CHECK(r.css.contains("#Hidden {"));
	CHECK(r.css.contains("display: none"));
	CHECK(r.css.contains("rotate(28.648deg)"));
	CHECK(r.css.contains("background-color: #ff000080"));
	// The select, grid columns and the BBCode.
	CHECK(r.html.contains("<option selected>Small</option><option>Large</option>"));
	CHECK(r.css.contains("grid-template-columns: max-content auto"));
	CHECK(r.html.contains("<span style=\"display: block; text-align: center\"><b>Bold</b> and <span style=\"color: #ff0000\">red</span></span><a href=\"https://example.com\">a link</a>"));
	CHECK(!FileAccess::exists(out_dir("mixed").path_join("page").path_join("mixed_theme.css")));
}

// Task 663: a converted page looks like the scene. Every control gets a complete rule set read from the theme the engine would use for it (a theme
// on a branch of the scene included), not the browser's own styling of a button or a progress bar.
TEST_CASE("[HtmlUI][EditorTools][SceneToHtml][SceneTree] a control is written with the look of its theme, complete") {
	const HtmlSceneConverter::Result r = convert("looks", LOOKS);
	const String theme = FileAccess::get_file_as_string(r.theme_path);
	// Two Buttons with two looks: the one under the themed branch is `.Button.Themed_style` (or the plain `.Button`), the other the default theme's.
	CHECK(theme.contains("font-size: 30px"));
	CHECK(theme.contains("font-size: 16px"));
	CHECK(theme.contains("background: #ff0000"));
	CHECK(theme.contains("border-style: solid"));
	CHECK(theme.contains("border-width: 3px"));
	CHECK(theme.contains("border-color: #00ff00"));
	CHECK(theme.contains("border-radius: 6px"));
	// The padding is the content margin less the border: 10 - 3 on the sides.
	CHECK(theme.contains("padding: 0 7px"));
	CHECK(theme.contains(":hover {"));
	CHECK(theme.contains("background: #0000ff"));
	// Complete: a button's own rule resets what the browser would add (an outset border, its own font and padding).
	CHECK(theme.contains("appearance: none"));
	CHECK(theme.contains("margin: 0"));
	// The two buttons have different classes.
	const int themed = r.html.find("id=\"Themed\" class=\"");
	const int plain = r.html.find("id=\"Plain\" class=\"");
	REQUIRE(themed >= 0);
	REQUIRE(plain >= 0);
	const String themed_class = r.html.substr(themed + 20, r.html.find("\"", themed + 20) - themed - 20);
	const String plain_class = r.html.substr(plain + 19, r.html.find("\"", plain + 19) - plain - 19);
	CHECK(themed_class != plain_class);
	// The default theme's bold and italic fonts are variations of the base font (emboldened, slanted): the page synthesises both, scoped to the label.
	CHECK(theme.contains(".RichTextLabel :is(b, strong) {"));
	CHECK(theme.contains("font-weight: 700"));
	CHECK(theme.contains("-webkit-text-stroke: 0.8px currentColor"));
	CHECK(theme.contains(".RichTextLabel :is(i, em) {"));
	CHECK(theme.contains("font-style: italic"));
	// The variations are of one font file: it is saved once.
	CHECK(theme.count("@font-face") == 1);
	// The page takes the sheet without a warning.
	HtmlView *view = load_page(r, Size2(800, 600));
	CHECK(view->get_css_warnings().is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][EditorTools][SceneToHtml] BBCode becomes HTML") {
	CHECK(HtmlSceneConverter::bbcode_to_html("plain & <b>") == "plain &amp; &lt;b&gt;");
	CHECK(HtmlSceneConverter::bbcode_to_html("[b]a[/b][i]b[/i][u]c[/u][s]d[/s]") == "<b>a</b><i>b</i><u>c</u><s>d</s>");
	CHECK(HtmlSceneConverter::bbcode_to_html("[lb]x[rb]") == "[x]");
	CHECK(HtmlSceneConverter::bbcode_to_html("[url]http://a.b[/url]") == "<a href=\"http://a.b\">http://a.b</a>");
	CHECK(HtmlSceneConverter::bbcode_to_html("[img=32x16]res://i.png[/img]") == "<img src=\"res://i.png\" alt=\"\" width=\"32\" height=\"16\">");
	CHECK(HtmlSceneConverter::bbcode_to_html("[font_size=20]big[/font_size]") == "<span style=\"font-size: 20px\">big</span>");
	CHECK(HtmlSceneConverter::bbcode_to_html("[color=ff0000]x[/color]") == "<span style=\"color: #ff0000\">x</span>");
	CHECK(HtmlSceneConverter::bbcode_to_html("[ul]a\n[*]b\n[*]c[/ul]").contains("<ul>a\n<li>b\n</li><li>c</li></ul>"));
	CHECK(HtmlSceneConverter::bbcode_to_html("[wave]hi[/wave]") == "<span style=\"-godot-text-effect: wave\">hi</span>");
	// Unclosed tags are closed, a stray closer and an unknown tag are reported and the text stays.
	Vector<String> bad;
	CHECK(HtmlSceneConverter::bbcode_to_html("[b]open", &bad) == "<b>open</b>");
	CHECK(bad.is_empty());
	CHECK(HtmlSceneConverter::bbcode_to_html("x[/i]y[dropcap]z[/dropcap]", &bad) == "xy<span data-bbcode=\"dropcap\">z</span>");
	CHECK(bad.size() == 2);
	// A block tag swallows the newline after it, as RichTextLabel's paragraph does.
	CHECK(HtmlSceneConverter::bbcode_to_html("[center]a[/center]\nb").ends_with("</span>b"));
	// A bracket that is not a tag is text.
	CHECK(HtmlSceneConverter::bbcode_to_html("a [ b") == "a [ b");
}

TEST_CASE("[HtmlUI][EditorTools][SceneToHtml][SceneTree] the converted layout lands within 2 px of the engine's") {
	const HtmlSceneConverter::Result r = convert("layout", LAYOUT);
	const Size2 window(800, 600);

	// The engine's own layout of the scene in a parent of the window's size.
	Ref<PackedScene> packed = ResourceLoader::load(out_dir("layout").path_join("layout.tscn"));
	REQUIRE(packed.is_valid());
	Control *holder = memnew(Control);
	holder->set_size(window);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	Control *scene_root = Object::cast_to<Control>(packed->instantiate());
	REQUIRE(scene_root);
	holder->add_child(scene_root);
	MessageQueue::get_singleton()->flush();

	HtmlView *view = load_page(r, window);
	CHECK(view->get_css_warnings().is_empty());

	int compared = 0;
	Vector<Node *> todo;
	todo.push_back(scene_root);
	while (!todo.is_empty()) {
		Node *n = todo[todo.size() - 1];
		todo.resize(todo.size() - 1);
		for (int i = 0; i < n->get_child_count(); i++) {
			todo.push_back(n->get_child(i));
		}
		Control *c = Object::cast_to<Control>(n);
		if (!c) {
			continue;
		}
		Ref<HtmlElement> e = view->get_element_by_id(String(c->get_name()));
		REQUIRE_MESSAGE(e.is_valid(), String(c->get_name()).utf8().get_data());
		const Rect2 want = c->get_global_rect();
		const Rect2 got = e->get_bounding_rect();
		const String what = String(c->get_name()) + ": the engine has " + String(want) + ", the page " + String(got);
		const bool matches = Math::abs(want.position.x - got.position.x) <= 2.0 && Math::abs(want.position.y - got.position.y) <= 2.0 && Math::abs(want.size.x - got.size.x) <= 2.0 && Math::abs(want.size.y - got.size.y) <= 2.0;
		CHECK_MESSAGE(matches, what.utf8().get_data());
		compared++;
	}
	CHECK(compared == 27);

	memdelete(view);
	holder->queue_free();
	MessageQueue::get_singleton()->flush();
}

} // namespace TestHtmlUISceneToHtml

#endif // TOOLS_ENABLED
