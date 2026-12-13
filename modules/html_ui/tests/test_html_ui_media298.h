/**************************************************************************/
/*  test_html_ui_media298.h                                               */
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
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/layout/image_source.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Task 298: what task 233 left of the media work. The overflow menu of <video controls> (playback speed, download, picture-in-picture),
// the volume pill, the files a <video> takes from its <source> children, content images on real elements, and font loading.
// Chrome 159's numbers are the ones measured on it (the pixel fixtures video_menu_* check the pictures).

namespace TestHtmlUIMedia298 {

using namespace HtmlUI;

static const char *CLIP = "res://modules/html_ui/tests/pixel/art/controls.ogv";

// A stand-in for the audio server a <video> needs.
struct AudioScope {
	bool own = false;
	AudioScope() {
		own = !AudioServer::get_singleton();
		if (own) {
			AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1);
			memnew(AudioServer)->init();
		}
	}
	~AudioScope() {
		if (own) {
			AudioServer::get_singleton()->finish();
			memdelete(AudioServer::get_singleton());
		}
	}
};

struct EventLog : public Object {
	Vector<String> types;
	void on(const Ref<HtmlEvent> &p_event) { types.push_back(p_event->get_type()); }
	int count(const String &p_type) const {
		int n = 0;
		for (const String &t : types) {
			n += t == p_type ? 1 : 0;
		}
		return n;
	}
};

// Every part with this name (the speed items share one), in tree order.
static Vector<NodeId> part_nodes(HtmlView *p_view, const char *p_part) {
	Vector<NodeId> nodes;
	const StringName tag = StringName(String("-godot-pe-") + p_part);
	Dom &dom = p_view->get_dom();
	for (NodeId n = 1; n < dom.size(); n++) {
		if (dom.is_alive(n) && dom.get(n).internal && dom.get(n).tag == tag) {
			nodes.push_back(n);
		}
	}
	return nodes;
}

static Rect2 node_rect(HtmlView *p_view, NodeId p_node) {
	HashMap<NodeId, BoxId>::ConstIterator it = p_view->get_layout_tree().node_to_box.find(p_node);
	return it ? p_view->get_layout_tree().boxes[it->value].border_rect : Rect2(-1, -1, -1, -1);
}

static Rect2 part_rect(HtmlView *p_view, const char *p_part, int p_index = 0) {
	const Vector<NodeId> nodes = part_nodes(p_view, p_part);
	return p_index < nodes.size() ? node_rect(p_view, nodes[p_index]) : Rect2(-1, -1, -1, -1);
}

// Where a part is on screen: a menu that scrolls holds its entries at their unscrolled places, and the view adds the scroll.
static Rect2 on_screen(HtmlView *p_view, const char *p_part, const char *p_scroller, int p_index = 0) {
	Rect2 r = part_rect(p_view, p_part, p_index);
	const Vector<NodeId> s = part_nodes(p_view, p_scroller);
	r.position -= p_view->get_node_scroll(s[0]);
	return r;
}

static bool shown(HtmlView *p_view, const char *p_part) {
	return part_rect(p_view, p_part).size.x > 0.0f;
}

static String part_class(HtmlView *p_view, const char *p_part, int p_index = 0) {
	const Vector<NodeId> nodes = part_nodes(p_view, p_part);
	if (p_index >= nodes.size()) {
		return "?";
	}
	const String *c = p_view->get_dom().get_attribute(nodes[p_index], StringName("class"));
	return c ? *c : String();
}

static Ref<InputEventMouseButton> mouse_button(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	if (p_pressed) {
		mb->set_button_mask(MouseButtonMask::LEFT);
	}
	return mb;
}

static Ref<InputEventMouseMotion> mouse_move(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	return mm;
}

static void click(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->gui_input(mouse_move(p_pos));
	p_view->gui_input(mouse_button(p_pos, true));
	p_view->gui_input(mouse_button(p_pos, false));
	p_view->update_now();
	p_view->update_now();
}

static void key(HtmlView *p_view, Key p_key) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(true);
	p_view->gui_input(k);
	p_view->update_now();
	p_view->update_now();
}

// Seconds of the view's own clock (60 steps a second), then the page is brought up to date.
static void advance(HtmlView *p_view, double p_seconds) {
	for (int i = 0; i < (int)Math::round(p_seconds * 60.0); i++) {
		p_view->process_frame_for_test(1.0 / 60.0);
	}
	p_view->update_now();
}

