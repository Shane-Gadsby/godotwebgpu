/**************************************************************************/
/*  test_html_ui_deprecated.h                                             */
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
#include "core/config/project_settings.h"
#include "core/input/input_map.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/message_queue.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/html_ui/tests/test_html_ui_api_sharp_edges.h"
#include "modules/html_ui/view/html_deprecation.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_input_glyphs.h"
#include "modules/html_ui/view/html_model.h"
#include "modules/html_ui/view/html_sound_theme.h"
#include "modules/html_ui/view/html_ui_singleton.h"
#include "modules/html_ui/view/html_ui_tester.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/lottie_texture.h"

// Task 652: the names the API had before 1.0 still work and warn once each; times are milliseconds; remove() detaches.

namespace TestHtmlUIDeprecated {

using namespace HtmlUI;
using TestHtmlUIApiSharpEdges::Printed;

// Calls p_old on p_object and says that it warned, once however often it is called.
static Variant call_old(Object *p_object, const String &p_class, const String &p_old, const Array &p_args = Array()) {
	reset_deprecation_warnings();
	Printed printed;
	const Variant result = p_object->callv(p_old, p_args);
	p_object->callv(p_old, p_args);
	INFO(p_class.utf8().get_data(), ".", p_old.utf8().get_data());
	CHECK(printed.count(p_class + "." + p_old + "() is deprecated") == 1);
	return result;
}

static Array args(const Variant &p_a = Variant(), const Variant &p_b = Variant()) {
	Array a;
	if (p_a.get_type() != Variant::NIL) {
		a.push_back(p_a);
	}
	if (p_b.get_type() != Variant::NIL) {
		a.push_back(p_b);
	}
	return a;
}

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Deprecated] HtmlView's old names") {
	HtmlView *view = make_view("<div id=a style='color:red'>hello</div>");
	const char *flags[] = { "user_agent_stylesheet", "script_handlers_enabled", "focus_on_click", "mouse_passthrough_empty", "title_tooltips", "popups_leave_view",
		"touch_text_selection", "mouse_text_selection", "report_text_overflow", "auto_lang", "auto_direction", "async_image_decode", "bind_poll", "bind_preview",
		"haptics_enabled", "stick_scroll_enabled", "virtual_cursor_enabled", "sandbox", "color_vision_correction", "sounds_enabled", "typewriter_accept" };
	for (const char *flag : flags) {
		const String name = flag;
		CHECK_MESSAGE(bool(call_old(view, "HtmlView", "get_" + name)) == bool(view->call("is_" + name)), flag);
		CHECK_MESSAGE(bool(view->get(name)) == bool(view->call("is_" + name)), flag);
	}
	call_old(view, "HtmlView", "set_content_minimum_size", args(false));
	CHECK_FALSE(bool(view->get("fit_content")));
	CHECK_FALSE(bool(call_old(view, "HtmlView", "get_content_minimum_size")));
	call_old(view, "HtmlView", "set_manual_clock", args(true));
	CHECK(bool(call_old(view, "HtmlView", "is_manual_clock")));
	call_old(view, "HtmlView", "process_frame_for_test", args(16));
	CHECK(Dictionary(call_old(view, "HtmlView", "dump_layout")).size() > 0);
	CHECK(Dictionary(call_old(view, "HtmlView", "get_update_timings")).has("layout"));
	const Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(String(call_old(view, "HtmlView", "get_computed_style", args(a, "color"))) == a->get_computed_style("color"));
	CHECK(Dictionary(call_old(view, "HtmlView", "get_computed_styles", args(a))) == a->get_computed_styles());
	CHECK(Array(call_old(view, "HtmlView", "get_matched_declarations", args(a))).size() == a->get_matched_declarations().size());
	CHECK(Array(call_old(view, "HtmlView", "get_inherited_declarations", args(a))).size() == a->get_inherited_declarations().size());
	CHECK(PackedStringArray(call_old(view, "HtmlView", "get_default_computed_properties", args(a))) == a->get_default_computed_properties());
	Array part;
	part.push_back(a);
	part.push_back("track");
	part.push_back("color");
	call_old(view, "HtmlView", "get_part_computed_style", part);
	call_old(view, "HtmlView", "get_element_at", args(Vector2(5, 5)));
	call_old(view, "HtmlView", "get_player_focused_element", args(1));
	call_old(view, "HtmlView", "get_malloc_memory_usage");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Deprecated] the format, font and input device calls moved to the HtmlUI singleton") {
	Object *ui = Engine::get_singleton()->get_singleton_object("HtmlUI");
	REQUIRE(ui);
	HtmlView *view = make_view("<p>x</p>");
	CHECK(String(call_old(view, "HtmlView", "format_number", args(1234.5, 1))) == String(ui->call("format_number", 1234.5, 1)));
	CHECK(String(call_old(view, "HtmlView", "format_percent", args(0.5))) == String(ui->call("format_percent", 0.5)));
	CHECK(String(call_old(view, "HtmlView", "format_date", args(86400.0))) == String(ui->call("format_date", 86400.0)));
	CHECK(String(call_old(view, "HtmlView", "format_currency", args(3.5, "EUR"))) == String(ui->call("format_currency", 3.5, "EUR")));
	CHECK(String(call_old(view, "HtmlView", "format_relative_time", args(-3, "day"))) == String(ui->call("format_relative_time", -3, "day")));
	call_old(view, "HtmlView", "set_fallback_fonts", args(Array()));
	call_old(view, "HtmlView", "clear_fallback_fonts");
	call_old(view, "HtmlView", "set_emoji_font", args(Ref<Font>()));
	CHECK(bool(call_old(view, "HtmlView", "is_system_fonts_enabled")) == bool(ui->call("is_system_fonts_enabled")));
	call_old(view, "HtmlView", "set_system_fonts_enabled", args(bool(ui->call("is_system_fonts_enabled"))));
	call_old(view, "HtmlView", "set_hyphenation_dictionary", args("xx", "a1b"));
	call_old(view, "HtmlView", "clear_hyphenation_dictionaries");
	call_old(view, "HtmlView", "ensure_input_actions");
	const int device = ui->call("get_input_device");
	const int family = ui->call("get_gamepad_family");
	call_old(view, "HtmlView", "set_input_device", args("gamepad", "xbox"));
	CHECK(int(ui->call("get_input_device")) == 1);
	CHECK(int(ui->call("get_gamepad_family")) == 1);
	CHECK(String(call_old(view, "HtmlView", "get_input_device")) == "gamepad");
	CHECK(String(call_old(view, "HtmlView", "get_gamepad_family")) == "xbox");
	ui->call("set_input_device", 2);
	CHECK(String(call_old(view, "HtmlView", "get_input_device")) == "touch");
	call_old(view, "HtmlView", "set_input_device_locked", args(false));
	CHECK_FALSE(bool(call_old(view, "HtmlView", "is_input_device_locked")));
	ui->call("set_input_device", device, family);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Deprecated] HtmlElement's old names and the new properties") {
	HtmlView *view = make_view("<div id=a style='height:20px;overflow:auto'><div style='height:200px'></div></div><video id=v></video>");
	const Ref<HtmlElement> a = view->get_element_by_id("a");
	const Ref<HtmlElement> v = view->get_element_by_id("v");
	a->set("volume", 0.5); // no media: quietly nothing
	a->call("set_scroll_offset", Vector2(0, 30));
	CHECK(Vector2(call_old(a.ptr(), "HtmlElement", "get_scroll_position")) == Vector2(0, 30));
	CHECK(Vector2(a->call("get_scroll_offset")) == Vector2(0, 30));
	call_old(a.ptr(), "HtmlElement", "queue_draw");
	call_old(a.ptr(), "HtmlElement", "play_sound", args("open"));
	call_old(v.ptr(), "HtmlElement", "get_current_frame");
	call_old(v.ptr(), "HtmlElement", "set_current_frame", args(0.0));
	call_old(v.ptr(), "HtmlElement", "get_preserves_pitch");
	call_old(v.ptr(), "HtmlElement", "state_machine_load", args("x"));
	call_old(v.ptr(), "HtmlElement", "state_machine_load_data", args("{}"));
	call_old(v.ptr(), "HtmlElement", "state_machine_start");
	call_old(v.ptr(), "HtmlElement", "state_machine_stop");
	call_old(v.ptr(), "HtmlElement", "state_machine_set_input", args("x", 1));
	call_old(v.ptr(), "HtmlElement", "state_machine_get_input", args("x"));
	call_old(v.ptr(), "HtmlElement", "state_machine_fire", args("x"));
	call_old(v.ptr(), "HtmlElement", "state_machine_reset_input", args("x"));
	call_old(v.ptr(), "HtmlElement", "state_machine_override_state", args("x"));
	call_old(v.ptr(), "HtmlElement", "state_machine_post_pointer", args("pointerdown", Vector2()));
	call_old(v.ptr(), "HtmlElement", "state_machine_set_open_url_policy", args(PackedStringArray()));
	for (const char *property : { "current_time", "volume", "muted", "playback_rate", "preserves_pitch", "frame", "progress", "fullscreen" }) {
		bool valid = false;
		v->get(property, &valid);
		CHECK_MESSAGE(valid, property);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Deprecated] models, sound theme, Lottie, tester") {
	Ref<HtmlModel> model;
	model.instantiate();
	call_old(model.ptr(), "HtmlModel", "notify_property", args("x"));

	reset_deprecation_warnings();
	{
		Printed printed;
		const Ref<HtmlSoundTheme> old_theme = HtmlSoundTheme::_deprecated_get_default();
		CHECK(old_theme == HtmlSoundTheme::get_default());
		CHECK(printed.count("HtmlSoundTheme.get_default() is deprecated") == 1);
	}

	Ref<LottieTexture> lottie;
	lottie.instantiate();
	call_old(lottie.ptr(), "LottieTexture", "set_speed", args(2.0));
	CHECK(float(lottie->get("playback_rate")) == 2.0f);
	CHECK(float(call_old(lottie.ptr(), "LottieTexture", "get_speed")) == 2.0f);
	call_old(lottie.ptr(), "LottieTexture", "seek_frame", args(0.0));
	call_old(lottie.ptr(), "LottieTexture", "seek_progress", args(0.0));

	HtmlView *view = make_view("<p class=a>x</p>");
	const Ref<HtmlUITester> keep = HtmlUITester::create(view);
	REQUIRE(keep.is_valid());
	HtmlUITester *tester = keep.ptr();
	CHECK(Ref<HtmlElement>(call_old(tester, "HtmlUITester", "query", args(".a"))).is_valid());
	CHECK(Array(call_old(tester, "HtmlUITester", "query_all", args(".a"))).size() == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Deprecated] renamed project settings are read under their old names") {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	const Variant repeat = ps->get_setting("html_ui/input/gamepad_repeat_delay");
	ps->set_setting("html_ui/input/pad_repeat_delay", 0.25);
	ps->set_setting("html_ui/text/glyph_cache_dir", "user://glyphs");
	// As at start: the new names are not set by the project.
	reset_deprecation_warnings();
	Printed printed;
	apply_renamed_settings(0b10001);
	CHECK(double(ps->get_setting("html_ui/input/gamepad_repeat_delay")) == 250.0);
	CHECK(String(ps->get_setting("html_ui/text/glyph_cache_folder")) == "user://glyphs");
	CHECK(printed.count("Project setting 'html_ui/input/pad_repeat_delay' is deprecated") == 1);
	CHECK(printed.count("Project setting 'html_ui/text/glyph_cache_dir' is deprecated") == 1);
	CHECK(find_renamed_settings() == 0); // the new names exist now
	ps->set_setting("html_ui/input/gamepad_repeat_delay", repeat);
	ps->set_setting("html_ui/text/glyph_cache_folder", "");
	ps->set_setting("html_ui/input/pad_repeat_delay", Variant());
	ps->set_setting("html_ui/text/glyph_cache_dir", Variant());
}

