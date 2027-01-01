/**************************************************************************/
/*  canvas_gi_2d_capture.h                                                */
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

#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_canvas_render.h"

// What goes into the capture of the 2D global illumination (board tasks 545, 592 and 919), shared by the canvas renderers so
// that they capture the same scene: which items and lights take part, the item that stands for a light, and the geometry of
// the LightOccluder2Ds.
namespace CanvasGI2D {

// A canvas item drawn into the capture: one with a GI mode. Items that need more than a plain draw into the target (a clip
// rectangle in viewport pixels, a canvas group's back buffer, a screen texture, a viewport) are left out.
bool is_capture_item(const RendererCanvasRender::Item *p_item);
// A light that bounces without an item under it (Light2D.gi_contribute). A subtracting light has nothing to send.
bool is_capture_light(const RendererCanvasRender::Light *p_light);
// Makes p_item the item of a light in the capture: a rectangle over the light's texture, shrunk to a compact source about its
// middle, lit by that light alone. It also shrinks the light's own light_shader_xform: the caller restores it after the draw.
void setup_light_item(RendererCanvasRender::Light *p_light, RendererCanvasRender::Item *p_item);

// A LightOccluder2D to draw into the capture: a closed polygon's triangles, or an open one's lines.
struct Occluder {
	uint64_t shape_version = 0; // changes whenever the polygon's points do.
	Transform2D transform; // occluder to canvas
	Color gi_color; // LightOccluder2D.gi_color
	const Vector<Vector2> *points = nullptr; // the triangles' points
	const Vector<int> *triangles = nullptr;
	const Vector<Vector2> *segments = nullptr; // both ends of each line
};

// Fills all but the shape of r_occluder. False for an occluder that takes no part: disabled, without a mask bit or without
// opacity.
bool occluder_from_instance(const RendererCanvasRender::LightOccluderInstance *p_instance, Occluder &r_occluder);

struct OccluderVertex {
	float position[2]; // canvas space; a line's first end
	float other[2]; // a line's second end
	float color[4]; // premultiplied radiance it sends back and its opacity, in linear light
	float corner; // a line quad's corner, 0 to 3; -1 for a triangle's vertex
};

// All the occluders in one vertex and index list, in canvas space, in their order (where two overlap the later one covers).
void build_occluder_geometry(const LocalVector<Occluder> &p_occluders, float p_bounce, LocalVector<OccluderVertex> &r_vertices, LocalVector<uint32_t> &r_indices);

// What an occluder's vertices are made from, to see whether the buffers still hold them.
struct OccluderState {
	uint64_t shape_version = 0;
	Transform2D transform;
	Color gi_color;
};

// True when r_state no longer describes p_occluders (or the bounce changed); r_state is then brought up to date.
bool update_occluder_state(const LocalVector<Occluder> &p_occluders, float p_bounce, LocalVector<OccluderState> &r_state, float &r_bounce);

} // namespace CanvasGI2D