// A 400x300 view with one video, placed as the pixel fixtures place theirs.
static HtmlView *video_view(const String &p_attrs, float p_left, float p_width, float p_top = 50.0f, float p_height = 230.0f) {
	HtmlView *view = memnew(HtmlView);
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->set_size(Size2(400, 300));
	view->set_manual_clock(true);
	view->load_html_string(vformat("<body style='margin:0'><video id=v controls %s src='%s' style='position:absolute;left:%fpx;top:%fpx;width:%fpx;height:%fpx'></video></body>", p_attrs, CLIP, p_left, p_top, p_width, p_height));
	view->update_now();
	view->update_now();
	view->process_frame_for_test(0.0);
	return view;
}

[[maybe_unused]] static float overflow_x(HtmlView *p_view) {
	return part_rect(p_view, "media-overflow-button").get_center().x;
}

// Opens the menu and, by default, lets its open animation (task 311, up to 0.75 s) finish: a menu still scaling in is not under the pointer.
static void open_menu(HtmlView *p_view, double p_settle = 1.0) {
	const Rect2 button = part_rect(p_view, "media-overflow-button");
	click(p_view, button.get_center());
	p_view->update_now();
	if (p_settle > 0.0) {
		advance(p_view, p_settle);
	}
}

TEST_CASE("[SceneTree][HtmlUI][Media298][Audio] the overflow menu has Chrome's entries in Chrome's order, at the button") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	// A 110 px video has only the overflow button: play, volume and full screen are in the menu.
	HtmlView *view = video_view("", 190, 110);
	CHECK_FALSE(shown(view, "media-overflow-menu")); // closed: no box
	open_menu(view);
	REQUIRE(shown(view, "media-overflow-menu"));
	// Chrome 159 puts the menu's right edge 4 px in from the button's and its bottom 4 px above the button's bottom, 200 wide,
	// 46 an entry (the button is [252, 208, 48, 48]), where nothing clips it (it is wider than the video).
	CHECK(part_rect(view, "media-overflow-button") == Rect2(252, 208, 48, 48));
	CHECK(part_rect(view, "media-overflow-menu") == Rect2(96, 68, 200, 184));
	CHECK(part_rect(view, "media-menu-play") == Rect2(96, 68, 200, 46));
	CHECK(part_rect(view, "media-menu-fullscreen") == Rect2(96, 114, 200, 46));
	CHECK(part_rect(view, "media-menu-mute") == Rect2(96, 160, 200, 46));
	CHECK(part_rect(view, "media-menu-speed") == Rect2(96, 206, 200, 46));
	CHECK_FALSE(shown(view, "media-menu-download")); // not offered unless the page asks
	CHECK_FALSE(shown(view, "media-menu-pip")); // nor is picture-in-picture
	CHECK(part_class(view, "media-menu-play").contains("focus")); // the first entry has the focus as it opens
	memdelete(view);

	// A wide video has everything on the bar: the menu is the speed entry alone.
	view = video_view("", 40, 320);
	open_menu(view);
	CHECK(part_rect(view, "media-overflow-menu") == Rect2(156, 206, 200, 46));
	CHECK(shown(view, "media-menu-speed"));
	CHECK_FALSE(shown(view, "media-menu-play"));
	CHECK_FALSE(shown(view, "media-menu-fullscreen"));
	CHECK_FALSE(shown(view, "media-menu-mute"));
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Media298][Audio] Download is there when controlslist asks for it, picture-in-picture when the view allows it") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	HtmlView *view = video_view("controlslist='download'", 190, 110);
	open_menu(view);
	// Chrome's order: play, full screen, download, mute, speed.
	CHECK(part_rect(view, "media-overflow-menu") == Rect2(96, 22, 200, 230));
	CHECK(part_rect(view, "media-menu-download") == Rect2(96, 114, 200, 46));
	CHECK(part_rect(view, "media-menu-mute").position.y == 160.0f);
	CHECK(part_rect(view, "media-menu-speed").position.y > part_rect(view, "media-menu-mute").position.y);
	CHECK(part_rect(view, "media-menu-download").position.y > part_rect(view, "media-menu-fullscreen").position.y);
	memdelete(view);
	// nodownload wins, as in Chrome, and a plain controlslist does not ask.
	for (const char *attrs : { "controlslist='nodownload'", "controlslist='download nodownload'", "controlslist='nofullscreen'", "" }) {
		view = video_view(attrs, 190, 110);
		open_menu(view);
		CHECK_MESSAGE(!shown(view, "media-menu-download"), attrs);
		memdelete(view);
	}
	// Picture-in-picture: off by default, on with the view's switch, and never with disablepictureinpicture.
	view = video_view("", 190, 110);
	open_menu(view);
	CHECK_FALSE(shown(view, "media-menu-pip"));
	view->set_picture_in_picture_enabled(true);
	advance(view, 0.1);
	CHECK(shown(view, "media-menu-pip"));
	CHECK(part_rect(view, "media-menu-pip").position.y > part_rect(view, "media-menu-speed").position.y); // last
	view->get_element_by_id("v")->set_attribute("disablepictureinpicture", "");
	advance(view, 0.1);
	CHECK_FALSE(shown(view, "media-menu-pip"));
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Media298][Audio] choosing Download or Picture-in-picture signals the video") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	HtmlView *view = video_view("controlslist='download'", 190, 110);
	view->set_picture_in_picture_enabled(true);
	view->update_now();
	EventLog log;
	Ref<HtmlElement> v = view->get_element_by_id("v");
	v->add_event_listener("-godot-download", callable_mp(&log, &EventLog::on));
	v->add_event_listener("enterpictureinpicture", callable_mp(&log, &EventLog::on));
	open_menu(view);
	click(view, on_screen(view, "media-menu-download", "media-overflow-menu").get_center());
	CHECK(log.count("-godot-download") == 1);
	CHECK_FALSE(shown(view, "media-overflow-menu")); // choosing closes it
	open_menu(view);
	click(view, on_screen(view, "media-menu-pip", "media-overflow-menu").get_center());
	CHECK(log.count("enterpictureinpicture") == 1);
	CHECK(log.count("-godot-download") == 1);
	CHECK(v->is_paused()); // nothing was played by them
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Media298][Audio] Playback speed opens a list of Chrome's rates that sets playbackRate") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	HtmlView *view = video_view("", 40, 320);
	Ref<HtmlElement> v = view->get_element_by_id("v");
	EventLog log;
	v->add_event_listener("ratechange", callable_mp(&log, &EventLog::on));
	CHECK(v->get_playback_rate() == 1.0);
	open_menu(view);
	click(view, part_rect(view, "media-menu-speed").get_center());
	// The list takes the menu's place: 200 wide, at most 250 tall, a header and eight rates of 48, scrolled so the checked one is in the middle.
	CHECK_FALSE(shown(view, "media-overflow-menu"));
	CHECK(part_rect(view, "media-speed-list") == Rect2(156, 2, 200, 250));
	CHECK(part_rect(view, "media-speed-header").size == Size2(200, 48));
	CHECK(part_nodes(view, "media-speed-item").size() == 8);
	CHECK(on_screen(view, "media-speed-item", "media-speed-list", 3) == Rect2(156, 103, 200, 48)); // "Normal": Chrome has it at 103..151 with 91 px scrolled
	CHECK(part_class(view, "media-speed-item", 3).contains("checked"));
	CHECK(part_class(view, "media-speed-item", 3).contains("focus"));
	CHECK_FALSE(part_class(view, "media-speed-item", 5).contains("checked"));
	// 1.5 is the sixth: choosing it sets the rate, tells the page, and closes the list.
	click(view, on_screen(view, "media-speed-item", "media-speed-list", 5).get_center());
	CHECK(v->get_playback_rate() == 1.5);
	CHECK(log.count("ratechange") == 1);
	CHECK_FALSE(shown(view, "media-speed-list"));
	CHECK(v->get_video_player()->get_speed_scale() == 1.5f);
	// Reopened it has 1.5 checked, and the header goes back to the menu.
	open_menu(view);
	click(view, part_rect(view, "media-menu-speed").get_center());
	CHECK(part_class(view, "media-speed-item", 5).contains("checked"));
	CHECK_FALSE(part_class(view, "media-speed-item", 3).contains("checked"));
	view->scroll_node_to(part_nodes(view, "media-speed-list")[0], Vector2(0, 0), HtmlView::SCROLL_BEHAVIOR_INSTANT); // (the header is above what is shown)
	view->update_now();
	click(view, on_screen(view, "media-speed-header", "media-speed-list").get_center());
	CHECK(shown(view, "media-overflow-menu"));
	CHECK_FALSE(shown(view, "media-speed-list"));
	// Escape closes whatever is open, and a rate set by the script shows as checked too.
	key(view, Key::ESCAPE);
	CHECK_FALSE(shown(view, "media-overflow-menu"));
	v->set_playback_rate(0.25);
	CHECK(log.count("ratechange") == 2);
	open_menu(view);
	click(view, part_rect(view, "media-menu-speed").get_center());
	CHECK(part_class(view, "media-speed-item", 0).contains("checked"));
	// A rate that is not in the list checks nothing, and a negative one is refused.
	click(view, Vector2(5, 5)); // outside: closes
	v->set_playback_rate(1.1);
	v->set_playback_rate(-1.0);
	CHECK(v->get_playback_rate() == 1.1);
	open_menu(view);
	click(view, part_rect(view, "media-menu-speed").get_center());
	for (int i = 0; i < 8; i++) {
		CHECK_FALSE(part_class(view, "media-speed-item", i).contains("checked"));
	}
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Media298][Audio] the keys of an open menu move the focus and choose") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	HtmlView *view = video_view("", 190, 110);
	Ref<HtmlElement> v = view->get_element_by_id("v");
	view->focus_node(v->get_node());
	open_menu(view);
	CHECK(part_class(view, "media-menu-play").contains("focus"));
	key(view, Key::DOWN);
	CHECK(part_class(view, "media-menu-fullscreen").contains("focus"));
	CHECK_FALSE(part_class(view, "media-menu-play").contains("focus"));
	key(view, Key::UP);
	key(view, Key::UP); // wraps to the last entry
	CHECK(part_class(view, "media-menu-speed").contains("focus"));
	const double before = v->get_current_time();
	key(view, Key::RIGHT); // the menu has the keys: the video does not seek
	CHECK(v->get_current_time() == before);
	key(view, Key::ENTER);
	CHECK(shown(view, "media-speed-list"));
	key(view, Key::LEFT); // back
	CHECK(shown(view, "media-overflow-menu"));
	key(view, Key::HOME);
	key(view, Key::SPACE); // chooses Play
	CHECK_FALSE(shown(view, "media-overflow-menu"));
	CHECK_FALSE(v->is_paused());
	v->pause();
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Media298][Audio] the volume pill opens after 200 ms over the control, closes as the pointer leaves, and stays while the slider has the focus") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	HtmlView *view = video_view("", 10, 320, 10, 180);
	const auto width = [&]() { return part_rect(view, "media-controls-volume-control-container").size.x; };
	CHECK(width() == 48.0f); // closed
	view->gui_input(mouse_move(Vector2(60, 60)));
	advance(view, 0.5);
	view->gui_input(mouse_move(Vector2(210, 142))); // over the mute button
	advance(view, 0.15);
	CHECK(width() == 48.0f); // Chrome 159 waits ~200 ms (measured: the width first moves at 190 to 215 ms)
	advance(view, 0.15); // 100 ms into the 0.3 s ease: Chrome has 87 to 93 at 100 ms
	CHECK(width() > 75.0f);
	CHECK(width() < 100.0f);
	advance(view, 0.5);
	CHECK(width() == 116.0f);
	// Leaving closes at once, over the same 0.3 s (Chrome: 77 to 84 at 100 ms, 48 by 280 ms).
	view->gui_input(mouse_move(Vector2(60, 60)));
	advance(view, 0.1);
	CHECK(width() > 65.0f);
	CHECK(width() < 95.0f);
	advance(view, 0.3);
	CHECK(width() == 48.0f);
	// A press on the slider keeps it open when the pointer goes, until something else is pressed.
	view->gui_input(mouse_move(Vector2(210, 142)));
	advance(view, 0.6);
	CHECK(width() == 116.0f);
	const Rect2 track = part_rect(view, "media-volume-track");
	view->gui_input(mouse_move(track.get_center()));
	view->gui_input(mouse_button(track.get_center(), true));
	view->gui_input(mouse_move(Vector2(60, 60)));
	view->gui_input(mouse_button(Vector2(60, 60), false));
	advance(view, 1.5);
	CHECK(width() == 116.0f);
	click(view, Vector2(150, 60)); // the picture: the slider lets go
	advance(view, 0.5);
	CHECK(width() == 48.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media298] canPlayType answers as Chrome does for the formats the engine plays") {
	// Chrome 159's answers for its own formats (probed), with Theora and Vorbis in place of its codecs.
	CHECK(video_can_play_type("video/ogg") == 1);
	CHECK(video_can_play_type("application/ogg") == 1);
	CHECK(video_can_play_type("VIDEO/OGG") == 1);
	CHECK(video_can_play_type("  video/ogg  ") == 1);
	CHECK(video_can_play_type("video/ogg;") == 1);
	CHECK(video_can_play_type("video/ogg; foo=bar") == 1);
	CHECK(video_can_play_type("video/ogg; codecs=\"\"") == 1);
	CHECK(video_can_play_type("video/ogg; codecs=\"theora\"") == 2);
	CHECK(video_can_play_type("video/ogg; codecs=\"theora, vorbis\"") == 2);
	CHECK(video_can_play_type("video/ogg; CODECS=\"Theora\"") == 2);
	CHECK(video_can_play_type("video/ogg; codecs=vorbis") == 2);
	CHECK(video_can_play_type("video/ogg; codecs=\"theora\"; foo=bar") == 2);
	CHECK(video_can_play_type("video/ogg ; codecs=\"theora\"") == 2);
	CHECK(video_can_play_type("video/ogg; codecs=\"vp8\"") == 0);
	CHECK(video_can_play_type("video/ogg; codecs=\"theora, opus\"") == 0);
	CHECK(video_can_play_type("video/ogg; codecs='theora'") == 0); // single quotes are not quotes
	CHECK(video_can_play_type("video/mp4") == 0);
	CHECK(video_can_play_type("video/webm; codecs=\"vp9\"") == 0);
	CHECK(video_can_play_type("audio/ogg") == 0);
	CHECK(video_can_play_type("video/ogv") == 0);
	CHECK(video_can_play_type("video") == 0);
	CHECK(video_can_play_type("") == 0);
}

