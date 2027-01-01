/**************************************************************************/
/*  html_motion.h                                                         */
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

#include "scene/animation/canvas_item_motion.h"

#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/view/html_element.h"

class HtmlView;

namespace HtmlUI {

// element.translate_to(), element.play_effect() and element.follow(): a page's side of CanvasItemMotion. Both are stepped once a
// frame after every node has processed, and the views they touch are brought up to date at once, so nothing is a frame late.
class ElementMotions {
public:
	struct Follower {
		Ref<HtmlElement> element;
		uint64_t id = 0; // given by follow(): a step finds its follower by this after anything that may have run a script
		ObjectID target;
		Ref<HtmlElement> target_element; // an element as the target is held, so that the script need not keep its handle
		bool target_left = false; // the target element left the page: the follow ends as for a freed node
		Vector2 offset;
		Vector3 offset_3d;
		Vector2 anchor = Vector2(0.5, 1); // the point of the element that sits on the target, 0 to 1
		bool keep_on_edge = false;
		real_t margin = 8;
		real_t full_size_distance = 0; // 3D: 0 keeps the size
		uint32_t occlusion_mask = 0;
		// What was last written, so that a still frame writes nothing.
		Vector2 place = Vector2(Math::INF, Math::INF);
		real_t scale = 1;
		int state = -1; // 0 shown, 1 at the edge, 2 hidden
		real_t angle = Math::INF;
	};

private:
	static LocalVector<Follower> followers;
	static LocalVector<ObjectID> touched; // views
	static uint64_t last_id;
	static int _find(uint64_t p_id); // -1: stopped or replaced

	static bool _locate(Object *p_object, Vector2 &r_position, Window **r_window);
	static bool _locate_rect(Object *p_object, Rect2 &r_rect);
	static void _flush();
	static void _step_followers();

public:
	static void initialize();
	static void finalize();
	static void touch(HtmlView *p_view);
	static bool prefers_reduced_motion(const HtmlView *p_view);
	static Rect2 get_visual_rect(HtmlView *p_view, NodeId p_node);
	// From the view's pixels to the pixels of the window that shows it.
	static Transform2D get_view_to_window(const HtmlView *p_view);
	static CanvasItemMotion::Body *make_picture(HtmlView *p_view, NodeId p_node);

	// The view's element left the page (removed, replaced or its row dropped): what follows with it lets go.
	static void element_removed(const HtmlView *p_view, NodeId p_node);
	static void follow(const Follower &p_follower);
	static bool stop_following(const HtmlElement *p_element);
	static bool is_following(const HtmlElement *p_element);
};

} // namespace HtmlUI
