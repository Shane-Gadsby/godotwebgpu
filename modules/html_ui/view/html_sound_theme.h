/**************************************************************************/
/*  html_sound_theme.h                                                    */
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

#include "core/io/resource.h"
#include "scene/resources/audio/audio_stream.h"

#include "modules/html_ui/view/html_deprecation.h"

// The sounds a UI plays, by name. `-godot-sound-hover: tick` in a style sheet asks the HtmlView's theme (or the project's
// default one) for the sound named "tick"; a url() skips the theme. The theme also holds the bus and the limits that keep a
// held D-pad from machine-gunning. See view/html_view_sound.cpp and DESIGN.md "UI sounds".
class HtmlSoundTheme : public Resource {
	GDCLASS(HtmlSoundTheme, Resource);

	Dictionary sounds; // name (String) -> AudioStream, or a path to one (String)
	StringName bus;
	float volume_db = 0.0f;
	double min_interval = 0.08; // seconds
	int max_polyphony = 2;

protected:
	static void _bind_methods();

public:
	void set_sounds(const Dictionary &p_sounds);
	Dictionary get_sounds() const { return sounds; }
	void set_sound(const String &p_name, const Ref<AudioStream> &p_stream);
	Ref<AudioStream> get_sound(const String &p_name) const;
	bool has_sound(const String &p_name) const { return sounds.has(p_name); }
	void remove_sound(const String &p_name);
	PackedStringArray get_sound_names() const;

	void set_bus(const StringName &p_bus);
	StringName get_bus() const { return bus; }
	void set_volume_db(float p_db);
	float get_volume_db() const { return volume_db; }
	void set_min_interval(double p_seconds);
	double get_min_interval() const { return min_interval; }
	void set_min_interval_msec(double p_msec) { set_min_interval(p_msec / 1000.0); }
	double get_min_interval_msec() const { return min_interval * 1000.0; }
	void set_max_polyphony(int p_count);
	int get_max_polyphony() const { return max_polyphony; }

	// The theme the project setting `html_ui/audio/sound_theme` names, or null.
	static Ref<HtmlSoundTheme> get_default();

public:
	// Deprecated names (html_deprecation.h).
	static Ref<HtmlSoundTheme> _deprecated_get_default() {
		HtmlUI::warn_deprecated("HtmlSoundTheme.get_default()", "get_active()");
		return get_default();
	}
};