static Vector<String> sources_of(const String &p_html, float p_width = 800.0f) {
	Dom dom;
	html_parse_document(p_html, dom);
	MediaEnvironment env;
	env.viewport_size = Vector2(p_width, 600);
	Vector<String> urls;
	select_video_sources(dom, dom.get_element_by_id(StringName("v")), &env, urls);
	return urls;
}

TEST_CASE("[HtmlUI][Media298] <video><source> children: in order, with the media query and the type, as Chrome 159 chooses them") {
	// Probed on Chrome: a media query that does not hold skips the source, a type it cannot play does too, an empty src is skipped, a
	// srcset on a <source> of a video is not used, and a source with no type is tried.
	Vector<String> urls = sources_of("<video id=v><source src=a.ogv media='(max-width: 10px)'><source src=b.mp4 type='video/mp4'><source src='' type='video/ogg'><source srcset=c.ogv><source src=d.ogv type='video/ogg; codecs=\"theora, vorbis\"'><source src=e.ogv></video>");
	CHECK(urls.size() == 2);
	CHECK(urls[0] == "d.ogv");
	CHECK(urls[1] == "e.ogv");
	// The media query reads the view's width.
	urls = sources_of("<video id=v><source src=wide.ogv media='(min-width: 600px)'><source src=narrow.ogv></video>", 800);
	CHECK(urls[0] == "wide.ogv");
	urls = sources_of("<video id=v><source src=wide.ogv media='(min-width: 600px)'><source src=narrow.ogv></video>", 400);
	CHECK(urls.size() == 1);
	CHECK(urls[0] == "narrow.ogv");
	// Other elements are not sources.
	urls = sources_of("<video id=v><track src=t.vtt><div><source src=nested.ogv></div><source src=ok.ogv></video>");
	CHECK(urls.size() == 1);
	CHECK(urls[0] == "ok.ogv");
}

