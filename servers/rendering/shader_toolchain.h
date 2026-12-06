/**************************************************************************/
/*  shader_toolchain.h                                                    */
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

// What a baked shader depends on besides its own source text, hashed at build time from the files listed in
// servers/rendering/shader_toolchain.py (the GLSL compiler, the shader containers, the WGSL converter, ShaderRD and
// the baker). It stands in the shader cache keys where the commit hash used to, so an export template built from
// another commit still loads the editor's baked shaders as long as none of those files changed.
//
// The value is GODOT_SHADER_TOOLCHAIN_PREFIX followed by 64 hexadecimal digits, kept as one string so that the
// export dialog can find it in a template binary (EditorExportPlatform::get_template_bake_match()).
#define GODOT_SHADER_TOOLCHAIN_PREFIX "GodotShaderToolchain:"
#define GODOT_SHADER_TOOLCHAIN_HASH_LENGTH 64

extern const char *const GODOT_SHADER_TOOLCHAIN_ID;
