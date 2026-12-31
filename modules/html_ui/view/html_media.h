/**************************************************************************/
/*  html_media.h                                                          */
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

#include "../dom/html_dom.h"
#include "../layout/media_provider.h"
#include "dotlottie.h"
#include "dotlottie_state_machine.h"
#include "lottie_player.h"

#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "scene/resources/image_texture.h"

class HtmlView;
class SubViewport;
class VideoStream;
class VideoStreamPlayer;

// <canvas>, <video>, <lottie> and <iframe> of one HtmlView (view/html_media.cpp).
//
// - A <canvas> shows a Texture2D, a SubViewport's texture, or an Image the script draws into; it is sized like a replaced element
//   (width and height attributes, else the texture's size, else 300x150) and object-fit applies.
// - A <video> plays a VideoStream (Theora) through a VideoStreamPlayer the view keeps as an internal child; the page paints that
//   player's texture like an image, so the box's borders, radius, object-fit and z-order all apply. The poster shows until it plays.
// - A <lottie> (and an <img> whose src is a .json file) plays a Lottie animation through a LottiePlayer (view/lottie_player.h):
//   the page paints its texture like an image (intrinsic size from the file, object-fit, borders, radius), the clock runs in tick(),
//   and a new frame is drawn into the same texture without repainting the page. Attributes: src, autoplay, loop, speed, marker,
//   segment ("begin end" in frames), mode (forward, reverse, bounce, reverse-bounce), loop-count; autoplay="false" and loop="false"
//   switch off what a dotLottie's manifest turned on. Events: load, error, play, pause, ended, loop. An <img> of a .json file plays
//   and loops by itself.
// - A <lottie> of a dotLottie file plays one of its state machines (view/dotlottie_state_machine.h) named by the `state-machine`
//   attribute, or loaded and started by script (HtmlElement.state_machine_*). It reads the pointer events of its element, answers
//   with the `statemachine*` events (HtmlEvent.message, input_name, old_value, new_value, old_state, new_state) and takes the clock.
// - An <iframe> is a nested HtmlView, an internal child of the view placed over the iframe's content box.
//
// Everything a page names (a src, a poster) goes through the view's ResourceGate before it is loaded.

namespace HtmlUI {

class MediaHost : public MediaProvider {
	HtmlView *view;
	// The views with a SubViewport on a <canvas>. While one of them resizes its viewport, _poll_canvas_viewports() runs each frame: a
	// CanvasLayer's or a camera's scale moves without a notification. It only compares sizes, so an idle page stays idle.
	static LocalVector<ObjectID> viewport_views;
	static uint64_t claim_serial;
	bool listed = false; // in viewport_views
	static void _poll_canvas_viewports();
	void _sync_canvas_viewport(NodeId p_node);
	bool _claims(uint64_t p_claim, ObjectID p_viewport) const; // a claim on p_viewport above p_claim
	static constexpr int64_t MAX_FILE_BYTES = 32 * 1024 * 1024; // a Lottie file bigger than this is refused

