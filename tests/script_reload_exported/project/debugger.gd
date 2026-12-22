extends SceneTree

# Plays the editor's debugger: takes the game's connection and tells it that scripts were saved.
func _initialize() -> void:
	var server := TCPServer.new()
	if server.listen(int(OS.get_environment("DEBUG_PORT")), "127.0.0.1") != OK:
		quit(1)
		return
	print("[DEBUGGER] listening")
	while not server.is_connection_available():
		await create_timer(0.02).timeout
	var peer := server.take_connection()
	await create_timer(0.4).timeout
	peer.poll()
	_send(peer, ["reload_scripts", OS.get_thread_caller_id(), ["res://main.gd", "res://not_exported.gd"]])
	await create_timer(0.4).timeout
	_send(peer, ["reload_all_scripts", OS.get_thread_caller_id(), []])
	print("[DEBUGGER] sent")
	var end := Time.get_ticks_msec() + 8000
	while Time.get_ticks_msec() < end:
		peer.poll()
		if peer.get_status() != StreamPeerTCP.STATUS_CONNECTED:
			break
		if peer.get_available_bytes() > 0:
			peer.get_data(peer.get_available_bytes())
		await create_timer(0.02).timeout
	quit()

func _send(p_peer: StreamPeerTCP, p_message: Array) -> void:
	# Length and payload in one write: the game drops a connection that delivers them apart.
	var payload := var_to_bytes(p_message)
	var packet := PackedByteArray([0, 0, 0, 0])
	packet.encode_u32(0, payload.size())
	p_peer.put_data(packet + payload)
