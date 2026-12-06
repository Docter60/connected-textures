@tool
extends VBoxContainer
## The Connected Textures dock: tile sets made from textures by the ct program.
##
## Each set has its textures (lowest terrain first), a layout and settings, and a folder for the
## sheet (<name>.png) and Godot TileSet (<name>.tres). The sets are kept in
## res://connected_textures.cfg, so they travel with the project. With "Update when the textures
## change", a set is made again whenever Godot reimports one of its textures.

const CONFIG_PATH := "res://connected_textures.cfg"
const PROGRAM_SETTING := "connected_textures/program"
const LAYOUTS := [
	["dual", "Dual grid: corners (16 tiles a terrain pair)"],
	["blob", "Blob: 47 tiles"],
	["paths", "Paths and rivers"],
	["gamemaker16", "16-tile corners (GameMaker order)"],
	["legacy", "Legacy 5×3 sheet"],
]

var sets := {}          # name -> Dictionary (see _new_set)
var current := ""       # the set shown
var pending := {}       # names of sets to make again, after a short wait
var loading := false    # filling the controls from a set, not the user changing them

var set_list: OptionButton
var name_edit: LineEdit
var texture_list: ItemList
var layout_option: OptionButton
var variants_spin: SpinBox
var seed_spin: SpinBox
var isometric_check: CheckBox
var settings_edit: TextEdit
var folder_edit: LineEdit
var auto_check: CheckBox
var program_edit: LineEdit
var status_label: Label
var texture_dialog: EditorFileDialog
var folder_dialog: EditorFileDialog
var program_dialog: EditorFileDialog
var wait_timer: Timer


func _ready() -> void:
	_build()
	_load_config()
	var filesystem := EditorInterface.get_resource_filesystem()
	if not filesystem.resources_reimported.is_connected(_on_resources_reimported):
		filesystem.resources_reimported.connect(_on_resources_reimported)


func _exit_tree() -> void:
	var filesystem := EditorInterface.get_resource_filesystem()
	if filesystem and filesystem.resources_reimported.is_connected(_on_resources_reimported):
		filesystem.resources_reimported.disconnect(_on_resources_reimported)


# ---- The controls ----

func _row(children: Array) -> HBoxContainer:
	var row := HBoxContainer.new()
	for child in children:
		row.add_child(child)
	add_child(row)
	return row


func _label(text: String) -> Label:
	var label := Label.new()
	label.text = text
	return label


func _button(text: String, tooltip: String, pressed: Callable) -> Button:
	var button := Button.new()
	button.text = text
	button.tooltip_text = tooltip
	button.pressed.connect(pressed)
	return button


