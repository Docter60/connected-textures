-- Connected Textures for Aseprite: makes a connected tile sheet from two open sprites with the
-- ct program (https://github.com/Docter60/connected-textures) and opens the result.
--
-- Install: Edit > Preferences > Extensions > Add Extension, and pick
-- connected-textures.aseprite-extension. Then File > Export > Connected Textures...
-- Aseprite asks once for permission to run ct.

local LAYOUTS = { "dual", "blob", "paths", "gamemaker", "gamemaker16", "rpgmaker", "rpgmaker-xp", "legacy" }

-- Quotes a path or word for the shell
local function quote(text)
  if app.fs.pathSeparator == "\\" then
    return '"' .. text .. '"'
  end
  return "'" .. text:gsub("'", "'\\''") .. "'"
end

-- Saves the first frame of a sprite, flattened, as a PNG for ct
local function exportSprite(sprite, name)
  local path = app.fs.joinPath(app.fs.tempPath, "connected-textures-" .. name .. ".png")
  local image = Image(sprite.width, sprite.height, sprite.colorMode)
  image:drawSprite(sprite, 1)
  if sprite.colorMode == ColorMode.INDEXED then
    -- Indexed images need the sprite's palette to be saved in colour
    local rgb = Image(sprite.width, sprite.height, ColorMode.RGB)
    local palette = sprite.palettes[1]
    for pixel in image:pixels() do
      local color = palette:getColor(pixel())
      rgb:drawPixel(pixel.x, pixel.y, app.pixelColor.rgba(color.red, color.green, color.blue, color.alpha))
    end
    image = rgb
  end
  image:saveAs(path)
  return path
end

local function show(plugin)
  local sprites, names = {}, {}
  for i, sprite in ipairs(app.sprites) do
    sprites[i] = sprite
    names[i] = i .. ": " .. app.fs.fileTitle(sprite.filename)
  end
  if #sprites < 2 then
    app.alert { title = "Connected Textures", text = "Open the top and the bottom texture as two sprites first." }
    return
  end

  local dialog = Dialog("Connected Textures")
  dialog:combobox { id = "top", label = "Top texture", options = names, option = names[1] }
  dialog:combobox { id = "bottom", label = "Bottom texture", options = names, option = names[2] }
  dialog:combobox { id = "layout", label = "Layout", options = LAYOUTS, option = plugin.preferences.layout or "dual" }
  dialog:number { id = "variants", label = "Variants", text = tostring(plugin.preferences.variants or 1), decimals = 0 }
  dialog:entry { id = "seed", label = "Seed", text = "" }
  dialog:entry { id = "more", label = "More options", text = plugin.preferences.more or "" }
  dialog:file { id = "output", label = "Save sheet as", save = true, filetypes = { "png" },
                filename = plugin.preferences.output or app.fs.joinPath(app.fs.userDocsPath, "tiles.png") }
  dialog:entry { id = "program", label = "ct program", text = plugin.preferences.program or "ct" }
  dialog:button { id = "ok", text = "Generate", focus = true }
  dialog:button { id = "cancel", text = "Cancel" }
  dialog:show()

  local data = dialog.data
  if not data.ok then
    return
  end
  local function spriteFor(option)
    for i, name in ipairs(names) do
      if name == option then
        return sprites[i]
      end
    end
  end
  local top, bottom = spriteFor(data.top), spriteFor(data.bottom)
  if top == bottom then
    app.alert { title = "Connected Textures", text = "Pick two different sprites." }
    return
  end
  if top.width ~= bottom.width or top.height ~= bottom.height then
    app.alert { title = "Connected Textures", text = "The two sprites must be the same size." }
    return
  end
  plugin.preferences.layout = data.layout
  plugin.preferences.variants = data.variants
  plugin.preferences.more = data.more
  plugin.preferences.output = data.output
  plugin.preferences.program = data.program

  local command = quote(data.program) .. " -t " .. quote(exportSprite(top, "top")) ..
                  " -b " .. quote(exportSprite(bottom, "bottom")) .. " -o " .. quote(data.output) ..
                  " --layout " .. data.layout .. " --variants " .. math.max(1, math.floor(data.variants))
  if data.seed ~= "" then
    command = command .. " --seed " .. data.seed
  end
  if data.more ~= "" then
    command = command .. " " .. data.more
  end
  if app.fs.pathSeparator == "\\" then
    command = '"' .. command .. '"' -- cmd.exe drops the outer quotes
  end
  local ok = os.execute(command)
  if not ok then
    app.alert { title = "Connected Textures", text = { "ct did not succeed. The command was:", command } }
    return
  end
  app.open(data.output)
end

function init(plugin)
  plugin:newCommand {
    id = "ConnectedTextures",
    title = "Connected Textures...",
    group = "file_export",
    onclick = function() show(plugin) end,
  }
end

function exit(plugin)
end
