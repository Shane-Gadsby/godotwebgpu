/**************************************************************************/
/*  test_html_ui_lottie_texture.h                                         */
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
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/dotlottie.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/lottie_player.h"
#include "modules/html_ui/view/lottie_texture.h"

// Task 362: LottieTexture (a Lottie animation as a Texture2D outside any HtmlView) and what a dotLottie manifest adds: its autoplay,
// loop and speed as defaults, and its themes (Lottie slots). tests/lottie/samples/themed.lottie is a still circle whose colour and
// opacity are slots; its manifest says autoplay, loop, speed 2, initial theme "green" and offers "blue" and "elsewhere" (the latter
// for another animation, so this one must not list it). A build without the `lottie` option or the zip module skips what needs them.

namespace TestHtmlUILottieTexture {

static const char *SAMPLES = "res://modules/html_ui/tests/lottie/samples/";

struct Signals : public Object {
	int looped = 0;
	int finished = 0;
	void on_looped() { looped++; }
	void on_finished() { finished++; }
};

#define SKIP_WITHOUT_LOTTIE_TEXTURE() \
	if (!LottieTexture::is_supported()) { \
		MESSAGE("built without the lottie option: skipped"); \
		return; \
	}

#define SKIP_WITHOUT_THEMES() \
	SKIP_WITHOUT_LOTTIE_TEXTURE(); \
	if (!HtmlUI::DotLottie::is_supported()) { \
		MESSAGE("built without the zip module: skipped"); \
		return; \
	}

static Ref<LottieTexture> make_texture(const String &p_name, bool p_autoplay = false) {
	Ref<LottieTexture> tex;
	tex.instantiate();
	tex->set_autoplay(p_autoplay);
	tex->set_file(String(SAMPLES) + p_name);
	return tex;
}

TEST_CASE("[HtmlUI][Lottie][LottieTexture] a .json plays into a texture of the animation's size and moves with the clock") {
	SKIP_WITHOUT_LOTTIE_TEXTURE();
	Ref<LottieTexture> tex = make_texture("circle.json");
	CHECK(tex->get_width() == 100);
	CHECK(tex->get_height() == 100);
	CHECK(tex->get_size() == Size2(100, 100));
	CHECK(tex->get_frame_count() == 60.0);
	CHECK(tex->has_alpha());
	REQUIRE(tex->get_rid().is_valid());
	Ref<Image> img = tex->get_image();
	REQUIRE(img.is_valid());
	CHECK(img->get_pixel(20, 50).a > 0.9f); // frame 0: the dot is on the left
	CHECK(img->get_pixel(50, 50).a < 0.1f);
	tex->advance(0.0);
	CHECK_FALSE(tex->is_playing());
	tex->play();
	CHECK(tex->is_playing());
	tex->advance(1.0); // frame 30
	CHECK(tex->get_frame() == 30.0);
	img = tex->get_image();
	CHECK(img->get_pixel(50, 50).a > 0.9f);
	CHECK(img->get_pixel(20, 50).a < 0.1f);
	tex->pause();
	CHECK_FALSE(tex->is_playing());
	tex->seek_progress(0.0);
	CHECK(tex->get_image()->get_pixel(20, 50).a > 0.9f);
}

TEST_CASE("[HtmlUI][Lottie][LottieTexture] the size can be chosen, and the RID stays the same through it and through a new file") {
	SKIP_WITHOUT_LOTTIE_TEXTURE();
	Ref<LottieTexture> tex = make_texture("circle.json");
	const RID before = tex->get_rid();
	REQUIRE(before.is_valid());
	tex->set_render_size(Vector2i(50, 40));
	CHECK(tex->get_width() == 50);
	CHECK(tex->get_height() == 40);
	CHECK(tex->get_rid() == before);
	CHECK(tex->get_image()->get_size() == Vector2i(50, 40));
	tex->set_render_size(Vector2i(0, 0)); // back to the composition's own size
	CHECK(tex->get_width() == 100);
	CHECK(tex->get_rid() == before);
}

TEST_CASE("[HtmlUI][Lottie][LottieTexture] looping, finishing, segments and markers") {
	SKIP_WITHOUT_LOTTIE_TEXTURE();
	Ref<LottieTexture> tex = make_texture("circle.json");
	Signals counts;
	tex->connect("looped", callable_mp(&counts, &Signals::on_looped));
	tex->connect("finished", callable_mp(&counts, &Signals::on_finished));
	CHECK(tex->get_marker_names() == PackedStringArray({ "first", "second" }));
	tex->set_loop(true);
	tex->play();
	tex->advance(2.5); // 2 s per pass: wrapped once
	CHECK(counts.looped == 1);
	CHECK(counts.finished == 0);
	CHECK(tex->is_playing());
	tex->set_loop(false);
	tex->advance(2.0);
	CHECK(counts.finished == 1);
	CHECK_FALSE(tex->is_playing());
	CHECK(tex->set_marker("second"));
	CHECK(tex->get_frame() == 30.0);
	CHECK_FALSE(tex->set_marker("nope"));
	tex->clear_segment();
	tex->set_segment(10, 20);
	CHECK(tex->get_frame() == 10.0);
	tex->set_speed(2.0f);
	CHECK(tex->get_speed() == 2.0f);
}

TEST_CASE("[HtmlUI][Lottie][LottieTexture] a file that is missing or not Lottie leaves the texture empty, not broken") {
	SKIP_WITHOUT_LOTTIE_TEXTURE();
	Ref<LottieTexture> tex;
	tex.instantiate();
	ERR_PRINT_OFF;
	tex->set_file("res://modules/html_ui/tests/lottie/samples/no_such_file.json");
	CHECK(tex->get_width() == 0);
	CHECK_FALSE(tex->get_rid().is_valid());
	PackedByteArray bad;
	bad.append_array(String("{ not lottie").to_utf8_buffer());
	CHECK(tex->load_from_buffer(bad) != OK);
	CHECK(tex->get_image().is_null());
	tex->play(); // nothing to play: harmless
	tex->advance(1.0);
	ERR_PRINT_ON;
	CHECK_FALSE(tex->is_playing());
	// A buffer of a real file loads.
	const Vector<uint8_t> json = FileAccess::get_file_as_bytes(String(SAMPLES) + "circle.json");
	PackedByteArray good;
	good.resize(json.size());
	memcpy(good.ptrw(), json.ptr(), json.size());
	CHECK(tex->load_from_buffer(good) == OK);
	CHECK(tex->get_width() == 100);
}

TEST_CASE("[HtmlUI][Lottie][DotLottie] a theme's rules become Lottie slots, and only the ones a slot can take") {
	SKIP_WITHOUT_THEMES();
	const String json = "{\"rules\":[{\"id\":\"a\",\"type\":\"Color\",\"value\":[0,1,0]},{\"id\":\"b\",\"type\":\"Scalar\",\"value\":50},"
						"{\"id\":\"c\",\"type\":\"Scalar\",\"keyframes\":[{\"t\":0,\"s\":[0]},{\"t\":10,\"s\":[100]}]},"
						"{\"id\":\"d\",\"type\":\"Text\",\"value\":{}},{\"id\":\"e\",\"type\":\"Color\",\"value\":[1,0,0],\"animations\":[\"other\"]},{\"type\":\"Color\",\"value\":[1,1,1]}]}";
	Variant theme = JSON::parse_string(json);
	const String slots = HtmlUI::DotLottie::theme_to_slots(theme, "mine");
	Dictionary parsed = JSON::parse_string(slots);
	CHECK(parsed.size() == 3); // a, b, c: Text is not a plain value, e names another animation, the last has no id
	CHECK(parsed.has("a"));
	CHECK(Dictionary(Dictionary(parsed["b"])["p"])["k"] == Variant(50.0));
	CHECK(Dictionary(Dictionary(parsed["c"])["p"])["a"] == Variant(1.0));
	CHECK(HtmlUI::DotLottie::theme_to_slots(Variant(), "mine").is_empty());
	CHECK(HtmlUI::DotLottie::theme_to_slots(JSON::parse_string("{\"rules\":[{\"id\":\"d\",\"type\":\"Text\"}]}"), "mine").is_empty());
}

TEST_CASE("[HtmlUI][Lottie][DotLottie] the manifest's playback and themes are read, the themes of other animations are not offered") {
	SKIP_WITHOUT_THEMES();
	Vector<uint8_t> json;
	HtmlUI::DotLottie::Info info;
	REQUIRE(HtmlUI::DotLottie::read(String(SAMPLES) + "themed.lottie", json, &info) == OK);
	CHECK(info.has_autoplay);
	CHECK(info.autoplay);
	CHECK(info.has_loop);
	CHECK(info.loop);
	CHECK(info.has_speed);
	CHECK(info.speed == 2.0f);
	CHECK(info.initial_theme == "green");
	REQUIRE(info.theme_ids.size() == 2);
	CHECK(info.theme_ids[0] == "green");
	CHECK(info.theme_ids[1] == "blue"); // "elsewhere" names another animation
	CHECK(info.themes.has("blue"));
	CHECK_FALSE(info.themes["blue"].is_empty());
	CHECK(info.state_machine_count == 1);
	// A manifest that says nothing about playback leaves the defaults alone.
	HtmlUI::DotLottie::Info plain;
	REQUIRE(HtmlUI::DotLottie::read(String(SAMPLES) + "circle.lottie", json, &plain) == OK);
	CHECK_FALSE(plain.has_autoplay);
	CHECK_FALSE(plain.has_loop);
	CHECK_FALSE(plain.has_speed);
	CHECK(plain.theme_ids.is_empty());
}

TEST_CASE("[HtmlUI][Lottie][LottieTexture] a dotLottie's themes recolour the texture, and its manifest sets the playback") {
	SKIP_WITHOUT_THEMES();
	Ref<LottieTexture> tex = make_texture("themed.lottie");
	CHECK(tex->get_theme() == ""); // none asked for: the manifest's initial theme (green) shows
	CHECK(tex->get_theme_ids() == PackedStringArray({ "green", "blue" }));
	CHECK(tex->is_playing()); // the manifest says autoplay, though this resource does not
	CHECK(tex->get_loop());
	Color c = tex->get_image()->get_pixel(50, 50);
	CHECK(c.g > 0.9f);
	CHECK(c.r < 0.1f);
	CHECK(c.a > 0.9f);
	tex->set_theme("blue");
	c = tex->get_image()->get_pixel(50, 50);
	CHECK(c.b > 0.9f);
	CHECK(c.g < 0.1f);
	CHECK(c.a > 0.4f);
	CHECK(c.a < 0.6f); // the theme's Scalar rule: half opacity
	tex->set_theme("none");
	c = tex->get_image()->get_pixel(50, 50);
	CHECK(c.r > 0.9f); // the file's own red
	CHECK(c.g < 0.1f);
	tex->set_theme("");
	CHECK(tex->get_image()->get_pixel(50, 50).g > 0.9f); // empty: the manifest's initial theme again
	tex->set_theme("none");
	CHECK(c.a > 0.9f);
}

TEST_CASE("[HtmlUI][Lottie][LottieTexture] the manifest's speed and loop apply, and use_manifest_playback turns them off") {
	SKIP_WITHOUT_THEMES();
	Ref<LottieTexture> tex = make_texture("themed.lottie");
	tex->advance(0.25); // speed 2 at 30 fps: 15 frames
	CHECK(tex->get_frame() == 15.0);
	Ref<LottieTexture> own;
	own.instantiate();
	own->set_use_manifest_playback(false);
	own->set_autoplay(false);
	own->set_loop(false);
	own->set_file(String(SAMPLES) + "themed.lottie");
	CHECK_FALSE(own->is_playing());
	CHECK_FALSE(own->get_loop());
	own->play();
	own->advance(0.25); // speed 1: 7.5 frames, shown as 7
	CHECK(own->get_frame() == 7.0);
}

TEST_CASE("[HtmlUI][Lottie] slots set while ThorVG's thread still loads the file are not lost") {
	SKIP_WITHOUT_LOTTIE_TEXTURE();
	// The loading thread publishes the animation before it has put in the slot values the file carries, and wrote those over any set in
	// between. Slots nothing uses make that step long, and the delay moves over it, so some of these loads always fall inside.
	String slots = "\"dot\":{\"p\":{\"a\":0,\"k\":[1,0,0,1]}}";
	for (int i = 0; i < 3000; i++) {
		slots += vformat(",\"unused_%d\":{\"p\":{\"a\":0,\"k\":[1,0,0,1]}}", i);
	}
	const CharString json = (R"({"v":"5.7.0","fr":30,"ip":0,"op":60,"w":20,"h":20,"assets":[],"layers":[{"ddd":0,"ind":1,"ty":4,"sr":1,)"
							 R"("ks":{"o":{"a":0,"k":100},"r":{"a":0,"k":0},"p":{"a":0,"k":[0,0,0]},"a":{"a":0,"k":[0,0,0]},"s":{"a":0,"k":[100,100,100]}},)"
							 R"("shapes":[{"ty":"gr","it":[{"ty":"rc","s":{"a":0,"k":[20,20]},"p":{"a":0,"k":[10,10]},"r":{"a":0,"k":0}},)"
							 R"({"ty":"fl","c":{"a":0,"k":[1,0,0,1],"sid":"dot"},"o":{"a":0,"k":100},"r":1},)"
							 R"({"ty":"tr","p":{"a":0,"k":[0,0]},"a":{"a":0,"k":[0,0]},"s":{"a":0,"k":[100,100]},"r":{"a":0,"k":0},"o":{"a":0,"k":100}}]}],)"
							 R"("ip":0,"op":60,"st":0,"bm":0}],"slots":{)" +
			slots + "}}")
									.utf8();
	int lost = 0;
	for (int i = 0; i < 100; i++) {
		HtmlUI::LottiePlayer player;
		REQUIRE(player.load((const uint8_t *)json.get_data(), json.length()) == OK);
		OS::get_singleton()->delay_usec(i * 20);
		REQUIRE(player.set_slots(R"({"dot":{"p":{"a":0,"k":[0,1,0,1]}}})"));
		REQUIRE(player.get_texture(Vector2i(20, 20)).is_valid());
		player.render_current();
		REQUIRE(player.get_image().is_valid());
		lost += player.get_image()->get_pixel(10, 10).g < 0.9f;
	}
	CHECK(lost == 0);
}

TEST_CASE("[HtmlUI][Lottie][DotLottie] <lottie> takes autoplay, loop and speed from the manifest, and a theme from its attribute") {
	SKIP_WITHOUT_THEMES();
	const String src = String(SAMPLES) + "themed.lottie";
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string("<body style='margin:0'><lottie id=a src='" + src + "'></lottie><lottie id=b src='" + src + "' theme=blue speed=1></lottie>"
																													   "<lottie id=c src='" +
			src + "' theme=nope></lottie><lottie id=d src='" + src + "' theme=none></lottie></body>");
	view->set_manual_clock(true);
	view->update_now();
	view->process_frame_for_test(0.0);
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	view->process_frame_for_test(0.25);
	CHECK(a->get_current_frame() == 15.0); // no autoplay attribute: the manifest started it, at its speed 2
	CHECK(b->get_current_frame() == 7.0); // the speed attribute wins
	REQUIRE(view->get_display_list().textures.size() == 4);
	const Color ca = view->get_display_list().textures[0]->get_image()->get_pixel(50, 50);
	const Color cb = view->get_display_list().textures[1]->get_image()->get_pixel(50, 50);
	const Color cc = view->get_display_list().textures[2]->get_image()->get_pixel(50, 50);
	CHECK(ca.g > 0.9f); // the manifest's initial theme
	CHECK(cb.b > 0.9f); // theme=blue
	CHECK(cc.r > 0.9f); // a theme that is not there: the file's own values
	CHECK(view->get_display_list().textures[3]->get_image()->get_pixel(50, 50).r > 0.9f); // theme=none says so on purpose
	view->process_frame_for_test(2.0);
	CHECK(a->get_current_frame() == 15.0); // 15 + 120 frames, wrapped twice: the manifest says loop, so it did not stop at the end
	memdelete(view);
}

} // namespace TestHtmlUILottieTexture
