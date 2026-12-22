/**************************************************************************/
/*  test_html_ui_lottie.h                                                 */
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
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/dotlottie.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/lottie_json.h"
#include "modules/html_ui/view/lottie_player.h"

// Task 245: Lottie animations (ThorVG's loader without expressions) as <lottie> and <img src="x.json">. The samples are in
// tests/lottie/samples (made by gen_samples.py, CC0, and three files of lottie-web's test folder, MIT: tests/lottie/README.md); the
// reference pictures are lottie-web's in Chrome 159 (tests/lottie/reference.mjs). A build without the `lottie` option skips all of it.

namespace TestHtmlUILottie {

using namespace HtmlUI;

static const char *SAMPLES = "res://modules/html_ui/tests/lottie/samples/";
static const char *REFERENCES = "res://modules/html_ui/tests/lottie/references/";

static Vector<uint8_t> read_sample(const String &p_name) {
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(String(SAMPLES) + p_name + ".json");
	REQUIRE_MESSAGE(bytes.size() > 0, vformat("missing sample %s", p_name));
	return bytes;
}

static bool load_sample(LottiePlayer &r_player, const String &p_name) {
	const Vector<uint8_t> bytes = read_sample(p_name);
	return r_player.load(bytes.ptr(), bytes.size()) == OK;
}

// How far a picture is from the reference, both laid over white: the share of pixels where a channel is more than 40/255 away,
// and the mean channel difference in 0..255.
struct Diff {
	double off = 0.0;
	double mean = 0.0;
	double worst = 0.0;
};

static Color over_white(const Color &p_c) {
	return Color(p_c.r * p_c.a + (1.0f - p_c.a), p_c.g * p_c.a + (1.0f - p_c.a), p_c.b * p_c.a + (1.0f - p_c.a), 1.0f);
}

static Diff compare_images(const Ref<Image> &p_got, const Ref<Image> &p_ref) {
	Diff d;
	REQUIRE(p_got.is_valid());
	REQUIRE(p_ref.is_valid());
	REQUIRE(p_got->get_size() == p_ref->get_size());
	int64_t off = 0;
	double sum = 0.0;
	const int w = p_got->get_width(), h = p_got->get_height();
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const Color a = over_white(p_got->get_pixel(x, y)), b = over_white(p_ref->get_pixel(x, y));
			const double m = MAX(MAX(Math::abs(a.r - b.r), Math::abs(a.g - b.g)), Math::abs(a.b - b.b)) * 255.0;
			sum += (Math::abs(a.r - b.r) + Math::abs(a.g - b.g) + Math::abs(a.b - b.b)) * 255.0 / 3.0;
			if (m > 40.0) {
				off++;
			}
			d.worst = MAX(d.worst, m);
		}
	}
	d.off = (double)off / (double)(w * h);
	d.mean = sum / (double)(w * h);
	return d;
}

static Ref<Image> reference_image(const String &p_name, int p_frame) {
	Ref<Image> img = Image::load_from_file(vformat("%s%s_f%d.png", REFERENCES, p_name, p_frame));
	REQUIRE_MESSAGE(img.is_valid(), vformat("missing reference %s", p_name));
	img->convert(Image::FORMAT_RGBA8);
	return img;
}

// ThorVG's picture of p_frame of a sample at p_size.
static Ref<Image> draw_frame(const String &p_name, int p_frame, const Vector2i &p_size) {
	LottiePlayer player;
	REQUIRE(load_sample(player, p_name));
	player.set_frame(p_frame);
	Ref<Texture2D> tex = player.get_texture(p_size);
	REQUIRE(tex.is_valid());
	Ref<Image> img = player.get_image();
	REQUIRE(img.is_valid());
	return img;
}

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->set_raster_scale(1.0f);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Rect2 border_rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]].border_rect;
}

static const PaintOp *image_op(HtmlView *p_view, int p_index = 0) {
	int n = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.type == PAINT_IMAGE && n++ == p_index) {
			return &op;
		}
	}
	return nullptr;
}

struct EventCounter : public Object {
	int count = 0;
	void on(const Ref<HtmlEvent> &) { count++; }
};

#define SKIP_WITHOUT_LOTTIE() \
	if (!LottiePlayer::is_supported()) { \
		MESSAGE("built without the lottie option: skipped"); \
		return; \
	}

// ---- the file ----

TEST_CASE("[HtmlUI][Lottie] a file gives its size, frames, rate, duration and markers") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	REQUIRE(load_sample(p, "circle"));
	CHECK(p.get_size() == Vector2(100, 100));
	CHECK(p.get_frame_count() == 60.0f);
	CHECK(p.get_frame_rate() == doctest::Approx(30.0f));
	CHECK(p.get_duration() == doctest::Approx(2.0));
	REQUIRE(p.get_marker_count() == 2);
	CHECK(p.get_marker(0).name == "first");
	CHECK(p.get_marker(0).begin == 0.0f);
	CHECK(p.get_marker(1).name == "second");
	CHECK(p.get_marker(1).begin == 30.0f);
	CHECK(p.get_marker(1).end == 60.0f);

	LottiePlayer rock;
	REQUIRE(load_sample(rock, "adrock"));
	CHECK(rock.get_size() == Vector2(690, 913));
	CHECK(rock.get_frame_count() == 20.0f);
	LottiePlayer dalek;
	REQUIRE(load_sample(dalek, "dalek"));
	CHECK(dalek.get_frame_count() == 290.0f);
	CHECK(dalek.get_duration() == doctest::Approx(290.0 / 30.0));
}

TEST_CASE("[HtmlUI][Lottie] a file that uses expressions loads and draws its static values") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	REQUIRE(load_sample(p, "starfish")); // loopOut and effect() expressions: no engine for them, no crash either
	CHECK(p.get_size() == Vector2(800, 600));
	p.set_frame(100);
	CHECK(p.get_texture(Vector2i(200, 150)).is_valid());
}

// ---- seeking, markers and segments ----

TEST_CASE("[HtmlUI][Lottie] seeking lands on the frame asked for") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	REQUIRE(load_sample(p, "circle"));
	p.set_frame(0);
	CHECK(p.get_frame() == 0.0f);
	p.set_frame(30);
	CHECK(p.get_frame() == 30.0f);
	CHECK(p.get_time() == doctest::Approx(1.0));
	CHECK(p.get_progress() == doctest::Approx(0.5f));
	p.set_frame(12.5f); // a fraction is drawn as it is
	CHECK(p.get_frame() == doctest::Approx(12.5f));
	p.set_time(0.5);
	CHECK(p.get_frame() == doctest::Approx(15.0f));
	p.set_progress(0.25f);
	CHECK(p.get_frame() == doctest::Approx(15.0f));
	CHECK(p.get_time() == doctest::Approx(0.5));
	p.set_frame(500); // past the end is the last frame, before the start the first
	CHECK(p.get_frame() == 59.0f);
	p.set_frame(-5);
	CHECK(p.get_frame() == 0.0f);
	p.set_time(Math::NaN); // nonsense does not stick
	CHECK(Math::is_finite(p.get_time()));
}

