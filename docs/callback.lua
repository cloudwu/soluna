---@meta

---游戏入口返回的 callback 表
---Callback table returned by the game entry script.
---@class Callback
local callback = {}

---每帧调用
---Called once per frame.
---@param count integer frame 计数 / Frame counter
function callback.frame(count)
end

---键盘事件
---Keyboard event.
---@param keycode integer Sokol key code / Sokol key code
---@param state integer 1 为按下，0 为释放 / 1 for key down, 0 for key up
function callback.key(keycode, state)
end

---Android 软键盘可见性或遮挡高度变化时调用。组合文字由框架处理。
---Called when the Android keyboard visibility or bottom inset changes. The framework handles composition.
---@param visible boolean 软键盘是否可见 / Whether the on-screen keyboard is visible
---@param height integer 窗口底部被遮挡的逻辑像素数，浮动键盘可为零 / Bottom inset in logical pixels, possibly zero for a floating keyboard
function callback.ime(visible, height)
end

---字符输入事件
---Text input event.
---@param codepoint integer Unicode codepoint / Unicode codepoint
function callback.char(codepoint)
end

---剪贴板粘贴事件
---Clipboard paste event.
---@param text string UTF-8 剪贴板文本 / UTF-8 clipboard text
function callback.clipboard_pasted(text)
end

---启用 `enable_dragndrop` 后，每次拖放回调一次。每次最多接收 `max_dropped_files` 个文件，默认 1。
---With `enable_dragndrop`, called once per drop with up to `max_dropped_files` files (default 1).
---路径含 `|` 时整批报错 / A path containing `|` rejects the entire drop.
---```lua
---for path in files:gmatch("[^|]+") do print(path) end
---```
---@param files string 用 `|` 分隔的 UTF-8 路径（Web 端为文件名） / Pipe-separated UTF-8 paths (filenames on Web)
function callback.files_dropped(files)
end

---鼠标按钮事件
---Mouse button event.
---@param button integer 0 左键，1 右键，2 中键 / 0 left, 1 right, 2 middle
---@param state integer 1 为按下，0 为释放 / 1 for down, 0 for up
function callback.mouse_button(button, state)
end

---鼠标移动事件
---Mouse move event.
---@param x integer 逻辑像素 X / Logical pixel X
---@param y integer 逻辑像素 Y / Logical pixel Y
function callback.mouse_move(x, y)
end

---鼠标滚轮事件
---Mouse scroll event.
---@param y integer 垂直滚动量 / Vertical scroll delta
---@param x integer 水平滚动量 / Horizontal scroll delta
function callback.mouse_scroll(y, x)
end

---其它鼠标事件
---Other mouse event.
---@param event_type integer Sokol event type / Sokol event type
function callback.mouse(event_type)
end

---触摸开始
---Touch begin event.
---@param x integer 逻辑像素 X / Logical pixel X
---@param y integer 逻辑像素 Y / Logical pixel Y
function callback.touch_begin(x, y)
end

---触摸移动
---Touch move event.
---@param x integer 逻辑像素 X / Logical pixel X
---@param y integer 逻辑像素 Y / Logical pixel Y
function callback.touch_moved(x, y)
end

---触摸结束
---Touch end event.
---@param x integer 逻辑像素 X / Logical pixel X
---@param y integer 逻辑像素 Y / Logical pixel Y
function callback.touch_end(x, y)
end

---触摸取消
---Touch cancelled event.
---@param x integer 逻辑像素 X / Logical pixel X
---@param y integer 逻辑像素 Y / Logical pixel Y
function callback.touch_cancelled(x, y)
end

---窗口尺寸变化
---Window resize event.
---@param width integer 新窗口宽度 / New window width
---@param height integer 新窗口高度 / New window height
function callback.window_resize(width, height)
end

---窗口焦点变化
---Window focus event.
---@param focused boolean true 为获得焦点，false 为失去焦点 / true for focused, false for unfocused
function callback.window_focus(focused)
end

return callback
