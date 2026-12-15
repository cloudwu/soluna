---@meta soluna.material.shape

---shape material 模块
---Shape material module.
---@class soluna.material.shape
local matshape = {}

---单个绘制实例的字节数。
---Bytes per draw instance.
---@type integer
matshape.instance_size = 0

---单个 GPU 顶点的字节数，用于计算缓冲区容量。
---Bytes per GPU vertex, used to size the shape buffer.
---@type integer
matshape.vertex_size = 0

---创建形状绘制命令
---Creates a shape drawing command.
---@param id integer `soluna.load_shapes` 返回的 id / Shape id returned by `soluna.load_shapes`
---@param color integer ARGB 颜色，alpha 为 0 时补为 0xff / ARGB color; alpha 0 is promoted to 0xff
---@return userdata command 可传给 `batch:add` 的 command / Command for `batch:add`
function matshape.shape(id, color)
end

return matshape
