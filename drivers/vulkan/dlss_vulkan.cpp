/**************************************************************************/
/*  dlss_vulkan.cpp                                                       */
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

#ifdef DLSS_ENABLED

#include "dlss_vulkan.h"

#include "nvsdk_ngx_helpers_vk.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/condition_variable.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/string/print_string.h"
#include "core/templates/local_vector.h"
#include "core/version.h"
#include "drivers/vulkan/rendering_device_driver_vulkan.h"
#include "servers/rendering/pipeline_compile_log.h"
#include "servers/rendering/rendering_device.h"

#include <atomic>
// After the Super Resolution helpers: its header uses their GBuffer type and image view check.
#include "nvsdk_ngx_helpers_dlssd_vk.h"
#include "nvsdk_ngx_helpers_dlssg_vk.h"
#include "nvsdk_ngx_vk.h"

#ifdef WINDOWS_ENABLED
#define DLSS_LIBRARY_NAME(m_model) "nvngx_" m_model ".dll"
#else
#define DLSS_LIBRARY_NAME(m_model) "libnvidia-ngx-" m_model ".so"
#endif

namespace DLSSVulkan {

// What NGX does with a DLSS feature, kept for as long as a viewport uses DLSS.
struct Context {
	CreateParams params;
	NVSDK_NGX_Handle *handle = nullptr;
	NVSDK_NGX_Parameter *ngx_params = nullptr;
	VkDevice device = VK_NULL_HANDLE;
	bool failed = false;
	// Evaluate callbacks recorded and not yet run. context_free() leaves the deleting to the last of them.
	uint32_t pending_callbacks = 0;
	bool free_requested = false;
	// Without auto exposure: the 1x1 texture the exposure goes to NGX in.
	RID exposure_texture;
};

namespace {

bool ngx_ready = false;
bool dlss_available = false;
bool fg_available = false;
bool rr_available = false;
VkInstance ngx_instance = VK_NULL_HANDLE;
VkDevice ngx_device = VK_NULL_HANDLE;
bool ngx_initialized = false;

// The path of the library NGX loads the DLSS model from is searched for in these folders, in order.
Vector<String> library_search_paths() {
	Vector<String> paths;
	const String env_path = OS::get_singleton()->get_environment("GODOT_DLSS_PATH");
	if (!env_path.is_empty()) {
		paths.push_back(env_path);
	}
	const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	paths.push_back(exe_dir);
	paths.push_back(exe_dir.path_join("dlss"));
	return paths;
}

// NGX wants a stable GUID-shaped project identifier; the project's name hashed into one keeps each game's own.
String project_id() {
	String name = GLOBAL_GET("application/config/name");
	if (name.is_empty()) {
		name = "godot";
	}
	const String hash = (String("godot-dlss:") + name).md5_text();
	return hash.substr(0, 8) + "-" + hash.substr(8, 4) + "-" + hash.substr(12, 4) + "-" + hash.substr(16, 4) + "-" + hash.substr(20, 12);
}

void ngx_log_callback(const char *p_message, NVSDK_NGX_Logging_Level p_level, NVSDK_NGX_Feature) {
	// Only ON-level lines are shown, and only in verbose mode, so most messages are never built. NGX's messages are not
	// always valid UTF-8 (String::utf8() printed over a hundred parse errors a start), so they are read as Latin-1.
	if (p_level != NVSDK_NGX_LOGGING_LEVEL_ON || !OS::get_singleton() || !OS::get_singleton()->is_stdout_verbose()) {
		return;
	}
	print_verbose("NGX: " + String::latin1(Span(p_message, strlen(p_message))).strip_edges());
}

NVSDK_NGX_PerfQuality_Value ngx_quality(RSE::ViewportDLSSQuality p_quality) {
	switch (p_quality) {
		case RSE::VIEWPORT_DLSS_QUALITY_DLAA:
			return NVSDK_NGX_PerfQuality_Value_DLAA;
		case RSE::VIEWPORT_DLSS_QUALITY_QUALITY:
			return NVSDK_NGX_PerfQuality_Value_MaxQuality;
		case RSE::VIEWPORT_DLSS_QUALITY_BALANCED:
			return NVSDK_NGX_PerfQuality_Value_Balanced;
		case RSE::VIEWPORT_DLSS_QUALITY_PERFORMANCE:
			return NVSDK_NGX_PerfQuality_Value_MaxPerf;
		case RSE::VIEWPORT_DLSS_QUALITY_ULTRA_PERFORMANCE:
			return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
		default:
			return NVSDK_NGX_PerfQuality_Value_MaxQuality;
	}
}

// The discovery info NGX's requirement queries take; the common info (library search path, log callback) lives as long as NGX.
struct CommonInfo {
	Vector<String> paths;
	Vector<Vector<wchar_t>> wide_paths;
	LocalVector<const wchar_t *> pointers;
	NVSDK_NGX_FeatureCommonInfo info = {};
	Vector<wchar_t> data_path;
	CharString project;
};
CommonInfo *common = nullptr;

// NGX's paths are wchar_t: UTF-16 on Windows, UTF-32 (the String's own characters) elsewhere.
Vector<wchar_t> wide_string(const String &p_string) {
#ifdef WINDOWS_ENABLED
	const Char16String units = p_string.utf16();
	const int length = units.length();
	const char16_t *source = units.get_data();
#else
	const int length = p_string.length();
	const char32_t *source = p_string.get_data();
#endif
	Vector<wchar_t> wide;
	wide.resize(length + 1);
	for (int i = 0; i < length; i++) {
		wide.write[i] = source[i];
	}
	wide.write[length] = 0;
	return wide;
}

void fill_common_info() {
	if (common) {
		return;
	}
	common = memnew(CommonInfo);
	common->paths = library_search_paths();
	common->wide_paths.resize(common->paths.size());
	for (int i = 0; i < common->paths.size(); i++) {
		common->wide_paths.write[i] = wide_string(common->paths[i]);
	}
	for (int i = 0; i < common->wide_paths.size(); i++) {
		common->pointers.push_back(common->wide_paths[i].ptr());
	}
	common->info.PathListInfo.Path = common->pointers.ptr();
	common->info.PathListInfo.Length = common->pointers.size();
	common->info.LoggingInfo.LoggingCallback = ngx_log_callback;
	common->info.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_ON;
	common->info.LoggingInfo.DisableOtherLoggingSinks = true;

	const String cache_dir = OS::get_singleton()->get_cache_path().path_join("godot").path_join("dlss");
	DirAccess::make_dir_recursive_absolute(cache_dir);
	common->data_path = wide_string(cache_dir);
	common->project = project_id().utf8();
}

NVSDK_NGX_FeatureDiscoveryInfo discovery_info(NVSDK_NGX_Feature p_feature) {
	fill_common_info();
	NVSDK_NGX_FeatureDiscoveryInfo info = {};
	info.SDKVersion = NVSDK_NGX_Version_API;
	info.FeatureID = p_feature;
	info.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
	info.Identifier.v.ProjectDesc.ProjectId = common->project.get_data();
	info.Identifier.v.ProjectDesc.EngineType = NVSDK_NGX_ENGINE_TYPE_CUSTOM;
	info.Identifier.v.ProjectDesc.EngineVersion = GODOT_VERSION_FULL_BUILD;
	info.ApplicationDataPath = common->data_path.ptr();
	info.FeatureInfo = &common->info;
	return info;
}

// What a frame's driver callback needs about one texture, read through the RenderingDevice while recording.
struct NativeImage {
	VkImage image = VK_NULL_HANDLE;
	VkImageView view = VK_NULL_HANDLE;
	VkFormat format = VK_FORMAT_UNDEFINED;
	uint32_t width = 0;
	uint32_t height = 0;
	VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
};

NativeImage native_image(RID p_texture, bool p_depth) {
	RD *rd = RD::get_singleton();
	NativeImage n;
	n.image = (VkImage)rd->get_driver_resource(RD::DRIVER_RESOURCE_TEXTURE, p_texture);
	n.view = (VkImageView)rd->get_driver_resource(RD::DRIVER_RESOURCE_TEXTURE_VIEW, p_texture);
	n.format = (VkFormat)rd->get_driver_resource(RD::DRIVER_RESOURCE_TEXTURE_DATA_FORMAT, p_texture);
	const RD::TextureFormat tf = rd->texture_get_format(p_texture);
	n.width = tf.width;
	n.height = tf.height;
	n.aspect = p_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
	return n;
}

struct EvalArgs {
	Context *context = nullptr;
	NativeImage color, depth, motion, output, exposure;
	bool has_exposure = false;
	// Ray Reconstruction's guide buffers.
	NativeImage diffuse_albedo, specular_albedo, normals_roughness, specular_hit_distance;
	bool has_hit_distance = false;
	float world_to_view[16] = {};
	float view_to_clip[16] = {};
	Size2i render_size;
	Vector2 jitter;
	Vector2 mv_scale;
	bool reset = false;
	float delta_time = 0.0f;
};

void release_feature(Context *p_context) {
	if (p_context->handle || p_context->ngx_params) {
		// The feature may still be named by frames in flight.
		vkDeviceWaitIdle(p_context->device);
		if (p_context->handle) {
			NVSDK_NGX_VULKAN_ReleaseFeature(p_context->handle);
			p_context->handle = nullptr;
		}
		if (p_context->ngx_params) {
			NVSDK_NGX_VULKAN_DestroyParameters(p_context->ngx_params);
			p_context->ngx_params = nullptr;
		}
	}
}

void delete_context(Context *p_context) {
	release_feature(p_context);
	if (p_context->exposure_texture.is_valid() && RD::get_singleton()) {
		RD::get_singleton()->free_rid(p_context->exposure_texture);
	}
	memdelete(p_context);
}

bool ensure_feature(Context *p_context, VkCommandBuffer p_cmd) {
	if (p_context->handle) {
		return true;
	}
	if (p_context->failed) {
		return false;
	}
	PipelineCompileLog::Scope log_scope(p_context->params.ray_reconstruction ? "ngx_create_dlss_rr" : "ngx_create_dlss_sr");
	if (!p_context->ngx_params) {
		NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_AllocateParameters(&p_context->ngx_params);
		if (NVSDK_NGX_FAILED(r)) {
			ERR_PRINT_ONCE(vformat("DLSS: NVSDK_NGX_VULKAN_AllocateParameters failed (0x%x).", (uint32_t)r));
			p_context->failed = true;
			return false;
		}
	}

	if (p_context->params.ray_reconstruction) {
		NVSDK_NGX_DLSSD_Create_Params create = {};
		create.InDenoiseMode = NVSDK_NGX_DLSS_Denoise_Mode_DLUnified;
		// Roughness rides in the normals' alpha, and the depth is the hardware (reversed Z) one.
		create.InRoughnessMode = NVSDK_NGX_DLSS_Roughness_Mode_Packed;
		create.InUseHWDepth = NVSDK_NGX_DLSS_Depth_Type_HW;
		create.InWidth = p_context->params.render_size.x;
		create.InHeight = p_context->params.render_size.y;
		create.InTargetWidth = p_context->params.display_size.x;
		create.InTargetHeight = p_context->params.display_size.y;
		create.InPerfQualityValue = ngx_quality(p_context->params.quality);
		int rr_flags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
		if (p_context->params.depth_inverted) {
			rr_flags |= NVSDK_NGX_DLSS_Feature_Flags_DepthInverted;
		}
		if (p_context->params.motion_vectors_jittered) {
			rr_flags |= NVSDK_NGX_DLSS_Feature_Flags_MVJittered;
		}
		create.InFeatureCreateFlags = rr_flags;

		NVSDK_NGX_Result rr = NGX_VULKAN_CREATE_DLSSD_EXT1(p_context->device, p_cmd, 1, 1, &p_context->handle, p_context->ngx_params, &create);
		if (NVSDK_NGX_FAILED(rr)) {
			ERR_PRINT_ONCE(vformat("DLSS: could not create the Ray Reconstruction feature (0x%x). Is " DLSS_LIBRARY_NAME("dlssd") " next to the executable (or in GODOT_DLSS_PATH)?", (uint32_t)rr));
			p_context->handle = nullptr;
			p_context->failed = true;
			return false;
		}
		return true;
	}

	NVSDK_NGX_DLSS_Create_Params create = {};
	create.Feature.InWidth = p_context->params.render_size.x;
	create.Feature.InHeight = p_context->params.render_size.y;
	create.Feature.InTargetWidth = p_context->params.display_size.x;
	create.Feature.InTargetHeight = p_context->params.display_size.y;
	create.Feature.InPerfQualityValue = ngx_quality(p_context->params.quality);
	int flags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
	if (p_context->params.depth_inverted) {
		flags |= NVSDK_NGX_DLSS_Feature_Flags_DepthInverted;
	}
	if (p_context->params.motion_vectors_jittered) {
		flags |= NVSDK_NGX_DLSS_Feature_Flags_MVJittered;
	}
	if (p_context->params.auto_exposure) {
		flags |= NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
	}
	create.InFeatureCreateFlags = flags;

	NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT1(p_context->device, p_cmd, 1, 1, &p_context->handle, p_context->ngx_params, &create);
	if (NVSDK_NGX_FAILED(r)) {
		ERR_PRINT_ONCE(vformat("DLSS: could not create the feature (0x%x). Is " DLSS_LIBRARY_NAME("dlss") " next to the executable (or in GODOT_DLSS_PATH)?", (uint32_t)r));
		p_context->handle = nullptr;
		p_context->failed = true;
		return false;
	}
	return true;
}

NVSDK_NGX_Resource_VK resource_of(const NativeImage &p_image, bool p_read_write) {
	VkImageSubresourceRange range = {};
	range.aspectMask = p_image.aspect;
	range.baseMipLevel = 0;
	range.levelCount = 1;
	range.baseArrayLayer = 0;
	range.layerCount = 1;
	return NVSDK_NGX_Create_ImageView_Resource_VK(p_image.view, p_image.image, range, p_image.format, p_image.width, p_image.height, p_read_write);
}

void evaluate_callback(RenderingDeviceDriver *, RenderingDeviceDriver::CommandBufferID p_command_buffer, void *p_userdata) {
	EvalArgs *args = static_cast<EvalArgs *>(p_userdata);
	Context *context = args->context;

	if (!context->free_requested && !context->failed) {
		VkCommandBuffer cmd = RenderingDeviceDriverVulkan::command_buffer_get_native(p_command_buffer);
		if (ensure_feature(context, cmd)) {
			NVSDK_NGX_Resource_VK color = resource_of(args->color, false);
			NVSDK_NGX_Resource_VK depth = resource_of(args->depth, false);
			NVSDK_NGX_Resource_VK motion = resource_of(args->motion, false);
			NVSDK_NGX_Resource_VK output = resource_of(args->output, true);

			if (context->params.ray_reconstruction) {
				NVSDK_NGX_Resource_VK diffuse_albedo = resource_of(args->diffuse_albedo, false);
				NVSDK_NGX_Resource_VK specular_albedo = resource_of(args->specular_albedo, false);
				NVSDK_NGX_Resource_VK normals = resource_of(args->normals_roughness, false);
				NVSDK_NGX_Resource_VK hit_distance = {};
				if (args->has_hit_distance) {
					hit_distance = resource_of(args->specular_hit_distance, false);
				}

				NVSDK_NGX_VK_DLSSD_Eval_Params eval = {};
				eval.pInDiffuseAlbedo = &diffuse_albedo;
				eval.pInSpecularAlbedo = &specular_albedo;
				eval.pInNormals = &normals;
				eval.pInColor = &color;
				eval.pInOutput = &output;
				eval.pInDepth = &depth;
				eval.pInMotionVectors = &motion;
				eval.InJitterOffsetX = args->jitter.x;
				eval.InJitterOffsetY = args->jitter.y;
				eval.InRenderSubrectDimensions.Width = args->render_size.x;
				eval.InRenderSubrectDimensions.Height = args->render_size.y;
				eval.InReset = args->reset ? 1 : 0;
				eval.InMVScaleX = args->mv_scale.x;
				eval.InMVScaleY = args->mv_scale.y;
				eval.InPreExposure = 1.0f;
				eval.InExposureScale = 1.0f;
				eval.InFrameTimeDeltaInMsec = args->delta_time * 1000.0f;
				if (args->has_hit_distance) {
					eval.pInSpecularHitDistance = &hit_distance;
					eval.pInWorldToViewMatrix = args->world_to_view;
					eval.pInViewToClipMatrix = args->view_to_clip;
				}

				NVSDK_NGX_Result rr = NGX_VULKAN_EVALUATE_DLSSD_EXT(cmd, context->handle, context->ngx_params, &eval);
				if (NVSDK_NGX_FAILED(rr)) {
					ERR_PRINT_ONCE(vformat("DLSS: Ray Reconstruction evaluate failed (0x%x).", (uint32_t)rr));
					context->failed = true;
				}
			} else {
				NVSDK_NGX_Resource_VK exposure = {};
				if (args->has_exposure) {
					exposure = resource_of(args->exposure, false);
				}

				NVSDK_NGX_VK_DLSS_Eval_Params eval = {};
				eval.pInExposureTexture = args->has_exposure ? &exposure : nullptr;
				eval.Feature.pInColor = &color;
				eval.Feature.pInOutput = &output;
				eval.pInDepth = &depth;
				eval.pInMotionVectors = &motion;
				eval.InJitterOffsetX = args->jitter.x;
				eval.InJitterOffsetY = args->jitter.y;
				eval.InRenderSubrectDimensions.Width = args->render_size.x;
				eval.InRenderSubrectDimensions.Height = args->render_size.y;
				eval.InReset = args->reset ? 1 : 0;
				eval.InMVScaleX = args->mv_scale.x;
				eval.InMVScaleY = args->mv_scale.y;
				eval.InPreExposure = 1.0f;
				eval.InExposureScale = 1.0f;
				eval.InFrameTimeDeltaInMsec = args->delta_time * 1000.0f;

				NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, context->handle, context->ngx_params, &eval);
				if (NVSDK_NGX_FAILED(r)) {
					ERR_PRINT_ONCE(vformat("DLSS: evaluate failed (0x%x).", (uint32_t)r));
					context->failed = true;
				}
			}
		}
	}

