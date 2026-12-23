/**************************************************************************/
/*  test_html_ui_style_variables.h                                        */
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

#include "core/object/message_queue.h"
#include "scene/2d/cpu_particles_2d.h"
#include "scene/2d/sprite_2d.h"
#ifndef _3D_DISABLED
#include "scene/3d/light_3d.h"
#endif
#ifndef _3D_DISABLED
#include "scene/3d/mesh_instance_3d.h"
#endif
#include "scene/gui/button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#ifndef _3D_DISABLED
#include "scene/resources/3d/primitive_meshes.h"
#endif
#include "scene/resources/material.h"
#include "scene/resources/particle_process_material.h"
#include "scene/resources/shader.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/theme/stylesheet_links.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_view.h"

// Style variables at runtime (task 265): ThemeDB::set_style_variable and Theme::set_stylesheet_variable_override, what follows them
// (a Theme's items and derived variables, linked properties, HtmlView pages), and the script side of a link.

namespace TestHtmlUIStyleVariables {

using namespace HtmlUI;

static Ref<Theme> make_theme(const String &p_css, Ref<CssStyleSheet> *r_sheet = nullptr) {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(p_css);
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylesheet(sheet);
	if (r_sheet) {
		*r_sheet = sheet;
	}
	return theme;
}

// Makes a theme the project theme for the length of a test, and leaves no project-wide value behind.
struct Scope {
	Ref<Theme> previous;
	Vector<String> names;
	Scope(const Ref<Theme> &p_theme) {
		previous = ThemeDB::get_singleton()->get_project_theme();
		ThemeDB::get_singleton()->set_project_theme(p_theme);
	}
	void use(const String &p_name) { names.push_back(p_name); }
	~Scope() {
		for (const String &name : names) {
			ThemeDB::get_singleton()->clear_style_variable(name);
		}
		ThemeDB::get_singleton()->set_project_theme(previous);
	}
};

class Listener : public Object {
public:
	Vector<String> names;
	Vector<bool> themed;
	void on_changed(const String &p_name, const Ref<Theme> &p_theme) {
		names.push_back(p_name);
		themed.push_back(p_theme.is_valid());
	}
};

static bool near_color(const Color &p_a, const Color &p_b) {
	return Math::abs(p_a.r - p_b.r) < 0.01 && Math::abs(p_a.g - p_b.g) < 0.01 && Math::abs(p_a.b - p_b.b) < 0.01 && Math::abs(p_a.a - p_b.a) < 0.01;
}

TEST_CASE("[HtmlUI][StyleVariables][SceneTree] a theme's own value wins over its sheet, and the items and variables built from it follow") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(":root { --accent: #3366ff; --accent-text: var(--accent); --gap: 4px; }\nButton { color: var(--accent); }\n", &sheet);
	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#3366ff")));

	theme->set_stylesheet_variable_override("--accent", Color::html("#ff0000"));
	CHECK(near_color(theme->get_color("font_color", "Button"), Color(1, 0, 0)));
	CHECK(near_color(theme->get_stylesheet_variable("--accent"), Color(1, 0, 0)));
	CHECK(theme->has_stylesheet_variable_override("--accent"));
	CHECK(theme->get_stylesheet_variable_text("--accent-text") == "#ff0000"); // derived from it in the sheet
	CHECK(theme->get_stylesheet_variable_text("--gap") == "4px"); // the others are the sheet's

	// A value no sheet declares is there too, as given.
	theme->set_stylesheet_variable_override("--made-up", 2.5);
	CHECK(theme->has_stylesheet_variable("--made-up"));
	CHECK((double)theme->get_stylesheet_variable("--made-up") == 2.5);

