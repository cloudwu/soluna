---@meta soluna.app

---输入法候选窗口矩形
---IME candidate window rectangle.
---@class soluna.app.ImeRect
---@field x number 左上角 X / Left coordinate
---@field y number 左上角 Y / Top coordinate
---@field width number 宽度 / Width
---@field height number 高度 / Height
---@field text_color? integer 文本 ARGB 颜色；alpha 为 0 时补为 0xff / Text color in ARGB; alpha 0 is promoted to 0xff

---应用控制模块
---Application control module.
---@class soluna.app
local app = {}

---@alias soluna.app.MouseCursor
---| '"default"'
---| '"arrow"'
---| '"ibeam"'
---| '"crosshair"'
---| '"pointing_hand"'
---| '"resize_ew"'
---| '"resize_ns"'
---| '"resize_nwse"'
---| '"resize_nesw"'
---| '"resize_all"'
---| '"not_allowed"'

---请求应用优雅退出
---Requests graceful application quit.
function app.quit()
end

---设置系统鼠标光标样式；nil 恢复默认样式。
---Sets the system mouse cursor; nil restores the default cursor.
---@param cursor? soluna.app.MouseCursor
function app.set_mouse_cursor(cursor)
end

---设置输入法字体
---Sets the IME font face and pixel size.
---Android 组合文字的字号使用逻辑像素 / Android uses logical pixels for the preedit font size.
---@overload fun()
---@overload fun(font_size: number)
---@param font_name? string 字体名；nil 表示平台默认字体 / Font face; nil uses platform default
---@param font_size number 字体像素大小 / Font size in pixels
function app.set_ime_font(font_name, font_size)
end

---设置输入法候选窗口矩形
---Sets the IME candidate window rectangle.
---Android 在光标旁的独立浮窗中显示组合文字。首次设置时打开软键盘，清除时关闭。
---On Android a separate popup displays composing text near the caret. Setting the first rectangle opens the keyboard, clearing it hides it.
---Android 仅在组合完成后通过 char 逐码点提交文字，插入位置由应用管理。
---Android delivers committed text through char, one code point at a time. The app controls the insertion point.
---Android 单次最多删除 256 个码点。按 UTF-16 计数时，光标任一侧超过一个单元的删除请求会被拒绝。
---Android accepts up to 256 code points per deletion, or at most one UTF-16 unit on each side of the caret for unit-based requests.
---@param rect? soluna.app.ImeRect nil 会清除矩形 / nil clears the rectangle
function app.set_ime_rect(rect)
end

---写入系统剪贴板文本
---Writes text to the system clipboard.
---Android 启用剪贴板时，文本不能含 NUL，包含终止符的字节数不能超过 clipboard_size。
---With the Android clipboard enabled, text must contain no NUL and fit in clipboard_size bytes including the terminator.
---@param text string UTF-8 文本 / UTF-8 text
function app.set_clipboard_text(text)
end

return app