	context->pending_callbacks--;
	const bool delete_now = context->free_requested && context->pending_callbacks == 0;
	memdelete(args);
	if (delete_now) {
		delete_context(context);
	}
}

} // namespace

Vector<CharString> get_required_device_extensions(VkInstance p_instance, VkPhysicalDevice p_physical_device) {
	Vector<CharString> extensions;
	// Super Resolution, Ray Reconstruction and Frame Generation each list what they need; the engine asks for the union.
	const NVSDK_NGX_Feature features[3] = { NVSDK_NGX_Feature_SuperSampling, NVSDK_NGX_Feature_RayReconstruction, NVSDK_NGX_Feature_FrameGeneration };
	for (const NVSDK_NGX_Feature feature : features) {
		NVSDK_NGX_FeatureDiscoveryInfo info = discovery_info(feature);

		uint32_t count = 0;
		VkExtensionProperties *props = nullptr;
		NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(p_instance, p_physical_device, &info, &count, &props);
		if (NVSDK_NGX_FAILED(r)) {
			print_verbose(vformat("DLSS: NGX reports no device extensions for feature %d on this GPU (0x%x).", (int)feature, (uint32_t)r));
			continue;
		}
		for (uint32_t i = 0; i < count; i++) {
			const CharString name = CharString(props[i].extensionName);
			if (!extensions.has(name)) {
				extensions.push_back(name);
			}
		}
	}
	return extensions;
}

