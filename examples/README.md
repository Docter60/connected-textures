# Sample projects

Build them with

    cmake --build build --target examples

which writes, in `build/examples`:

- **`godot/`**: a Godot 4 project. Open it and press Play to walk over the level in
  `island.txt`, drawn with tiles made from `demo/dirt.png` and `demo/grass.png`. The
  Connected Textures editor plugin is turned on and set up: paint over `textures/grass.png`, and
  when Godot imports it the plugin makes `terrain.png` and `terrain.tres` again. (It runs the
  `ct` program; set its path in the plugin's dock if `ct` is not on your PATH.)
- **`gamemaker/terrain.yymps`**: the same level for GameMaker 2.3 or later. Make a new project,
  choose **Tools → Import Local Package**, import everything, and put `obj_terrain_demo` in the
  room. It draws the level with the tile set when the game runs.

`island.txt` holds a terrain number per map point: 0 for dirt, 1 for grass.
