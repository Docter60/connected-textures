@tool
extends EditorPlugin
## Adds the Connected Textures dock (dock.gd) to the editor.

var dock: Control


func _enter_tree() -> void:
	dock = preload("dock.gd").new()
	dock.name = "Connected Textures"
	add_control_to_dock(DOCK_SLOT_RIGHT_UL, dock)


func _exit_tree() -> void:
	if dock:
		remove_control_from_docks(dock)
		dock.queue_free()
		dock = null
