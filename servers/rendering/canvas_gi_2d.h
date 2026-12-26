/**************************************************************************/
/*  canvas_gi_2d.h                                                        */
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

#include "core/math/vector2i.h"
#include "core/templates/vector.h"

// Settings and layout math of the fork's 2D global illumination (webgpu_site/LIGHTING_2D_DESIGN.md section 6.5, board task 545),
// shared by the canvas renderers: the RD renderer runs the passes as compute (RendererRD::CanvasGI), the GLES3 one as fragment passes (GLES3::CanvasGI).
namespace CanvasGI2D {

enum Resolution {
	RESOLUTION_FULL,
	RESOLUTION_HALF,
	RESOLUTION_QUARTER,
	RESOLUTION_EIGHTH,
};

enum Quality {
	QUALITY_LOW, // 12 trace iterations per interval.
	QUALITY_MEDIUM, // 24 trace iterations per interval.
	QUALITY_HIGH, // 24, and the bilinear fix: each merge traces one ray per neighbouring upper probe.
};

enum {
	MIN_CASCADES = 2,
	MAX_CASCADES = 6,
	// Length of cascade 0's ray interval, in GI pixels (the probe, webgpu_tests/lighting_2d_gi_probe, measured it).
	INTERVAL_LENGTH_0 = 2,
};

struct Settings {
	bool enabled = false; // rendering/2d/gi/enabled: GI for every viewport (a LightingEnvironment2D turns it on for one).
	Resolution resolution = RESOLUTION_HALF;
	int cascades = 5;
	Quality quality = QUALITY_MEDIUM;
	// How much of an occluder's own color it sends back as light (the capture's rgb for an occluder is color * alpha * this).
	float occluder_bounce = 0.1f;

	int divisor() const { return 1 << int(resolution); }
	int trace_iterations() const { return quality == QUALITY_LOW ? 12 : 24; }
	bool bilinear_fix() const { return quality == QUALITY_HIGH; }
};

// Registers rendering/2d/gi/* (called where the other rendering/2d settings are). Everything is off or at its default.
void register_project_settings();
Settings read_settings();
// False on a phone (the mobile feature, or a web export in a mobile browser) unless rendering/2d/gi/allow_on_mobile is on: the probe
// (task 544) measured the passes at several times the budget there, so GI stays off by default on mobile adapters.
bool is_allowed_on_this_device();

// The sizes of the GI textures of a viewport: the content (the viewport divided by the resolution, rounded up) and the texture
// size (the content rounded up to a multiple of 2^cascades, so every cascade tiles it exactly).
struct Layout {
	Size2i content;
	Size2i size;
	int cascades = 0;
	// Jump flood: the jumps in the order they run (half the larger side, rounded down to a power of two, down to 1).
	Vector<int> jumps;
};
Layout compute_layout(const Size2i &p_viewport_size, const Settings &p_settings);

} // namespace CanvasGI2D
