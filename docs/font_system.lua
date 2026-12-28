---@meta soluna.font.system

---系统字体模块
---System font module.
---@class soluna.font.system
local font_system = {}

---按字体族名读取系统 TTF/TTC 数据
---Reads system TTF/TTC data by family name.
---加载失败会抛出错误。尝试多个字体时可使用 pcall。
---Loading errors raise a Lua error. Use pcall when trying several families.
---@param name string 字体族名 / Font family name
---@return string? data 字体数据；wasm 未实现 / Font data, nil on wasm
function font_system.ttfdata(name)
end

return font_system