TEST_CASE("[SceneTree][HtmlUI][Media298][Audio] a video with no src plays the first <source> that loads, once chosen it stays, and src wins") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	HtmlView *view = memnew(HtmlView);
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->set_size(Size2(400, 300));
	const String good = CLIP;
	view->load_html_string("<video id=v><source src='res://nothing_here.ogv'><source src='res://clip.mp4' type='video/mp4'><source src='" + good + "' type='video/ogg'><source src='" + good + "?second'></video>");
	view->update_now();
	view->update_now();
	Ref<HtmlElement> v = view->get_element_by_id("v");
	// The missing file is passed over, the mp4 is never tried (its type is one the engine cannot play), the third plays.
	CHECK(v->get_current_src() == good);
	CHECK(v->get_video_player() != nullptr);
	CHECK(v->get_video_player()->get_stream().is_valid());
	CHECK(v->get_duration() > 9.0);
	CHECK(v->can_play_type("video/ogg; codecs=\"theora\"") == "probably");
	CHECK(v->can_play_type("video/mp4") == "");
	// Chrome chooses once: a source added in front later does not change what plays.
	Ref<HtmlElement> early = view->create_element("source");
	early->set_attribute("src", good + "?early");
	v->append_child(early);
	view->update_now();
	view->update_now();
	CHECK(v->get_current_src() == good);
	// The src attribute wins over the sources.
	v->set_attribute("src", good);
	view->update_now();
	view->update_now();
	CHECK(v->get_current_src() == good);
	memdelete(view);

	// Nothing playable: no current source, and a source that arrives later is taken.
	view = memnew(HtmlView);
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->set_size(Size2(400, 300));
	view->load_html_string("<video id=v><source src='res://nothing_here.ogv'><source src='" + good + "' media='(max-width: 10px)'></video>");
	view->update_now();
	view->update_now();
	v = view->get_element_by_id("v");
	CHECK(v->get_current_src() == "");
	Ref<HtmlElement> late = view->create_element("source");
	late->set_attribute("src", good);
	v->append_child(late);
	view->update_now();
	view->update_now();
	CHECK(v->get_current_src() == good);
	memdelete(view);
}

