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

#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "scene/resources/image_texture.h"

class HtmlView;
class SubViewport;
class VideoStreamPlayer;

// <canvas>, <video> and <iframe> of one HtmlView (view/html_media.cpp).
//
// - A <canvas> shows a Texture2D, a SubViewport's texture, or an Image the script draws into; it is sized like a replaced element
//   (width and height attributes, else the texture's size, else 300x150) and object-fit applies.
// - A <video> plays a VideoStream (Theora) through a VideoStreamPlayer the view keeps as an internal child; the page paints that
//   player's texture like an image, so the box's borders, radius, object-fit and z-order all apply. The poster shows until it plays.
// - An <iframe> is a nested HtmlView, an internal child of the view placed over the iframe's content box.
//
// Everything a page names (a src, a poster) goes through the view's ResourceGate before it is loaded.

namespace HtmlUI {

class MediaHost : public MediaProvider {
	HtmlView *view;

	struct Canvas {
		uint32_t generation = 0;
		Ref<Texture2D> texture;
		ObjectID viewport; // a SubViewport whose texture the canvas shows
		bool resize_viewport = false;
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
	HashMap<NodeId, Video> videos;
	HashMap<NodeId, Frame> frames;

	void _sync_video(NodeId p_node);
	void _sync_frame(NodeId p_node);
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

	// Called for every <video> and <iframe> element while the view places its slots; begin/end bracket one pass, and what the
	// pass did not see (a removed element) is freed.
	void begin_sync();
	void sync_node(NodeId p_node);
	void end_sync();
	// A canvas, video or iframe attribute changed.
	void node_changed(NodeId p_node);
	// Frees everything (a new document).
	void clear();
	// Once per frame (the view's internal process): a video's size or state changed, one ended.
	void poll();

	// <canvas>
	void set_canvas_texture(NodeId p_node, const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_canvas_texture(NodeId p_node) const;
	void set_canvas_viewport(NodeId p_node, SubViewport *p_viewport, bool p_resize_to_box);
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
	VideoStreamPlayer *get_video_player(NodeId p_node) const { return _player(p_node); }

	// <iframe>
	HtmlView *get_frame_view(NodeId p_node) const;
};

} // namespace HtmlUI
