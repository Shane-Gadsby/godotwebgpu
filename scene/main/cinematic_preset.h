/**************************************************************************/
/*  cinematic_preset.h                                                    */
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

#ifndef _3D_DISABLED

#include "core/object/class_db.h"
#include "core/object/object.h"
#include "scene/resources/camera_attributes.h"
#include "scene/resources/environment.h"

class Camera3D;
class Viewport;

// The "cinematic" starting point: the post processing, lens and anti-aliasing that a new project in a film-minded
// engine has switched on, made of settings the engine already has. Nothing is applied unless asked for.
class CinematicPreset : public Object {
	GDCLASS(CinematicPreset, Object);

	// Hooks: the tone curve's working space (ACEScg) and the exposure metering rule have their own settings coming
	// (board tasks 1097 and 1100). They are set here, and nowhere else.
	static void _apply_tone_curve(const Ref<Environment> &p_environment);
	static void _apply_metering(const Ref<CameraAttributes> &p_attributes);
	static void _apply_lighting(Viewport *p_viewport, const Ref<Environment> &p_environment, Camera3D *p_camera, bool p_top_tier);

protected:
	static void _bind_methods();

public:
	static void apply(Viewport *p_viewport, const Ref<Environment> &p_environment, Camera3D *p_camera, bool p_top_tier = false);
	static void apply_viewport(Viewport *p_viewport, bool p_top_tier = false);
	static void apply_environment(const Ref<Environment> &p_environment);
	static void apply_camera_attributes(const Ref<CameraAttributes> &p_attributes, bool p_auto_exposure = true, bool p_motion_blur = true);

	static Dictionary get_project_settings();
	static Error write_project_settings();
	// Writes default_environment.tres and default_camera_attributes.tres into a project folder.
	static Error save_default_resources(const String &p_dir);
};

#endif // _3D_DISABLED