TEST_CASE("[HtmlUI][Lottie] a marker or a segment plays only its part") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	REQUIRE(load_sample(p, "circle"));
	REQUIRE(p.set_marker("second"));
	CHECK(p.get_segment_begin() == 30.0f);
	CHECK(p.get_segment_end() == 60.0f);
	CHECK(p.get_duration() == doctest::Approx(1.0));
	CHECK(p.get_frame() == 30.0f); // back at the start of the part
	p.set_frame(45);
	CHECK(p.get_frame() == 45.0f);
	CHECK(p.get_progress() == doctest::Approx(0.5f));
	p.set_frame(10); // before the part: its first frame
	CHECK(p.get_frame() == 30.0f);
	CHECK_FALSE(p.set_marker("nope"));
	p.set_segment(10, 20);
	CHECK(p.get_duration() == doctest::Approx(10.0 / 30.0));
	CHECK(p.get_frame() == 10.0f);
	p.set_segment(20, 10); // an end before the begin is the rest
	CHECK(p.get_segment_end() == 60.0f);
	p.clear_segment();
	CHECK(p.get_segment_begin() == 0.0f);
	CHECK(p.get_duration() == doctest::Approx(2.0));
}

// ---- the clock ----

TEST_CASE("[HtmlUI][Lottie] the clock plays, loops, ends and runs backwards") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	REQUIRE(load_sample(p, "circle"));
	CHECK_FALSE(p.is_playing());
	CHECK_FALSE(p.advance(1.0).frame_changed); // paused: nothing moves
	CHECK(p.play());
	CHECK_FALSE(p.play());
	LottiePlayer::Tick t = p.advance(0.5);
	CHECK(t.frame_changed);
	CHECK(p.get_frame() == 15.0f);
	t = p.advance(0.01); // a third of a frame: the same picture
	CHECK_FALSE(t.frame_changed);
	CHECK(p.get_frame() == 15.0f);
	t = p.advance(0.03);
	CHECK(t.frame_changed);
	CHECK(p.get_frame() == 16.0f);
	p.set_speed(2.0f);
	p.set_time(0.0);
	p.advance(0.5);
	CHECK(p.get_frame() == 30.0f);

	// To the end: it stops on the last frame and says so once.
	p.set_speed(1.0f);
	t = p.advance(5.0);
	CHECK(t.ended);
	CHECK_FALSE(t.looped);
	CHECK(p.has_ended());
	CHECK_FALSE(p.is_playing());
	CHECK(p.get_frame() == 59.0f);
	CHECK_FALSE(p.advance(1.0).ended);
	// play() after the end starts again.
	CHECK(p.play());
	CHECK(p.get_frame() == 0.0f);
	CHECK_FALSE(p.has_ended());

	// Looping wraps and says so.
	p.set_loop(true);
	t = p.advance(2.5);
	CHECK(t.looped);
	CHECK_FALSE(t.ended);
	CHECK(p.is_playing());
	CHECK(p.get_frame() == 15.0f);

	// Backwards: a fresh animation starts at its end.
	LottiePlayer q;
	REQUIRE(load_sample(q, "circle"));
	q.set_speed(-1.0f);
	q.play();
	CHECK(q.get_frame() == 59.0f);
	q.advance(1.0);
	CHECK(q.get_frame() == 30.0f);
	t = q.advance(5.0);
	CHECK(t.ended);
	CHECK(q.get_frame() == 0.0f);

	// A segment loops inside itself.
	LottiePlayer s;
	REQUIRE(load_sample(s, "circle"));
	s.set_marker("second");
	s.set_loop(true);
	s.play();
	t = s.advance(1.25);
	CHECK(t.looped);
	CHECK(s.get_frame() == 37.0f);
}

TEST_CASE("[HtmlUI][Lottie] a frame is drawn only when it changes, into one texture") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	REQUIRE(load_sample(p, "circle"));
	bool recreated = false;
	Ref<Texture2D> tex = p.get_texture(Vector2i(50, 50), &recreated);
	REQUIRE(tex.is_valid());
	CHECK(recreated);
	CHECK(p.get_render_count() == 1);
	CHECK(p.get_texture(Vector2i(50, 50), &recreated) == tex);
	CHECK_FALSE(recreated);
	CHECK(p.get_render_count() == 1); // asking again draws nothing
	p.play();
	int drawn = 0;
	for (int i = 0; i < 60; i++) { // 60 display frames at 60 Hz: 30 pictures of a 30 fps file
		p.advance(1.0 / 60.0);
		if (p.render_current()) {
			drawn++;
		}
	}
	CHECK(drawn == 30);
	CHECK(p.get_render_count() == 31);
	CHECK(p.get_texture(Vector2i(50, 50)) == tex); // the same texture all along
	CHECK_FALSE(p.render_current());
	// Another size is another texture.
	Ref<Texture2D> other = p.get_texture(Vector2i(80, 80), &recreated);
	REQUIRE(other.is_valid());
	CHECK(recreated);
	CHECK(other != tex);
	CHECK(other->get_size() == Size2(80, 80));
}

// ---- pixels against lottie-web ----

struct PixelCase {
	const char *name;
	int frame;
	Vector2i size;
	double off; // the allowed share of pixels more than 40/255 away
	double mean;
};

// Measured with ThorVG 1.1.3 against lottie-web 5.13 in Chrome 159 (tests/lottie/README.md); each limit is about twice the
// measurement, tight enough that a frame off by one fails (see the next case).
static const PixelCase PIXEL_CASES[] = {
	{ "circle", 0, Vector2i(100, 100), 0.0005, 0.1 },
	{ "circle", 15, Vector2i(100, 100), 0.0005, 0.1 },
	{ "circle", 30, Vector2i(100, 100), 0.0005, 0.1 },
	{ "circle", 59, Vector2i(100, 100), 0.0005, 0.1 },
	{ "loader", 0, Vector2i(64, 64), 0.003, 0.8 },
	{ "loader", 15, Vector2i(64, 64), 0.003, 0.8 },
	{ "loader", 30, Vector2i(64, 64), 0.003, 0.8 },
	{ "loader", 45, Vector2i(64, 64), 0.003, 0.8 },
	{ "heart", 0, Vector2i(64, 64), 0.001, 0.6 },
	{ "heart", 15, Vector2i(64, 64), 0.001, 0.6 },
	{ "heart", 30, Vector2i(64, 64), 0.001, 0.6 },
	{ "tiles", 0, Vector2i(96, 96), 0.001, 0.7 },
	{ "tiles", 12, Vector2i(96, 96), 0.001, 0.7 },
	{ "tiles", 24, Vector2i(96, 96), 0.001, 0.7 },
	{ "tiles", 47, Vector2i(96, 96), 0.001, 0.7 },
	{ "tiles_big", 24, Vector2i(256, 256), 0.001, 0.3 },
	{ "dalek", 0, Vector2i(480, 270), 0.001, 0.05 },
	{ "dalek", 100, Vector2i(480, 270), 0.002, 0.4 }, // a v3.1.6 file: its 0..255 colours (LottieJson::normalise_legacy_colours)
	{ "dalek", 200, Vector2i(480, 270), 0.01, 1.2 },
	{ "adrock", 0, Vector2i(345, 456), 0.01, 0.5 }, // a v4.0.0 file. Frame 100 is not here: its merge paths (38) are ThorVG's "not supported yet"
};

