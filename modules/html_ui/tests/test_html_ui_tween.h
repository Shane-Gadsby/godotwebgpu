/**************************************************************************/
/*  test_html_ui_tween.h                                                  */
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

#include "core/config/engine.h"
#include "scene/animation/animation_player.h"
#include "scene/animation/tween.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_css.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Tween and AnimationPlayer on CSS properties: HtmlElement.css / "css/<property>" and HtmlView "css/<selector>/<property>".

namespace TestHtmlUITween {

using namespace HtmlUI;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((double)(m_got) - (double)(m_want)) < 0.01, "got ", (double)(m_got), ", expected ", (double)(m_want))

static const char *PAGE = "<style>html,body{margin:0} #a{position:absolute;left:10px;top:20px;width:100px;height:50px;background:#ff0000;opacity:0.8;color:#000}</style><div id=a></div><div id=b class=card style='position:absolute;left:0;top:100px;width:40px;height:40px'></div>";

static HtmlView *make() {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(PAGE);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Tween] element.css reads and writes properties as the type that fits them") {
	HtmlView *view = make();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlCss> css = a->get_css();
	REQUIRE(css.is_valid());
	CHECK(css->get("opacity").get_type() == Variant::FLOAT);
	CHECK_NEAR((double)css->get("opacity"), 0.8);
	CHECK_NEAR((double)css->get("left"), 10.0);
	CHECK_NEAR((double)css->get("width"), 100.0);
	CHECK(css->get("background-color") == Variant(Color(1, 0, 0)));
	CHECK(css->get("background_color") == Variant(Color(1, 0, 0))); // snake_case, as GDScript writes it
	CHECK(css->get("translate") == Variant(Vector2())); // none is a zero pair, so a track keeps its type
	CHECK(css->get("scale") == Variant(Vector2(1, 1)));
	CHECK_NEAR((double)css->get("rotate"), 0.0);
	CHECK(css->get("display") == Variant("block"));
	css->set("opacity", 0.25);
	css->set("left", 40.0);
	css->set("background_color", Color(0, 0, 1, 0.5));
	css->set("translate", Vector2(5, 7));
	css->set("rotate", 45.0);
	css->set("scale", Vector2(2, 3));
	css->set("transform-origin", "left top");
	CHECK(a->get_computed_style("opacity") == "0.25");
	CHECK(a->get_computed_style("left") == "40px");
	CHECK(a->get_computed_style("background-color") == "rgba(0, 0, 255, 0.5)");
	CHECK(a->get_computed_style("translate") == "5px 7px");
	CHECK(a->get_computed_style("rotate") == "45deg");
	CHECK(a->get_computed_style("scale") == "2 3");
	CHECK(css->get("translate") == Variant(Vector2(5, 7)));
	CHECK(css->get("scale") == Variant(Vector2(2, 3)));
	CHECK_NEAR((double)css->get("rotate"), 45.0);
	// The same through the element's own css/ and style/ names, and an empty value removing the declaration.
	a->set("css/opacity", 0.5);
	CHECK_NEAR((double)a->get("style/opacity"), 0.5);
	css->set("left", "");
	CHECK(a->get_style("left") == "");
	// Not a property.
	ERR_PRINT_OFF;
	bool valid = true;
	css->get("not-a-property");
	a->get("css/not-a-property", &valid);
	ERR_PRINT_ON;
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Tween] tween_property on css:opacity, css/left and a view's css/<selector>/<property>") {
	HtmlView *view = make();
	SceneTree::get_singleton()->get_root()->add_child(view);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<Tween> tween = SceneTree::get_singleton()->create_tween();
	tween->set_parallel(true);
	tween->tween_property(a.ptr(), NodePath("css:opacity"), 0.0, 1.0)->set_trans(Tween::TRANS_LINEAR);
	tween->tween_property(a.ptr(), NodePath("css/left"), 110.0, 1.0)->set_trans(Tween::TRANS_LINEAR);
	tween->tween_property(a.ptr(), NodePath("css:background-color"), Color(0, 0, 1), 1.0)->set_trans(Tween::TRANS_LINEAR);
	tween->tween_property(a.ptr(), NodePath("css:translate"), Vector2(40, 80), 1.0)->set_trans(Tween::TRANS_LINEAR);
	tween->tween_property(view, NodePath("css/.card/width"), 140.0, 1.0)->set_trans(Tween::TRANS_LINEAR);
	tween->custom_step(0.0);
	tween->custom_step(0.5);
	CHECK(a->get_computed_style("opacity") == "0.4");
	CHECK(a->get_computed_style("left") == "60px");
	CHECK(a->get_computed_style("background-color") == "rgb(128, 0, 128)");
	CHECK(a->get_computed_style("translate") == "20px 40px");
	CHECK(view->get_element_by_id("b")->get_computed_style("width") == "90px");
	tween->custom_step(0.6);
	CHECK(a->get_computed_style("opacity") == "0");
	CHECK(a->get_computed_style("left") == "110px");
	CHECK(a->get_computed_style("translate") == "40px 80px");
	CHECK_FALSE(tween->is_running());
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Tween] an AnimationPlayer track on HtmlView:css/#id/property") {
	::Node *holder = memnew(::Node);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	HtmlView *view = make();
	view->set_name("View");
	holder->add_child(view);
	AnimationPlayer *player = memnew(AnimationPlayer);
	holder->add_child(player);
	Ref<Animation> anim;
	anim.instantiate();
	anim->set_length(1.0);
	const int t_opacity = anim->add_track(Animation::TYPE_VALUE);
	anim->track_set_path(t_opacity, NodePath("View:css/#a/opacity"));
	anim->track_insert_key(t_opacity, 0.0, 0.0);
	anim->track_insert_key(t_opacity, 1.0, 1.0);
	const int t_move = anim->add_track(Animation::TYPE_VALUE);
	anim->track_set_path(t_move, NodePath("View:css/#a/translate"));
	anim->track_insert_key(t_move, 0.0, Vector2(0, 0));
	anim->track_insert_key(t_move, 1.0, Vector2(100, 50));
	Ref<AnimationLibrary> lib;
	lib.instantiate();
	lib->add_animation("slide", anim);
	player->add_animation_library("", lib);
	player->play("slide");
	player->advance(0.0);
	player->advance(0.5);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(a->get_computed_style("opacity") == "0.5");
	CHECK(a->get_computed_style("translate") == "50px 25px");
	player->advance(0.5);
	CHECK(a->get_computed_style("opacity") == "1");
	CHECK(a->get_computed_style("translate") == "100px 50px");
	SceneTree::get_singleton()->get_root()->remove_child(holder);
	memdelete(holder);
}

TEST_CASE("[HtmlUI][Tween] the view lists css/#id/property for the elements that have an id, so the editor can key tracks") {
	HtmlView *view = make();
	List<PropertyInfo> props;
	view->list_css_properties(&props);
	int opacity = 0, others = 0;
	for (const PropertyInfo &p : props) {
		if (p.name == "css/#a/opacity") {
			opacity++;
			CHECK(p.type == Variant::FLOAT);
			CHECK((p.usage & PROPERTY_USAGE_STORAGE) == 0); // never saved with the scene
		} else if (String(p.name).begins_with("css/#a/translate")) {
			CHECK(p.type == Variant::VECTOR2);
		} else if (String(p.name).begins_with("css/#a/")) {
			others++;
		}
	}
	CHECK(opacity == 1);
	CHECK(others > 5);
	// What it lists is readable and writable on the view.
	CHECK_NEAR((double)view->get("css/#a/opacity"), 0.8);
	view->set("css/#a/opacity", 0.3);
	CHECK(view->get_element_by_id("a")->get_computed_style("opacity") == "0.3");
	memdelete(view);
}

} // namespace TestHtmlUITween