static HtmlView *page_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string(p_html);
	view->update_now();
	view->update_now();
	return view;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]].border_rect;
}

static const char *ART = "res://modules/html_ui/tests/pixel/art/";

TEST_CASE("[HtmlUI][Media298] content: <image> on an element replaces what it has inside, as a replaced box of the image's size") {
	const String a = ART;
	HtmlView *view = page_view("<body style='margin:0'>"
							   "<div id=d1 style=\"content:url(" +
			a + "frame24.png)\">text <b>child</b></div>"
				"<div id=d2 style=\"content:url(" +
			a + "frame24.png);width:100px;height:50px\">x</div>"
				"<div id=d3 style=\"content:url(" +
			a + "frame24.png);width:100px;height:50px;border:2px solid red;padding:3px\"></div>"
				"<div id=d4 style=\"content:image-set(url(" +
			a + "set1x.png) 1x, url(" + a + "set2x.png) 2x)\"></div>"
											"<div id=d5 style=\"content:url(" +
			a + "missing.png)\">fallback text</div>"
				"<div id=d6 style=\"content:linear-gradient(red, blue)\">text</div>"
				"<div id=d7 style=\"content:linear-gradient(red, blue);width:60px;height:40px\">text</div>"
				"<div id=d8 style=\"content:url(" +
			a + "frame24.png) 'x'\">stays a block</div>"
				"<p><span id=s1 style=\"content:url(" +
			a + "frame24.png)\">inline</span></p></body>");
	// Chrome 159 (probed): the box is the image's size, a block-level one too (it does not stretch), width and height size it, the
	// border and padding go outside, a file that is not there leaves a 0x0 box with no text, and a gradient has no size at all.
	CHECK(rect_of(view, "d1").size == Size2(24, 24));
	CHECK(rect_of(view, "d2").size == Size2(100, 50));
	CHECK(rect_of(view, "d3").size == Size2(110, 60));
	CHECK(rect_of(view, "d4").size == Size2(24, 24)); // the 2x file of 48 px covers 24
	CHECK(rect_of(view, "d5").size == Size2(0, 0));
	CHECK(rect_of(view, "d6").size == Size2(0, 0));
	CHECK(rect_of(view, "d7").size == Size2(60, 40));
	CHECK(rect_of(view, "d8").size.x == 400.0f); // an image next to a string is not a replacement
	CHECK(rect_of(view, "s1").size == Size2(24, 24));
	// Nothing inside it is laid out: the text of d1 has no box.
	int boxes_of_d1 = 0;
	const NodeId d1 = view->get_element_by_id("d1")->get_node();
	for (const Box &b : view->get_layout_tree().boxes) {
		boxes_of_d1 += b.node != INVALID_NODE && view->get_dom().get(b.node).parent == d1 ? 1 : 0;
	}
	CHECK(boxes_of_d1 == 0);
	// And it paints the image: a texture is in the display list for d1.
	bool drawn = false;
	for (const PaintOp &op : view->get_display_list().ops) {
		drawn = drawn || op.type == PAINT_IMAGE;
	}
	CHECK(drawn);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media298] a gradient as content is a box that shows it only where width and height give it room") {
	HtmlView *view = page_view("<style>body{margin:0} .a::before{content:linear-gradient(red,blue);display:block;width:60px;height:40px;border:2px solid #000}"
							   " .b::after{content:linear-gradient(red,blue);display:block}</style>"
							   "<div id=a class=a></div><div id=b class=b style='width:70px'>x</div></body>");
	Size2 pseudo_size;
	for (const Box &bx : view->get_layout_tree().boxes) {
		if (bx.pseudo == PSEUDO_ELEMENT_BEFORE && bx.type != BOX_TEXT) {
			pseudo_size = bx.border_rect.size;
		}
	}
	CHECK(pseudo_size == Size2(64, 44)); // the block of the pseudo-element is 60x40 and its border
	// With no width and height the image has no size, but it is in a line of its own: the block is a text line taller than "x" alone.
	const float one_line = rect_of(view, "b").size.y;
	HtmlView *plain = page_view("<style>body{margin:0}</style><div id=b style='width:70px'>x</div>");
	CHECK(one_line > rect_of(plain, "b").size.y);
	int gradients = view->get_display_list().gradients.size();
	CHECK(gradients == 1); // only the sized one is drawn
	memdelete(plain);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media298] list-style-image: a gradient is the marker, half the font's rounded ascent square") {
	// Chrome 159 with Inter (the parity fixture list_style_gradient_sizes has 17 sizes): 10 -> 5, 11 -> 5.5, 12 -> 6, 14 -> 7, 16 -> 8,
	// 20 -> 9.5, 24 -> 11.5, 32 -> 15.5, 64 -> 31.
	Ref<FileAccess> in = FileAccess::open("thirdparty/fonts/Inter_Regular.woff2", FileAccess::READ);
	REQUIRE(in.is_valid());
	TestHtmlUIUserDir::ensure();
	{
		Ref<FileAccess> out = FileAccess::open("user://m298_inter.woff2", FileAccess::WRITE);
		REQUIRE(out.is_valid());
		out->store_buffer(in->get_buffer(in->get_length()));
	}
	const int sizes[] = { 10, 11, 12, 14, 16, 20, 24, 32, 64 };
	const float want[] = { 5, 5.5f, 6, 7, 8, 9.5f, 11.5f, 15.5f, 31 };
	for (int i = 0; i < 9; i++) {
		HtmlView *view = page_view(vformat("<style>@font-face { font-family: Inter298; src: url(user://m298_inter.woff2) } body{margin:0;font-family:Inter298} ul{margin:0;padding-left:100px;list-style-image:linear-gradient(red,blue)} li{font-size:%dpx}</style><ul><li id=i>x</li></ul>", sizes[i]));
		float side = -1.0f;
		for (const Box &b : view->get_layout_tree().boxes) {
			if (b.type == BOX_REPLACED && b.pseudo == PSEUDO_ELEMENT_MARKER) {
				side = b.border_rect.size.x;
				CHECK(b.border_rect.size.y == side);
			}
		}
		CHECK_MESSAGE(side == want[i], vformat("at %d px: %f", sizes[i], side));
		memdelete(view);
	}
	// An image that loads is still the marker at its own size, and none (or a missing file) leaves the bullet.
	HtmlView *view = page_view(String("<style>body{margin:0} li{list-style-image:url(") + ART + "frame24.png)}</style><ul><li>x</li></ul>");
	bool image_marker = false;
	for (const Box &b : view->get_layout_tree().boxes) {
		image_marker = image_marker || (b.type == BOX_REPLACED && b.pseudo == PSEUDO_ELEMENT_MARKER && b.border_rect.size.x == 24.0f);
	}
	CHECK(image_marker);
	memdelete(view);
}