TEST_CASE("[HtmlUI][Lottie] fixed frames match lottie-web's in Chrome") {
	SKIP_WITHOUT_LOTTIE();
	const bool stats = !OS::get_singleton()->get_environment("LOTTIE_STATS").is_empty();
	for (const PixelCase &c : PIXEL_CASES) {
		const String file = String(c.name).begins_with("tiles_big") ? "tiles" : String(c.name);
		Ref<Image> got = draw_frame(file, c.frame, c.size);
		const Diff d = compare_images(got, reference_image(c.name, c.frame));
		const String dump = OS::get_singleton()->get_environment("LOTTIE_DUMP");
		if (!dump.is_empty()) {
			got->save_png(vformat("%s/%s_f%d.png", dump, c.name, c.frame));
		}
		if (stats) {
			print_line(vformat("lottie pixels %s f%d: off %.4f%% mean %.3f worst %.0f", c.name, c.frame, d.off * 100.0, d.mean, d.worst));
		}
		CHECK_MESSAGE(d.off <= c.off, vformat("%s frame %d: %.3f%% of the pixels are off", c.name, c.frame, d.off * 100.0));
		CHECK_MESSAGE(d.mean <= c.mean, vformat("%s frame %d: mean difference %.3f", c.name, c.frame, d.mean));
	}
}

TEST_CASE("[HtmlUI][Lottie] the pixel check fails for a frame off by one") {
	SKIP_WITHOUT_LOTTIE();
	// The same comparison with ThorVG's frame 16 against lottie-web's frame 15 must be over the limit, or the cases above could not
	// tell a seek that lands a frame early or late.
	for (const PixelCase &c : PIXEL_CASES) {
		if (c.frame == 0 || c.frame == 47 || c.frame == 59 || String(c.name) == "tiles_big" || String(c.name) == "dalek" || String(c.name) == "adrock") {
			continue;
		}
		Ref<Image> got = draw_frame(String(c.name), c.frame + 1, c.size);
		const Diff d = compare_images(got, reference_image(c.name, c.frame));
		CHECK_MESSAGE((d.off > c.off || d.mean > c.mean), vformat("%s frame %d against %d passes: the limits are too loose", c.name, c.frame + 1, c.frame));
	}
}

// ---- the element ----