TEST_CASE("[HtmlUI][Deprecated] script times are milliseconds") {
	HtmlView *view = make_view("<div id=a>x</div>");
	view->set("tooltip_delay", 300);
	CHECK(view->get_tooltip_delay() == doctest::Approx(0.3));
	CHECK(double(view->get("tooltip_delay")) == doctest::Approx(300.0));
	view->set("drag_glide", 150);
	CHECK(view->get_drag_glide() == doctest::Approx(0.15));
	view->set("font_load_delay", 2000);
	CHECK(view->get_font_load_delay() == doctest::Approx(2.0));
	Ref<HtmlSoundTheme> theme;
	theme.instantiate();
	CHECK(double(theme->get("min_interval")) == doctest::Approx(80.0));
	const Ref<HtmlUITester> tester = HtmlUITester::create(view);
	tester->call("advance", 1000);
	CHECK(double(tester->call("get_time")) == doctest::Approx(1000.0).epsilon(0.03));
	tester->call("set_frame_time", 20);
	CHECK(double(tester->call("get_frame_time")) == doctest::Approx(20.0));
	memdelete(view);
}

#ifndef DISABLE_DEPRECATED
TEST_CASE("[HtmlUI][Deprecated] old property names still set the value, as a script using them does") {
	HtmlView *view = make_view("<p>x</p>");
	reset_deprecation_warnings();
	Printed printed;
	bool valid = false;
	view->set("content_minimum_size", false, &valid);
	CHECK(valid);
	CHECK_FALSE(bool(view->get("fit_content")));
	CHECK(printed.count("HtmlView.set_content_minimum_size() is deprecated") == 1);
	for (const char *property : { "model_history_enabled", "model_history_cap", "debug_draw", "raster_scale", "fit_content" }) {
		view->get(property, &valid);
		CHECK_MESSAGE(valid, property);
	}
	view->set("model_history_cap", 7);
	CHECK(int(view->call("get_model_history_cap")) == 7);
	Ref<LottieTexture> lottie;
	lottie.instantiate();
	lottie->set("speed", 3.0, &valid);
	CHECK(valid);
	CHECK(float(lottie->get("playback_rate")) == 3.0f);
	CHECK(printed.count("LottieTexture.set_speed() is deprecated") == 1);
	CHECK(float(lottie->get("speed")) == 3.0f);
	CHECK_FALSE(bool(view->get("content_minimum_size")));
	// Not properties, so nothing saves them again (and doctool keeps their methods).
	List<PropertyInfo> properties;
	view->get_property_list(&properties);
	lottie->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		CHECK(property.name != "content_minimum_size");
		CHECK(property.name != "speed");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Deprecated] a scene saved with the old property names loads") {
	const String path = TestUtils::get_temp_path(itos(OS::get_singleton()->get_process_id()) + "_html_old_names.tscn");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[gd_scene format=3]\n\n"
						   "[sub_resource type=\"LottieTexture\" id=\"lottie\"]\n"
						   "speed = 3.0\n\n"
						   "[node name=\"View\" type=\"HtmlView\"]\n"
						   "content_minimum_size = false\n"
						   "metadata/lottie = SubResource(\"lottie\")\n");
	}
	reset_deprecation_warnings();
	Printed printed;
	Ref<PackedScene> scene = ResourceLoader::load(path, "PackedScene", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(scene.is_valid());
	::Node *node = scene->instantiate();
	HtmlView *view = Object::cast_to<HtmlView>(node);
	REQUIRE(view != nullptr);
	CHECK_FALSE(bool(view->get("fit_content")));
	Ref<LottieTexture> lottie = view->get_meta("lottie");
	REQUIRE(lottie.is_valid());
	CHECK(float(lottie->get("playback_rate")) == 3.0f);
	CHECK(printed.count("HtmlView.set_content_minimum_size() is deprecated") == 1);
	CHECK(printed.count("LottieTexture.set_speed() is deprecated") == 1);
	memdelete(node);
}
#endif // DISABLE_DEPRECATED

