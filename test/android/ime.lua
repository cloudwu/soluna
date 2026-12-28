-- Run from the repository root: soluna entry=test/android/ime.lua
local app = require "soluna.app"
local file = require "soluna.file"
local font = require "soluna.font"
local sysfont = require "soluna.font.system"

-- Fix the base font for layout checks, but use the real optional emoji font.
local font_name, ttfdata = font.name, sysfont.ttfdata
function sysfont.ttfdata(name)
	if name == "Noto Emoji" then return ttfdata(name) end
	return file.load "website/public/fonts/SourceHanSansSC-Regular.ttf"
end
function font.name(name)
	if name == "Noto Emoji" then return font_name(name) end
	return font_name "Source Han Sans SC"
end

local rect, last_x
function app.set_ime_rect(r, ...)
	assert(select("#", ...) == 0)
	assert(not r or (r.width > 0 and r.width < r.height))
	assert(not r or (r.text == nil and r.cursor_index == nil))
	-- The sample draws text before setting the IME rect and the game caret after.
	rect, last_x = r, nil
end

local args = ...
args.width, args.height = 450, 680
args.batch = {
	layer = function() end,
	add = function(_, sprite, x) last_x = x end,
}
-- Check the text drawn by the sample independently of the IME rectangle.
local text = require "soluna.material.text"
local block, rendered = text.block
function text.block(...)
	local draw, layout = block(...)
	return function(value, ...)
		rendered = value
		return draw(value, ...)
	end, layout
end
local demo = assert(load(file.load "test/android/sample/package/main.lua"))(args)
text.block = block
local function cursor()
	demo.frame(1)
	return assert(rect)
end

demo.touch_begin(34, 600)
local empty = cursor()
assert(empty.width == 2)
assert(last_x == empty.x)
demo.char(utf8.codepoint "a")
local ascii = cursor()
assert(last_x == ascii.x and ascii.x > empty.x)
for i = 1, 30 do demo.frame(i) end
assert(last_x ~= ascii.x, "The game caret should blink")
demo.key(259, 1)
assert(cursor().x == empty.x)
demo.char(utf8.codepoint "中")
local first = cursor()
assert(first.x > empty.x, "The IME should follow committed text")
demo.clipboard_pasted "文"
assert(cursor().x > first.x)
demo.key(259, 1)
assert(cursor().x == first.x)
-- Style tags must never count as cursor positions.
demo.char(utf8.codepoint "😀")
local smile = cursor()
assert(smile.x > first.x)
assert(rendered:find("😀", 1, true))
demo.touch_begin(first.x, 600)
assert(cursor().x == first.x)
demo.key(262, 1)
assert(cursor().x == smile.x)
demo.key(259, 1)
assert(cursor().x == first.x, "Backspace removes one Unicode code point")
demo.clipboard_pasted "[s1]"
local literal = cursor()
assert(literal.x > first.x)
assert(rendered == "中[[s1]")
for i = 1, 4 do demo.key(259, 1) end

-- Backspace and Delete each remove one emoji at the current caret.
demo.clipboard_pasted "😀😀"
demo.key(263, 1)
demo.key(259, 1)
assert(cursor().x == first.x)
demo.key(261, 1)
demo.key(269, 1)
assert(cursor().x == first.x)

-- Move the caret between committed characters.
demo.clipboard_pasted "文ab"
local full = cursor()
assert(full.x > first.x)
demo.key(263, 1)
demo.key(263, 1)
local second = cursor()
assert(second.x > first.x and second.x < full.x)
assert(rendered == "中文ab")
demo.key(263, 1)
demo.char(utf8.codepoint "！")
assert(cursor().x > first.x and rendered == "中！文ab")
demo.key(259, 1)
demo.key(262, 1)
assert(cursor().x == second.x and rendered == "中文ab")
demo.touch_begin(first.x, 600)
assert(cursor().x == first.x)
demo.touch_begin(second.x, 600)
assert(cursor().x == second.x)
demo.key(259, 1)
demo.key(261, 1)
demo.key(261, 1)
demo.key(269, 1)
assert(cursor().x == first.x)

-- Inserting committed characters leaves the suffix and game caret together.
demo.char(utf8.codepoint "b")
local ending = cursor()
demo.key(263, 1)
assert(cursor().x == first.x)
assert(rendered == "中b" and last_x == first.x)
demo.char(utf8.codepoint "你")
demo.char(utf8.codepoint "好")
local committed = cursor()
assert(rendered == "中你好b")
assert(committed.x > first.x and last_x == committed.x)
assert(cursor().x == committed.x and last_x == committed.x)
demo.key(259, 1)
demo.key(259, 1)
demo.clipboard_pasted "文😀"
demo.key(259, 1)
demo.key(259, 1)
demo.key(262, 1)
assert(cursor().x == ending.x)
demo.touch_begin(28, 600)
assert(cursor().x == empty.x)
demo.char(utf8.codepoint "a")
assert(cursor().x == ascii.x)
demo.key(259, 1)
demo.key(262, 1)
assert(cursor().x == first.x)
demo.key(261, 1)
demo.key(262, 1)
assert(cursor().x == first.x)