TEST_CASE("[HtmlUI][Lottie] a <lottie> is a replaced element with the file's size and ratio") {
	SKIP_WITHOUT_LOTTIE();
	const String src = String(SAMPLES) + "circle.json";
	HtmlView *view = make_view("<body style='margin:0'><lottie id=a src='" + src + "'></lottie><lottie id=b src='" + src + "' width=50></lottie>"
																														   "<lottie id=c src='" +
			src + "' style='width:200px;height:100px'></lottie><lottie id=d></lottie><img id=e src='" + src + "'></body>");
	view->update_now();
	CHECK(border_rect_of(view, "a").size == Size2(100, 100));
	CHECK(border_rect_of(view, "b").size == Size2(50, 50)); // the ratio gives the other side
	CHECK(border_rect_of(view, "c").size == Size2(200, 100));
	CHECK(border_rect_of(view, "d").size == Size2(300, 150)); // no file: the default replaced size
	CHECK(border_rect_of(view, "e").size == Size2(100, 100)); // an <img> of a .json file is the same animation
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(a->get_frame_count() == 60.0);
	CHECK(a->get_frame_rate() == doctest::Approx(30.0));
	CHECK(a->get_duration() == doctest::Approx(2.0));
	CHECK(a->is_paused()); // no autoplay
	CHECK(view->get_element_by_id("e")->get_frame_count() == 60.0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie] the picture is drawn at the box's size and follows object-fit") {
	SKIP_WITHOUT_LOTTIE();
	const String src = String(SAMPLES) + "circle.json";
	HtmlView *view = make_view("<body style='margin:0'><lottie id=a src='" + src + "' style='width:200px;height:100px'></lottie></body>");
	view->update_now();
	const PaintOp *op = image_op(view);
	REQUIRE(op != nullptr);
	CHECK(op->shape.rect.size == Size2(100, 100)); // contain, the UA default
	CHECK(op->shape.rect.position == Vector2(50, 0));
	Ref<Texture2D> tex = view->get_display_list().textures[0];
	CHECK(tex->get_size() == Size2(100, 100));
	view->get_element_by_id("a")->set_style("object-fit", "fill");
	view->update_now();
	op = image_op(view);
	REQUIRE(op != nullptr);
	CHECK(op->shape.rect.size == Size2(200, 100));
	CHECK(view->get_display_list().textures[0]->get_size() == Size2(200, 100)); // drawn at the stretched size
	// A device scale of 2 draws twice the pixels.
	view->set_raster_scale(2.0f);
	view->update_now();
	CHECK(view->get_display_list().textures[0]->get_size() == Size2(400, 200));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie] autoplay, loop, speed and the events") {
	SKIP_WITHOUT_LOTTIE();
	const String src = String(SAMPLES) + "circle.json";
	HtmlView *view = make_view("<body style='margin:0'><lottie id=a src='" + src + "' autoplay speed=2></lottie><lottie id=b src='" + src + "' autoplay loop></lottie></body>");
	view->set_manual_clock(true);
	EventCounter loaded, played, ended_a, looped_b, ended_b;
	Ref<HtmlElement> a = view->get_element_by_id("a"), b = view->get_element_by_id("b");
	a->add_event_listener("load", callable_mp(&loaded, &EventCounter::on));
	a->add_event_listener("play", callable_mp(&played, &EventCounter::on));
	a->add_event_listener("ended", callable_mp(&ended_a, &EventCounter::on));
	b->add_event_listener("loop", callable_mp(&looped_b, &EventCounter::on));
	b->add_event_listener("ended", callable_mp(&ended_b, &EventCounter::on));
	view->process_frame_for_test(0.0);
	CHECK(loaded.count == 1);
	CHECK(played.count == 1);
	CHECK_FALSE(a->is_paused());
	CHECK(a->get_playback_rate() == doctest::Approx(2.0));
	view->process_frame_for_test(0.25);
	CHECK(a->get_current_frame() == 15.0); // twice the speed: 0.5 s of the animation
	CHECK(b->get_current_frame() == 7.0);
	for (int i = 0; i < 60; i++) {
		view->process_frame_for_test(1.0 / 30.0); // 2 s
	}
	CHECK(ended_a.count == 1);
	CHECK(a->has_ended());
	CHECK(a->is_paused());
	CHECK(a->get_current_frame() == 59.0);
	CHECK(looped_b.count >= 1);
	CHECK(ended_b.count == 0);
	CHECK_FALSE(b->is_paused());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie] an <img> of a .json file plays and loops by itself") {
	SKIP_WITHOUT_LOTTIE();
	HtmlView *view = make_view("<body style='margin:0'><img id=a src='" + String(SAMPLES) + "circle.json'></body>");
	view->set_manual_clock(true);
	view->process_frame_for_test(0.0);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK_FALSE(a->is_paused());
	view->process_frame_for_test(2.5); // past the end of a 2 s animation
	CHECK_FALSE(a->has_ended());
	CHECK_FALSE(a->is_paused());
	CHECK(a->get_current_frame() == 15.0);
	// Pointing it at a picture takes it back to an image.
	a->set_attribute("src", "res://modules/html_ui/tests/pixel/art/set1x.png");
	view->update_now();
	view->update_now();
	CHECK(a->get_frame_count() == 0.0);
	CHECK(border_rect_of(view, "a").size.x > 0.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie] play, pause and seeking from script, and the attributes that pick a part") {
	SKIP_WITHOUT_LOTTIE();
	const String src = String(SAMPLES) + "circle.json";
	HtmlView *view = make_view("<body style='margin:0'><lottie id=a src='" + src + "'></lottie><lottie id=m src='" + src + "' marker=second></lottie>"
																														   "<lottie id=s src='" +
			src + "' segment='10 20'></lottie><lottie id=x src='" + src + "' marker=nothing></lottie></body>");
	view->set_manual_clock(true);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	EventCounter played, paused;
	a->add_event_listener("play", callable_mp(&played, &EventCounter::on));
	a->add_event_listener("pause", callable_mp(&paused, &EventCounter::on));
	CHECK(a->get_current_frame() == 0.0);
	a->set_current_frame(30);
	CHECK(a->get_current_frame() == 30.0);
	CHECK(a->get_current_time() == doctest::Approx(1.0));
	a->set_progress(0.75);
	CHECK(a->get_current_frame() == 45.0);
	a->set_current_time(0.5);
	CHECK(a->get_current_frame() == 15.0);
	a->play();
	CHECK_FALSE(a->is_paused());
	CHECK(played.count == 1);
	view->process_frame_for_test(0.2);
	CHECK(a->get_current_frame() == 21.0);
	a->pause();
	CHECK(a->is_paused());
	CHECK(paused.count == 1);
	view->process_frame_for_test(1.0);
	CHECK(a->get_current_frame() == 21.0);
	a->set_playback_rate(4.0);
	CHECK(a->get_playback_rate() == doctest::Approx(4.0));
	TypedArray<Dictionary> markers = a->get_markers();
	REQUIRE(markers.size() == 2);
	CHECK(String(Dictionary(markers[1])["name"]) == "second");
	CHECK(a->set_marker("second"));
	CHECK(a->get_duration() == doctest::Approx(1.0));
	CHECK_FALSE(a->set_marker("nothing"));
	CHECK(a->set_segment(0, 15));
	CHECK(a->get_duration() == doctest::Approx(0.5));

	CHECK(view->get_element_by_id("m")->get_duration() == doctest::Approx(1.0));
	CHECK(view->get_element_by_id("m")->get_current_frame() == 30.0);
	CHECK(view->get_element_by_id("s")->get_duration() == doctest::Approx(10.0 / 30.0));
	CHECK(view->get_element_by_id("s")->get_current_frame() == 10.0);
	CHECK(view->get_element_by_id("x")->get_duration() == doctest::Approx(2.0)); // an unknown marker leaves the whole animation
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie] a frame changing does not repaint the page, a new src does") {
	SKIP_WITHOUT_LOTTIE();
	const String src = String(SAMPLES) + "circle.json";
	HtmlView *view = make_view("<body style='margin:0'><lottie id=a src='" + src + "' autoplay></lottie></body>");
	view->set_manual_clock(true);
	view->process_frame_for_test(0.0);
	view->update_now();
	Ref<Texture2D> tex = view->get_display_list().textures[0];
	const Ref<Image> first = tex->get_image();
	const Color before = first->get_pixel(20, 50); // the dot starts here
	CHECK(before.a > 0.9f);
	view->process_frame_for_test(1.0); // frame 30: the dot is at x = 50
	view->update_now();
	CHECK(view->get_display_list().textures[0] == tex); // the same texture object, drawn into
	const Ref<Image> later = tex->get_image();
	CHECK(later->get_pixel(20, 50).a < 0.1f);
	CHECK(later->get_pixel(50, 50).a > 0.9f);
	// Another file is another texture and another box.
	view->get_element_by_id("a")->set_attribute("src", String(SAMPLES) + "loader.json");
	view->update_now();
	view->update_now();
	CHECK(border_rect_of(view, "a").size == Size2(64, 64));
	memdelete(view);
}