TEST_CASE("[HtmlUI][Deprecated] a bind:for row that script removes: the list can still change") {
	HtmlView *view = make_view("<ul id=l><template bind:for=\"item in items\"><li bind:text=\"item\"></li></template></ul>");
	Array items;
	items.push_back("a");
	items.push_back("b");
	items.push_back("c");
	Dictionary model;
	model["items"] = items;
	view->set_model(model);
	view->update_now();
	REQUIRE(view->query_selector_all("#l li").size() == 3);
	Ref<HtmlElement> row = view->query_selector("li");
	row->remove();
	view->update_now();
	CHECK(row->is_valid()); // detached: nothing has rebuilt the list yet
	items.push_back("d");
	view->notify_changed("items");
	view->update_now();
	CHECK(view->query_selector_all("#l li").size() >= 3);
	row.unref(); // valid or not: the list owns its rows and may have destroyed this one
	view->free_detached_elements();
	items.push_back("e");
	view->notify_changed("items");
	view->update_now();
	CHECK(view->query_selector_all("#l li").size() >= 4);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Deprecated] remove() detaches: the element can be put back, and is freed with its last handle") {
	HtmlView *view = make_view("<div id=a><span id=b>b</span></div><div id=c></div>");
	const Ref<HtmlElement> c = view->get_element_by_id("c");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	b->remove();
	CHECK(b->is_valid());
	CHECK(view->get_element_by_id("b").is_null());
	CHECK(view->get_element_by_id("a")->get_child_count() == 0);
	b->remove(); // already out: nothing
	view->free_detached_elements();
	CHECK(b->is_valid()); // held
	c->append_child(b);
	CHECK(view->get_element_by_id("b").is_valid());
	CHECK(c->get_child_count() == 1);

	// Listeners stay with a moved element.
	b->remove();
	const NodeId node = b->get_node();
	b.unref();
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(view->get_dom().is_alive(node));

	// So is a created element that was never put in.
	Ref<HtmlElement> made = view->create_element("p");
	const NodeId made_node = made->get_node();
	made.unref();
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(view->get_dom().is_alive(made_node));
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Deprecated] input glyphs take the HtmlUI enums, and the old strings warn once") {
	const StringName action = "html_ui_glyph_enum_test";
	InputMap::get_singleton()->add_action(action);
	Ref<InputEventJoypadButton> button;
	button.instantiate();
	button->set_button_index(JoyButton::A);
	InputMap::get_singleton()->action_add_event(action, button);
	Ref<HtmlInputGlyphs> glyphs;
	glyphs.instantiate();

	reset_deprecation_warnings();
	{
		Printed printed;
		const Dictionary shown = glyphs->call("describe_action", action, HtmlUIBind::HtmlUI::INPUT_DEVICE_GAMEPAD, HtmlUIBind::HtmlUI::GAMEPAD_FAMILY_PLAYSTATION);
		CHECK(String(shown.get("label", "")) == "Cross");
		const Array all = glyphs->call("describe_bindings", action, HtmlUIBind::HtmlUI::INPUT_DEVICE_GAMEPAD, HtmlUIBind::HtmlUI::GAMEPAD_FAMILY_SWITCH);
		REQUIRE(all.size() == 1);
		CHECK(String(Dictionary(all[0]).get("family", "")) == "switch");
		CHECK(printed.warnings.is_empty());
		CHECK(printed.errors.is_empty());
	}
	for (const char *method : { "describe_action", "describe_bindings" }) {
		Printed printed;
		const Variant first = glyphs->call(method, action, "gamepad", "playstation");
		glyphs->call(method, action, "gamepad", "playstation");
		CHECK(first.get_type() != Variant::NIL);
		CHECK(printed.count(String("HtmlInputGlyphs.") + method + "() with a String device or family is deprecated") == 1);
	}
	{
		Printed printed;
		CHECK(Dictionary(glyphs->call("describe_action", action, 7, 0)).is_empty());
		CHECK(Array(glyphs->call("describe_bindings", action, 0, 9)).is_empty());
		CHECK(printed.errors.size() == 2);
	}
	InputMap::get_singleton()->erase_action(action);
}