-- Up and Down act like Home and End in the single-line field.
demo.clipboard_pasted "好你好，"
local comma = cursor()
demo.key(265, 1)
assert(cursor().x == empty.x)
demo.key(264, 1)
assert(cursor().x == comma.x)
for i = 1, 4 do demo.key(259, 1) end
assert(cursor().x == first.x)

-- A docked keyboard moves the field and its hit test together.
demo.ime(true, 260)
local moved = cursor()
assert(moved.y + moved.height <= 680 - 260)
demo.touch_begin(200, 370)
assert(cursor().y == moved.y)

-- A quick refocus can leave the keyboard open without another IME callback.
demo.touch_begin(250, 200)
assert(not rect)
demo.touch_begin(200, 370)
demo.frame(1)
assert(rect and rect.y == moved.y, "Refocusing must preserve the keyboard inset")

-- A late keyboard inset update still applies when refocusing.
demo.touch_begin(250, 200)
demo.ime(true, 200)
demo.touch_begin(200, 430)
assert(cursor().y == moved.y + 60 and last_x == first.x)
demo.ime(true, 0)
assert(cursor().y == first.y, "A floating keyboard does not cover the bottom edge")
demo.ime(true, 655)
assert(cursor().y == first.y, "An unusable hardware keyboard inset should not push the field to the top")
demo.ime(true, 0)
demo.touch_begin(34, 200)
local upper = cursor()
demo.ime(true, 200)
assert(cursor().y == upper.y, "An unobscured field should stay put")
demo.touch_begin(34, 200)
demo.window_resize(900, 1360)
local scaled = cursor()
assert(scaled.x == first.x * 2 and scaled.width == first.width * 2 and scaled.height == first.height * 2)

-- The input connection stays active when a physical keyboard hides the soft keyboard.
demo.ime(false, 0)
assert(cursor().x == scaled.x)
-- Type, click Move field with the mouse, then keep typing without refocusing.
demo.key(65, 1)
demo.char(utf8.codepoint "a")
demo.key(65, 0)
local typed = cursor()
assert(typed.x > scaled.x)
demo.mouse_move(68, 400)
demo.mouse_button(0, 1)
demo.mouse_button(0, 0)
local relocated = cursor()
assert(relocated.y < typed.y and relocated.x == typed.x)
demo.char(utf8.codepoint "文")
assert(cursor().x > relocated.x)
demo.key(259, 1)
demo.touch_begin(68, 400)
assert(cursor().y == typed.y and rect.x == typed.x)
demo.key(259, 1)
demo.char(utf8.codepoint "文")
assert(cursor().x == second.x * 2)
demo.key(259, 1)
assert(cursor().x == scaled.x)
demo.touch_begin(400, 1200)
assert(not rect, "Tapping the field again should request a new keyboard session")
local reopened = cursor()
assert(reopened.x == first.x * 2 and reopened.y == first.y * 2)
demo.touch_begin(500, 400)
demo.char(utf8.codepoint "外")
demo.touch_begin(400, 1200)
assert(cursor().x == reopened.x, "A tap outside must stop hardware input")
demo.clipboard_pasted(("中文abc"):rep(8))
assert(cursor().x < 900)
demo.key(268, 1)
assert(cursor().x == empty.x * 2)
demo.key(262, 1)
assert(cursor().x == first.x * 2)
assert(last_x == first.x)
demo.key(269, 1)
assert(cursor().x < 900)
demo.touch_begin(500, 400)
demo.frame(1)
assert(not rect)
-- Scroll at the last complete glyph, regardless of character width.
demo.window_resize(450, 680)
for _, char in ipairs { "i", "W", "中" } do
	demo.touch_begin(300, 145) -- Clear
	demo.touch_begin(34, 600)
	demo.char(utf8.codepoint(char))
	local step = cursor().x - empty.x
	local count = (422 - empty.x - empty.width) // step
	demo.clipboard_pasted(char:rep(count))
	local filled = cursor()
	assert(filled.x == empty.x + count * step, "Unused space in the field for " .. char)
	demo.touch_begin(empty.x + step, 600)
	assert(cursor().x == empty.x + step, "Hit testing must include the scroll offset")
	demo.key(269, 1)
	demo.key(259, 1)
	assert(cursor().x == filled.x, "Deleting should refill the line from the left")
	demo.key(259, 1)
	assert(cursor().x == filled.x - step)
end
print "Android IME layout OK"
return { frame = function() app.quit() end }