// Task 258: an animation whose box is scrolled out of view keeps its clock but is not rasterised.
TEST_CASE("[HtmlUI][Lottie] an animation scrolled out of view is not drawn, and catches up when it is back") {
	SKIP_WITHOUT_LOTTIE();
	const String src = String(SAMPLES) + "circle.json";
	HtmlView *view = make_view("<body style='margin:0'><div style='height:3000px'></div><lottie id=a src='" + src + "' autoplay loop></lottie><div style='height:1500px'></div></body>");
	view->set_manual_clock(true);
	view->process_frame_for_test(0.0);
	view->update_now();
	REQUIRE(view->get_display_list().textures.size() > 0);
	Ref<Texture2D> tex = view->get_display_list().textures[0];
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(tex->get_image()->get_pixel(20, 50).a > 0.9f); // frame 0: the dot is on the left
	view->process_frame_for_test(0.5); // frame 15
	view->process_frame_for_test(0.5); // frame 30, where the dot is at x = 50
	CHECK(a->get_current_frame() == 30.0); // the clock ran
	CHECK(tex->get_image()->get_pixel(20, 50).a > 0.9f); // but nothing was drawn
	CHECK(tex->get_image()->get_pixel(50, 50).a < 0.1f);
	view->scroll_to(Vector2(0, 2900), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	view->update_now();
	view->process_frame_for_test(0.0);
	CHECK(tex->get_image()->get_pixel(50, 50).a > 0.9f); // back on screen: the frame it should be on
	CHECK(tex->get_image()->get_pixel(20, 50).a < 0.1f);
	memdelete(view);
}

// ---- the sandbox and bad files ----

TEST_CASE("[HtmlUI][Lottie] a file outside the allowed roots is refused, and an <img> of one stays broken") {
	SKIP_WITHOUT_LOTTIE();
	const String src = String(SAMPLES) + "circle.json";
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(1.0f);
	PackedStringArray roots;
	roots.push_back("user://");
	view->set_allowed_roots(roots);
	view->load_html_string("<body style='margin:0'><lottie id=a src='" + src + "' autoplay></lottie><img id=b src='" + src + "'></body>");
	EventCounter errors, loads;
	ERR_PRINT_OFF;
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->add_event_listener("error", callable_mp(&errors, &EventCounter::on));
	a->add_event_listener("load", callable_mp(&loads, &EventCounter::on));
	view->set_manual_clock(true);
	view->process_frame_for_test(0.1);
	view->update_now();
	ERR_PRINT_ON;
	CHECK(a->get_frame_count() == 0.0);
	CHECK(border_rect_of(view, "a").size == Size2(300, 150));
	CHECK(image_op(view) == nullptr);
	CHECK(view->get_display_list().textures.size() == 0);
	CHECK(view->get_element_by_id("b")->get_frame_count() == 0.0);
	memdelete(view);
	// The same page inside the roots plays.
	view = make_view("<body style='margin:0'><lottie id=a src='" + src + "' autoplay></lottie></body>");
	CHECK(view->get_element_by_id("a")->get_frame_count() == 60.0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie] an animation bigger than the image limit is refused") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	const Vector<uint8_t> bytes = read_sample("circle");
	CHECK(p.load(bytes.ptr(), bytes.size(), 64) == ERR_INVALID_PARAMETER); // 100 px wide, limit 64
	CHECK_FALSE(p.is_loaded());
	CHECK(p.load(bytes.ptr(), bytes.size(), 100) == OK);
}

static Error load_text(LottiePlayer &r_player, const String &p_text) {
	const CharString cs = p_text.utf8();
	return r_player.load((const uint8_t *)cs.get_data(), cs.length());
}

TEST_CASE("[HtmlUI][Lottie] a malformed file is an error, not a crash") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	ERR_PRINT_OFF;
	CHECK(p.load(nullptr, 0) != OK);
	const char *bad[] = {
		"", "{", "}", "[]", "null", "42", "\"lottie\"", "not json at all", "{}", "{\"v\":\"5\"}",
		"{\"fr\":0,\"ip\":0,\"op\":0,\"w\":0,\"h\":0,\"layers\":[]}",
		"{\"fr\":30,\"ip\":0,\"op\":60,\"w\":-4,\"h\":100,\"layers\":[]}",
		"{\"fr\":30,\"ip\":10,\"op\":5,\"w\":100,\"h\":100,\"layers\":[]}",
		"{\"fr\":1e999,\"ip\":0,\"op\":60,\"w\":100,\"h\":100,\"layers\":[]}",
		"{\"fr\":30,\"ip\":0,\"op\":60,\"w\":100,\"h\":100,\"layers\":\"x\"}",
		"{\"fr\":30,\"ip\":0,\"op\":60,\"w\":100,\"h\":100,\"layers\":[{\"ty\":4,\"shapes\":[{\"ty\":\"gr\",\"it\":[{\"ty\":\"sh\"}]}]}]}",
		"{\"fr\":30,\"ip\":0,\"op\":60,\"w\":100,\"h\":100,\"layers\":[{\"ty\":4,\"ks\":{\"o\":{\"a\":1,\"k\":[{\"t\":0}]}}}]}",
		nullptr
	};
	for (int i = 0; bad[i]; i++) {
		LottiePlayer q;
		const Error err = load_text(q, bad[i]);
		if (err == OK) { // some of these are valid files with nothing in them: they must still draw
			q.set_frame(1);
			q.get_texture(Vector2i(16, 16));
		}
	}
	// Deeply nested and huge inputs.
	String deep;
	for (int i = 0; i < 100000; i++) {
		deep += "[";
	}
	CHECK(load_text(p, deep) != OK);
	deep = "{\"layers\":" + deep;
	CHECK(load_text(p, deep) != OK);
	// Random bytes, and a valid file cut at every seventh byte and with one byte broken at every seventh position.
	Vector<uint8_t> noise;
	noise.resize(4096);
	uint32_t seed = 12345;
	for (int i = 0; i < noise.size(); i++) {
		seed = seed * 1664525u + 1013904223u;
		noise.write[i] = (uint8_t)(seed >> 24);
	}
	CHECK(p.load(noise.ptr(), noise.size()) != OK);
	const Vector<uint8_t> good = read_sample("loader");
	int accepted = 0;
	for (int cut = 1; cut < good.size(); cut += 7) {
		LottiePlayer q;
		if (q.load(good.ptr(), cut) == OK) {
			accepted++;
			q.set_frame(20);
			q.get_texture(Vector2i(32, 32));
		}
		Vector<uint8_t> broken = good;
		broken.write[cut] = '#';
		LottiePlayer r;
		if (r.load(broken.ptr(), broken.size()) == OK) {
			r.set_frame(20);
			r.get_texture(Vector2i(32, 32));
		}
	}
	ERR_PRINT_ON;
	CHECK(accepted < good.size() / 7); // a cut file is mostly refused
	CHECK(load_sample(p, "loader")); // and the player works after all that
}