	// A reload of the sheet keeps it.
	sheet->set_source(":root { --accent: #00ff00; }\nButton { color: var(--accent); }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(near_color(theme->get_color("font_color", "Button"), Color(1, 0, 0)));

	theme->clear_stylesheet_variable_override("--accent");
	CHECK(near_color(theme->get_color("font_color", "Button"), Color(0, 1, 0)));
	CHECK_FALSE(theme->has_stylesheet_variable_override("--accent"));

	// What is not a variable name or a value is refused, and nothing changes.
	ERR_PRINT_OFF;
	theme->set_stylesheet_variable_override("accent", Color(1, 1, 1));
	theme->set_stylesheet_variable_override("--bad", "red; } body { color: blue");
	theme->set_stylesheet_variable_override("--bad", Vector2(1, 2));
	ERR_PRINT_ON;
	CHECK_FALSE(theme->has_stylesheet_variable("--bad"));
	CHECK_FALSE(theme->has_stylesheet_variable("accent"));
}

TEST_CASE("[HtmlUI][StyleVariables][SceneTree] a project-wide value reaches every theme with a sheet, each variable announces once") {
	Ref<Theme> project = make_theme(":root { --accent: #3366ff; --accent-dark: color-mix(in srgb, var(--accent) 50%, black); }\nButton { color: var(--accent); }\n");
	Ref<Theme> other = make_theme(":root { --accent: #888888; }\nLabel { color: var(--accent); }\n");
	Scope scope(project);
	scope.use("--accent");
	ThemeDB *db = ThemeDB::get_singleton();

	Listener *listener = memnew(Listener);

	CHECK(db->has_style_variable("--accent"));
	CHECK(near_color(db->get_style_variable("--accent"), Color::html("#3366ff"))); // the sheet's, until a value is set
	CHECK(db->get_style_variable("--nope").get_type() == Variant::NIL);

	db->connect("style_variable_changed", callable_mp(listener, &Listener::on_changed));
	db->set_style_variable("--accent", Color::html("#ff8800"));
	// Taken at once: the call is the change.
	CHECK(near_color(project->get_color("font_color", "Button"), Color::html("#ff8800")));
	CHECK(near_color(other->get_color("font_color", "Label"), Color::html("#ff8800")));
	CHECK(near_color(db->get_style_variable("--accent"), Color::html("#ff8800")));
	CHECK(project->get_stylesheet_variable_text("--accent-dark").contains("#ff8800")); // the variable the sheet built from it
	// --accent first, then the variable the sheet built from it; nobody twice, and none per theme.
	REQUIRE(listener->names.size() >= 1);
	CHECK(listener->names[0] == "--accent");
	CHECK_FALSE(listener->themed[0]);
	for (int i = 0; i < listener->names.size(); i++) {
		for (int j = i + 1; j < listener->names.size(); j++) {
			CHECK(listener->names[i] != listener->names[j]);
		}
	}

	// The same value again says nothing.
	const int count = listener->names.size();
	db->set_style_variable("--accent", Color::html("#ff8800"));
	CHECK(listener->names.size() == count);

	// A value for a name no sheet has.
	db->set_style_variable("--hp", 0.5);
	scope.use("--hp");
	CHECK((double)db->get_style_variable("--hp") == 0.5);
	CHECK(db->get_style_variable_names().has("--hp"));
	CHECK(db->get_style_variable_names().has("--accent"));

	// Clearing gives the sheets' own back.
	db->clear_style_variable("--accent");
	CHECK(near_color(project->get_color("font_color", "Button"), Color::html("#3366ff")));
	CHECK(near_color(other->get_color("font_color", "Label"), Color::html("#888888")));
	CHECK(listener->names[listener->names.size() - 1].begins_with("--"));
	db->disconnect("style_variable_changed", callable_mp(listener, &Listener::on_changed));
	memdelete(listener);
}

TEST_CASE("[HtmlUI][StyleVariables][SceneTree] a node sees the value of the theme nearest to it") {
	Ref<Theme> project = make_theme(":root { --accent: #111111; }\n");
	Ref<Theme> near_theme = make_theme(":root { --accent: #222222; }\n");
	Scope scope(project);
	Control *parent = memnew(Control);
	parent->set_theme(near_theme);
	Button *button = memnew(Button);
	parent->add_child(button);
	SceneTree::get_singleton()->get_root()->add_child(parent);
	ThemeDB *db = ThemeDB::get_singleton();

	CHECK(near_color(db->get_style_variable("--accent", button), Color::html("#222222")));
	CHECK(near_color(db->get_style_variable("--accent"), Color::html("#111111")));

	// The theme's own value is the node's; a project-wide one is read by both sheets.
	near_theme->set_stylesheet_variable_override("--accent", Color::html("#abcdef"));
	CHECK(near_color(db->get_style_variable("--accent", button), Color::html("#abcdef")));
	CHECK(near_color(db->get_style_variable("--accent"), Color::html("#111111")));
	db->set_style_variable("--accent", Color::html("#445566"));
	scope.use("--accent");
	CHECK(near_color(db->get_style_variable("--accent"), Color::html("#445566")));
	CHECK(near_color(db->get_style_variable("--accent", button), Color::html("#abcdef"))); // own value beats the project-wide one
	near_theme->clear_stylesheet_variable_override("--accent");
	CHECK(near_color(db->get_style_variable("--accent", button), Color::html("#445566")));
	memdelete(parent);
}

#ifndef _3D_DISABLED
TEST_CASE("[HtmlUI][StyleVariables][SceneTree] linking from script: nodes, resources, components, and what is refused") {
	Ref<Theme> project = make_theme(":root { --accent: #3366ff; --glow: 3; --alpha: 0.25; }\n");
	Scope scope(project);
	scope.use("--accent");
	scope.use("--glow");
	ThemeDB *db = ThemeDB::get_singleton();

	Sprite2D *sprite = memnew(Sprite2D);
	OmniLight3D *light = memnew(OmniLight3D);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	mesh->set_material_override(material);
	SceneTree::get_singleton()->get_root()->add_child(sprite);
	SceneTree::get_singleton()->get_root()->add_child(light);
	SceneTree::get_singleton()->get_root()->add_child(mesh);

	CHECK(db->link_property(sprite, "modulate", "--accent"));
	CHECK(db->link_property(sprite, "self_modulate:a", "--alpha"));
	CHECK(db->link_property(light, "light_color", "--accent"));
	CHECK(db->link_property(light, "light_energy", "--glow"));
	CHECK(db->link_property(mesh, "material_override:albedo_color", "--accent"));
	CHECK(db->link_property(mesh, "material_override:emission_energy_multiplier", "--glow"));

	// Taken as linked.
	CHECK(near_color(sprite->get_modulate(), Color::html("#3366ff")));
	CHECK(Math::is_equal_approx(sprite->get_self_modulate().a, 0.25f));
	CHECK(near_color(light->get_color(), Color::html("#3366ff")));
	CHECK(Math::is_equal_approx(light->get_param(Light3D::PARAM_ENERGY), (real_t)3.0));
	CHECK(near_color(material->get_albedo(), Color::html("#3366ff")));

	// ... and following the variable, in the call that sets it.
	db->set_style_variable("--accent", Color::html("#ff0000"));
	db->set_style_variable("--glow", 8);
	CHECK(near_color(sprite->get_modulate(), Color(1, 0, 0)));
	CHECK(near_color(light->get_color(), Color(1, 0, 0)));
	CHECK(near_color(material->get_albedo(), Color(1, 0, 0)));
	CHECK(Math::is_equal_approx(light->get_param(Light3D::PARAM_ENERGY), (real_t)8.0));
	CHECK(Math::is_equal_approx(material->get_emission_energy_multiplier(), 8.0f));
	// A text value does the same.
	db->set_style_variable("--accent", "#00ff00");
	CHECK(near_color(sprite->get_modulate(), Color(0, 1, 0)));
	CHECK(near_color(material->get_albedo(), Color(0, 1, 0)));

	// Reading the links back: the variable's name, whatever the property path.
	CHECK(db->get_property_link(sprite, "modulate") == "--accent");
	CHECK(db->get_property_link(mesh, "material_override:albedo_color") == "--accent");
	CHECK(db->get_property_link(sprite, "visible") == "");
	const Dictionary links = db->get_property_links(light);
	CHECK(links.size() == 2);
	CHECK(String(links["light_energy"]) == "--glow");
	// The link is the metadata the inspector writes and saves.
	CHECK(sprite->has_meta("_stylesheet_links"));
	CHECK(StylesheetLinks::get_link(sprite, "modulate") == "var(--accent)");

	// Refused: a property that is not there, one a style sheet cannot give, a resource that is not held.
	ERR_PRINT_OFF;
	CHECK_FALSE(db->link_property(sprite, "no_such_property", "--accent"));
	CHECK_FALSE(db->link_property(sprite, "visible", "--accent"));
	CHECK_FALSE(db->link_property(sprite, "texture:resource_name", "--accent")); // no texture held
	CHECK_FALSE(db->link_property(sprite, "modulate", ""));
	ERR_PRINT_ON;
	CHECK_FALSE(db->get_property_link(sprite, "visible").length());

	// Unlinking keeps the value and stops following.
	db->unlink_property(sprite, "modulate");
	CHECK_FALSE(StylesheetLinks::has_link(sprite, "modulate"));
	db->set_style_variable("--accent", Color::html("#0000ff"));
	CHECK(near_color(sprite->get_modulate(), Color(0, 1, 0)));
	CHECK(near_color(light->get_color(), Color(0, 0, 1)));

	memdelete(sprite);
	memdelete(light);
	memdelete(mesh);
}
#endif // _3D_DISABLED

#ifndef _3D_DISABLED
static LinkKind kind_of(const Object *p_object, const String &p_property) {
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &pi : list) {
		if (pi.name == p_property) {
			return StylesheetLinks::kind_for_property(pi.type, pi.hint, pi.hint_string, pi.name);
		}
	}
	return LINK_NONE;
}

