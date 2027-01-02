local app = require "soluna.app"
local font = require "soluna.font"
local sysfont = require "soluna.font.system"
local quad = require "soluna.material.quad"
local text = require "soluna.material.text"

local args = ...
local batch = args.batch
local square = quad.quad(128, 128, 0xffad42)

local function draw_square(count, x, y)
	batch:layer(1, count * math.pi / 180, x, y)
	batch:add(square, -64, -64)
	batch:layer()
end

local function load_font(candidates)
	for _, name in ipairs(candidates) do
		local ok, data = pcall(sysfont.ttfdata, name)
		if ok and data then
			font.import(data)
			local fontid = font.name(name)
			if fontid then
				return fontid
			end
		end
	end
end

local fontid = load_font { "Noto Sans CJK SC", "Noto Serif CJK SC", "Noto Sans SC", "Roboto" }
if not fontid then
	local x, y = args.width / 2, args.height / 2
	local function move(tx, ty)
		x, y = tx, ty
	end
	return {
		touch_begin = move,
		touch_moved = move,
		window_resize = function(w, h) move(w / 2, h / 2) end,
		frame = function(count) draw_square(count, x, y) end,
	}
end

local heading = text.block(font.cobj(), fontid, 26, 0xffffff, "LV")
local emoji = load_font { "Noto Emoji" }
local styles = text.styles(font.cobj(), {
	{ font = fontid, size = 18, color = 0xf5f8fb },
	emoji and { font = emoji, size = 18, color = 0xf5f8fb },
})
local label, layout = text.block(styles, "LV")
local button = quad.quad(202, 48, 0x315a81)
local field = quad.quad(418, 54, 0x223d57)

local KEY_BACKSPACE <const> = 259
local KEY_DELETE <const> = 261
local KEY_RIGHT <const> = 262
local KEY_LEFT <const> = 263
local KEY_DOWN <const> = 264
local KEY_UP <const> = 265
local KEY_HOME <const> = 268
local KEY_END <const> = 269
local TEXT_WIDTH <const> = 394
local CURSOR_BLINK <const> = 30
local caret_tick = 0
local input = {}
local line, display
local cursor, first = 0, 0
local ime_visible, ime_height = false, 0
local mouse_x, mouse_y = 0, 0
local editing = false
local scale, window_height
local bottom = true

-- Rendering and hit testing share the same position, in the sample's design units.
local function field_y()
	local y = bottom and window_height / scale - 90 or 310
	local limit = (window_height - ime_height) / scale - 54 - 12
	-- With a hardware keyboard, Android 11 can report a hidden IME covering
	-- almost the entire window. Keep the field in place if it can't fit above it.
	if limit < 0 then return y end
	return math.min(y, limit)
end

local function close_ime()
	editing = false
	app.set_ime_rect(nil)
end

local buttons = {
	{ "Copy sample", function() app.set_clipboard_text("Soluna clipboard") end },
	{ "Clear", function()
		close_ime()
		input, line, cursor, first = {}, nil, 0, 0
	end },
	{ "Move field", function() bottom = not bottom end },
}

local callback = {}

function callback.window_resize(w, h)
	window_height = h
	scale = math.min(w / 450, h / 680)
	app.set_ime_font("sans-serif", 18 * scale)
end
callback.window_resize(args.width, args.height)

local function button_position(i)
	return 16 + (i - 1) % 2 * 216, 126 + (i - 1) // 2 * 58
end

-- One display string per code point keeps style tags out of cursor positions.
local function glyph(char)
	local code = utf8.codepoint(char)
	if code < 32 then return " " end
	if char == "[" then return "[[" end
	if emoji and code >= 0x1f300 and code <= 0x1faff then
		return "[s1]" .. char .. "[s]"
	end
	return char
end

