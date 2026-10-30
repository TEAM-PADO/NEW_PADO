"""Author the missing stash controls and quantity view using existing UI assets.

Run in Unreal after building PADOEditor:
  -run=pythonscript -script=<this file>
Existing destination assets are preserved so rerunning cannot reset designer edits.
The shared controls use one authored tab template, not a WBP per tab or screen.
"""
import json
import uuid
import unreal

ROOT = '/Game/PADO/UI/'
CONTROLS = ROOT + 'Inventory/WBP_StashControls'
QUANTITY = ROOT + 'Inventory/WBP_QuantityDialog'


def load(path):
    value = unreal.load_asset(path)
    assert value, 'Missing UI dependency: ' + path
    return value


def widgets(bp):
    tree = unreal.find_object(bp, 'WidgetTree')
    return tree, {w.get_name(): w for w in unreal.ObjectIterator(unreal.Widget) if w.get_outer() == tree}


def new(tree, cls, name):
    widget = unreal.new_object(cls, outer=tree, name=name)
    # Native BindWidget fields are resolved by name by the widget compiler.
    return widget


def color(value):
    return unreal.SlateColor(specified_color=value)


def text(key):
    return unreal.TextLibrary.text_from_string_table('/Game/PADO/UI/Localization/ST_Inventory.ST_Inventory', key)


def register_widget_guids(bp):
    """Keep existing widget IDs and register newly authored widgets (UE 5.8)."""
    setter = unreal.CURemoteLibrary.set_object_property_by_path
    prop = 'WidgetVariableNameToGuidMap'
    probe = json.loads(setter(bp.get_path_name(), prop, '()', True))
    assert probe.get('success'), probe
    previous = probe['previous_value']
    restored = json.loads(setter(bp.get_path_name(), prop, previous, True))
    assert restored.get('success'), restored
    _, values = widgets(bp)
    entries = []
    for name in values:
        if name in previous:
            continue
        digits = uuid.uuid4().hex
        guid = '(' + ','.join(f'{key}={int(digits[index:index + 8], 16)}' for key, index in zip('ABCD', range(0, 32, 8))) + ')'
        entries.append(f'(Key="{name}",Value={guid})' if 'Key=' in previous else f'("{name}",{guid})')
    if not entries:
        return False
    value = '(' + ','.join(filter(None, [previous[1:-1], *entries])) + ')'
    registered = json.loads(setter(bp.get_path_name(), prop, value, True))
    assert registered.get('success'), registered
    unreal.log('STASH_WIDGET_IDS_REGISTERED ' + bp.get_name() + ' ' + str(len(entries)))
    return True


def finish(bp):
    register_widget_guids(bp)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False)
    unreal.log('STASH_WIDGET_AUTHORED ' + bp.get_path_name())


def button(tree, name, text_key, compact=True):
    source = ROOT + ('NPC/WBP_NPCCompactButton' if compact else 'Settings/WBP_SettingsButton')
    value = new(tree, load(source).generated_class(), name)
    value.set_editor_property('ButtonText', text(text_key))
    return value


theme = load(ROOT + 'Theme/DA_UITheme')
surface = theme.get_editor_property('Surface')
accent = theme.get_editor_property('Accent')
foreground = theme.get_editor_property('Foreground')
muted = theme.get_editor_property('Muted')
font_size = int(theme.get_editor_property('BodyFontSize'))