TEST_CASE("[HtmlUI][StyleVariables][SceneTree] the inspector offers a link on the rows of colours, lights, materials, particles and shaders") {
	// The inspector decorates every row whose property takes a kind of value (StylesheetLinkEditor::_decorate): these are the kinds.
	Sprite2D *sprite = memnew(Sprite2D);
	OmniLight3D *light = memnew(OmniLight3D);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	CPUParticles2D *particles = memnew(CPUParticles2D);
	Ref<ParticleProcessMaterial> process;
	process.instantiate();
	CHECK(kind_of(sprite, "modulate") == LINK_COLOR);
	CHECK(kind_of(sprite, "self_modulate") == LINK_COLOR);
	CHECK(kind_of(light, "light_color") == LINK_COLOR);
	CHECK(kind_of(light, "light_energy") == LINK_NUMBER);
	CHECK(kind_of(material.ptr(), "albedo_color") == LINK_COLOR);
	CHECK(kind_of(material.ptr(), "emission") == LINK_COLOR);
	CHECK(kind_of(material.ptr(), "emission_energy_multiplier") == LINK_NUMBER);
	CHECK(kind_of(particles, "color") == LINK_COLOR);
	CHECK(kind_of(process.ptr(), "color") == LINK_COLOR);

	// A shader's parameters: a colour uniform is a colour, a float one a number.
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type canvas_item;\nuniform vec4 tint : source_color = vec4(1.0);\nuniform float strength : hint_range(0.0, 1.0) = 0.5;\nvoid fragment() { COLOR = texture(TEXTURE, UV) * tint * strength; }\n");
	Ref<ShaderMaterial> shader_material;
	shader_material.instantiate();
	shader_material->set_shader(shader);
	if (kind_of(shader_material.ptr(), "shader_parameter/tint") != LINK_NONE) { // a renderer that parses shaders lists them
		CHECK(kind_of(shader_material.ptr(), "shader_parameter/tint") == LINK_COLOR);
		CHECK(kind_of(shader_material.ptr(), "shader_parameter/strength") == LINK_NUMBER);
	}
	// Linked from script, a parameter follows the variable whether or not the property list names it.
	Ref<Theme> project = make_theme(":root { --tint: #204060; }\n");
	Scope scope(project);
	ThemeDB::get_singleton()->link_property(shader_material.ptr(), "shader_parameter/tint", "--tint");
	const Color tint = shader_material->get_shader_parameter("tint");
	CHECK(near_color(tint, Color::html("#204060")));
	memdelete(sprite);
	memdelete(light);
	memdelete(particles);
}
#endif // _3D_DISABLED