TEST_CASE("[HtmlUI][Lottie] a broken file in the page leaves an empty box and an error event") {
	SKIP_WITHOUT_LOTTIE();
	TestHtmlUIUserDir::ensure();
	{
		Ref<FileAccess> f = FileAccess::open("user://lottie_broken.json", FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("{\"fr\": 30, \"layers\": [");
	}
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'><lottie id=a src='user://lottie_broken.json' autoplay></lottie></body>");
	EventCounter errors;
	view->get_element_by_id("a")->add_event_listener("error", callable_mp(&errors, &EventCounter::on));
	ERR_PRINT_OFF;
	view->update_now();
	view->set_manual_clock(true);
	view->process_frame_for_test(0.1);
	ERR_PRINT_ON;
	CHECK(errors.count == 1);
	CHECK(border_rect_of(view, "a").size == Size2(300, 150));
	CHECK(view->get_element_by_id("a")->get_frame_count() == 0.0);
	memdelete(view);
}

// Task 258: files from before 4.1.9 keep fill and stroke colours as 0 to 255, which lottie-web divides by 255 and ThorVG did not.
TEST_CASE("[HtmlUI][Lottie] the colours of an old file are put on a 0 to 1 scale, a newer file is left alone") {
	const char *old_file = "{\"v\":\"4.0.0\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":10,\"h\":10,\"layers\":[{\"ty\":4,\"shapes\":[{\"ty\":\"gr\",\"it\":[{\"ty\":\"fl\",\"c\":{\"k\":[255,0,51,255]}},{\"ty\":\"st\",\"c\":{\"k\":[{\"i\":{},\"t\":0,\"s\":[0,255,0,255],\"e\":[255,255,255,255]}]}}]}]}]}";
	Vector<uint8_t> out;
	const CharString text = String(old_file).utf8();
	REQUIRE(LottieJson::normalise_legacy_colours((const uint8_t *)text.get_data(), text.length(), out));
	const String fixed = String::utf8((const char *)out.ptr(), out.size());
	CHECK(fixed.contains("\"k\":[1,0,0.2,1]"));
	CHECK(fixed.contains("\"s\":[0,1,0,1]"));
	CHECK(fixed.contains("\"e\":[1,1,1,1]"));
	CHECK(fixed.contains("\"ty\":4")); // integers stay integers
	CHECK_FALSE(fixed.contains("\"ty\":4.0"));
	// 4.1.9 and later, and a file with no version, keep their colours (and 4.4.18 and later their paths as they are).
	for (const char *keep : { "4.4.18", "5.7.0", "" }) {
		const CharString newer = String(old_file).replace("4.0.0", keep).utf8();
		CHECK_FALSE(LottieJson::normalise_legacy_colours((const uint8_t *)newer.get_data(), newer.length(), out));
	}
	{
		// 4.1.9 up to 4.4.17 keep their colours but still get their paths closed.
		const CharString mid = String(old_file).replace("4.0.0", "4.4.0").utf8();
		REQUIRE(LottieJson::normalise_legacy_colours((const uint8_t *)mid.get_data(), mid.length(), out));
		CHECK(String::utf8((const char *)out.ptr(), out.size()).contains("\"k\":[255,0,51,255]"));
	}
	for (const char *below : { "3.1.6", "4.1.8", "4.0.9" }) {
		const CharString older = String(old_file).replace("4.0.0", below).utf8();
		CHECK(LottieJson::normalise_legacy_colours((const uint8_t *)older.get_data(), older.length(), out));
	}
	// A path's vertices are "v" too, but arrays: the version is only the string one.
	const Vector<uint8_t> circle = read_sample("circle");
	CHECK_FALSE(LottieJson::normalise_legacy_colours(circle.ptr(), circle.size(), out));
}

// Task 258 (user look): the dalek's eye and plunger came out with a straight chord across them. An old file says a path is closed on the
// shape (`"closed"`) or the mask (`"cl"`), and ThorVG reads the flag from the path; the closing curve of an ellipse was left out.
static String old_ellipse_file(const String &p_version) {
	// A 60 px ring: four vertices with the usual tangents, stroked white 8 px wide, no fill.
	return "{\"v\":\"" + p_version + "\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":100,\"h\":100,\"layers\":[{\"ty\":4,\"ind\":0,\"ip\":0,\"op\":30,\"st\":0,"
									 "\"ks\":{\"o\":{\"k\":100},\"r\":{\"k\":0},\"p\":{\"k\":[50,50,0]},\"a\":{\"k\":[0,0,0]},\"s\":{\"k\":[100,100,100]}},"
									 "\"shapes\":[{\"ty\":\"gr\",\"it\":[{\"ty\":\"sh\",\"closed\":true,\"ks\":{\"k\":{\"i\":[[0,-16.6],[16.6,0],[0,16.6],[-16.6,0]],\"o\":[[0,16.6],[-16.6,0],[0,-16.6],[16.6,0]],"
									 "\"v\":[[30,0],[0,30],[-30,0],[0,-30]]}}},{\"ty\":\"st\",\"c\":{\"k\":[255,255,255,255]},\"o\":{\"k\":100},\"w\":{\"k\":8},\"lc\":1,\"lj\":1,\"ml\":10},"
									 "{\"ty\":\"tr\",\"p\":{\"k\":[0,0]},\"a\":{\"k\":[0,0]},\"s\":{\"k\":[100,100]},\"r\":{\"k\":0},\"o\":{\"k\":100}}]}]}]}";
}

TEST_CASE("[HtmlUI][Lottie] a path an old file calls closed is closed, so an ellipse keeps its last curve") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	const CharString old_text = old_ellipse_file("3.1.6").utf8();
	REQUIRE(p.load((const uint8_t *)old_text.get_data(), old_text.length()) == OK);
	REQUIRE(p.get_texture(Vector2i(100, 100)).is_valid());
	const Ref<Image> img = p.get_image();
	// The last curve runs from the top vertex (50, 20) to the right one (80, 50): the quadrant at the upper right, 45 degrees through it.
	CHECK(img->get_pixel(71, 29).a > 0.9f);
	CHECK(img->get_pixel(50, 50).a < 0.1f); // a stroke, no fill: the middle is empty, not a chord's fill
	CHECK(img->get_pixel(29, 71).a > 0.9f); // the opposite side, which was drawn before
	// The same text from a version that already says it in the path is left alone, and draws the same.
	Vector<uint8_t> out;
	const CharString new_text = old_ellipse_file("5.7.0").utf8();
	CHECK_FALSE(LottieJson::normalise_legacy_colours((const uint8_t *)new_text.get_data(), new_text.length(), out));
}

TEST_CASE("[HtmlUI][Lottie] the dalek's eye is a whole ring and disc, not cut by a chord") {
	SKIP_WITHOUT_LOTTIE();
	const Ref<Image> img = draw_frame("dalek", 100, Vector2i(960, 540));
	// Upper right of the eye's disc and ring, white in lottie-web's picture; ThorVG drew the chord's black there.
	CHECK(img->get_pixel(470, 99).r > 0.9f);
	CHECK(img->get_pixel(471, 100).r > 0.9f);
}

