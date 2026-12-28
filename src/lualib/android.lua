local input = ...
local utf8 = utf8
local android = {}

-- The host owns the Sokol lifecycle and the order of native events.
function android.init(host, send_message)
	input.start_input()
	local event, cleanup = host.event, host.cleanup
	local last
	function host.event(ev)
		-- Deliver earlier edits before this native key, mouse or touch event.
		local pending = input.snapshot()
		if pending and pending ~= last and send_message("android_input", "i", pending) then
			last = pending
		end
		event(ev)
	end
	function host.cleanup()
		input.stop_input()
		cleanup()
	end
end

-- The start service is the only consumer of queued edits and IME state.
function android.frame(callback)
	local frame, ime = callback.frame, callback.ime
	local char, key, paste = callback.char, callback.key, callback.clipboard_pasted
	local visible, height = false, 0

	local function press(code, count)
		if key then
			for i = 1, count do
				key(code, 1)
				key(code, 0)
			end
		end
	end

	local function dispatch(last)
		while true do
			local what, a, b = input.poll_input(last)
			if not what then
				return
			elseif what == "commit" then
				if char then
					for _, code in utf8.codes(a) do
						char(code, 0)
					end
				end
			elseif what == "key" then
				press(a, 1)
			elseif what == "delete" then
				press(input.BACKSPACE, a)
				press(input.DELETE, b)
			elseif what == "clipboard_pasted" and paste then
				paste(a)
			end
		end
	end

	local function render(count)
		local last, v, h = input.snapshot(ime ~= nil)
		if last then
			dispatch(last)
		end
		if ime and (v ~= visible or h ~= height) then
			visible, height = v, h
			ime(v, h)
		end
		frame(count)
	end
	return render, dispatch
end

return android
