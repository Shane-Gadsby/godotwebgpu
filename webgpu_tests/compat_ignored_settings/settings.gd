extends SceneTree

func _initialize() -> void:
	var mode: String = OS.get_cmdline_user_args()[0]
	var viewport := SubViewport.new()
	root.add_child(viewport)
	if mode == "compositor" or mode == "compositor_late":
		_compositor(mode == "compositor_late")
		return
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
		# A Compositor with no effects does nothing on any renderer.
		var idle := Camera3D.new()
		idle.compositor = Compositor.new()
		root.add_child(idle)
	if RenderingServer.has_method("is_dof_blur_supported"):
		print("dof %s ssr %s" % [RenderingServer.call("is_dof_blur_supported"), RenderingServer.call("is_ssr_supported")])
	print("done %s %s" % [mode, RenderingServer.get_current_rendering_method()])
	quit()

# CompositorEffects never run in Compatibility. "compositor": two nodes that have them when they enter the tree, one
# warning naming the first. "compositor_late": the effects arrive after the Camera3D took its Compositor.
func _compositor(late: bool) -> void:
	await process_frame
	var compositor := Compositor.new()
	if not late:
		compositor.compositor_effects = [CompositorEffect.new()]
		var environment := WorldEnvironment.new()
		environment.name = "Effects"
		environment.compositor = compositor
		root.add_child(environment)
	var camera := Camera3D.new()
	camera.name = "Lens"
	camera.compositor = compositor
	root.add_child(camera)
	if late:
		compositor.compositor_effects = [CompositorEffect.new()]
	await process_frame
	print("done %s %s" % ["compositor_late" if late else "compositor", RenderingServer.get_current_rendering_method()])
	quit()
