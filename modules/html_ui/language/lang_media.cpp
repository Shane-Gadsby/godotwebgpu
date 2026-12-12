/**************************************************************************/
/*  lang_media.cpp                                                        */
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

#include "lang_media.h"

#include "../css/css_types.h"
#include "../style/css_values.h"
#include "../style/style_engine.h"

#include "core/os/mutex.h"

namespace HtmlUI {

namespace {

struct Candidate {
	const char *name;
	const char *syntax;
	const char *description;
	bool legacy;
};

// The standard features, and the engine's own. Words only: nothing here says what the engine evaluates.
const Candidate CANDIDATES[] = {
	{ "width", "<length>", "The width of the view.", false },
	{ "height", "<length>", "The height of the view.", false },
	{ "aspect-ratio", "<ratio>", "The width to height ratio of the view.", false },
	{ "orientation", "portrait | landscape", "Whether the view is taller than it is wide.", false },
	{ "resolution", "<resolution>", "The pixel density of the screen.", false },
	{ "prefers-color-scheme", "light | dark", "Whether the player prefers a light or a dark look.", false },
	{ "prefers-reduced-motion", "no-preference | reduce", "Whether the player asked for less motion.", false },
	{ "prefers-reduced-transparency", "no-preference | reduce", "Whether the player asked for less transparency.", false },
	{ "prefers-contrast", "no-preference | more | less | custom", "Whether the player asked for more or less contrast.", false },
	{ "prefers-reduced-data", "no-preference | reduce", "Whether the player asked for less data use.", false },
	{ "forced-colors", "none | active", "Whether the system palette replaces the page's colours.", false },
	{ "inverted-colors", "none | inverted", "Whether the system inverts colours.", false },
	{ "hover", "none | hover", "Whether the main input can hover over elements.", false },
	{ "any-hover", "none | hover", "Whether any input can hover over elements.", false },
	{ "pointer", "none | coarse | fine", "How precise the main pointing device is.", false },
	{ "any-pointer", "none | coarse | fine", "How precise the most precise pointing device is.", false },
	{ "color", "<integer>", "The bits per colour channel of the screen.", false },
	{ "color-index", "<integer>", "The number of entries of the screen's colour lookup table, 0 for none.", false },
	{ "monochrome", "<integer>", "The bits per pixel of a monochrome screen, 0 for a colour one.", false },
	{ "color-gamut", "srgb | p3 | rec2020", "The range of colours the screen shows.", false },
	{ "dynamic-range", "standard | high", "Whether the screen shows high dynamic range.", false },
	{ "video-dynamic-range", "standard | high", "Whether the screen shows high dynamic range video.", false },
	{ "scan", "interlace | progressive", "How the screen scans.", false },
	{ "grid", "<integer>", "Whether the screen is a grid, such as a text terminal.", false },
	{ "update", "none | slow | fast", "How fast the screen redraws.", false },
	{ "overflow-block", "none | scroll | paged", "What happens to content that overflows the view in the block direction.", false },
	{ "overflow-inline", "none | scroll", "What happens to content that overflows the view in the inline direction.", false },
	{ "scripting", "none | initial-only | enabled", "Whether scripts run.", false },
	{ "display-mode", "browser | fullscreen | standalone | minimal-ui | picture-in-picture", "How the page is shown.", false },
	{ "nav-controls", "none | back", "Whether the page has navigation controls.", false },
	{ "horizontal-viewport-segments", "<integer>", "The number of side by side segments of a folding screen.", false },
	{ "vertical-viewport-segments", "<integer>", "The number of stacked segments of a folding screen.", false },
	{ "-godot-input", "keyboard | mouse | gamepad | touch", "The kind of device the player last used: this engine's extension, so a style sheet can show gamepad prompts.", false },
	{ "input", "keyboard | mouse | gamepad | touch", "The kind of device the player last used: the short spelling of -godot-input.", false },
	{ "-godot-prefers-reduced-sound", "no-preference | reduce", "Whether the player asked for less sound: this engine's extension.", false },
	{ "device-width", "<length>", "The width of the screen. Use width instead.", true },
	{ "device-height", "<length>", "The height of the screen. Use height instead.", true },
	{ "device-aspect-ratio", "<ratio>", "The width to height ratio of the screen. Use aspect-ratio instead.", true },
	{ "-webkit-device-pixel-ratio", "<number>", "The pixel density of the screen. Use resolution instead.", true },
};

// The words a discrete feature may be tried with.
const char *VALUE_POOL =
		"none no-preference reduce light dark more less custom active inverted hover fine coarse portrait landscape "
		"srgb p3 rec2020 standard high progressive interlace fast slow scroll paged enabled initial-only "
		"browser fullscreen standalone minimal-ui picture-in-picture window-controls-overlay back "
		"keyboard mouse gamepad touch";

MediaEnvironment base_environment() {
	return MediaEnvironment();
}

// The default environment and one more per setting, each with one setting changed: a discrete feature answers true for a value only
// in the environment that has it, and this covers every state the environment can be in.
Vector<MediaEnvironment> environments() {
	Vector<MediaEnvironment> out;
	out.push_back(base_environment());
	{
		MediaEnvironment e = base_environment();
		e.prefers_dark = true;
		out.push_back(e);
	}
	{
		MediaEnvironment e = base_environment();
		e.prefers_reduced_motion = true;
		out.push_back(e);
	}
	for (int contrast = 1; contrast <= 3; contrast++) {
		MediaEnvironment e = base_environment();
		e.prefers_contrast = contrast;
		out.push_back(e);
	}
	{
		MediaEnvironment e = base_environment();
		e.forced_colors = true;
		out.push_back(e);
	}
	{
		MediaEnvironment e = base_environment();
		e.prefers_reduced_transparency = true;
		out.push_back(e);
	}
	{
		MediaEnvironment e = base_environment();
		e.prefers_reduced_sound = true;
		out.push_back(e);
	}
	{
		MediaEnvironment e = base_environment();
		e.input_gamepad = true;
		out.push_back(e);
	}
	{
		MediaEnvironment e = base_environment();
		e.hover = false;
		e.pointer_fine = false;
		out.push_back(e);
	}
	{
		MediaEnvironment e = base_environment();
		e.viewport_size = Vector2(600, 900);
		out.push_back(e);
	}
	return out;
}

bool matches_in(const String &p_condition, const MediaEnvironment &p_env) {
	CssTokenList tokens;
	css_tokenize(p_condition, tokens);
	return css_media_query_matches(tokens, p_env);
}

struct Catalog {
	Vector<LangMediaFeature> features;
	Vector<String> rejected;
};

const Catalog &catalog() {
	static Catalog result;
	static bool done = false;
	static Mutex mutex;
	MutexLock lock(mutex);
	if (done) {
		return result;
	}
	done = true;
	const Vector<MediaEnvironment> envs = environments();
	const Vector<String> pool = String(VALUE_POOL).split(" ");
	for (const Candidate &c : CANDIDATES) {
		const String name = c.name;
		LangMediaFeature feature;
		feature.name = name;
		feature.syntax = c.syntax;
		feature.description = c.description;
		feature.legacy = c.legacy;
		feature.boolean = LangMedia::evaluates("(" + name + ")");
		// A number the feature takes a prefix with: a length, a ratio, a resolution or a plain number.
		feature.ranged = LangMedia::evaluates("(min-" + name + ": 0)") || LangMedia::evaluates("(min-" + name + ": 0dppx)");
		if (!feature.ranged && feature.boolean) {
			for (const String &value : pool) {
				bool answered = false;
				for (const MediaEnvironment &env : envs) {
					if (matches_in("(" + name + ": " + value + ")", env)) {
						answered = true;
						break;
					}
				}
				if (answered) {
					feature.values.push_back(value);
				}
			}
		}
		if (!feature.boolean && !feature.ranged) {
			result.rejected.push_back(name);
			continue;
		}
		result.features.push_back(feature);
	}
	return result;
}

} // namespace

bool LangMedia::evaluates(const String &p_condition) {
	const MediaEnvironment env = base_environment();
	// A condition the engine does not understand is neither true nor false: it and its negation both fail.
	return matches_in(p_condition, env) || matches_in("not " + p_condition, env);
}

const Vector<LangMediaFeature> &LangMedia::get_features() {
	return catalog().features;
}

const Vector<String> &LangMedia::get_rejected_candidates() {
	return catalog().rejected;
}

const LangMediaFeature *LangMedia::find_feature(const String &p_name) {
	String name = p_name.to_lower();
	if (name.begins_with("min-") || name.begins_with("max-")) {
		name = name.substr(4);
	}
	for (const LangMediaFeature &f : catalog().features) {
		if (f.name == name) {
			return &f;
		}
	}
	return nullptr;
}

} // namespace HtmlUI
