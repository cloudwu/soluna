-- Drive the real host and start callbacks synchronously from input.c.
local android = require "soluna.android"
local host = { cleanup = function() end }
local dispatch

function host.event(ev)
	callback[ev[1]](table.unpack(ev, 2))
end

function callback.frame(count)
	assert(count == 42)
end

android.init(host, function(what, fmt, last)
	assert(what == "android_input" and fmt == "i")
	dispatch(last)
	return true
end)
frame, dispatch = android.frame(callback)
frame_no_ime = android.frame { frame = callback.frame, char = callback.char }
cleanup = host.cleanup

function tap()
	host.event { "touch_begin", 28, 600, true }
end

function click()
	host.event { "mouse_button", 0, 1 }
end

function native_key(code, pressed)
	host.event { "key", code, pressed }
end