void initialize(VkInstance p_instance, VkPhysicalDevice p_physical_device, VkDevice p_device) {
	// NGX belongs to the first device, the one that draws. A local RenderingDevice (texture compression, a bake) makes a
	// device of its own: starting NGX again for it, and stopping NGX with it, left the first device's NGX running and the
	// process segfaulted on the way out.
	if (ngx_initialized) {
		return;
	}
	fill_common_info();
	NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(common->project.get_data(), NVSDK_NGX_ENGINE_TYPE_CUSTOM, GODOT_VERSION_FULL_BUILD, common->data_path.ptr(), p_instance, p_physical_device, p_device, vkGetInstanceProcAddr, vkGetDeviceProcAddr, &common->info, NVSDK_NGX_Version_API);
	if (NVSDK_NGX_FAILED(r)) {
		print_verbose(vformat("DLSS: NGX did not start (0x%x). DLSS is off.", (uint32_t)r));
		return;
	}
	ngx_initialized = true;
	ngx_instance = p_instance;
	ngx_device = p_device;

	NVSDK_NGX_Parameter *caps = nullptr;
	r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&caps);
	if (NVSDK_NGX_FAILED(r) || !caps) {
		print_verbose(vformat("DLSS: NGX would not report its capabilities (0x%x). DLSS is off.", (uint32_t)r));
		return;
	}
	int available = 0;
	int needs_driver = 0;
	int init_result = 0;
	int fg_ok = 0;
	int rr_ok = 0;
	int rr_init_result = 0;
	int fg_init_result = 0;
	unsigned int fg_multi_max = 0;
	// NGX's C functions, never caps->Get(): a MinGW build calls into a DLL that MSVC laid out (platform/windows/SCsub).
	NVSDK_NGX_Parameter_GetI(caps, NVSDK_NGX_Parameter_FrameGeneration_Available, &fg_ok);
	NVSDK_NGX_Parameter_GetI(caps, NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &fg_init_result);
	NVSDK_NGX_Parameter_GetUI(caps, NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &fg_multi_max);
	NVSDK_NGX_Parameter_GetI(caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_Available, &rr_ok);
	NVSDK_NGX_Parameter_GetI(caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_FeatureInitResult, &rr_init_result);
	NVSDK_NGX_Parameter_GetI(caps, NVSDK_NGX_Parameter_SuperSampling_Available, &available);
	NVSDK_NGX_Parameter_GetI(caps, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needs_driver);
	NVSDK_NGX_Parameter_GetI(caps, NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &init_result);
	NVSDK_NGX_VULKAN_DestroyParameters(caps);

	dlss_available = available != 0;
	// 2x only is all the engine drives; a GPU with multi frame generation still gets 2x.
	fg_available = fg_ok != 0;
	rr_available = rr_ok != 0;
	ngx_ready = true;
	if (rr_available) {
		print_verbose("DLSS: Ray Reconstruction is available on this GPU.");
	} else {
		print_verbose(vformat("DLSS: Ray Reconstruction is not available here (feature init result 0x%x). Is " DLSS_LIBRARY_NAME("dlssd") " next to the executable, or in GODOT_DLSS_PATH?", (uint32_t)rr_init_result));
	}
	if (fg_available) {
		print_verbose(vformat("DLSS: Frame Generation is available on this GPU (multi frame count max %d).", (int)fg_multi_max));
	} else {
		print_verbose(vformat("DLSS: Frame Generation is not available here (feature init result 0x%x). Is " DLSS_LIBRARY_NAME("dlssg") " next to the executable, or in GODOT_DLSS_PATH?", (uint32_t)fg_init_result));
	}
	if (dlss_available) {
		print_verbose("DLSS: Super Resolution is available on this GPU.");
	} else if (needs_driver) {
		print_line("DLSS: this driver is too old for Super Resolution.");
	} else {
		print_verbose(vformat("DLSS: Super Resolution is not available here (feature init result 0x%x). Is libnvidia-ngx-dlss.so next to the executable, or in GODOT_DLSS_PATH?", (uint32_t)init_result));
	}
}

