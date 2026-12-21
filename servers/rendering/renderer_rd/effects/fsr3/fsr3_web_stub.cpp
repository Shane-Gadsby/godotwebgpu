/**************************************************************************/
/*  fsr3_web_stub.cpp                                                     */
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

#include "servers/rendering/renderer_rd/effects/fsr3/fsr3.h"

// The web build of fsr3.cpp: the same interface, no SDK. FSR 3 needs 32 bit image atomics and formatless storage image
// reads, which WebGPU lacks (`RendererRD::Utilities::has_os_feature("fsr3")` is false on the web), so a viewport asking for
// it renders with FSR 2 and nothing here could ever run. Leaving the SDK (thirdparty/amd-fsr3), its 19 passes' GLSL and the
// backend out of the template saves about 0.7 MB of the wasm (board task 510). Every create_context() reports "could not be
// set up", which is what RenderForwardClustered already handles by falling back to FSR 2 from the next frame.

namespace RendererRD {

class FSR3Context {};
class FSR3FrameInterpolationContext {};

FSR3Effect::FSR3Effect() {}

FSR3Effect::~FSR3Effect() {}

FSR3Context *FSR3Effect::create_context(Size2i p_max_render_size, Size2i p_display_size) {
	return nullptr;
}

void FSR3Effect::destroy_context(FSR3Context *p_context) {
	DEV_ASSERT(p_context == nullptr);
}

Size2i FSR3Effect::get_max_render_size(const FSR3Context *p_context) {
	return Size2i();
}

Size2i FSR3Effect::get_display_size(const FSR3Context *p_context) {
	return Size2i();
}

bool FSR3Effect::upscale(const Parameters &p_params) {
	return false;
}

FSR3FrameInterpolationEffect::FSR3FrameInterpolationEffect() {}

FSR3FrameInterpolationEffect::~FSR3FrameInterpolationEffect() {}

FSR3FrameInterpolationContext *FSR3FrameInterpolationEffect::create_context(Size2i p_max_render_size, Size2i p_display_size, int p_hudless_format) {
	return nullptr;
}

void FSR3FrameInterpolationEffect::destroy_context(FSR3FrameInterpolationContext *p_context) {
	DEV_ASSERT(p_context == nullptr);
}

Size2i FSR3FrameInterpolationEffect::get_max_render_size(const FSR3FrameInterpolationContext *p_context) {
	return Size2i();
}

Size2i FSR3FrameInterpolationEffect::get_display_size(const FSR3FrameInterpolationContext *p_context) {
	return Size2i();
}

bool FSR3FrameInterpolationEffect::interpolate(const Parameters &p_params) {
	return false;
}

} // namespace RendererRD
