extends SceneTree

func _initialize() -> void:
	var mode: String = OS.get_cmdline_user_args()[0]
	var viewport := SubViewport.new()
	root.add_child(viewport)
	if mode == "set":
		# Twice, to show that each warning prints once.
		for i in 2:
			viewport.fsr_sharpness = 0.5 + i
			viewport.texture_mipmap_bias = 0.5 + i
			viewport.anisotropic_filtering_level = Viewport.ANISOTROPY_2X if i == 0 else Viewport.ANISOTROPY_8X
			# FXAA and debanding work (task 895), so only SMAA is warned about.
			viewport.screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA
			viewport.screen_space_aa = Viewport.SCREEN_SPACE_AA_SMAA
			viewport.use_debanding = false
			viewport.use_debanding = true
			viewport.vrs_mode = Viewport.VRS_TEXTURE
	else:
		# Every default, set explicitly, and the anisotropy level away from the project's and back to it.
		var rid := viewport.get_viewport_rid()
		RenderingServer.viewport_set_fsr_sharpness(rid, 0.2)
		RenderingServer.viewport_set_texture_mipmap_bias(rid, 0.0)
		RenderingServer.viewport_set_anisotropic_filtering_level(rid, RenderingServer.VIEWPORT_ANISOTROPY_16X)
		RenderingServer.viewport_set_screen_space_aa(rid, RenderingServer.VIEWPORT_SCREEN_SPACE_AA_FXAA)
		RenderingServer.viewport_set_use_debanding(rid, true)
		RenderingServer.viewport_set_vrs_mode(rid, RenderingServer.VIEWPORT_VRS_DISABLED)
	if RenderingServer.has_method("is_dof_blur_supported"):
		print("dof %s ssr %s" % [RenderingServer.call("is_dof_blur_supported"), RenderingServer.call("is_ssr_supported")])
	print("done %s %s" % [mode, RenderingServer.get_current_rendering_method()])
	quit()