void shutdown(VkDevice p_device) {
	if (ngx_initialized && p_device != ngx_device) {
		return; // A local device: NGX is not on it.
	}
	if (ngx_initialized) {
		NVSDK_NGX_VULKAN_Shutdown1(p_device);
		ngx_initialized = false;
		ngx_device = VK_NULL_HANDLE;
	}
	ngx_ready = false;
	dlss_available = false;
	fg_available = false;
	rr_available = false;
	if (common) {
		memdelete(common);
		common = nullptr;
	}
}

bool is_available() {
	return ngx_ready && dlss_available;
}

bool is_ray_reconstruction_available() {
	return ngx_ready && rr_available;
}

Context *context_create(const CreateParams &p_params) {
	ERR_FAIL_COND_V(!is_available(), nullptr);
	ERR_FAIL_COND_V(p_params.ray_reconstruction && !is_ray_reconstruction_available(), nullptr);
	Context *context = memnew(Context);
	context->params = p_params;
	context->device = ngx_device;
	return context;
}

void context_free(Context *p_context) {
	if (!p_context) {
		return;
	}
	if (p_context->pending_callbacks > 0) {
		// A recorded frame still names it: the last callback to run deletes it.
		p_context->free_requested = true;
		return;
	}
	delete_context(p_context);
}

