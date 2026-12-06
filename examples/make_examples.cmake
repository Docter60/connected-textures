# Writes the sample projects (cmake --build build --target examples):
#   <OUT>/godot      a Godot 4 project showing a level, with the editor plugin turned on and set
#                    up, so changing a texture in textures/ makes the tiles again
#   <OUT>/gamemaker  a GameMaker local package of the same level, to import into a project
# Run as cmake -DCT=<ct program> -DSRC=<source folder> -DOUT=<folder> -P make_examples.cmake
cmake_minimum_required(VERSION 3.16)

set(godot "${OUT}/godot")
set(gamemaker "${OUT}/gamemaker")
file(REMOVE_RECURSE "${godot}" "${gamemaker}")
file(MAKE_DIRECTORY "${godot}/textures" "${gamemaker}")

# The textures go in the project, where the plugin finds them
file(COPY "${SRC}/demo/dirt.png" "${SRC}/demo/grass.png" DESTINATION "${godot}/textures")
set(terrains --terrain "${godot}/textures/dirt.png" --terrain "${godot}/textures/grass.png")

execute_process(COMMAND "${CT}" ${terrains} -o "${OUT}/terrain.png" --seed 1 --level "${SRC}/examples/island.txt"
                        --godot-project "${godot}" --gamemaker-package "${gamemaker}/terrain.yymps"
                RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "ct failed")
endif()
file(REMOVE "${OUT}/terrain.png")

# The editor plugin, turned on, with the tile set it makes again when the textures change
file(COPY "${SRC}/packaging/godot/addons" DESTINATION "${godot}")
file(APPEND "${godot}/project.godot"
     "\n[editor_plugins]\n\nenabled=PackedStringArray(\"res://addons/connected_textures/plugin.cfg\")\n")
file(WRITE "${godot}/connected_textures.cfg"
     "[set terrain]\n\n"
     "textures=[\"res://textures/dirt.png\", \"res://textures/grass.png\"]\n"
     "layout=\"dual\"\nvariants=1\nseed=1\nisometric=false\nsettings=\"\"\nfolder=\"res://\"\nauto=true\n")
message(STATUS "Wrote the sample projects in ${OUT}")