-- Measure one unwrapped line. Scroll only at glyph boundaries, keeping the
-- caret visible and filling any space at the end after deleting text.
local function viewport()
	if not line then
		display = {}
		for i, char in ipairs(input) do display[i] = glyph(char) end
		line = layout(table.concat(display), 0x7fffffff, 26)
	end
	local x, _, w = line:cursor(cursor)
	local width = TEXT_WIDTH - w
	local left = math.min(line:cursor(first), x, line:cursor(#input) - width)
	left = math.max(left, x - width)
	first = line:hit_test(left, 13)
	if line:cursor(first) < left then first = first + 1 end
	local start = line:cursor(first)
	local last = line:hit_test(start + width, 13)
	return start, last
end

function callback.ime(visible, height)
	-- The keyboard can outlive the current editing session.
	ime_visible, ime_height = visible, height
end

local function place_cursor(x)
	-- A new tap can reopen the keyboard after it was dismissed.
	if editing and not ime_visible then app.set_ime_rect(nil) end
	local start, last = viewport()
	x = x + start
	local index = line:hit_test(x, 13)
	local left = line:cursor(index)
	local right = line:cursor(index + 1)
	if right > left and x > (left + right) / 2 then index = index + 1 end
	cursor = math.max(first, math.min(last, index))
	caret_tick = 0
end

function callback.touch_begin(x, y)
	x, y = x / scale, y / scale
	local top = field_y()
	if x >= 16 and x < 434 and y >= top and y < top + 54 then
		place_cursor(x - 28)
		editing = true
		return
	end
	for i, item in ipairs(buttons) do
		local bx, by = button_position(i)
		if x >= bx and x < bx + 202 and y >= by and y < by + 48 then
			item[2]()
			return
		end
	end
	if editing then close_ime() end
end

function callback.mouse_move(x, y)
	mouse_x, mouse_y = x, y
end

function callback.mouse_button(code, pressed)
	if code == 0 and pressed == 1 then callback.touch_begin(mouse_x, mouse_y) end
end

function callback.char(code)
	if not editing then return end
	caret_tick = 0
	cursor = cursor + 1
	table.insert(input, cursor, utf8.char(code))
	line = nil
end

function callback.key(code, pressed)
	if not editing or pressed ~= 1 then return end
	if code == KEY_LEFT then
		cursor = math.max(0, cursor - 1)
	elseif code == KEY_RIGHT then
		cursor = math.min(#input, cursor + 1)
	elseif code == KEY_HOME or code == KEY_UP then
		cursor = 0
	elseif code == KEY_END or code == KEY_DOWN then
		cursor = #input
	elseif code == KEY_BACKSPACE and cursor > 0 then
		table.remove(input, cursor)
		line = nil
		cursor = cursor - 1
	elseif code == KEY_DELETE and cursor < #input then
		table.remove(input, cursor + 1)
		line = nil
	else
		return
	end
	caret_tick = 0
end

function callback.clipboard_pasted(value)
	if not editing then return end
	caret_tick = 0
	local n = utf8.len(value)
	table.move(input, cursor + 1, #input, cursor + n + 1)
	for char in value:gmatch(utf8.charpattern) do
		cursor = cursor + 1
		input[cursor] = char
	end
	line = nil
end

local function draw_input()
	local top = field_y()
	batch:add(field, 16, top)
	local start, last = viewport()
	local value = not editing and #input == 0 and "Tap to type" or table.concat(display, "", first + 1, last)
	batch:add(label(value, TEXT_WIDTH, 26), 28, top + 10)
	if not editing then return end
	local x, y, w, h, _, descent = line:cursor(cursor)
	x, y = 28 + x - start, top + 10 + y
	app.set_ime_rect {
		x = x * scale, y = (y - descent) * scale,
		width = w * scale, height = h * scale, text_color = 0xf5f8fb,
	}
	if caret_tick < CURSOR_BLINK then
		batch:add(quad.quad(w, h, 0xf5f8fb), x, y)
	end
	caret_tick = (caret_tick + 1) % (CURSOR_BLINK * 2)
end

function callback.frame(count)
	batch:layer(scale, 0, 0)
	batch:add(heading("Soluna Android", 418, 38), 16, 54)
	batch:add(label(("Tap to type or paste  /  %d chars"):format(#input), 418, 32), 16, 88)
	for i, item in ipairs(buttons) do
		local x, y = button_position(i)
		batch:add(button, x, y)
		batch:add(label(item[1], 178, 32), x + 14, y + 8)
	end
	draw_square(count, 225, 480)
	draw_input()
	batch:layer()
end

return callback
