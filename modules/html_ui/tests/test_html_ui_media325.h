/**************************************************************************/
/*  test_html_ui_media325.h                                               */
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

#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_media298.h"

// Task 325: a <video>'s audio keeps its pitch at a playbackRate other than 1 (preservesPitch, true by default as in Chrome): the player's
// preserve_pitch follows it, through the same element as the rate.

namespace TestHtmlUIMedia325 {

using namespace HtmlUI;
using namespace TestHtmlUIMedia298;

TEST_CASE("[SceneTree][HtmlUI][Media325][Audio] preservesPitch is on by default and sets the player's preserve_pitch") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	HtmlView *view = video_view("", 40, 320);
	Ref<HtmlElement> v = view->get_element_by_id("v");
	VideoStreamPlayer *player = v->get_video_player();
	REQUIRE(player);
	CHECK(v->get_preserves_pitch());
	CHECK(player->is_preserving_pitch());
	v->set_playback_rate(1.5);
	CHECK(v->get_playback_rate() == 1.5);
	CHECK(player->is_preserving_pitch());

	v->set_preserves_pitch(false);
	CHECK_FALSE(v->get_preserves_pitch());
	CHECK_FALSE(player->is_preserving_pitch());
	CHECK(player->get_speed_scale() == 1.5f);

	v->set_preserves_pitch(true);
	CHECK(v->get_preserves_pitch());
	CHECK(player->is_preserving_pitch());
	memdelete(view);
}

} // namespace TestHtmlUIMedia325