func _build() -> void:
	set_list = OptionButton.new()
	set_list.size_flags_horizontal = SIZE_EXPAND_FILL
	set_list.tooltip_text = "The tile set to show"
	set_list.item_selected.connect(func(index: int) -> void: _show_set(set_list.get_item_text(index)))
	_row([set_list, _button("New", "A new tile set", _on_new), _button("Remove", "Forget this tile set (its files stay)", _on_remove)])

	name_edit = LineEdit.new()
	name_edit.size_flags_horizontal = SIZE_EXPAND_FILL
	name_edit.tooltip_text = "The name of the sheet and TileSet files"
	name_edit.text_submitted.connect(func(_text: String) -> void: _rename())
	name_edit.focus_exited.connect(_rename)
	_row([_label("Name"), name_edit])

	add_child(_label("Textures, lowest terrain first"))
	texture_list = ItemList.new()
	texture_list.custom_minimum_size = Vector2(0, 110)
	texture_list.select_mode = ItemList.SELECT_SINGLE
	texture_list.fixed_icon_size = Vector2i(32, 32)
	add_child(texture_list)
	_row([
		_button("Add…", "Add textures of the same size", func() -> void: texture_dialog.popup_centered_ratio(0.6)),
		_button("Up", "Draw it under the terrains after it", func() -> void: _move_texture(-1)),
		_button("Down", "Draw it over the terrains before it", func() -> void: _move_texture(1)),
		_button("Remove", "Remove the selected texture", _remove_texture),
	])

	layout_option = OptionButton.new()
	for layout in LAYOUTS:
		layout_option.add_item(layout[1])
	layout_option.item_selected.connect(func(_index: int) -> void: _changed())
	layout_option.size_flags_horizontal = SIZE_EXPAND_FILL
	_row([_label("Layout"), layout_option])

	variants_spin = SpinBox.new()
	variants_spin.min_value = 1
	variants_spin.max_value = 16
	variants_spin.tooltip_text = "Versions of every tile, to hide repetition"
	variants_spin.value_changed.connect(func(_value: float) -> void: _changed())
	seed_spin = SpinBox.new()
	seed_spin.min_value = 0
	seed_spin.max_value = 2147483647
	seed_spin.value_changed.connect(func(_value: float) -> void: _changed())
	_row([_label("Variants"), variants_spin, _label("Seed"), seed_spin,
		_button("New seed", "A new random seed", func() -> void: seed_spin.value = randi() % 1000000000)])

	isometric_check = CheckBox.new()
	isometric_check.text = "Isometric (diamond) tiles"
	isometric_check.toggled.connect(func(_on: bool) -> void: _changed())
	add_child(isometric_check)

	add_child(_label("Settings, one \"key = value\" a line"))
	settings_edit = TextEdit.new()
	settings_edit.custom_minimum_size = Vector2(0, 80)
	settings_edit.placeholder_text = "blend = 0.1\nnormal-map = 1"
	settings_edit.focus_exited.connect(_changed)
	add_child(settings_edit)

	folder_edit = LineEdit.new()
	folder_edit.size_flags_horizontal = SIZE_EXPAND_FILL
	folder_edit.tooltip_text = "Where the sheet and TileSet go"
	folder_edit.text_submitted.connect(func(_text: String) -> void: _changed())
	folder_edit.focus_exited.connect(_changed)
	_row([_label("Folder"), folder_edit, _button("…", "Choose the folder", func() -> void: folder_dialog.popup_centered_ratio(0.6))])

	auto_check = CheckBox.new()
	auto_check.text = "Update when the textures change"
	auto_check.toggled.connect(func(_on: bool) -> void: _changed())
	add_child(auto_check)

	var generate := _button("Generate", "Make the sheet and TileSet now", func() -> void: _generate(current))
	generate.size_flags_horizontal = SIZE_EXPAND_FILL
	_row([generate])

	status_label = Label.new()
	status_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	status_label.custom_minimum_size = Vector2(0, 40)
	add_child(status_label)

	add_child(HSeparator.new())
	program_edit = LineEdit.new()
	program_edit.size_flags_horizontal = SIZE_EXPAND_FILL
	program_edit.tooltip_text = "The ct program: a path, or \"ct\" if it is on the PATH"
	program_edit.text = _program()
	program_edit.text_changed.connect(func(text: String) -> void:
		EditorInterface.get_editor_settings().set_setting(PROGRAM_SETTING, text))
	_row([_label("Program"), program_edit, _button("…", "Find the ct program", func() -> void: program_dialog.popup_centered_ratio(0.6))])

	texture_dialog = EditorFileDialog.new()
	texture_dialog.file_mode = EditorFileDialog.FILE_MODE_OPEN_FILES
	texture_dialog.access = EditorFileDialog.ACCESS_RESOURCES
	texture_dialog.add_filter("*.png, *.jpg, *.jpeg, *.webp, *.tga, *.bmp", "Images")
	texture_dialog.files_selected.connect(_add_textures)
	add_child(texture_dialog)

	folder_dialog = EditorFileDialog.new()
	folder_dialog.file_mode = EditorFileDialog.FILE_MODE_OPEN_DIR
	folder_dialog.access = EditorFileDialog.ACCESS_RESOURCES
	folder_dialog.dir_selected.connect(func(dir: String) -> void:
		folder_edit.text = dir
		_changed())
	add_child(folder_dialog)

	program_dialog = EditorFileDialog.new()
	program_dialog.file_mode = EditorFileDialog.FILE_MODE_OPEN_FILE
	program_dialog.access = EditorFileDialog.ACCESS_FILESYSTEM
	program_dialog.file_selected.connect(func(path: String) -> void:
		program_edit.text = path
		EditorInterface.get_editor_settings().set_setting(PROGRAM_SETTING, path))
	add_child(program_dialog)

	wait_timer = Timer.new()
	wait_timer.one_shot = true
	wait_timer.wait_time = 0.5
	wait_timer.timeout.connect(_generate_pending)
	add_child(wait_timer)