Size2i context_get_max_render_size(const Context *p_context) {
	return p_context->params.render_size;
}

Size2i context_get_display_size(const Context *p_context) {
	return p_context->params.display_size;
}

RSE::ViewportDLSSQuality context_get_quality(const Context *p_context) {
	return p_context->params.quality;
}

bool context_get_auto_exposure(const Context *p_context) {
	return p_context->params.auto_exposure;
}

bool context_get_ray_reconstruction(const Context *p_context) {
	return p_context->params.ray_reconstruction;
}

bool context_has_failed(const Context *p_context) {
	return p_context->failed;
}

Error evaluate(Context *p_context, const EvalParams &p_params) {
	ERR_FAIL_NULL_V(p_context, ERR_INVALID_PARAMETER);

	EvalArgs *args = memnew(EvalArgs);
	args->context = p_context;
	args->color = native_image(p_params.color, false);
	args->depth = native_image(p_params.depth, true);
	args->motion = native_image(p_params.motion_vectors, false);
	args->output = native_image(p_params.output, false);
	args->render_size = p_params.render_size;
	args->jitter = p_params.jitter_pixels;
	args->mv_scale = p_params.motion_vector_scale;
	args->reset = p_params.reset;
	args->delta_time = p_params.delta_time;

	if (p_context->params.ray_reconstruction) {
		args->diffuse_albedo = native_image(p_params.diffuse_albedo, false);
		args->specular_albedo = native_image(p_params.specular_albedo, false);
		args->normals_roughness = native_image(p_params.normals_roughness, false);
		// GODOT_RR_NO_HIT_DISTANCE=1 leaves the specular hit distance out, for comparing what it adds.
		if (p_params.specular_hit_distance.is_valid() && OS::get_singleton()->get_environment("GODOT_RR_NO_HIT_DISTANCE") != "1") {
			args->specular_hit_distance = native_image(p_params.specular_hit_distance, false);
			args->has_hit_distance = true;
			memcpy(args->world_to_view, p_params.world_to_view, sizeof(args->world_to_view));
			memcpy(args->view_to_clip, p_params.view_to_clip, sizeof(args->view_to_clip));
		}
	}

	// Ray Reconstruction has no exposure input: the colour goes in as the scene lit it.
	if (!p_context->params.auto_exposure && !p_context->params.ray_reconstruction) {
		// A 1x1 float with the exposure, written by the CPU each frame (it is four bytes).
		RD *rd = RD::get_singleton();
		if (p_context->exposure_texture.is_null()) {
			RD::TextureFormat tf;
			tf.format = RD::DATA_FORMAT_R32_SFLOAT;
			tf.width = 1;
			tf.height = 1;
			tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT;
			p_context->exposure_texture = rd->texture_create(tf, RD::TextureView());
		}
		Vector<uint8_t> bytes;
		bytes.resize(sizeof(float));
		memcpy(bytes.ptrw(), &p_params.exposure, sizeof(float));
		rd->texture_update(p_context->exposure_texture, 0, bytes);
		args->exposure = native_image(p_context->exposure_texture, false);
		args->has_exposure = true;
	}

	RD::CallbackResource resources[9];
	resources[0].rid = p_params.color;
	resources[0].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[1].rid = p_params.depth;
	resources[1].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[2].rid = p_params.motion_vectors;
	resources[2].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[3].rid = p_params.output;
	resources[3].usage = RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE;
	uint32_t resource_count = 4;
	if (args->has_exposure) {
		resources[resource_count].rid = p_context->exposure_texture;
		resources[resource_count].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
		resource_count++;
	}
	if (p_context->params.ray_reconstruction) {
		const RID guides[4] = { p_params.diffuse_albedo, p_params.specular_albedo, p_params.normals_roughness, args->has_hit_distance ? p_params.specular_hit_distance : RID() };
		for (const RID &guide : guides) {
			if (guide.is_valid()) {
				resources[resource_count].rid = guide;
				resources[resource_count].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
				resource_count++;
			}
		}
	}

	p_context->pending_callbacks++;
	Error err = RD::get_singleton()->driver_callback_add(evaluate_callback, args, VectorView<RD::CallbackResource>(resources, resource_count));
	if (err != OK) {
		p_context->pending_callbacks--;
		memdelete(args);
	}
	return err;
}

