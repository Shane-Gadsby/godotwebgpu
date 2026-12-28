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
class DirectionalLight3D;
class Node;
class Viewport;

// The "cinematic" starting point: the post processing, lens, anti-aliasing and lighting that a new project in a
// film-minded engine has switched on, made of settings the engine already has. Nothing is applied unless asked for.
class CinematicPreset : public Object {
	GDCLASS(CinematicPreset, Object);

	// Hooks: the tone curve's working space (ACEScg) and the exposure metering rule have their own settings coming
	// (board tasks 1097 and 1100). They are set here, and nowhere else.
	static void _apply_tone_curve(const Ref<Environment> &p_environment);
	static void _apply_metering(const Ref<CameraAttributes> &p_attributes);

protected:
	static void _bind_methods();

public:
	// The lighting half's tiers, picked from the device (get_lighting_tier()), not from apply()'s top_tier. The lighter
	// one is never picked: the game asks for it.
	enum LightingTier {
		LIGHTING_TIER_AUTO,
		LIGHTING_TIER_NONE, // Mobile and Compatibility renderers: the lighting half changes nothing.
		LIGHTING_TIER_RASTER, // The web, and desktop GPUs without ray queries.
		LIGHTING_TIER_RAY_TRACING,
		LIGHTING_TIER_LIGHTER, // Slower GPUs: bounce light in a cheaper form, no screen-space reflections or contact shadows.
	};

	static void apply(Viewport *p_viewport, const Ref<Environment> &p_environment, Camera3D *p_camera, bool p_top_tier = false, LightingTier p_lighting_tier = LIGHTING_TIER_AUTO);
	static void apply_viewport(Viewport *p_viewport, bool p_top_tier = false);
	static void apply_environment(const Ref<Environment> &p_environment);
	static void apply_camera_attributes(const Ref<CameraAttributes> &p_attributes, bool p_auto_exposure = true, bool p_motion_blur = true);

	static LightingTier get_lighting_tier();
	static void apply_lighting(Viewport *p_viewport, const Ref<Environment> &p_environment, DirectionalLight3D *p_sun, LightingTier p_tier = LIGHTING_TIER_AUTO);
	// The lighting half's lists, by property or setting name, for apply_lighting() and the editor dialog.
	static Dictionary get_lighting_project_settings(LightingTier p_tier);
	// What depends on the environment (the SDFGI cascade count, to keep its reach) is worked out from p_environment.
	static Dictionary get_lighting_environment_properties(LightingTier p_tier, const Ref<Environment> &p_environment);
	static Dictionary get_lighting_sun_properties(LightingTier p_tier);
	// The physical atmosphere as the sky, for a scene with a sun and no sky of its own.
	static void apply_sky(const Ref<Environment> &p_environment, const DirectionalLight3D *p_sun, bool p_atmosphere_supported);
	// The brightest visible DirectionalLight3D under p_root, without entering other viewports.
	static DirectionalLight3D *find_sun(Node *p_root);

	static Dictionary get_project_settings(LightingTier p_lighting_tier = LIGHTING_TIER_AUTO);
	static Error write_project_settings(LightingTier p_lighting_tier = LIGHTING_TIER_AUTO);
	// Writes default_environment.tres and default_camera_attributes.tres into a project folder.
	static Error save_default_resources(const String &p_dir);
};

VARIANT_ENUM_CAST(CinematicPreset::LightingTier);

#endif // _3D_DISABLED
