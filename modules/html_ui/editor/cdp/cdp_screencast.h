/**************************************************************************/
/*  cdp_screencast.h                                                      */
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

#include "cdp_protocol.h"

#include "core/io/image.h"
#include "core/math/rect2i.h"
#include "core/object/ref_counted.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

class HtmlView;

// The picture of a page for DevTools' screencast pane (DESIGN.md, "The picture pane"): Page.startScreencast and its frames, Page.captureScreenshot,
// and the input the pane sends back (cdp_input.cpp). The picture is the HtmlView's own area cut out of the picture its viewport drew, so a view in a
// SubViewport, a CanvasLayer or under a scale is the same case as any other. Nothing here runs, reads or allocates anything for a page no client
// has asked a screencast of: deliver() is one pass over the sessions.

namespace HtmlUI {

class CdpPage;
class CdpServer;
class CdpSession;

// What one client asked of Page.startScreencast, and where it is in the acknowledgement protocol.
struct CdpScreencastState {
	bool active = false;
	bool png = false; // else JPEG
	int quality = 80;
	int max_width = 0; // 0: no limit
	int max_height = 0;
	int every_nth = 1; // a frame is sent when the game has drawn this many since the last one
	int64_t frame_id = 0; // the sessionId of the last frame sent: the number the client acknowledges
	bool waiting = false; // a frame is out and not acknowledged: no other goes before it is
	bool has_hash = false; // what the client was last sent, so that a picture that has not changed is not sent again
	uint64_t last_hash = 0;
	uint64_t last_frame_drawn = 0;
	bool sent_any = false;
	int visible = -1; // what the client was told of the view's visibility, -1 for nothing yet
};

// One picture on its way: the readback of the viewport (asynchronous: the game does not wait for the GPU), then the cut, hash and encoding on a
// worker thread. It is a RefCounted because the readback's callback holds it, so it outlives a page that was freed meanwhile.
struct CdpScreencastJob : public RefCounted {
	struct Want { // a client that is ready for a frame
		uint32_t connection = 0;
		bool png = false;
		int quality = 80;
		int max_width = 0;
		int max_height = 0;
		bool has_hash = false;
		uint64_t last_hash = 0;
	};
	struct Made { // an encoding of the picture: clients that asked for the same one share it
		bool png = false;
		int quality = 80;
		int max_width = 0;
		int max_height = 0;
		String data; // base64
		int width = 0;
		int height = 0;
	};
	Vector<Want> wants;
	Rect2i region; // the view's area in the viewport's picture, in pixels
	double device_width = 0; // the view's size: what the protocol's coordinates are in
	double device_height = 0;
	uint64_t frames_drawn = 0;
	uint64_t view_signature = 0;
	bool arrived = false; // the readback came back
	bool started = false; // the worker has it
	WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	Ref<Image> image;
	uint64_t hash = 0; // of the cut picture
	Vector<Made> made;
	String error;
};

// What a page keeps of its screencast: the picture on its way, when to look next, and the pointer of each client that sent input.
class CdpScreencaster {
public:
	// The pointer of a client that sent input through the pane, for the buttons held and for letting go of the page when it leaves.
	struct Pointer {
		int buttons = 0; // the buttons held, as the mask of the engine
		Point2 last;
		bool has_last = false;
		bool key_had_text = false; // the last key down carried its text, so the char that follows is not typed twice
	};

private:
	Ref<CdpScreencastJob> job;
	uint64_t last_sample_usec = 0;
	uint64_t last_tick_usec = 0; // the last time the page's own poll ran: a page that does not poll is not drawing
	uint64_t busy_until_usec = 0; // while the pictures differ, the next is taken as soon as it may be
	uint64_t last_serial = 0; // what the view's update count was at the last picture
	uint64_t last_signature = 0;
	bool has_previous = false;
	uint64_t previous_hash = 0;
	bool force = false;
	uint64_t samples = 0; // the readbacks started, for the tests and the Performance domain
	uint64_t frames_sent = 0;
	uint64_t bytes_sent = 0;
	HashMap<uint32_t, Pointer> pointers;

	void _start_sample(CdpServer &p_server, HtmlView *p_view, const Vector<CdpScreencastJob::Want> &p_wants);
	void _finish(CdpServer &p_server, CdpPage &p_page);
	static void _arrived(const Ref<Image> &p_image, Ref<RefCounted> p_job);

public:
	// Once a frame by the page's poll.
	void deliver(CdpServer &p_server, CdpPage &p_page);
	// A client asked for a picture now (a screencast started, a frame was acknowledged).
	void request_sample() { force = true; }
	// The page has no client left: the picture on its way is let go of.
	void clients_gone();
	// The picture on its way is let go of, when the worker is through with it.
	void release_job();
	// A client left: what it held down is let go of in the page.
	void session_closed(uint32_t p_connection, HtmlView *p_view);

	// Why there is no picture of the view now, empty when there is. Hard reasons (no view, no renderer) are the ones that can not change by waiting:
	// a screencast is refused for them, and a screenshot for those and the others.
	String get_hard_reason(HtmlView *p_view) const;
	String get_reason(HtmlView *p_view) const;
	// The view's area in the picture its viewport drew, in pixels.
	static Rect2i get_view_region(HtmlView *p_view);
	// What Page.screencastFrame says of the picture: the view's size in the protocol's units, which a click in the picture is mapped through.
	static Dictionary make_metadata(double p_device_width, double p_device_height);

	Pointer &get_pointer(uint32_t p_connection) { return pointers[p_connection]; }
	uint64_t get_samples() const { return samples; }
	uint64_t get_frames_sent() const { return frames_sent; }
	uint64_t get_bytes_sent() const { return bytes_sent; }

	~CdpScreencaster();
};

void cdp_register_screencast(CdpMethodTable &r_methods);
void cdp_register_input(CdpMethodTable &r_methods);

} // namespace HtmlUI