/*************************/
/**** FRAME GENERATION ****/
/*************************/

struct FGContext {
	FGCreateParams params;
	NVSDK_NGX_Handle *handle = nullptr;
	NVSDK_NGX_Parameter *ngx_params = nullptr;
	VkDevice device = VK_NULL_HANDLE;
	bool failed = false;
	// The last evaluate the frame's commands recorded produced a frame the driver may present.
	bool output_valid = false;
	uint32_t pending_callbacks = 0;
	bool free_requested = false;
};

namespace {

struct FGEvalArgs {
	FGContext *context = nullptr;
	NativeImage backbuffer, depth, motion, hudless, ui, output;
	bool has_hudless = false;
	bool has_ui = false;
	FGEvalParams params;
};

void release_fg_feature(FGContext *p_context) {
	if (p_context->handle || p_context->ngx_params) {
		vkDeviceWaitIdle(p_context->device);
		if (p_context->handle) {
			NVSDK_NGX_VULKAN_ReleaseFeature(p_context->handle);
			p_context->handle = nullptr;
		}
		if (p_context->ngx_params) {
			NVSDK_NGX_VULKAN_DestroyParameters(p_context->ngx_params);
			p_context->ngx_params = nullptr;
		}
	}
}

void delete_fg_context(FGContext *p_context) {
	release_fg_feature(p_context);
	memdelete(p_context);
}

bool ensure_fg_feature(FGContext *p_context, VkCommandBuffer p_cmd) {
	if (p_context->handle) {
		return true;
	}
	if (p_context->failed) {
		return false;
	}
	PipelineCompileLog::Scope log_scope("ngx_create_dlss_fg");
	if (!p_context->ngx_params) {
		NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_AllocateParameters(&p_context->ngx_params);
		if (NVSDK_NGX_FAILED(r)) {
			ERR_PRINT_ONCE(vformat("DLSS Frame Generation: NVSDK_NGX_VULKAN_AllocateParameters failed (0x%x).", (uint32_t)r));
			p_context->failed = true;
			return false;
		}
	}

	NVSDK_NGX_DLSSG_Create_Params create = {};
	create.Width = p_context->params.display_size.x;
	create.Height = p_context->params.display_size.y;
	create.NativeBackbufferFormat = p_context->params.backbuffer_format;
	create.RenderWidth = p_context->params.render_size.x;
	create.RenderHeight = p_context->params.render_size.y;
	create.DynamicResolutionScaling = p_context->params.dynamic_resolution;
	NVSDK_NGX_Parameter_SetUI(p_context->ngx_params, NVSDK_NGX_DLSSG_Parameter_Width, create.Width);
	NVSDK_NGX_Parameter_SetUI(p_context->ngx_params, NVSDK_NGX_DLSSG_Parameter_Height, create.Height);
	NVSDK_NGX_Parameter_SetUI(p_context->ngx_params, NVSDK_NGX_DLSSG_Parameter_InternalWidth, create.RenderWidth);
	NVSDK_NGX_Parameter_SetUI(p_context->ngx_params, NVSDK_NGX_DLSSG_Parameter_InternalHeight, create.RenderHeight);
	NVSDK_NGX_Parameter_SetUI(p_context->ngx_params, NVSDK_NGX_DLSSG_Parameter_DynamicResolution, create.DynamicResolutionScaling ? 1 : 0);
	NVSDK_NGX_Parameter_SetUI(p_context->ngx_params, NVSDK_NGX_DLSSG_Parameter_UserInterfaceRecompositionEnabled, p_context->params.ui_recomposition ? 1 : 0);

	NVSDK_NGX_Result r = NGX_VK_CREATE_DLSSG(p_cmd, 1, 1, &p_context->handle, p_context->ngx_params, &create);
	if (NVSDK_NGX_FAILED(r)) {
		ERR_PRINT_ONCE(vformat("DLSS Frame Generation: could not create the feature (0x%x). Is libnvidia-ngx-dlssg.so next to the executable (or in GODOT_DLSS_PATH)?", (uint32_t)r));
		p_context->handle = nullptr;
		p_context->failed = true;
		return false;
	}
	return true;
}

void copy_matrix(float p_dst[4][4], const float p_src[16]) {
	for (int i = 0; i < 4; i++) {
		for (int j = 0; j < 4; j++) {
			p_dst[i][j] = p_src[i * 4 + j];
		}
	}
}

void fg_evaluate_callback(RenderingDeviceDriver *, RenderingDeviceDriver::CommandBufferID p_command_buffer, void *p_userdata) {
	FGEvalArgs *args = static_cast<FGEvalArgs *>(p_userdata);
	FGContext *context = args->context;
	const FGEvalParams &p = args->params;

	context->output_valid = false;
	if (!context->free_requested && !context->failed) {
		VkCommandBuffer cmd = RenderingDeviceDriverVulkan::command_buffer_get_native(p_command_buffer);
		if (ensure_fg_feature(context, cmd)) {
			NVSDK_NGX_Resource_VK backbuffer = resource_of(args->backbuffer, false);
			NVSDK_NGX_Resource_VK depth = resource_of(args->depth, false);
			NVSDK_NGX_Resource_VK motion = resource_of(args->motion, false);
			NVSDK_NGX_Resource_VK hudless = {};
			NVSDK_NGX_Resource_VK ui = {};
			if (args->has_hudless) {
				hudless = resource_of(args->hudless, false);
			}
			if (args->has_ui) {
				ui = resource_of(args->ui, false);
			}
			NVSDK_NGX_Resource_VK output = resource_of(args->output, true);

			NVSDK_NGX_VK_DLSSG_Eval_Params eval = {};
			eval.pBackbuffer = &backbuffer;
			eval.pDepth = &depth;
			eval.pMVecs = &motion;
			eval.pHudless = args->has_hudless ? &hudless : nullptr;
			eval.pUI = (args->has_hudless && args->has_ui) ? &ui : nullptr;
			eval.pOutputInterpFrame = &output;

			NVSDK_NGX_DLSSG_Opt_Eval_Params opt = {};
			opt.multiFrameCount = 1;
			opt.multiFrameIndex = 1;
			copy_matrix(opt.cameraViewToClip, p.camera_view_to_clip);
			copy_matrix(opt.clipToCameraView, p.clip_to_camera_view);
			copy_matrix(opt.clipToPrevClip, p.clip_to_prev_clip);
			copy_matrix(opt.prevClipToClip, p.prev_clip_to_clip);
			for (int i = 0; i < 4; i++) {
				for (int j = 0; j < 4; j++) {
					opt.clipToLensClip[i][j] = i == j ? 1.0f : 0.0f; // No lens distortion.
				}
			}
			opt.jitterOffset[0] = p.jitter.x;
			opt.jitterOffset[1] = p.jitter.y;
			opt.mvecScale[0] = p.motion_vector_scale.x;
			opt.mvecScale[1] = p.motion_vector_scale.y;
			for (int i = 0; i < 3; i++) {
				opt.cameraPos[i] = p.camera_position[i];
				opt.cameraUp[i] = p.camera_up[i];
				opt.cameraRight[i] = p.camera_right[i];
				opt.cameraFwd[i] = p.camera_forward[i];
			}
			opt.cameraNear = p.z_near;
			opt.cameraFar = p.z_far;
			opt.cameraFOV = p.fov_y;
			opt.cameraAspectRatio = p.aspect;
			opt.colorBuffersHDR = false;
			opt.depthInverted = p.depth_inverted;
			opt.cameraMotionIncluded = true; // The dense motion vectors are reprojected from depth: camera motion is in them.
			opt.reset = p.reset;
			opt.orthoProjection = p.orthogonal;
			opt.motionVectorsInvalidValue = 0.0f;
			opt.motionVectorsDilated = false;

			NVSDK_NGX_Parameter_SetUI(context->ngx_params, NVSDK_NGX_DLSSG_Parameter_InternalWidth, p.render_size.x);
			NVSDK_NGX_Parameter_SetUI(context->ngx_params, NVSDK_NGX_DLSSG_Parameter_InternalHeight, p.render_size.y);

			NVSDK_NGX_Result r = NGX_VK_EVALUATE_DLSSG(cmd, context->handle, context->ngx_params, &eval, &opt);
			if (NVSDK_NGX_FAILED(r)) {
				ERR_PRINT_ONCE(vformat("DLSS Frame Generation: evaluate failed (0x%x).", (uint32_t)r));
				context->failed = true;
			} else {
				context->output_valid = true;
			}
		}
	}

	context->pending_callbacks--;
	const bool delete_now = context->free_requested && context->pending_callbacks == 0;
	memdelete(args);
	if (delete_now) {
		delete_fg_context(context);
	}
}

} // namespace