static String computed(const Ref<HtmlElement> &p_element, const String &p_property) {
	return p_element->get_computed_style(p_property);
}

TEST_CASE("[HtmlUI][StyleVariables][SceneTree] a page follows a value set at runtime, the theme's sheet, and keeps its own scopes") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> project = make_theme(":root { --accent: #336699; --only-theme: #112233; }\n", &sheet);
	Scope scope(project);
	scope.use("--accent");
	ThemeDB *db = ThemeDB::get_singleton();

	Control *holder = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	holder->add_child(view);
	view->load_html_string(
			"<style>:root { --page: #010203; --accent: #00ff00; }"
			" #a { color: var(--accent); } #b { color: var(--only-theme); } #c { color: var(--page); }"
			" #d { --accent: #0000ff; color: var(--accent); }</style>"
			"<p id='a'>a</p><p id='b'>b</p><p id='c'>c</p><p id='d'>d</p>");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	Ref<HtmlElement> d = view->get_element_by_id("d");
	REQUIRE(a.is_valid());
	CHECK(computed(a, "color") == "rgb(0, 255, 0)"); // the page's own, no value set yet
	CHECK(computed(b, "color") == "rgb(17, 34, 51)"); // the theme's sheet gives what the page does not declare
	CHECK(computed(c, "color") == "rgb(1, 2, 3)");

	db->set_style_variable("--accent", Color::html("#ff0000"));
	view->update_now();
	CHECK(computed(a, "color") == "rgb(255, 0, 0)"); // above the page's own declaration
	CHECK(computed(d, "color") == "rgb(0, 0, 255)"); // an element that declares it itself keeps its own scope
	CHECK(computed(c, "color") == "rgb(1, 2, 3)");

	db->set_style_variable("--only-theme", "#abcdef");
	scope.use("--only-theme");
	view->update_now();
	CHECK(computed(b, "color") == "rgb(171, 205, 239)");

	// A value of the theme the page is styled by, nearer than the project's.
	Ref<Theme> own = make_theme(":root { --x: 1; }\n");
	holder->set_theme(own);
	own->set_stylesheet_variable_override("--accent", Color::html("#123456"));
	view->update_now();
	CHECK(computed(a, "color") == "rgb(18, 52, 86)");
	own->clear_stylesheet_variable_override("--accent");
	view->update_now();
	CHECK(computed(a, "color") == "rgb(255, 0, 0)");

	// Cleared: the page's own value again.
	db->clear_style_variable("--accent");
	view->update_now();
	CHECK(computed(a, "color") == "rgb(0, 255, 0)");

	// A value set while the page is out of the tree is read when it comes back.
	holder->remove_child(view);
	db->set_style_variable("--accent", Color::html("#fedcba"));
	holder->add_child(view);
	view->update_now();
	CHECK(computed(a, "color") == "rgb(254, 220, 186)");
	memdelete(holder);
}

} // namespace TestHtmlUIStyleVariables