if not unreal.EditorAssetLibrary.does_asset_exist(CONTROLS):
    factory = unreal.WidgetBlueprintFactory()
    factory.set_editor_property('parent_class', unreal.PDStashPageTabsWidget)
    bp = unreal.AssetToolsHelpers.get_asset_tools().create_asset('WBP_StashControls', ROOT + 'Inventory', unreal.WidgetBlueprint, factory)
    tree, _ = widgets(bp)
    root = new(tree, unreal.VerticalBox, 'StashControls')
    # The reflected RootWidget is not Python editor-visible. Narsha's documented
    # FProperty setter assigns the new root through Unreal's type-checked ImportText.
    value = root.get_class().get_path_name() + "'" + root.get_path_name() + "'"
    assigned = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(tree.get_path_name(), 'RootWidget', value))
    assert assigned.get('success'), assigned

    search_row = new(tree, unreal.HorizontalBox, 'SearchRow')
    search_row.set_visibility(unreal.SlateVisibility.COLLAPSED)
    root.add_child_to_vertical_box(search_row).set_padding(unreal.Margin(bottom=8))
    search_box = new(tree, unreal.EditableTextBox, 'SearchBox')
    search_box.set_hint_text(text('Stash.SearchHint'))
    search_style = search_box.get_editor_property('widget_style')
    for field in ['background_image_normal', 'background_image_hovered', 'background_image_focused']:
        brush = search_style.get_editor_property(field)
        brush.set_editor_property('tint_color', color(surface))
        search_style.set_editor_property(field, brush)
    search_style.set_editor_property('foreground_color', color(foreground))
    text_style = search_style.get_editor_property('text_style')
    font = text_style.get_editor_property('font')
    font.set_editor_property('size', max(12, font_size - 4))
    text_style.set_editor_property('font', font)
    search_style.set_editor_property('text_style', text_style)
    search_box.set_editor_property('widget_style', search_style)
    slot = search_row.add_child_to_horizontal_box(search_box)
    slot.set_size(unreal.SlateChildSize(size_rule=unreal.SlateSizeRule.FILL))

    count = new(tree, unreal.TextBlock, 'SearchCount')
    font = count.get_editor_property('font')
    font.set_editor_property('size', max(11, font_size - 6))
    count.set_editor_property('font', font)
    count.set_color_and_opacity(color(muted))
    slot = search_row.add_child_to_horizontal_box(count)
    slot.set_padding(unreal.Margin(left=8))
    slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    slot = search_row.add_child_to_horizontal_box(button(tree, 'SortButton', 'Stash.Sort'))
    slot.set_padding(unreal.Margin(left=8))
    slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)

    page_row = new(tree, unreal.HorizontalBox, 'PageRow')
    page_row.set_visibility(unreal.SlateVisibility.COLLAPSED)
    root.add_child_to_vertical_box(page_row)
    previous = new(tree, unreal.PDInputKeyWidget, 'PreviousHint')
    previous.set_editor_property('IconHeight', 24)
    previous.set_visibility(unreal.SlateVisibility.COLLAPSED)
    slot = page_row.add_child_to_horizontal_box(previous)
    slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    slot.set_padding(unreal.Margin(right=8))
    tabs = new(tree, unreal.HorizontalBox, 'TabRow')
    page_row.add_child_to_horizontal_box(tabs).set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    template = new(tree, unreal.PDStashPageTabButton, 'TabTemplate')
    template.set_visibility(unreal.SlateVisibility.COLLAPSED)
    style = template.get_editor_property('widget_style')
    for field, tint in [('normal', surface), ('hovered', accent), ('pressed', accent)]:
        brush = style.get_editor_property(field)
        brush.set_editor_property('tint_color', color(tint))
        style.set_editor_property(field, brush)
    template.set_editor_property('widget_style', style)
    selected = template.get_editor_property('widget_style').copy()
    brush = selected.get_editor_property('normal')
    brush.set_editor_property('tint_color', color(accent))
    selected.set_editor_property('normal', brush)
    template.set_editor_property('SelectedStyle', selected)
    label = new(tree, unreal.TextBlock, 'Text_Page')
    label.set_text(unreal.Text('1'))
    font = label.get_editor_property('font')
    font.set_editor_property('size', max(12, font_size - 4))
    label.set_editor_property('font', font)
    label.set_color_and_opacity(color(foreground))
    template.add_child(label)
    tabs.add_child_to_horizontal_box(template).set_padding(unreal.Margin(right=4))
    next_hint = new(tree, unreal.PDInputKeyWidget, 'NextHint')
    next_hint.set_editor_property('IconHeight', 24)
    next_hint.set_visibility(unreal.SlateVisibility.COLLAPSED)
    slot = page_row.add_child_to_horizontal_box(next_hint)
    slot.set_padding(unreal.Margin(left=4))
    slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)

    spacing = new(tree, unreal.Spacer, 'PageGridSpacing')
    spacing.set_size(unreal.Vector2D(0, 8))
    spacing.set_visibility(unreal.SlateVisibility.COLLAPSED)
    root.add_child_to_vertical_box(spacing)
    grid = new(tree, unreal.NamedSlot, 'GridContent')
    grid.set_visibility(unreal.SlateVisibility.COLLAPSED)
    root.add_child_to_vertical_box(grid)
    finish(bp)