// ---- @font-face ----

static int paint_text_ops(HtmlView *p_view) {
	int n = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		n += op.type == PAINT_TEXT ? 1 : 0;
	}
	return n;
}

static void copy_font(const String &p_to) {
	TestHtmlUIUserDir::ensure();
	Ref<FileAccess> in = FileAccess::open("thirdparty/fonts/Inter_Bold.woff2", FileAccess::READ);
	REQUIRE(in.is_valid());
	Ref<FileAccess> out = FileAccess::open(p_to, FileAccess::WRITE);
	REQUIRE(out.is_valid());
	out->store_buffer(in->get_buffer(in->get_length()));
}

TEST_CASE("[HtmlUI][Media298] an @font-face loads off the frame: the text is hidden, then set in the font when it arrives, and only that text is laid out again") {
	copy_font("user://m298_late.woff2");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 200));
	view->set_manual_clock(true);
	view->load_html_string("<style>@font-face { font-family: Late; src: url(user://m298_late.woff2) } body { margin: 0; font-size: 24px } div { width: fit-content }"
						   " #a { font-family: Late, monospace } #b { font-family: monospace } #c { font-family: monospace }</style>"
						   "<div id=a>Waiting for the font</div><div id=b>Other text</div><div id=c>More</div>");
	// One frame: the page is laid out in the fallback font, and the text that wants the face is not drawn (the block period).
	view->process_frame_for_test(0.016);
	const float fallback = rect_of(view, "a").size.x;
	CHECK(fallback > 0.0f);
	CHECK(rect_of(view, "b").size.x > 0.0f);
	// The load is on its way on another thread: the frames go on and pick it up when it is there, whatever that takes.
	const uint32_t full_before = view->get_layout_tree().full_layouts;
	const uint32_t incremental_before = view->get_layout_tree().incremental_layouts;
	const float b_width = rect_of(view, "b").size.x;
	const Rect2 b_rect = rect_of(view, "b");
	int frames = 0;
	while (rect_of(view, "a").size.x == fallback && frames < 1000) {
		OS::get_singleton()->delay_usec(5000);
		view->process_frame_for_test(0.016);
		view->update_now();
		frames++;
	}
	CHECK(frames < 1000);
	CHECK(rect_of(view, "a").size.x != fallback); // Inter Bold is not as wide as the monospace fallback
	CHECK(rect_of(view, "b").size.x == b_width); // the text in the other family kept its box
	CHECK(rect_of(view, "b").size.y == b_rect.size.y);
	CHECK(view->get_layout_tree().full_layouts == full_before); // and no full layout was needed for it: only the text that uses the face
	CHECK(view->get_layout_tree().incremental_layouts > incremental_before);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media298] update_now() waits for the faces on their way, and a face already loaded is there at once") {
	copy_font("user://m298_late2.woff2");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 200));
	view->set_manual_clock(true);
	const String page = "<style>@font-face { font-family: Late2; src: url(user://m298_late2.woff2) } body { margin: 0; font-size: 24px } div { width: fit-content } #a { font-family: Late2, monospace }</style><div id=a>Waiting for the font</div>";
	view->load_html_string(page);
	view->update_now();
	const float with_font = rect_of(view, "a").size.x;
	HtmlView *plain = memnew(HtmlView);
	plain->set_size(Size2(600, 200));
	plain->load_html_string("<style>body { margin: 0; font-size: 24px } div { width: fit-content } #a { font-family: monospace }</style><div id=a>Waiting for the font</div>");
	plain->update_now();
	CHECK(with_font != rect_of(plain, "a").size.x); // the face is in use after update_now()
	// A change of the style sheets registers the faces again: this one was loaded, so there is no hidden period.
	view->load_html_string(page + "<p id=p>x</p>");
	view->update_now();
	view->get_element_by_id("p")->set_attribute("style", "color: red");
	view->process_frame_for_test(0.016);
	CHECK(rect_of(view, "a").size.x == with_font);
	CHECK(paint_text_ops(view) > 0);
	memdelete(plain);
	memdelete(view);
}

} // namespace TestHtmlUIMedia298
