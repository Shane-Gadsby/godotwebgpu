/**************************************************************************/
/*  test_player_settings.cpp                                              */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_player_settings)

#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "scene/gui/check_box.h"
#include "scene/gui/option_button.h"
#include "scene/gui/slider.h"
#include "scene/main/player_settings.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "tests/test_utils.h"

namespace TestPlayerSettings {

class SettingLog : public Object {
	GDSOFTCLASS(SettingLog, Object);

public:
	Vector<String> log;
	void applied(const Variant &p_value) { log.push_back(p_value); }
	void changed(const StringName &p_key, const Variant &p_value) { log.push_back(String(p_key) + "=" + String(p_value)); }
	String take() {
		const String s = String(" ").join(log);
		log.clear();
		return s;
	}
};

static Dictionary saved(const String &p_path) {
	Ref<ConfigFile> file;
	file.instantiate();
	Dictionary d;
	if (file->load(p_path) == OK && file->has_section("values")) {
		for (const String &key : file->get_section_keys("values")) {
			d[key] = file->get_value("values", key);
		}
	}
	return d;
}

TEST_CASE("[SceneTree][PlayerSettings] Only what the player changed is saved, and a new default reaches everyone else") {
	const String path = TestUtils::get_temp_path("player_settings_test.cfg");
	DirAccess::remove_absolute(path);
	SettingLog log;
	{
		PlayerSettings settings;
		settings.set_path(path);
		settings.connect("changed", callable_mp(&log, &SettingLog::changed));
		settings.add("gameplay/shake", 1.0);
		settings.add("gameplay/invert_y", false, callable_mp(&log, &SettingLog::applied));
		CHECK(log.take() == "gameplay/shake=1.0 false gameplay/invert_y=false");
		settings.set_value("gameplay/invert_y", 1); // Converted to the default's type.
		CHECK(settings.get_value("gameplay/invert_y") == Variant(true));
		CHECK(settings.get_value("gameplay/invert_y").get_type() == Variant::BOOL);
		CHECK(log.take() == "true gameplay/invert_y=true");
		settings.set_value("gameplay/invert_y", true);
		CHECK(log.take() == "");
		CHECK(settings.save() == OK);
		CHECK(saved(path).size() == 1);

		// Back at the default, it follows the default again.
		settings.set_value("gameplay/shake", 0.5);
		settings.save();
		CHECK(saved(path).size() == 2);
		settings.set_value("gameplay/shake", 1.0);
		CHECK_FALSE(settings.is_changed("gameplay/shake"));
		settings.save();
		CHECK(saved(path).size() == 1);
		settings.reset("gameplay/invert_y");
		CHECK(settings.get_value("gameplay/invert_y") == Variant(false));
		settings.set_value("gameplay/invert_y", true);
		settings.set_value("gameplay/shake", 0.25);
		settings.finish(); // Without waiting for the delayed save.
		(void)log.take();
	}
	{
		PlayerSettings settings;
		settings.set_path(path);
		settings.add("gameplay/invert_y", false, callable_mp(&log, &SettingLog::applied));
		CHECK(log.take() == "true"); // Applied as it is added.
#ifdef TOOLS_ENABLED
		// Run from the editor, a changed default wins over the developer's own saved value.
		settings.add("gameplay/shake", 0.8);
		CHECK(double(settings.get_value("gameplay/shake")) == doctest::Approx(0.8));
		settings.save();
		CHECK_FALSE(saved(path).has("gameplay/shake"));
#endif
		// A setting this version of the game no longer has is kept in the file.
		Dictionary before = saved(path);
		CHECK(before.has("gameplay/invert_y"));
	}
	{
		PlayerSettings settings;
		settings.set_path(path);
		settings.add("other", 3);
		settings.set_value("other", 4);
		settings.save();
		CHECK(saved(path).has("gameplay/invert_y"));
		ERR_PRINT_OFF;
		CHECK(settings.get_value("no/such") == Variant());
		ERR_PRINT_ON;
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][PlayerSettings] Bus volumes, full screen, and Controls bound to them") {
	const String path = TestUtils::get_temp_path("player_settings_test_2.cfg");
	DirAccess::remove_absolute(path);
	AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1); // The dummy one.
	AudioServer *audio = memnew(AudioServer); // The end of the test frees it.
	audio->init();
	const int buses = audio->get_bus_count();
	audio->add_bus();
	audio->set_bus_name(buses, "Sound Effects");
	audio->set_bus_volume_linear(buses, 0.5);
	{
		PlayerSettings settings;
		settings.set_path(path);
		CHECK(double(settings.get_value("audio/sound_effects")) == doctest::Approx(0.5));
		settings.set_value("audio/sound_effects", 0.25);
		CHECK(audio->get_bus_volume_linear(buses) == doctest::Approx(0.25));
		CHECK(double(settings.get("audio_sound_effects")) == doctest::Approx(0.25));
		settings.set("audio_sound_effects", 0.75);
		CHECK(double(settings.get_value("audio/sound_effects")) == doctest::Approx(0.75));

		// A bus added later has a setting too.
		audio->add_bus();
		audio->set_bus_name(buses + 1, "Voice");
		audio->set_bus_volume_linear(buses + 1, 1.0);
		audio->emit_signal("bus_layout_changed");
		CHECK(settings.has("audio/voice"));

		HSlider *slider = memnew(HSlider); // 0 to 100
		SceneTree::get_singleton()->get_root()->add_child(slider); // A Range outside the tree reports nothing.
		settings.bind_control(slider, "audio/sound_effects");
		CHECK(slider->get_value() == doctest::Approx(75));
		slider->set_value(40);
		CHECK(double(settings.get_value("audio/sound_effects")) == doctest::Approx(0.4));
		settings.set_value("audio/sound_effects", 0.1);
		CHECK(slider->get_value() == doctest::Approx(10));

		CheckBox *box = memnew(CheckBox);
		settings.bind_control(box, "video/fullscreen");
		CHECK_FALSE(box->is_pressed());
		box->set_pressed(true);
		CHECK(settings.get_value("video/window_mode") == Variant("fullscreen"));
		settings.set_value("video/window_mode", "windowed");
		CHECK_FALSE(box->is_pressed());
		settings.set_value("video/window_mode", "exclusive_fullscreen");
		CHECK(box->is_pressed());
		box->set_pressed(false);
		CHECK_FALSE(settings.is_changed("video/window_mode"));

		OptionButton *options = memnew(OptionButton);
		options->add_item("Easy", 10);
		options->add_item("Hard", 20);
		settings.add("gameplay/difficulty", 10);
		settings.bind_control(options, "gameplay/difficulty");
		options->select(1);
		options->emit_signal("item_selected", 1);
		CHECK(settings.get_value("gameplay/difficulty") == Variant(20));
		settings.reset_all();
		CHECK(options->get_selected() == 0);
		CHECK(slider->get_value() == doctest::Approx(50));

		settings.set_value("audio/sound_effects", 0.3);
		memdelete(slider); // A bound Control may go away.
		settings.set_value("audio/sound_effects", 0.2);
		memdelete(box);
		memdelete(options);
		settings.finish();
	}
	audio->set_bus_volume_linear(buses, 0.5);
	{
		PlayerSettings settings;
		settings.set_path(path);
		settings.start(SceneTree::get_singleton()); // What the engine does before the first scene.
		CHECK(audio->get_bus_volume_linear(buses) == doctest::Approx(0.2));
	}
	audio->set_bus_count(buses);
	DirAccess::remove_absolute(path);
}

} // namespace TestPlayerSettings