// Task 258: a text layer set in glyph outlines kept in the file ("chars": the way exporters embed a font) draws; a font that is only
// named is not drawn (a file is never read by path, and there is no system font to fall back on).
TEST_CASE("[HtmlUI][Lottie] a text layer drawn from embedded glyph outlines shows its letters") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	REQUIRE(load_sample(p, "text"));
	p.set_frame(0);
	REQUIRE(p.get_texture(Vector2i(120, 60)).is_valid());
	const Ref<Image> img = p.get_image();
	REQUIRE(img.is_valid());
	CHECK(img->get_pixel(16, 30).a > 0.9f); // the bar of the first letter (10..24, up from the baseline at 50)
	CHECK(img->get_pixel(16, 5).a < 0.1f); // above it
	CHECK(img->get_pixel(32, 30).a < 0.1f); // the gap between the letters
	CHECK(img->get_pixel(90, 30).a < 0.1f); // the second letter is an upright (60..74) and a foot: right of the upright is empty above it
	CHECK(img->get_pixel(66, 30).a > 0.9f); // its upright
	CHECK(img->get_pixel(90, 46).a > 0.9f); // its foot
}

TEST_CASE("[HtmlUI][Lottie] a glyph that holds more than paths is drawn without a crash") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	REQUIRE(load_sample(p, "text_bad_glyph")); // ThorVG cast the fill to a path and crashed here
	p.set_frame(0);
	REQUIRE(p.get_texture(Vector2i(120, 60)).is_valid());
	CHECK(p.get_image()->get_pixel(16, 30).a > 0.9f); // the paths are still drawn
}

// Task 503 and 512: two malformed files that ThorVG mishandled (thirdparty/thorvg/patches/0006 and 0007). A leak or a read past an object
// shows only under a sanitizer, so these also run in tests/lottie/asan/run.sh (a build of the loader under ASan and LSan, which fails
// without the patches) and in the clang sanitizer editor job, whose leak suppression for this is gone.
static float max_alpha(const Ref<Image> &p_image) {
	REQUIRE(p_image.is_valid());
	float most = 0.0f;
	for (int y = 0; y < p_image->get_height(); y++) {
		for (int x = 0; x < p_image->get_width(); x++) {
			most = MAX(most, p_image->get_pixel(x, y).a);
		}
	}
	return most;
}

TEST_CASE("[HtmlUI][Lottie] a garbled easing key does not put the parser out of step") {
	SKIP_WITHOUT_LOTTIE();
	// loader.json with the "x" of one easing key spelt "#": ThorVG left the key's value unread, read a layer name twice and leaked the first.
	LottiePlayer good;
	REQUIRE(load_sample(good, "loader"));
	LottiePlayer p;
	ERR_PRINT_OFF;
	const bool loaded = load_sample(p, "bad_easing");
	ERR_PRINT_ON;
	REQUIRE(loaded);
	CHECK(p.get_frame_count() == good.get_frame_count());
	for (const float frame : { 0.0f, 20.0f, 45.0f }) {
		p.set_frame(frame);
		REQUIRE(p.get_texture(Vector2i(64, 64)).is_valid());
		CHECK(max_alpha(p.get_image()) > 0.9f); // the arc is still drawn
	}
}

TEST_CASE("[HtmlUI][Lottie] a glyph with no character code is dropped, the others are still drawn") {
	SKIP_WITHOUT_LOTTIE();
	LottiePlayer p;
	ERR_PRINT_OFF;
	const bool loaded = load_sample(p, "bad_glyph_code"); // text.json with no "ch" on the glyph of its second letter: ThorVG leaked the glyph
	ERR_PRINT_ON;
	REQUIRE(loaded);
	p.set_frame(0);
	REQUIRE(p.get_texture(Vector2i(120, 60)).is_valid());
	const Ref<Image> img = p.get_image();
	CHECK(img->get_pixel(16, 30).a > 0.9f); // the first letter is drawn as in text.json
	CHECK(img->get_pixel(66, 30).a < 0.1f); // the second one has no glyph now
}

TEST_CASE("[HtmlUI][Lottie] a precomp layer that holds shapes is drawn without reading them as layers") {
	SKIP_WITHOUT_LOTTIE();
	// circle.json with its layer's type 0 (a precomp, with no asset) and its shapes kept: ThorVG cast each shape to a layer.
	LottiePlayer p;
	ERR_PRINT_OFF;
	const bool loaded = load_sample(p, "bad_precomp_shapes");
	ERR_PRINT_ON;
	REQUIRE(loaded);
	for (const float frame : { 0.0f, 30.0f, 59.0f }) {
		p.set_frame(frame);
		REQUIRE(p.get_texture(Vector2i(64, 64)).is_valid());
		CHECK(max_alpha(p.get_image()) < 0.01f); // a precomp with nothing to show is empty
	}
}

TEST_CASE("[HtmlUI][Lottie] a mask keyframe whose end value no frame follows is drawn") {
	SKIP_WITHOUT_LOTTIE();
	// circle.json with a keyframed mask (old keyframe form) whose last keyframe has an end value ("e"): ThorVG read it ahead into a slot
	// that nothing owned, a leak the sanitizer build (tests/lottie/asan/run.sh) finds; the mask itself is a square that grows.
	LottiePlayer p;
	ERR_PRINT_OFF;
	const bool loaded = load_sample(p, "bad_mask_path");
	ERR_PRINT_ON;
	REQUIRE(loaded);
	p.set_frame(30); // the circle is at x 50: inside the mask's square
	REQUIRE(p.get_texture(Vector2i(100, 100)).is_valid());
	CHECK(p.get_image()->get_pixel(50, 50).a > 0.9f);
	CHECK(p.get_image()->get_pixel(5, 5).a < 0.01f);
}

// Task 258: dotLottie (.lottie) files, the zip the LottieFiles tools export.
#define SKIP_WITHOUT_DOTLOTTIE() \
	SKIP_WITHOUT_LOTTIE(); \
	if (!DotLottie::is_supported()) { \
		MESSAGE("built without the zip module: skipped"); \
		return; \
	}