func _program() -> String:
	var settings := EditorInterface.get_editor_settings()
	if settings.has_setting(PROGRAM_SETTING) and str(settings.get_setting(PROGRAM_SETTING)) != "":
		return str(settings.get_setting(PROGRAM_SETTING))
	return "ct.exe" if OS.get_name() == "Windows" else "ct"


func _status(text: String) -> void:
	status_label.text = text


# ---- Sets ----

func _new_set() -> Dictionary:
	return {
		"textures": [],
		"layout": "dual",
		"variants": 1,
		"seed": 1,
		"isometric": false,
		"settings": "",
		"folder": "res://tiles",
		"auto": true,
	}


func _on_new() -> void:
	var key := "terrain"
	var n := 2
	while sets.has(key):
		key = "terrain%d" % n
		n += 1
	sets[key] = _new_set()
	_save_config()
	_show_set(key)


func _on_remove() -> void:
	if current == "":
		return
	sets.erase(current)
	_save_config()
	_show_set(sets.keys()[0] if sets.size() > 0 else "")


func _rename() -> void:
	var key := name_edit.text.strip_edges().validate_filename()
	if current == "" or key == "" or key == current:
		name_edit.text = current
		return
	if sets.has(key):
		_status("There is a tile set called %s already." % key)
		name_edit.text = current
		return
	sets[key] = sets[current]
	sets.erase(current)
	_save_config()
	_show_set(key)


func _show_set(key: String) -> void:
	current = key
	loading = true
	set_list.clear()
	var names := sets.keys()
	names.sort()
	for i in names.size():
		set_list.add_item(names[i])
		if names[i] == key:
			set_list.select(i)
	var s: Dictionary = sets.get(key, _new_set())
	name_edit.text = key
	texture_list.clear()
	for path in s.textures:
		var icon: Texture2D = load(path) if ResourceLoader.exists(path) else null
		texture_list.add_item(path.get_file(), icon)
		texture_list.set_item_tooltip(texture_list.item_count - 1, path)
	for i in LAYOUTS.size():
		if LAYOUTS[i][0] == s.layout:
			layout_option.select(i)
	variants_spin.value = s.variants
	seed_spin.value = s.seed
	isometric_check.button_pressed = s.isometric
	settings_edit.text = s.settings
	folder_edit.text = s.folder
	auto_check.button_pressed = s.auto
	for control in [name_edit, texture_list, layout_option, variants_spin, seed_spin, isometric_check, settings_edit,
			folder_edit, auto_check]:
		control.visible = key != ""
	loading = false
	if key == "":
		_status("Press New to make a tile set from your textures.")


## Reads the controls into the set shown
func _changed() -> void:
	if loading or current == "":
		return
	var s: Dictionary = sets[current]
	s.layout = LAYOUTS[max(layout_option.selected, 0)][0]
	s.variants = int(variants_spin.value)
	s.seed = int(seed_spin.value)
	s.isometric = isometric_check.button_pressed
	s.settings = settings_edit.text
	s.folder = folder_edit.text.strip_edges() if folder_edit.text.strip_edges() != "" else "res://tiles"
	s.auto = auto_check.button_pressed
	_save_config()