bool is_frame_generation_available() {
	return ngx_ready && fg_available;
}

FGContext *fg_context_create(const FGCreateParams &p_params) {
	ERR_FAIL_COND_V(!is_frame_generation_available(), nullptr);
	FGContext *context = memnew(FGContext);
	context->params = p_params;
	context->device = ngx_device;
	return context;
}

void fg_context_free(FGContext *p_context) {
	if (!p_context) {
		return;
	}
	if (p_context->pending_callbacks > 0) {
		p_context->free_requested = true;
		return;
	}
	delete_fg_context(p_context);
}

bool fg_context_has_failed(const FGContext *p_context) {
	return p_context->failed;
}

bool fg_context_output_valid(const FGContext *p_context) {
	return p_context->output_valid && !p_context->failed;
}

Size2i fg_context_get_display_size(const FGContext *p_context) {
	return p_context->params.display_size;
}

Size2i fg_context_get_render_size(const FGContext *p_context) {
	return p_context->params.render_size;
}

Error fg_evaluate(FGContext *p_context, const FGEvalParams &p_params) {
	ERR_FAIL_NULL_V(p_context, ERR_INVALID_PARAMETER);

	FGEvalArgs *args = memnew(FGEvalArgs);
	args->context = p_context;
	args->params = p_params;
	args->backbuffer = native_image(p_params.backbuffer, false);
	args->depth = native_image(p_params.depth, true);
	args->motion = native_image(p_params.motion_vectors, false);
	args->output = native_image(p_params.output, false);
	args->has_hudless = p_params.hudless.is_valid();
	args->has_ui = p_params.ui.is_valid();
	if (args->has_hudless) {
		args->hudless = native_image(p_params.hudless, false);
	}
	if (args->has_ui) {
		args->ui = native_image(p_params.ui, false);
	}

	RD::CallbackResource resources[6];
	uint32_t count = 0;
	auto add = [&](RID p_rid, RD::CallbackResourceUsage p_usage) {
		resources[count].rid = p_rid;
		resources[count].usage = p_usage;
		count++;
	};
	add(p_params.backbuffer, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE);
	add(p_params.depth, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE);
	add(p_params.motion_vectors, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE);
	if (args->has_hudless) {
		add(p_params.hudless, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE);
		if (args->has_ui) {
			add(p_params.ui, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE);
		}
	}
	add(p_params.output, RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE);

	p_context->pending_callbacks++;
	Error err = RD::get_singleton()->driver_callback_add(fg_evaluate_callback, args, VectorView<RD::CallbackResource>(resources, count));
	if (err != OK) {
		p_context->pending_callbacks--;
		memdelete(args);
	}
	return err;
}

} // namespace DLSSVulkan

#endif // DLSS_ENABLED