TEST_CASE("[HtmlUI][Lottie][DotLottie] a version 1 .lottie plays like the JSON it holds") {
	SKIP_WITHOUT_DOTLOTTIE();
	const String src = String(SAMPLES) + "circle.lottie";
	HtmlView *view = make_view("<body style='margin:0'><lottie id=a src='" + src + "' autoplay></lottie><img id=b src='" + src + "'></body>");
	view->set_manual_clock(true);
	EventCounter loaded, errors;
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->add_event_listener("load", callable_mp(&loaded, &EventCounter::on));
	a->add_event_listener("error", callable_mp(&errors, &EventCounter::on));
	view->process_frame_for_test(0.0);
	view->update_now();
	CHECK(loaded.count == 1);
	CHECK(errors.count == 0);
	CHECK(border_rect_of(view, "a").size == Size2(100, 100));
	CHECK(border_rect_of(view, "b").size == Size2(100, 100)); // an <img> of a .lottie file is the same animation
	CHECK(a->get_frame_count() == 60.0);
	view->process_frame_for_test(0.5);
	CHECK(a->get_current_frame() == 15.0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie][DotLottie] a version 2 .lottie gets the image it keeps as a file") {
	SKIP_WITHOUT_DOTLOTTIE();
	HtmlView *view = make_view("<body style='margin:0'><lottie id=a src='" + String(SAMPLES) + "image.lottie' autoplay></lottie></body>");
	view->set_manual_clock(true);
	view->process_frame_for_test(0.0);
	view->update_now();
	REQUIRE(view->get_display_list().textures.size() > 0);
	const Ref<Image> img = view->get_display_list().textures[0]->get_image();
	REQUIRE(img.is_valid());
	CHECK(img->get_size() == Vector2i(40, 40));
	const Color middle = img->get_pixel(20, 20);
	CHECK(middle.a > 0.9f);
	CHECK(middle.g > 0.6f);
	CHECK(middle.r < 0.2f);
	CHECK(img->get_pixel(2, 2).a < 0.1f); // outside the 20 px picture
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie][DotLottie] a zip that holds no animation is an error, not a crash") {
	SKIP_WITHOUT_DOTLOTTIE();
	TestHtmlUIUserDir::ensure();
	{
		Ref<FileAccess> f = FileAccess::open("user://lottie_empty.lottie", FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("PK\x03\x04 not really a zip"); // starts like one
	}
	Vector<uint8_t> json;
	ERR_PRINT_OFF;
	CHECK(DotLottie::read("user://lottie_empty.lottie", json) != OK);
	CHECK(DotLottie::read("user://lottie_missing.lottie", json) != OK);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'><lottie id=a src='user://lottie_empty.lottie' autoplay></lottie></body>");
	EventCounter errors;
	view->get_element_by_id("a")->add_event_listener("error", callable_mp(&errors, &EventCounter::on));
	view->update_now();
	view->set_manual_clock(true);
	view->process_frame_for_test(0.1);
	ERR_PRINT_ON;
	CHECK(errors.count == 1);
	memdelete(view);
}

// ---- cost ----

// Microseconds to draw one new frame (seek, draw, upload to the texture) of a sample at p_size, the average of p_count frames spread
// over the animation, after one warm-up draw.
static double microseconds_per_frame(const String &p_name, const Vector2i &p_size, int p_count) {
	LottiePlayer player;
	REQUIRE(load_sample(player, p_name));
	player.set_frame(0);
	REQUIRE(player.get_texture(p_size).is_valid());
	const int frames = (int)player.get_frame_count();
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < p_count; i++) {
		player.set_frame((float)((i * 7 + 3) % frames));
		player.render_current();
	}
	return (double)(OS::get_singleton()->get_ticks_usec() - start) / p_count;
}

TEST_CASE("[HtmlUI][Lottie][Perf] what a frame costs at icon sizes") {
	SKIP_WITHOUT_LOTTIE();
	const bool stats = !OS::get_singleton()->get_environment("LOTTIE_STATS").is_empty();
	const char *names[] = { "circle", "loader", "heart", "tiles", "dalek", nullptr };
	for (int i = 0; names[i]; i++) {
		const double at64 = microseconds_per_frame(names[i], Vector2i(64, 64), 200);
		const double at256 = microseconds_per_frame(names[i], Vector2i(256, 256), 100);
		if (stats) {
			print_line(vformat("lottie perf %s: %.0f us/frame at 64 px, %.0f us/frame at 256 px", names[i], at64, at256));
		}
		// A very loose ceiling (a debug build on a shared machine is slow): it is there to catch a frame that takes whole milliseconds
		// more than it should, not to time anything.
		CHECK_MESSAGE(at64 < 20000.0, vformat("%s: %.0f us a frame at 64 px", names[i], at64));
		CHECK_MESSAGE(at256 < 60000.0, vformat("%s: %.0f us a frame at 256 px", names[i], at256));
	}
}

// ---- images inside the animation ----

static String image_asset_animation(const String &p_asset_fields) {
	return "{\"v\":\"5.7.0\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":16,\"h\":16,\"ddd\":0,\"assets\":[{\"id\":\"image_0\",\"w\":16,\"h\":16," + p_asset_fields +
			"}],\"layers\":[{\"ddd\":0,\"ind\":1,\"ty\":2,\"nm\":\"img\",\"refId\":\"image_0\",\"sr\":1,"
			"\"ks\":{\"o\":{\"a\":0,\"k\":100},\"r\":{\"a\":0,\"k\":0},\"p\":{\"a\":0,\"k\":[8,8,0]},\"a\":{\"a\":0,\"k\":[8,8,0]},\"s\":{\"a\":0,\"k\":[100,100,100]}},"
			"\"ao\":0,\"ip\":0,\"op\":30,\"st\":0,\"bm\":0}]}";
}

TEST_CASE("[HtmlUI][Lottie] an image is drawn from the file itself, never from a path") {
	SKIP_WITHOUT_LOTTIE();
	// A picture the loader could read by path from the folder the tests run in (the project folder).
	const String art = "modules/html_ui/tests/pixel/art/";
	REQUIRE(FileAccess::exists("res://" + art + "set1x.png"));
	Ref<Image> png = Image::load_from_file("res://" + art + "set1x.png");
	REQUIRE(png.is_valid());
	png->convert(Image::FORMAT_RGBA8);
	png->resize(16, 16);
	const Vector<uint8_t> png_bytes = png->save_png_to_buffer();
	const String data_uri = "data:image/png;base64," + CryptoCore::b64_encode_str(png_bytes.ptr(), png_bytes.size());

	LottiePlayer embedded;
	REQUIRE(load_text(embedded, image_asset_animation("\"u\":\"\",\"p\":\"" + data_uri + "\",\"e\":1")) == OK);
	Ref<Texture2D> tex = embedded.get_texture(Vector2i(16, 16));
	REQUIRE(tex.is_valid());
	CHECK(embedded.get_image()->get_pixel(8, 8).a > 0.5f); // the embedded picture is there

	LottiePlayer external;
	REQUIRE(load_text(external, image_asset_animation("\"u\":\"" + art + "\",\"p\":\"set1x.png\",\"e\":0")) == OK);
	tex = external.get_texture(Vector2i(16, 16));
	REQUIRE(tex.is_valid());
	bool any = false;
	for (int y = 0; y < 16; y++) {
		for (int x = 0; x < 16; x++) {
			any = any || external.get_image()->get_pixel(x, y).a > 0.0f;
		}
	}
	CHECK_FALSE(any); // the file next to the animation is not read
}

} // namespace TestHtmlUILottie