	struct Canvas {
		uint32_t generation = 0;
		Ref<Texture2D> texture;
		ObjectID viewport; // a SubViewport whose texture the canvas shows
		bool resize_viewport = false;
		Vector2i viewport_max; // the cap on a resized viewport; 0 is none
		Vector2i viewport_natural; // the viewport's size when it was given: the canvas's natural size while it is resized
		uint64_t claim = 0; // of two canvases resizing one viewport, the higher one does
		Ref<Image> image; // the script's own pixels
		Ref<ImageTexture> image_texture;
	};
	struct Video {
		uint32_t generation = 0;
		ObjectID player;
		String src; // as last loaded
		bool started = false; // play() ran: the poster gives way to frames
		bool ended = false;
		bool paused_by_script = false;
		Vector2 last_size;
		bool muted = false; // the muted attribute, or the mute button: the player is silent, the volume is kept
		float volume = 1.0f;
		double rate = 1.0; // playbackRate (the player's speed scale)
		bool preserves_pitch = true; // preservesPitch: the audio keeps its pitch at a rate other than 1 (the player's preserve_pitch)
		String current_src; // the file that plays (currentSrc): the src attribute, or the <source> that was chosen
		bool from_source = false; // current_src came from a <source> child
		String source_sig; // the playable-looking <source> urls the last selection was made from
		double last_timeupdate = -1.0; // the stream position the last `timeupdate` was for
		double timeupdate_clock = 0.0;
		bool last_playing = false;
		bool seen = false;
	};
	struct Frame {
		uint32_t generation = 0;
		ObjectID child;
		String src;
		String srcdoc;
		String sandbox;
		bool seen = false;
	};
	HashMap<NodeId, Canvas> canvases;
	struct Lottie {
		uint32_t generation = 0;
		LottiePlayer player;
		String src; // as last loaded
		bool requested = false;
		bool failed = false;
		bool play_requested = false; // play() (or autoplay) before there was a file to play
		bool attrs_applied = false;
		String speed_attr;
		String segment_key;
		DotLottie::Info info; // a dotLottie's manifest: the defaults of autoplay, loop and speed, and its themes
		String theme_key; // the theme last applied ("" for the file's own values)
		String theme_attr_seen; // the theme the `theme` attribute (else the manifest) named when last looked at
		bool machine_theme_set = false; // a state machine's SetTheme chose the theme: it stands until the attribute changes
		String machine_theme;
		String slots_json; // the slot values the player was last given
		String path; // the file's resolved path, for another animation of a dotLottie
		DotLottieStateMachine *machine = nullptr; // the state machine, loaded (running or not)
		String machine_attr; // the `state-machine` attribute last applied
		String machine_id; // the id of the machine's definition ("" for one loaded from text)
		Rect2 draw_rect; // where the page drew the picture, in the page's coordinates (set at paint)
		bool seen = false;
		~Lottie() {
			if (machine) {
				memdelete(machine);
			}
		}
	};
	struct PendingMachineEvent {
		NodeId node = INVALID_NODE;
		uint32_t generation = 0;
		DotLottieStateMachine::Event event;
	};
	struct PendingEvent {
		NodeId node = INVALID_NODE;
		uint32_t generation = 0;
		StringName name;
	};
	HashMap<NodeId, Video> videos;
	HashMap<NodeId, Frame> frames;
	HashMap<NodeId, Lottie *> lotties;
	mutable uint64_t lottie_visibility_tests = 0;
	Vector<PendingEvent> pending_events;
	Vector<PendingMachineEvent> machine_events;

	void _sync_video(NodeId p_node);
	Ref<VideoStream> _load_video_stream(const String &p_src, bool p_warn, NodeId p_node = INVALID_NODE);
	void _sync_frame(NodeId p_node);
	void _sync_lottie(NodeId p_node);
	void _free_lottie(NodeId p_node);
	void _queue_event(NodeId p_node, const StringName &p_name);
	void _collect_machine_events(NodeId p_node, Lottie &p_lottie);
	bool _view_to_picture(NodeId p_node, const Lottie &p_lottie, const Vector2 &p_view_position, Vector2 &r_pixel) const;
	bool _load_animation(NodeId p_node, Lottie &p_lottie, const String &p_id);
	// Puts the theme p_theme ("" and "none": the file's own values) on the picture; false when the file has no such theme. With p_over
	// the values of the theme the picture shows stay where the new one names none (what dotLottie's setTheme() does).
	bool _apply_lottie_theme(Lottie &p_lottie, const String &p_theme, bool p_warn, bool p_reset, bool p_over = false);
	void _wire_machine(NodeId p_node, Lottie &p_lottie);
	void _lottie_event(NodeId p_node, const StringName &p_name);
	VideoStreamPlayer *_player(NodeId p_node) const;
	void _request_layout();
	String _resolve(const String &p_src) const;

public:
	explicit MediaHost(HtmlView *p_view) :
			view(p_view) {}
	~MediaHost();

	// MediaProvider
	Ref<Texture2D> get_media_texture(NodeId p_node) const override;
	bool get_media_size(NodeId p_node, Vector2 &r_size) const override;
	bool media_shows_poster(NodeId p_node) const override;
	bool is_lottie(NodeId p_node) const override;
	Ref<Texture2D> get_lottie_texture(NodeId p_node, const Vector2i &p_px_size, const Rect2 &p_draw_rect = Rect2()) const override;