TEST_CASE("[SceneTree][HtmlUI][Deprecated] Node2D and Control motion times are milliseconds") {
	Node2D *node = memnew(Node2D);
	SceneTree::get_singleton()->get_root()->add_child(node);
	Dictionary options;
	options["duration"] = 200; // Only an option all three calls take.
	Dictionary linear = options.duplicate();
	linear["easing"] = "linear";
	{
		Printed printed;
		Ref<CanvasItemMotion> motion = node->translate_to(Vector2(100, 0), linear);
		REQUIRE(motion.is_valid());
		CanvasItemMotion::process_all(0.1);
		CHECK(motion->get_progress() == doctest::Approx(0.5));
		motion->cancel();
		motion = node->play_effect("bounce", options);
		REQUIRE(motion.is_valid());
		CanvasItemMotion::process_all(0.1);
		CHECK(motion->get_progress() == doctest::Approx(0.5));
		motion->cancel();
		CHECK(printed.warnings.is_empty());
	}
	{
		// A number that looks like seconds says so, from each of the three calls.
		Printed printed;
		options["duration"] = 0.5;
		node->translate_to(Vector2(100, 0), options)->cancel();
		node->play_effect("bounce", options)->cancel();
		Node2D *burst = node->burst("sparkle", options);
		CHECK(printed.count("translate_to(): duration is 0.5 ms") == 1);
		CHECK(printed.count("play_effect(): duration is 0.5 ms") == 1);
		CHECK(printed.count("burst(): duration is 0.5 ms") == 1);
		if (burst) {
			memdelete(burst);
		}
	}
	{
		options["duration"] = 200;
		Node2D *burst = node->burst("sparkle", options);
		REQUIRE(burst);
		const ObjectID id = burst->get_instance_id();
		for (int i = 0; i < 10; i++) {
			SceneTree::get_singleton()->process(0.1);
		}
		CHECK_FALSE(ObjectDB::get_instance(id));
	}
	memdelete(node);
}

} // namespace TestHtmlUIDeprecated
