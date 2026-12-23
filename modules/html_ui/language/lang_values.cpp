/**************************************************************************/
/*  lang_values.cpp                                                       */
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

#include "lang_values.h"

#include "../css/css_types.h"
#include "../style/css_values.h"
#include "../style/style_engine.h"

#include "core/os/mutex.h"
#include "core/templates/hash_set.h"

namespace HtmlUI {

namespace {

// Standard CSS keywords, as candidates only: the probe keeps the ones the engine takes. (The engine's own tables come first, so a
// keyword only this dialect has is found without being listed here.)
const char *STANDARD_KEYWORDS =
		"auto none normal initial inherit unset revert revert-layer all both always avoid never "
		"block inline inline-block flex inline-flex grid inline-grid flow-root contents list-item table inline-table table-row table-cell "
		"table-column table-column-group table-row-group table-header-group table-footer-group table-caption ruby ruby-base ruby-text "
		"static relative absolute fixed sticky "
		"row row-reverse column column-reverse wrap nowrap wrap-reverse stretch start end center left right top bottom middle baseline "
		"first last safe unsafe flex-start flex-end self-start self-end space-between space-around space-evenly dense "
		"content-box border-box padding-box margin-box fill-box stroke-box view-box "
		"visible hidden scroll clip overlay collapse separate "
		"solid dashed dotted double groove ridge inset outset "
		"thin medium thick "
		"bold bolder lighter italic oblique small-caps all-small-caps petite-caps unicase titling-caps "
		"xx-small x-small small large x-large xx-large xxx-large smaller larger "
		"ultra-condensed extra-condensed condensed semi-condensed semi-expanded expanded extra-expanded ultra-expanded "
		"serif sans-serif monospace cursive fantasy system-ui ui-serif ui-sans-serif ui-monospace ui-rounded math emoji fangsong "
		"uppercase lowercase capitalize full-width full-size-kana "
		"underline overline line-through blink wavy from-font "
		"justify justify-all match-parent inter-word inter-character distribute "
		"nowrap pre pre-wrap pre-line break-spaces break-word break-all keep-all anywhere balance pretty stable "
		"clip ellipsis fade "
		"ltr rtl horizontal-tb vertical-rl vertical-lr sideways-rl sideways-lr mixed upright sideways "
		"disc circle square decimal decimal-leading-zero lower-roman upper-roman lower-greek lower-latin upper-latin lower-alpha upper-alpha "
		"armenian georgian hebrew cjk-ideographic hiragana katakana disclosure-open disclosure-closed inside outside marker "
		"repeat repeat-x repeat-y no-repeat space round cover contain scale-down fill "
		"local scroll fixed "
		"ease ease-in ease-out ease-in-out linear step-start step-end infinite alternate alternate-reverse reverse forwards backwards running paused "
		"read-only read-write read-write-plaintext-only text-bottom text-top sub super "
		"default pointer text wait help move crosshair grab grabbing not-allowed no-drop progress cell alias copy zoom-in zoom-out context-menu "
		"vertical-text e-resize w-resize n-resize s-resize ne-resize nw-resize se-resize sw-resize ew-resize ns-resize nesw-resize nwse-resize col-resize row-resize all-scroll "
		"multiply screen overlay darken lighten color-dodge color-burn hard-light soft-light difference exclusion hue saturation color luminosity plus-lighter plus-darker "
		"pan-x pan-y pan-left pan-right pan-up pan-down manipulation pinch-zoom "
		"x y inline block mandatory proximity smooth instant "
		"currentcolor transparent canvas canvastext linktext visitedtext activetext buttonface buttontext field fieldtext highlight highlighttext graytext "
		"accentcolor accentcolortext mark marktext selecteditem selecteditemtext "
		"light dark only light-dark "
		"min-content max-content fit-content stretch available "
		"flat preserve-3d element ltr "
		"over under alternate "
		"optimizespeed optimizelegibility geometricprecision crisp-edges pixelated smooth high-quality "
		"text-decoration luminance alpha add subtract intersect exclude "
		"nonzero evenodd butt square round miter bevel "
		"match-source view-box visiblepainted "
		"capitalize lowercase "
		"zero one two few many other "
		"currentcolor "
		"menulist menulist-button textfield searchfield checkbox radio push-button slider-horizontal "
		"normal-only both-edges "
		"scrollbar thumb track thin-scrollbar "
		"nearest ease-out-sine "
		"i b u "
		"top-left top-right bottom-left bottom-right "
		"closest-side farthest-side closest-corner farthest-corner at in to circle ellipse "
		"srgb srgb-linear display-p3 a98-rgb prophoto-rgb rec2020 lab lch oklab oklch hsl hwb xyz xyz-d50 xyz-d65 shorter longer increasing decreasing "
		"auto-fill auto-fit subgrid masonry span minmax "
		"top-outside bottom-outside left-outside right-outside "
		"horizontal vertical block-start block-end inline-start inline-end "
		"smooth-scroll "
		"no-open-quote no-close-quote open-quote close-quote "
		"lining-nums oldstyle-nums proportional-nums tabular-nums diagonal-fractions stacked-fractions ordinal slashed-zero "
		"common-ligatures no-common-ligatures discretionary-ligatures no-discretionary-ligatures historical-ligatures no-historical-ligatures contextual no-contextual "
		"jis78 jis83 jis90 jis04 simplified traditional full-width proportional-width ruby "
		"slice clone "
		"logical visual "
		"opaque "
		"hanging each-line "
		"isolate isolate-override plaintext embed bidi-override "
		"economy exact "
		"drop-shadow "
		"contents "
		"first-baseline last-baseline "
		"anchor-center "
		"normal-weight ";

const char *STANDARD_UNITS =
		"px em rem ex ch lh rlh cap ic rcap rex rch ric vw vh vmin vmax vi vb svw svh svi svb svmin svmax lvw lvh lvi lvb lvmin lvmax dvw dvh dvi dvb dvmin dvmax "
		"cqw cqh cqi cqb cqmin cqmax cm mm Q in pt pc % deg grad rad turn s ms fr dpi dpcm dppx x";

struct UnitInfo {
	const char *name;
	uint32_t kind;
	const char *description;
};

const UnitInfo UNIT_TABLE[] = {
	{ "px", VALUE_LENGTH, "Pixels." },
	{ "em", VALUE_LENGTH, "The element's font size." },
	{ "rem", VALUE_LENGTH, "The root element's font size." },
	{ "ex", VALUE_LENGTH, "The font's x-height." },
	{ "ch", VALUE_LENGTH, "The width of the digit 0 in the font." },
	{ "lh", VALUE_LENGTH, "The element's line height." },
	{ "rlh", VALUE_LENGTH, "The root element's line height." },
	{ "cap", VALUE_LENGTH, "The font's cap height." },
	{ "ic", VALUE_LENGTH, "The width of the CJK water ideograph." },
	{ "rcap", VALUE_LENGTH, "The root element's cap height." },
	{ "rex", VALUE_LENGTH, "The root element's x-height." },
	{ "rch", VALUE_LENGTH, "The root element's 0 width." },
	{ "ric", VALUE_LENGTH, "The root element's ideographic width." },
	{ "vw", VALUE_LENGTH, "1% of the viewport width." },
	{ "vh", VALUE_LENGTH, "1% of the viewport height." },
	{ "vmin", VALUE_LENGTH, "1% of the smaller viewport side." },
	{ "vmax", VALUE_LENGTH, "1% of the larger viewport side." },
	{ "vi", VALUE_LENGTH, "1% of the viewport's inline size." },
	{ "vb", VALUE_LENGTH, "1% of the viewport's block size." },
	{ "svw", VALUE_LENGTH, "1% of the small viewport width." },
	{ "svh", VALUE_LENGTH, "1% of the small viewport height." },
	{ "svi", VALUE_LENGTH, "1% of the small viewport's inline size." },
	{ "svb", VALUE_LENGTH, "1% of the small viewport's block size." },
	{ "svmin", VALUE_LENGTH, "1% of the smaller small viewport side." },
	{ "svmax", VALUE_LENGTH, "1% of the larger small viewport side." },
	{ "lvw", VALUE_LENGTH, "1% of the large viewport width." },
	{ "lvh", VALUE_LENGTH, "1% of the large viewport height." },
	{ "lvi", VALUE_LENGTH, "1% of the large viewport's inline size." },
	{ "lvb", VALUE_LENGTH, "1% of the large viewport's block size." },
	{ "lvmin", VALUE_LENGTH, "1% of the smaller large viewport side." },
	{ "lvmax", VALUE_LENGTH, "1% of the larger large viewport side." },
	{ "dvw", VALUE_LENGTH, "1% of the dynamic viewport width." },
	{ "dvh", VALUE_LENGTH, "1% of the dynamic viewport height." },
	{ "dvi", VALUE_LENGTH, "1% of the dynamic viewport's inline size." },
	{ "dvb", VALUE_LENGTH, "1% of the dynamic viewport's block size." },
	{ "dvmin", VALUE_LENGTH, "1% of the smaller dynamic viewport side." },
	{ "dvmax", VALUE_LENGTH, "1% of the larger dynamic viewport side." },
	{ "cqw", VALUE_LENGTH, "1% of the query container's width." },
	{ "cqh", VALUE_LENGTH, "1% of the query container's height." },
	{ "cqi", VALUE_LENGTH, "1% of the query container's inline size." },
	{ "cqb", VALUE_LENGTH, "1% of the query container's block size." },
	{ "cqmin", VALUE_LENGTH, "The smaller of cqi and cqb." },
	{ "cqmax", VALUE_LENGTH, "The larger of cqi and cqb." },
	{ "cm", VALUE_LENGTH, "Centimetres (96px per inch)." },
	{ "mm", VALUE_LENGTH, "Millimetres." },
	{ "Q", VALUE_LENGTH, "Quarter millimetres." },
	{ "in", VALUE_LENGTH, "Inches (96px)." },
	{ "pt", VALUE_LENGTH, "Points (1/72 inch)." },
	{ "pc", VALUE_LENGTH, "Picas (12 points)." },
	{ "%", VALUE_PERCENTAGE, "A percentage of a related size or value." },
	{ "deg", VALUE_ANGLE, "Degrees (360 in a turn)." },
	{ "grad", VALUE_ANGLE, "Gradians (400 in a turn)." },
	{ "rad", VALUE_ANGLE, "Radians (2π in a turn)." },
	{ "turn", VALUE_ANGLE, "Turns." },
	{ "s", VALUE_TIME, "Seconds." },
	{ "ms", VALUE_TIME, "Milliseconds." },
	{ "fr", VALUE_FLEX, "A fraction of the free space of a grid." },
	{ "dpi", VALUE_RESOLUTION, "Dots per inch." },
	{ "dpcm", VALUE_RESOLUTION, "Dots per centimetre." },
	{ "dppx", VALUE_RESOLUTION, "Dots per pixel." },
	{ "x", VALUE_RESOLUTION, "Dots per pixel (an alias of dppx)." },
};

// A function the probe tries, with the arguments it tries it with and how the arguments read.
struct FunctionProbe {
	const char *name;
	const char *args; // What goes between the parentheses of the probe.
	const char *signature;
};

const FunctionProbe FUNCTION_PROBES[] = {
	// Maths.
	{ "calc", "1px + 2px", "calc(<expression>)" },
	{ "min", "1px, 2px", "min(<value>, ...)" },
	{ "max", "1px, 2px", "max(<value>, ...)" },
	{ "clamp", "1px, 2px, 3px", "clamp(<min>, <preferred>, <max>)" },
	{ "round", "1px, 2px", "round(<value>, <interval>)" },
	{ "mod", "3px, 2px", "mod(<dividend>, <divisor>)" },
	{ "rem", "3px, 2px", "rem(<dividend>, <divisor>)" },
	{ "abs", "-1px", "abs(<value>)" },
	{ "sign", "-1px", "sign(<value>)" },
	{ "sin", "1deg", "sin(<angle>)" },
	{ "cos", "1deg", "cos(<angle>)" },
	{ "tan", "1deg", "tan(<angle>)" },
	{ "pow", "1, 2", "pow(<base>, <exponent>)" },
	{ "sqrt", "4", "sqrt(<value>)" },
	{ "hypot", "3px, 4px", "hypot(<value>, ...)" },
	{ "log", "2", "log(<value>)" },
	{ "exp", "1", "exp(<value>)" },
	// References.
	{ "var", "--x", "var(--<name>, <fallback>?)" },
	{ "env", "safe-area-inset-top", "env(<name>)" },
	{ "attr", "x", "attr(<name>)" },
	{ "calc-size", "auto, size", "calc-size(<basis>, <calc-sum>)" },
	{ "sibling-index", "", "sibling-index()" },
	{ "sibling-count", "", "sibling-count()" },
	{ "url", "a.png", "url(<path>)" },
	{ "counter", "x", "counter(<name>, <style>?)" },
	{ "counters", "x, '.'", "counters(<name>, <separator>)" },
	// Colours.
	{ "rgb", "0 0 0", "rgb(<r> <g> <b> / <alpha>?)" },
	{ "rgba", "0, 0, 0, 1", "rgba(<r>, <g>, <b>, <alpha>)" },
	{ "hsl", "0 0% 0%", "hsl(<hue> <saturation> <lightness> / <alpha>?)" },
	{ "hsla", "0, 0%, 0%, 1", "hsla(<hue>, <saturation>, <lightness>, <alpha>)" },
	{ "hwb", "0 0% 0%", "hwb(<hue> <whiteness> <blackness> / <alpha>?)" },
	{ "lab", "0% 0 0", "lab(<lightness> <a> <b> / <alpha>?)" },
	{ "lch", "0% 0 0", "lch(<lightness> <chroma> <hue> / <alpha>?)" },
	{ "oklab", "0% 0 0", "oklab(<lightness> <a> <b> / <alpha>?)" },
	{ "oklch", "0% 0 0", "oklch(<lightness> <chroma> <hue> / <alpha>?)" },
	{ "color", "srgb 0 0 0", "color(<space> <c1> <c2> <c3> / <alpha>?)" },
	{ "color-mix", "in srgb, red, blue", "color-mix(in <space>, <color> <percentage>?, <color> <percentage>?)" },
	{ "light-dark", "red, blue", "light-dark(<light colour>, <dark colour>)" },
	// Images.
	{ "linear-gradient", "red, blue", "linear-gradient(<angle>?, <colour stop>, ...)" },
	{ "radial-gradient", "red, blue", "radial-gradient(<shape> at <position>?, <colour stop>, ...)" },
	{ "conic-gradient", "red, blue", "conic-gradient(from <angle>? at <position>?, <colour stop>, ...)" },
	{ "repeating-linear-gradient", "red, blue 10px", "repeating-linear-gradient(<angle>?, <colour stop>, ...)" },
	{ "repeating-radial-gradient", "red, blue 10px", "repeating-radial-gradient(<shape> at <position>?, <colour stop>, ...)" },
	{ "repeating-conic-gradient", "red, blue 10deg", "repeating-conic-gradient(from <angle>? at <position>?, <colour stop>, ...)" },
	{ "image-set", "url(a.png) 1x", "image-set(<image> <resolution>, ...)" },
	{ "image", "url(a.png)", "image(<image>)" },
	{ "element", "#x", "element(#<id>)" },
	{ "cross-fade", "url(a.png), url(b.png)", "cross-fade(<image> <percentage>?, <image>)" },
	// Transforms.
	{ "translate", "1px, 2px", "translate(<x>, <y>?)" },
	{ "translateX", "1px", "translateX(<x>)" },
	{ "translateY", "1px", "translateY(<y>)" },
	{ "translateZ", "1px", "translateZ(<z>)" },
	{ "translate3d", "1px, 2px, 3px", "translate3d(<x>, <y>, <z>)" },
	{ "scale", "1, 2", "scale(<x>, <y>?)" },
	{ "scaleX", "1", "scaleX(<x>)" },
	{ "scaleY", "1", "scaleY(<y>)" },
	{ "scaleZ", "1", "scaleZ(<z>)" },
	{ "scale3d", "1, 2, 3", "scale3d(<x>, <y>, <z>)" },
	{ "rotate", "1deg", "rotate(<angle>)" },
	{ "rotateX", "1deg", "rotateX(<angle>)" },
	{ "rotateY", "1deg", "rotateY(<angle>)" },
	{ "rotateZ", "1deg", "rotateZ(<angle>)" },
	{ "rotate3d", "1, 1, 1, 1deg", "rotate3d(<x>, <y>, <z>, <angle>)" },
	{ "skew", "1deg, 2deg", "skew(<x angle>, <y angle>?)" },
	{ "skewX", "1deg", "skewX(<angle>)" },
	{ "skewY", "1deg", "skewY(<angle>)" },
	{ "matrix", "1, 0, 0, 1, 0, 0", "matrix(<a>, <b>, <c>, <d>, <tx>, <ty>)" },
	{ "matrix3d", "1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1", "matrix3d(<16 numbers>)" },
	{ "perspective", "1px", "perspective(<length>)" },
	// Filters.
	{ "blur", "1px", "blur(<radius>)" },
	{ "brightness", "1", "brightness(<amount>)" },
	{ "contrast", "1", "contrast(<amount>)" },
	{ "grayscale", "1", "grayscale(<amount>)" },
	{ "hue-rotate", "1deg", "hue-rotate(<angle>)" },
	{ "invert", "1", "invert(<amount>)" },
	{ "opacity", "1", "opacity(<amount>)" },
	{ "saturate", "1", "saturate(<amount>)" },
	{ "sepia", "1", "sepia(<amount>)" },
	{ "drop-shadow", "1px 1px 1px red", "drop-shadow(<x> <y> <blur>? <colour>?)" },
	// Shapes and paths.
	{ "circle", "1px", "circle(<radius> at <position>?)" },
	{ "ellipse", "1px 2px", "ellipse(<rx> <ry> at <position>?)" },
	{ "inset", "1px", "inset(<top> <right>? <bottom>? <left>?)" },
	{ "polygon", "0 0, 1px 1px, 2px 0", "polygon(<x> <y>, ...)" },
	{ "path", "'M0 0L1 1'", "path('<svg path>')" },
	{ "rect", "1px 2px 3px 4px", "rect(<top> <right> <bottom> <left>)" },
	{ "xywh", "1px 2px 3px 4px", "xywh(<x> <y> <width> <height>)" },
	{ "ray", "1deg", "ray(<angle> <size>?)" },
	// Grids, easing, fonts.
	{ "repeat", "2, 1fr", "repeat(<count>, <track list>)" },
	{ "minmax", "1px, 2px", "minmax(<min>, <max>)" },
	{ "fit-content", "1px", "fit-content(<length>)" },
	{ "cubic-bezier", "0, 0, 1, 1", "cubic-bezier(<x1>, <y1>, <x2>, <y2>)" },
	{ "steps", "2", "steps(<count>, <position>?)" },
	{ "linear", "0, 1", "linear(<stop>, ...)" },
	{ "format", "'woff2'", "format(<format>)" },
	{ "local", "x", "local(<font name>)" },
	{ "src", "'a.png'", "src(<path>)" },
	{ "anchor", "top", "anchor(<side>)" },
	{ "anchor-size", "width", "anchor-size(<size>)" },
	{ "target-text", "url(a)", "target-text(<url>)" },
	{ "view", "block", "view(<axis>)" },
	{ "scroll", "block", "scroll(<scroller> <axis>)" },
};

struct Cache {
	Mutex mutex;
	HashMap<String, LangPropertyValues> properties;
	Vector<String> candidates;
	bool candidates_ready = false;
	Vector<String> css_wide;
};

Cache &cache() {
	static Cache c;
	return c;
}

// The engine's verdict on `property: value`, from the same entry the cascade and css_lint use.
bool probe_valid(const String &p_property, const String &p_value) {
	Vector<CssDeclaration> declarations;
	css_parse_declaration_list(p_property + ": " + p_value, declarations);
	if (declarations.size() != 1) {
		return false;
	}
	return css_declaration_is_valid(declarations[0].name, declarations[0].value);
}

void ensure_candidates(Cache &p_cache) {
	if (p_cache.candidates_ready) {
		return;
	}
	HashSet<String> seen;
	for (const String &k : css_get_keyword_vocabulary()) {
		if (!seen.has(k)) {
			seen.insert(k);
			p_cache.candidates.push_back(k);
		}
	}
	for (const String &k : String(STANDARD_KEYWORDS).split(" ", false)) {
		if (!seen.has(k)) {
			seen.insert(k);
			p_cache.candidates.push_back(k);
		}
	}
	p_cache.css_wide = Vector<String>{ "inherit", "initial", "unset", "revert", "revert-layer" };
	p_cache.candidates_ready = true;
}

} // namespace

static const LangPropertyValues &get_property_locked(Cache &c, const String &p_property);

const Vector<String> &LangValues::get_css_wide_keywords() {
	Cache &c = cache();
	MutexLock lock(c.mutex);
	ensure_candidates(c);
	return c.css_wide;
}

const Vector<String> &LangValues::get_keyword_candidates() {
	Cache &c = cache();
	MutexLock lock(c.mutex);
	ensure_candidates(c);
	return c.candidates;
}

bool LangValues::is_color_keyword(const String &p_keyword, Color *r_color) {
	Color color;
	const String lower = p_keyword.to_lower();
	if (lower == "transparent") {
		if (r_color) {
			*r_color = Color(0, 0, 0, 0);
		}
		return true;
	}
	if (css_named_color(lower, color)) {
		if (r_color) {
			*r_color = color;
		}
		return true;
	}
	return lower == "currentcolor";
}

uint32_t LangValues::get_unit_kind(const String &p_unit) {
	for (const UnitInfo &u : UNIT_TABLE) {
		if (p_unit == u.name) {
			return u.kind;
		}
	}
	return 0;
}

String LangValues::get_unit_description(const String &p_unit) {
	for (const UnitInfo &u : UNIT_TABLE) {
		if (p_unit == u.name) {
			return u.description;
		}
	}
	return String();
}

Vector<String> LangValues::get_function_units(const String &p_property, const String &p_function) {
	static HashMap<String, Vector<String>> memo;
	static Mutex memo_mutex;
	const String key = p_property + "/" + p_function;
	{
		MutexLock lock(memo_mutex);
		HashMap<String, Vector<String>>::Iterator it = memo.find(key);
		if (it) {
			return it->value;
		}
	}
	Vector<String> units;
	for (const String &u : String(STANDARD_UNITS).split(" ", false)) {
		if (probe_valid(p_property, p_function + "(1" + u + ")")) {
			units.push_back(u);
		}
	}
	MutexLock lock(memo_mutex);
	memo[key] = units;
	return units;
}

bool LangValues::is_valid_value(const String &p_property, const String &p_value) {
	return probe_valid(p_property, p_value);
}

const LangPropertyValues &LangValues::get_property(const String &p_property) {
	Cache &c = cache();
	MutexLock lock(c.mutex);
	return get_property_locked(c, p_property);
}

static const LangPropertyValues &get_property_locked(Cache &c, const String &p_property) {
	HashMap<String, LangPropertyValues>::Iterator it = c.properties.find(p_property);
	if (it) {
		return it->value;
	}
	ensure_candidates(c);

	LangPropertyValues out;
	const CssProp prop = css_property_from_name(StringName(p_property));
	if (prop == CSS_PROP_INVALID) {
		// A custom property or something the engine does not have: nothing is known.
		return c.properties.insert(p_property, out)->value;
	}
	out.known = true;
	out.shorthand = css_is_shorthand(prop);

	// An identifier nobody knows: a property that takes it (font-family, animation-name) has no keyword list.
	if (probe_valid(p_property, "zzqxkv")) {
		out.flags |= VALUE_ANY_IDENT;
	}
	if (probe_valid(p_property, "1")) {
		out.flags |= VALUE_NUMBER;
		if (!probe_valid(p_property, "1.5")) {
			out.flags |= VALUE_INTEGER;
		}
	}
	for (const char *unit : { "px", "%", "deg", "s", "fr", "dppx" }) {
		const uint32_t kind = LangValues::get_unit_kind(unit);
		if (!probe_valid(p_property, "1" + String(unit))) {
			continue;
		}
		out.flags |= kind;
		// A property that takes one unit of a kind takes (nearly) all of them: try each, keep the ones the engine takes.
		for (const String &u : String(STANDARD_UNITS).split(" ", false)) {
			if (LangValues::get_unit_kind(u) == kind && probe_valid(p_property, "1" + u)) {
				out.units.push_back(u);
			}
		}
	}
	// A hash colour cannot be an identifier; a name can (font-family: red), so it tells nothing for a property that takes any.
	if (probe_valid(p_property, "#fff") || (!out.has(VALUE_ANY_IDENT) && probe_valid(p_property, "red"))) {
		out.flags |= VALUE_COLOR;
	}
	if (probe_valid(p_property, "url(a.png)")) {
		out.flags |= VALUE_URL;
	}
	if (probe_valid(p_property, "\"a\"")) {
		out.flags |= VALUE_STRING;
	}
	if (probe_valid(p_property, "linear-gradient(red, blue)")) {
		out.flags |= VALUE_IMAGE;
	}

	// The keywords. A property that takes any identifier cannot be probed with words, so a shorthand of that kind (animation,
	// transition) is read through its longhands instead: animation-timing-function says what `ease` is.
	Vector<String> probed;
	if (out.has(VALUE_ANY_IDENT)) {
		if (out.shorthand) {
			const CssPropertyInfo &info = css_property_info(prop);
			for (int i = 0; i < info.longhand_count; i++) {
				const String longhand = css_property_info((CssProp)css_shorthand_longhands[info.longhand_start + i]).name;
				const LangPropertyValues &part = get_property_locked(c, longhand);
				if (part.has(VALUE_ANY_IDENT)) {
					continue;
				}
				for (const String &k : part.keywords) {
					if (!probed.has(k)) {
						probed.push_back(k);
					}
				}
				for (const String &u : part.units) {
					if (!out.units.has(u)) {
						out.units.push_back(u);
					}
				}
				out.flags |= part.flags & (VALUE_NUMBER | VALUE_INTEGER | VALUE_LENGTH | VALUE_PERCENTAGE | VALUE_ANGLE | VALUE_TIME | VALUE_FLEX | VALUE_COLOR);
			}
		}
	} else {
		const bool colour = out.has(VALUE_COLOR);
		for (const String &k : c.candidates) {
			if (c.css_wide.has(k) || (colour && LangValues::is_color_keyword(k))) {
				continue;
			}
			if (probe_valid(p_property, k)) {
				probed.push_back(k);
			}
		}
	}
	out.keywords = probed;
	for (const FunctionProbe &f : FUNCTION_PROBES) {
		if (probe_valid(p_property, String(f.name) + "(" + f.args + ")")) {
			LangValueFunction fn;
			fn.name = f.name;
			fn.signature = f.signature;
			out.functions.push_back(fn);
		}
	}

	// The grammar, as far as it was learnt: the types first, then the keywords that are not colours.
	Vector<String> parts;
	const auto add_type = [&](uint32_t p_flag, const char *p_text) {
		if (out.has(p_flag)) {
			parts.push_back(p_text);
		}
	};
	add_type(VALUE_INTEGER, "<integer>");
	if (out.has(VALUE_NUMBER) && !out.has(VALUE_INTEGER)) {
		parts.push_back("<number>");
	}
	add_type(VALUE_LENGTH, "<length>");
	add_type(VALUE_PERCENTAGE, "<percentage>");
	add_type(VALUE_ANGLE, "<angle>");
	add_type(VALUE_TIME, "<time>");
	add_type(VALUE_FLEX, "<flex>");
	add_type(VALUE_RESOLUTION, "<resolution>");
	add_type(VALUE_COLOR, "<color>");
	add_type(VALUE_URL, "<url>");
	add_type(VALUE_IMAGE, "<image>");
	add_type(VALUE_STRING, "<string>");
	add_type(VALUE_ANY_IDENT, "<custom-ident>");
	int shown = 0;
	for (const String &k : out.keywords) {
		if (out.has(VALUE_COLOR) && LangValues::is_color_keyword(k)) {
			continue;
		}
		if (k.begins_with("-webkit-") || k.begins_with("-moz-")) {
			continue;
		}
		if (shown++ < 12) {
			parts.push_back(k);
		}
	}
	if (shown > 12) {
		parts.push_back("...");
	}
	String syntax;
	for (int i = 0; i < parts.size(); i++) {
		syntax += (i ? " | " : "") + parts[i];
	}
	out.syntax = syntax;
	return c.properties.insert(p_property, out)->value;
}

} // namespace HtmlUI
