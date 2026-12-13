/**************************************************************************/
/*  dotlottie.h                                                           */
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

#include "core/error/error_list.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

// A dotLottie file (.lottie, the zip the LottieFiles tools export: a manifest.json naming the animations, each animation's JSON and
// the images it uses) turned into the plain Lottie JSON ThorVG reads: the first animation of the manifest (an animation listed under
// "animations" in version 1, or "a/" in version 2), with the images it names as embedded data URIs. Version 1 puts files under
// animations/ and images/, version 2 under a/ and i/. The manifest's autoplay, loop, speed and direction for that animation come back
// as defaults (Info), and so do its themes (version 2, under t/, or themes/): each theme file is a list of rules naming Lottie slots,
// turned into the slot JSON ThorVG applies. State machines (s/ or states/) come back as their JSON text, by id (view/dotlottie_state_machine.h plays one). Needs the zip module.

namespace HtmlUI {

class DotLottie {
public:
	// What the manifest says about the animation that was read. Each has_* tells a value that is there from the default of the field.
	struct Info {
		bool has_autoplay = false;
		bool autoplay = false;
		bool has_loop = false;
		bool loop = false;
		bool has_speed = false;
		int loop_count = 0; // plays a loop makes before it stops (the manifest's loopCount), 0 for ever
		float speed = 1.0f; // negative for a reversed animation (direction -1 or playMode "reverse")
		bool bounce = false; // playMode "bounce" or "reverse-bounce": forward and back again (a reversed one has a negative speed)
		String initial_theme; // the id the manifest names for the animation (initialTheme, or defaultTheme in version 1), when that theme exists
		Vector<String> theme_ids; // the themes that apply to the animation, in the manifest's order
		HashMap<String, Vector<uint8_t>> fonts; // the font files of a version 2 container (f/), by their path in it and by file name; the bytes are shared
		HashMap<String, String> themes; // theme id -> Lottie slot JSON ("" for a theme that holds no rule this file can use)
		int state_machine_count = 0; // state machine files in the zip (s/ or states/)
		Vector<String> state_machine_ids; // their ids (the file names), the manifest's order first
		HashMap<String, String> state_machines; // state machine id -> its JSON text (view/dotlottie_state_machine.h plays it)
		String animation_id; // the animation that was read
		Vector<String> animation_ids; // every animation of the file, the manifest's order
	};

	static bool is_supported();
	// True for the first bytes of a zip file (a dotLottie is one; a Lottie JSON starts with "{" after any white space).
	static bool is_zip(const uint8_t *p_data, size_t p_size);
	// Reads the animation out of the file at p_path (the one named p_animation_id, else the manifest's first). ERR_PARSE_ERROR: not a
	// dotLottie, or no such animation; ERR_UNAVAILABLE: built without the zip module.
	static Error read(const String &p_path, Vector<uint8_t> &r_json, Info *r_info = nullptr, const String &p_animation_id = String());
	// A theme file's rules as Lottie slot JSON, {"slot_id": {"p": ...}, ...}: Color (its three channels), Scalar, Vector, Position,
	// Gradient (stops of offset and colour), BezierPath ({vertices, inTangents, outTangents, closed}), Text (a document) and Image (a data URI: ThorVG reads no picture by path or URL) rules, each
	// with a value or keyframes ({frame, value, inTangent, outTangent, valueInTangent, valueOutTangent, hold}); p_animation_id filters
	// rules that name animations. Image rules of a file or URL are left out. "" when no rule is usable.
	static String theme_to_slots(const Variant &p_theme, const String &p_animation_id);
	// Slot JSON p_over laid over p_base: a slot of both takes p_over's, the others stay. What dotLottie's setTheme() does to the values
	// the previous theme left (only resetTheme() puts the file's own back), and so what a state machine's SetTheme does.
	static String merge_slots(const String &p_base, const String &p_over);
};

} // namespace HtmlUI
