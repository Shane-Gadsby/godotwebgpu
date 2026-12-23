/**************************************************************************/
/*  html_animation.h                                                      */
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
#include "../style/style_engine.h"

#include "core/object/ref_counted.h"
#include "core/variant/typed_array.h"

class HtmlView;
class HtmlElement;

// What element.animate() and getAnimations() return (Web Animations 1, the Animation and KeyframeEffect interfaces together): a
// handle to one animation that the view's style engine keeps, whether it came from script, from a CSS animation or from a CSS
// transition. Times are milliseconds, as in the browsers. See modules/html_ui/DESIGN.md "Web Animations".
class HtmlAnimation : public RefCounted {
	GDCLASS(HtmlAnimation, RefCounted);

	friend class HtmlView;
	friend class HtmlElement;

	ObjectID view_id;
	HtmlUI::NodeId node = HtmlUI::INVALID_NODE;
	uint32_t uid = 0;
	HtmlUI::AnimationHandle::Kind kind = HtmlUI::AnimationHandle::SCRIPT;
	bool finished_seen = false; // The animation played out while this handle watched; it stays "finished" after its transition is gone.
	double finished_time = -1.0; // ms: its current time once finished and gone (a transition's delay plus duration); < 0 when unknown
	bool cancelled_seen = false;
	bool removed_seen = false;

	HtmlView *_view() const;
	bool _info(HtmlUI::AnimationInfo &r_info) const;
	void _changed() const; // the view runs a frame, so the new state shows
	void _report(const String &p_error) const;

protected:
	static void _bind_methods();

public:
	bool is_valid() const;
	String get_id() const;
	void set_id(const String &p_id);
	String get_kind() const; // "script", "css_animation" or "css_transition"
	String get_animation_name() const; // CSS animations: animation-name
	String get_transition_property() const; // CSS transitions: the property
	Ref<HtmlElement> get_target() const;

	Variant get_current_time() const; // ms; null while idle
	void set_current_time(const Variant &p_time);
	Variant get_start_time() const; // ms on the document timeline; null while paused, idle or waiting for its first frame
	void set_start_time(const Variant &p_time);
	double get_playback_rate() const;
	void set_playback_rate(double p_rate);
	void update_playback_rate(double p_rate);
	String get_play_state() const; // "idle", "running", "paused" or "finished"
	bool is_pending() const;
	String get_replace_state() const;

	void play();
	void pause();
	void reverse();
	void finish();
	void cancel();
	void persist();
	void commit_styles();

	Dictionary get_timing() const;
	void update_timing(const Dictionary &p_timing);
	Dictionary get_computed_timing() const;
	Array get_keyframes() const;
	void set_keyframes(const Variant &p_keyframes);

	~HtmlAnimation();
};

namespace HtmlUI {

// A script value as the text of a CSS value for a property: strings as they are, numbers as a number or (for a property that takes
// lengths) as px or (for an angle) deg, a Color as rgba(), a Vector2 as a pair, anything else as str(). Empty for null.
String html_css_value_text(const StringName &p_property, const Variant &p_value);
// The same value as the typed value a style write takes (StyleEngine::set_inline_typed()), for a property whose answer to a number is the
// same for every number of its kind (a length, an opacity, an order), without making the text. False when html_css_value_text() would be
// needed: a string, a property that checks ranges, a value the property drops, a NaN.
bool html_css_typed_value(const StringName &p_property, const Variant &p_value, StyleEngine::InlineTypedValue &r_out);
// A computed value as the script type that fits it: a length or a number a float (px), a colour a Color, a pair of lengths a
// Vector2, anything else the text.
Variant html_css_value_variant(const String &p_text);
// "backgroundColor", "background_color" and "background-color" are the property background-color; "cssFloat" is float.
StringName html_css_property_name(const String &p_name);
// Keyframes (an Array of Dictionaries or a Dictionary of Arrays) and options (a duration or a Dictionary) as the engine takes them.
String html_parse_keyframes(const Variant &p_keyframes, Vector<AnimationKeyframeSpec> &r_out);
// r_timing holds the defaults (or the current timing, for an update) and takes what the options set.
String html_parse_timing(const Variant &p_options, AnimationTimingSpec &r_timing, String *r_id);

} // namespace HtmlUI
