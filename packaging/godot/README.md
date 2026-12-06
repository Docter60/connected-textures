# Godot editor plugin

A dock that makes tile sheets and Godot TileSets from your textures with the `ct` program, and
makes them again when the textures change.

**Install:** copy `addons/connected_textures` into your project's `addons` folder (or unpack
`connected-textures-godot-addon.zip`, built with `cmake --build build --target godot_addon`),
then turn it on under **Project → Project Settings → Plugins**. It needs Godot 4.2 or later and
the `ct` program: on the PATH, or set **Program** at the bottom of the dock.

**Use:** in the Connected Textures dock, press **New**, add two or more textures of the same size
(lowest terrain first), and press **Generate**. The sheet and TileSet go in the folder shown
(`res://tiles` at first) as `<name>.png` and `<name>.tres`; give the TileSet to a TileMapLayer and
paint with its terrains. Settings take the same `key = value` lines as a settings file, for
example `normal-map = 1` for a normal map the TileSet lights with.

With **Update when the textures change**, a set is made again whenever Godot imports one of its
textures, for example after you save it from your image editor. The sets are kept in
`res://connected_textures.cfg`, so they go with the project.
