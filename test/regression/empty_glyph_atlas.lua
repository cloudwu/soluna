-- Run from the repository root with soluna entry=test/regression/empty_glyph_atlas.lua
local file = require "soluna.file"
local font = require "soluna.font"
local text = require "soluna.material.text"

local function check_space(layout, cp)
	local pos = layout("A" .. utf8.char(cp) .. "B")
	assert(not font.submit(), ("U+%04X dirtied the atlas"):format(cp))
	local advance = pos:cursor(2) - pos:cursor(1)
	assert(advance > 0, ("U+%04X lost its advance"):format(cp))
	return advance
end

local function test()
	font.import(assert(file.load "website/public/fonts/arial.ttf"))
	local _, layout = text.block(font.cobj(), assert(font.name "Arial"), 24)

	-- Cache both letters so only the inserted character can dirty the atlas.
	layout("AB")
	assert(font.submit(), "visible letters did not update the atlas")

	-- Arial maps both spaces to the same empty glyph.
	assert(check_space(layout, 0xA0) == check_space(layout, 0x20))

	-- A combining acute accent has zero advance but still needs a visible glyph.
	local accent = layout("A\u{0301}B")
	assert(accent:cursor(2) == accent:cursor(1))
	assert(font.submit(), "combining accent was skipped")
end

local ok, err = pcall(test)
if not ok then
	io.stderr:write(err, "\n")
	os.exit(1)
end
print("Empty glyph atlas tests passed")
