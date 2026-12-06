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

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/templates/local_vector.h"
#include "core/version.h"
#include "drivers/vulkan/rendering_device_driver_vulkan.h"
#include "servers/rendering/rendering_device.h"

#include "nvsdk_ngx_helpers_vk.h"
#include "nvsdk_ngx_vk.h"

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
};

namespace {

bool ngx_ready = false;
bool dlss_available = false;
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

void fill_common_info() {
	if (common) {
		return;
	}
	common = memnew(CommonInfo);
	common->paths = library_search_paths();
	common->wide_paths.resize(common->paths.size());
	for (int i = 0; i < common->paths.size(); i++) {
		const String &p = common->paths[i];
		Vector<wchar_t> wide;
		wide.resize(p.length() + 1);
		for (int c = 0; c < p.length(); c++) {
			wide.write[c] = p[c];
		}
		wide.write[p.length()] = 0;
		common->wide_paths.write[i] = wide;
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
	common->data_path.resize(cache_dir.length() + 1);
	for (int c = 0; c < cache_dir.length(); c++) {
		common->data_path.write[c] = cache_dir[c];
	}
	common->data_path.write[cache_dir.length()] = 0;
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
	NativeImage color, depth, motion, output;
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
	memdelete(p_context);
}

bool ensure_feature(Context *p_context, VkCommandBuffer p_cmd) {
	if (p_context->handle) {
		return true;
	}
	if (p_context->failed) {
		return false;
	}
	if (!p_context->ngx_params) {
		NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_AllocateParameters(&p_context->ngx_params);
		if (NVSDK_NGX_FAILED(r)) {
			ERR_PRINT_ONCE(vformat("DLSS: NVSDK_NGX_VULKAN_AllocateParameters failed (0x%x).", (uint32_t)r));
			p_context->failed = true;
			return false;
		}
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
		ERR_PRINT_ONCE(vformat("DLSS: could not create the feature (0x%x). Is libnvidia-ngx-dlss.so next to the executable (or in GODOT_DLSS_PATH)?", (uint32_t)r));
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

			NVSDK_NGX_VK_DLSS_Eval_Params eval = {};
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
	NVSDK_NGX_FeatureDiscoveryInfo info = discovery_info(NVSDK_NGX_Feature_SuperSampling);

	uint32_t count = 0;
	VkExtensionProperties *props = nullptr;
	NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(p_instance, p_physical_device, &info, &count, &props);
	if (NVSDK_NGX_FAILED(r)) {
		print_verbose(vformat("DLSS: NGX reports no device extensions for this GPU (0x%x).", (uint32_t)r));
		return extensions;
	}
	for (uint32_t i = 0; i < count; i++) {
		extensions.push_back(CharString(props[i].extensionName));
	}
	return extensions;
}

void initialize(VkInstance p_instance, VkPhysicalDevice p_physical_device, VkDevice p_device) {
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
	caps->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
	caps->Get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needs_driver);
	caps->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &init_result);
	NVSDK_NGX_VULKAN_DestroyParameters(caps);

	dlss_available = available != 0;
	ngx_ready = true;
	if (dlss_available) {
		print_verbose("DLSS: Super Resolution is available on this GPU.");
	} else if (needs_driver) {
		print_line("DLSS: this driver is too old for Super Resolution.");
	} else {
		print_verbose(vformat("DLSS: Super Resolution is not available here (feature init result 0x%x). Is libnvidia-ngx-dlss.so next to the executable, or in GODOT_DLSS_PATH?", (uint32_t)init_result));
	}
}

void shutdown(VkDevice p_device) {
	if (ngx_initialized) {
		NVSDK_NGX_VULKAN_Shutdown1(p_device);
		ngx_initialized = false;
	}
	ngx_ready = false;
	dlss_available = false;
	if (common) {
		memdelete(common);
		common = nullptr;
	}
}

bool is_available() {
	return ngx_ready && dlss_available;
}

Context *context_create(const CreateParams &p_params) {
	ERR_FAIL_COND_V(!is_available(), nullptr);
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

	RD::CallbackResource resources[4];
	resources[0].rid = p_params.color;
	resources[0].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[1].rid = p_params.depth;
	resources[1].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[2].rid = p_params.motion_vectors;
	resources[2].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[3].rid = p_params.output;
	resources[3].usage = RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE;

	p_context->pending_callbacks++;
	Error err = RD::get_singleton()->driver_callback_add(evaluate_callback, args, VectorView<RD::CallbackResource>(resources, 4));
	if (err != OK) {
		p_context->pending_callbacks--;
		memdelete(args);
	}
	return err;
}

} // namespace DLSSVulkan

#endif // DLSS_ENABLED