	// Called for every <video> and <iframe> element while the view places its slots; begin/end bracket one pass, and what the
	// pass did not see (a removed element) is freed.
	void begin_sync();
	void sync_node(NodeId p_node);
	// Whether sync_node() has work for this element: a <video>, <iframe>, <lottie> or an <img> naming a .json file.
	bool wants_sync(NodeId p_node) const;
	void end_sync();
	// A canvas, video or iframe attribute changed.
	void node_changed(NodeId p_node);
	// Frees everything (a new document).
	void clear();
	// Once per frame (the view's internal process): a video's size or state changed, one ended.
	void poll();
	// Once per frame with the view's time step (HtmlView::_frame, so a manual clock drives it): Lottie clocks move, the frames that
	// changed are drawn into their textures and loop/ended events go out.
	// Whether tick() or poll() would do anything: a video, a lottie or an event waiting to be sent (task 922).
	bool needs_tick() const { return !videos.is_empty() || !lotties.is_empty() || !pending_events.is_empty() || !machine_events.is_empty(); }
	void tick(double p_delta);
	// Statistics (task 719): on-screen tests the Lottie tick made, and Lottie files read from disk (by any view) since startup.
	uint64_t get_lottie_visibility_tests() const { return lottie_visibility_tests; }
	static uint64_t get_lottie_file_reads();
	static uint64_t get_lottie_file_checks(); // times a Lottie file was looked at on disk (exists, open, length, modified time) to read or to see it had not changed
	bool _lottie_on_screen(NodeId p_node) const;

	// <canvas>
	void set_canvas_texture(NodeId p_node, const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_canvas_texture(NodeId p_node) const;
	void set_canvas_viewport(NodeId p_node, SubViewport *p_viewport, bool p_resize_to_box, const Vector2i &p_max_size);
	bool media_fills_box(NodeId p_node) const override;
	bool has_canvas_viewports() const { return listed; }
	// Sets the size of each SubViewport this view's canvases resize, where it differs from the box's in device pixels.
	void sync_canvas_viewports();
	Ref<Image> get_canvas_image(NodeId p_node);
	void update_canvas(NodeId p_node);

	// <video>
	void video_play(NodeId p_node);
	void video_pause(NodeId p_node);
	bool video_is_paused(NodeId p_node) const;
	bool video_has_ended(NodeId p_node) const;
	double video_get_time(NodeId p_node) const;
	void video_set_time(NodeId p_node, double p_seconds);
	double video_get_duration(NodeId p_node) const;
	void video_set_muted(NodeId p_node, bool p_muted);
	bool video_is_muted(NodeId p_node) const;
	void video_set_volume(NodeId p_node, float p_volume);
	float video_get_volume(NodeId p_node) const;
	// playbackRate: 1 is normal speed; `ratechange` fires when it changes. Negative and absurd rates are refused (the engine does not play backwards).
	void video_set_rate(NodeId p_node, double p_rate);
	double video_get_rate(NodeId p_node) const;
	// preservesPitch: true (as in Chrome) keeps the audio's pitch at a playbackRate other than 1, false lets it follow the speed.
	void video_set_preserves_pitch(NodeId p_node, bool p_preserves);
	bool video_get_preserves_pitch(NodeId p_node) const;
	// currentSrc: the file the video plays, as written (empty when none could be played).
	String video_get_current_src(NodeId p_node) const;
	VideoStreamPlayer *get_video_player(NodeId p_node) const { return _player(p_node); }

	// <lottie> and <img src=x.json>; play(), pause(), the time and the duration go through the video_* calls above.
	LottiePlayer *get_lottie(NodeId p_node) const;
	// After the script changed the clock or the segment: draws the frame now and tells a world-space view something changed.
	void lottie_refresh(NodeId p_node);
	void lottie_dispatch(NodeId p_node, const StringName &p_event);

	// A <lottie>'s state machine. load takes a machine of the dotLottie file by id, or JSON text; both stop the machine that ran.
	bool machine_load(NodeId p_node, const String &p_id);
	bool machine_load_data(NodeId p_node, const String &p_json);
	DotLottieStateMachine *get_machine(NodeId p_node) const;
	Vector<String> machine_get_ids(NodeId p_node) const;
	// Runs a call on the machine and sends the events it made.
	bool machine_start(NodeId p_node);
	void machine_stop(NodeId p_node);
	void flush_machine_events();
	// The view's pointer reached an element (a DOM event type of the mouse family, at p_position in the view's coordinates).
	void lottie_pointer(const String &p_type, NodeId p_node, const Vector2 &p_position);
	void machine_post_pointer(NodeId p_node, DotLottieStateMachine::PointerKind p_kind, const Vector2 &p_view_position);
	// After the script (or a pointer) changed the machine: its events go out and the picture is drawn.
	void machine_changed(NodeId p_node);
	// Whether any <lottie> has a state machine: the pointer hook returns at once when none has.
	bool has_machines() const;

	// <iframe>
	HtmlView *get_frame_view(NodeId p_node) const;
};

} // namespace HtmlUI