else:
    unreal.log('STASH_WIDGET_PRESERVED ' + CONTROLS)

if not unreal.EditorAssetLibrary.does_asset_exist(QUANTITY):
    # Keep the existing confirm-dialog shell, title/body and common confirm/cancel buttons.
    bp = unreal.EditorAssetLibrary.duplicate_asset(ROOT + 'Common/WBP_ConfirmDialog', QUANTITY)
    tree, existing = widgets(bp)
    if 'Text_Countdown' in existing:
        existing['Text_Countdown'].set_visibility(unreal.SlateVisibility.COLLAPSED)
    row = new(tree, unreal.HorizontalBox, 'HorizontalBox_Input')
    row.add_child_to_horizontal_box(button(tree, 'Button_Decrease', 'Dialog.Decrease')).set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    size = new(tree, unreal.SizeBox, 'SizeBox_Input')
    size.set_width_override(120)
    input_box = new(tree, unreal.EditableTextBox, 'Input_Quantity')
    input_box.set_editor_property('justification', unreal.TextJustify.CENTER)
    input_style = input_box.get_editor_property('widget_style')
    input_style.set_editor_property('foreground_color', color(theme.get_editor_property('Panel')))
    input_style.set_editor_property('read_only_foreground_color', color(theme.get_editor_property('Panel')))
    input_box.set_editor_property('widget_style', input_style)
    size.add_child(input_box)
    slot = row.add_child_to_horizontal_box(size)
    slot.set_padding(unreal.Margin(left=6, right=6))
    slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    row.add_child_to_horizontal_box(button(tree, 'Button_Increase', 'Dialog.Increase')).set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    slot = row.add_child_to_horizontal_box(button(tree, 'Button_Max', 'Dialog.Max'))
    slot.set_padding(unreal.Margin(left=6))
    slot.set_vertical_alignment(unreal.VerticalAlignment.V_ALIGN_CENTER)
    column = existing['VBox_Dialog']
    buttons = existing['HBox_Buttons']
    # Keep its authored button-row slot properties when inserting the input before it.
    buttons.remove_from_parent()
    column.add_child_to_vertical_box(row).set_padding(unreal.Margin(top=14))
    slot = column.add_child_to_vertical_box(buttons)
    slot.set_padding(unreal.Margin(top=16))
    slot.set_horizontal_alignment(unreal.HorizontalAlignment.H_ALIGN_RIGHT)
    existing['Button_Confirm'].set_editor_property('ButtonText', text('Dialog.Confirm'))
    existing['Button_Cancel'].set_editor_property('ButtonText', text('Dialog.Cancel'))
    register_widget_guids(bp)
    unreal.BlueprintEditorLibrary.reparent_blueprint(bp, unreal.PDQuantityDialogWidget)
    finish(bp)
else:
    unreal.log('STASH_WIDGET_PRESERVED ' + QUANTITY)

# Repair editor IDs on an interrupted earlier run without changing authored design.
for path in (CONTROLS, QUANTITY):
    bp = load(path)
    if register_widget_guids(bp):
        finish(bp)