func _add_textures(paths: PackedStringArray) -> void:
	if current == "":
		_on_new()
	var textures: Array = sets[current].textures
	for path in paths:
		textures.append(path)
	sets[current].textures = textures
	_save_config()
	_show_set(current)


func _move_texture(step: int) -> void:
	var selected := texture_list.get_selected_items()
	if current == "" or selected.is_empty():
		return
	var textures: Array = sets[current].textures
	var i: int = selected[0]
	var j := i + step
	if j < 0 or j >= textures.size():
		return
	var moved: String = textures[i]
	textures[i] = textures[j]
	textures[j] = moved
	sets[current].textures = textures
	_save_config()
	_show_set(current)
	texture_list.select(j)


func _remove_texture() -> void:
	var selected := texture_list.get_selected_items()
	if current == "" or selected.is_empty():
		return
	var textures: Array = sets[current].textures
	textures.remove_at(selected[0])
	sets[current].textures = textures
	_save_config()
	_show_set(current)


func _load_config() -> void:
	var config := ConfigFile.new()
	if config.load(CONFIG_PATH) == OK:
		for section in config.get_sections():
			if not section.begins_with("set "):
				continue
			var s := _new_set()
			for key in s.keys():
				s[key] = config.get_value(section, key, s[key])
			s.textures = Array(s.textures)
			sets[section.substr(4)] = s
	var names := sets.keys()
	names.sort()
	_show_set(names[0] if names.size() > 0 else "")


func _save_config() -> void:
	var config := ConfigFile.new()
	for set_key in sets:
		for key in sets[set_key]:
			config.set_value("set " + set_key, key, sets[set_key][key])
	config.save(CONFIG_PATH)


# ---- Making the files ----

func _on_resources_reimported(resources: PackedStringArray) -> void:
	for key in sets:
		var s: Dictionary = sets[key]
		if not s.auto:
			continue
		for path in resources:
			if s.textures.has(path):
				pending[key] = true
	if not pending.is_empty():
		wait_timer.start()


func _generate_pending() -> void:
	var names := pending.keys()
	pending.clear()
	for key in names:
		if sets.has(key):
			_generate(key)


## Runs ct for a set; true if it made the files
func _generate(key: String) -> bool:
	if key == "" or not sets.has(key):
		_status("Press New to make a tile set first.")
		return false
	_changed()
	var s: Dictionary = sets[key]
	if s.textures.size() < 2:
		_status("Add two or more textures of the same size.")
		return false
	var folder: String = s.folder
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(folder))
	var sheet := folder.path_join(key + ".png")
	var tile_set := folder.path_join(key + ".tres")
	var arguments := PackedStringArray()
	for path in s.textures:
		arguments.append_array(["--terrain", ProjectSettings.globalize_path(path)])
	arguments.append_array(["-o", ProjectSettings.globalize_path(sheet), "--layout", s.layout,
		"--variants", str(s.variants), "--seed", str(s.seed), "--godot", ProjectSettings.globalize_path(tile_set)])
	if s.isometric:
		arguments.append("--isometric")
	if str(s.settings).strip_edges() != "":
		var settings_path := "user://connected_textures_%s.txt" % key
		var file := FileAccess.open(settings_path, FileAccess.WRITE)
		file.store_string(s.settings)
		file.close()
		arguments.append_array(["--settings", ProjectSettings.globalize_path(settings_path)])
	var output := []
	var code := OS.execute(_program(), arguments, output, true)
	var text := "\n".join(PackedStringArray(output)).strip_edges()
	if code != 0:
		if code == -1:
			_status("Could not run %s. Set Program to the ct program's path." % _program())
		else:
			_status("%s: %s" % [key, text.get_slice("\n", 0) if text.begins_with("Error") else text])
		push_warning("Connected Textures: %s" % text)
		return false
	_status("Made %s and %s." % [sheet, tile_set])
	# Godot imports the new sheet, and loads the TileSet again
	EditorInterface.get_resource_filesystem().scan()
	return true
