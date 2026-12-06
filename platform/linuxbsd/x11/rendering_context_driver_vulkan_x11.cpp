/**************************************************************************/
/*  rendering_context_driver_vulkan_x11.cpp                               */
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

#ifdef VULKAN_ENABLED

#include "rendering_context_driver_vulkan_x11.h"

#include "core/os/os.h"

#include <drivers/vulkan/godot_vulkan.h>

// GODOT_VULKAN_HEADLESS_SURFACE=1 presents to VK_EXT_headless_surface instead of the window: for testing swap chain work
// (frame generation, pacing) on a display that cannot present, such as Xvfb (no DRI3). Nothing is shown anywhere.
static bool use_headless_surface() {
	static const bool headless = OS::get_singleton()->get_environment("GODOT_VULKAN_HEADLESS_SURFACE") == "1";
	return headless;
}

const char *RenderingContextDriverVulkanX11::_get_platform_surface_extension() const {
	return use_headless_surface() ? VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME : VK_KHR_XLIB_SURFACE_EXTENSION_NAME;
}

RenderingContextDriver::SurfaceID RenderingContextDriverVulkanX11::surface_create(const void *p_platform_data) {
	const WindowPlatformData *wpd = (const WindowPlatformData *)(p_platform_data);

	if (use_headless_surface()) {
		VkHeadlessSurfaceCreateInfoEXT headless_info = {};
		headless_info.sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT;
		VkSurfaceKHR headless_surface = VK_NULL_HANDLE;
		PFN_vkCreateHeadlessSurfaceEXT create_headless = (PFN_vkCreateHeadlessSurfaceEXT)vkGetInstanceProcAddr(instance_get(), "vkCreateHeadlessSurfaceEXT");
		ERR_FAIL_NULL_V(create_headless, SurfaceID());
		VkResult headless_err = create_headless(instance_get(), &headless_info, get_allocation_callbacks(VK_OBJECT_TYPE_SURFACE_KHR), &headless_surface);
		ERR_FAIL_COND_V(headless_err != VK_SUCCESS, SurfaceID());
		Surface *headless = memnew(Surface);
		headless->vk_surface = headless_surface;
		return SurfaceID(headless);
	}

	VkXlibSurfaceCreateInfoKHR create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR;
	create_info.dpy = wpd->display;
	create_info.window = wpd->window;

	VkSurfaceKHR vk_surface = VK_NULL_HANDLE;
	VkResult err = vkCreateXlibSurfaceKHR(instance_get(), &create_info, get_allocation_callbacks(VK_OBJECT_TYPE_SURFACE_KHR), &vk_surface);
	ERR_FAIL_COND_V(err != VK_SUCCESS, SurfaceID());

	Surface *surface = memnew(Surface);
	surface->vk_surface = vk_surface;
	return SurfaceID(surface);
}

RenderingContextDriverVulkanX11::RenderingContextDriverVulkanX11() {
	// Does nothing.
}

RenderingContextDriverVulkanX11::~RenderingContextDriverVulkanX11() {
	// Does nothing.
}

#endif // VULKAN_ENABLED
