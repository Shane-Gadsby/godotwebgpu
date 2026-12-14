extends Node
# Reads large WebSocket messages on a thread while the browser delivers them on the main one. Every message is
# SIZE bytes long: a 4 byte sequence number, then the low byte of it repeated. A short, torn or mixed packet is "bad".

const SIZE := 20000
const COUNT := 3000

var _ws := WebSocketPeer.new()
var _thread := Thread.new()
var _quit := false
var _received := 0
var _bad := 0
var _first_bad := ""
var _last_seq := -1
var _gaps := 0
var _lock := Mutex.new()


func _ready() -> void:
	var port: String = str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('port')"))
	_ws.inbound_buffer_size = 1 << 24
	_ws.max_queued_packets = 1 << 14
	var err := _ws.connect_to_url("ws://127.0.0.1:%s/" % port)
	if err != OK:
		print("WSTEST connect_failed %d" % err)
		return
	while _ws.get_ready_state() == WebSocketPeer.STATE_CONNECTING:
		await get_tree().process_frame
	print("WSTEST connected state=%d" % _ws.get_ready_state())
	_thread.start(_reader)


func _reader() -> void:
	# Another thread than the one the browser's message events run on: what the data race is about.
	while not _quit:
		if _ws.get_available_packet_count() > 0:
			var p := _ws.get_packet()
			_check(p)
		elif _ws.get_ready_state() != WebSocketPeer.STATE_OPEN:
			break


func _check(p: PackedByteArray) -> void:
	_lock.lock()
	_received += 1
	var ok := p.size() == SIZE
	if ok:
		var seq := p.decode_u32(0)
		var fill := seq & 0xff
		for i in range(4, SIZE, 997):
			if p[i] != fill:
				ok = false
				break
		if ok and p[SIZE - 1] != fill:
			ok = false
		if ok:
			if _last_seq >= 0 and seq != _last_seq + 1:
				_gaps += 1
			_last_seq = seq
	if not ok:
		_bad += 1
		if _first_bad.is_empty():
			_first_bad = "size=%d" % p.size()
	_lock.unlock()


func _process(_delta: float) -> void:
	if _quit:
		return
	_lock.lock()
	var done := _received >= COUNT or _ws.get_ready_state() == WebSocketPeer.STATE_CLOSED
	var line := "WSTEST received=%d bad=%d gaps=%d first_bad=%s" % [_received, _bad, _gaps, _first_bad]
	_lock.unlock()
	if done:
		_quit = true
		print(line)
		print("WSTEST done")
