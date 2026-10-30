"""Create explicit inventory presentations, then consolidate the six duplicate WBPs.

Run in Unreal with -ExecutePythonScript=<this file> -InventoryMigration=prepare.
After validating both screens, run again with -InventoryMigration=consolidate.
The prepare phase copies exact authored differences before any consolidation.
Redirectors are retained for references outside the UI folders.
"""
import json
import re
from pathlib import Path
import unreal

ROOT = '/Game/PADO/UI'
MAIN_PATH = ROOT + '/Inventory/DA_InventoryPresentation'
TRADE_PATH = ROOT + '/NPC/DA_TradeInventoryPresentation'
PARTS = {
    'InventorySection': ('SectionClass', 'PDInventorySectionWidget'),
    'InventorySlotGrid': ('GridClass', 'PDInventorySlotGridWidget'),
    'InventoryCell': ('CellClass', 'PDInventoryCellWidget'),
    'InventoryItem': ('ItemClass', 'PDInventoryItemWidget'),
    'ItemActionMenu': ('ActionMenuClass', 'PDItemActionMenuWidget'),
    'ItemTooltip': ('TooltipClass', 'PDItemTooltipWidget'),
}
PHASE = re.search(r'-InventoryMigration=(\w+)', unreal.SystemLibrary.get_command_line())
PHASE = PHASE.group(1).lower() if PHASE else 'prepare'
assert PHASE in ('prepare', 'consolidate'), PHASE
tools = unreal.AssetToolsHelpers.get_asset_tools()
output = Path(unreal.Paths.project_saved_dir()) / 'UIStyleAudit/2026-10-30/InventoryRefactor'
output.mkdir(parents=True, exist_ok=True)


def asset(path):
    result = unreal.load_asset(path)
    assert result, 'Missing asset: ' + path
    return result


def profile(path):
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return asset(path)
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.PDInventoryPresentation)
    folder, name = path.rsplit('/', 1)
    result = tools.create_asset(name, folder, unreal.PDInventoryPresentation, factory)
    assert result, path
    return result


def save(value):
    assert unreal.EditorAssetLibrary.save_loaded_asset(value, only_if_is_dirty=False), value.get_path_name()


def widgets(bp):
    tree = unreal.find_object(bp, 'WidgetTree')
    assert tree, bp.get_path_name()
    return {w.get_name(): w for w in unreal.ObjectIterator(unreal.Widget) if w.get_outer() == tree}


def text(value):
    return value.export_text() if hasattr(value, 'export_text') else str(value)


main, trade = profile(MAIN_PATH), profile(TRADE_PATH)
if PHASE == 'prepare':
    settings = {
        'bPreserveAuthoredLayout': False, 'CellSize': 96.0, 'GridColumns': 5,
        'ItemGap': 6.0, 'EmptyCellGap': 6.0, 'SectionSpacing': 8.0,
        'bFitStashColumnsToWidth': False, 'StashMinColumns': 5, 'StashMaxColumns': 5,
        'bCompactText': False, 'bTintTooltipNameByItemType': False,
        'bShowItemOutlineStates': True, 'bUseHSVSelectionTint': False, 'SelectedTintBlend': 0.12,
        'ThemeOverride': asset(ROOT + '/Theme/DA_InventoryTheme'),
    }
    for key, value in settings.items():
        trade.set_editor_property(key, value)
    appearances, differences = [], []
    for name, (field, native) in PARTS.items():
        original = asset(ROOT + '/Inventory/WBP_' + name)
        variant = asset(ROOT + '/NPC/InventoryShared/WBP_' + name)
        assert original != variant, 'Already consolidated; do not regenerate styles from redirectors.'
        main.set_editor_property(field, original.generated_class())
        trade.set_editor_property(field, variant.generated_class())
        original_widgets, variant_widgets = widgets(original), widgets(variant)
        assert set(original_widgets) == set(variant_widgets), 'Topology changed: ' + name
        group = unreal.PDInventoryPartAppearance()
        group.set_editor_property('WidgetClass', unreal.load_class(None, '/Script/PADO.' + native))
        overrides = []
        for widget_name, source in variant_widgets.items():
            target = original_widgets[widget_name]
            assert source.get_class().get_name() == target.get_class().get_name(), widget_name
            values = []
            if isinstance(source, unreal.TextBlock):
                values += [('font', 'bOverrideFont', 'Font'), ('color_and_opacity', 'bOverrideTextColor', 'TextColor')]
            if isinstance(source, unreal.Border):
                values += [('background', 'bOverrideBrush', 'Brush'), ('brush_color', 'bOverrideBrushColor', 'BrushColor')]
            style = unreal.PDInventoryWidgetAppearance()
            style.set_editor_property('WidgetName', widget_name)
            changed = []
            for prop, enabled, destination in values:
                value = source.get_editor_property(prop)
                if text(value) == text(target.get_editor_property(prop)):
                    continue
                style.set_editor_property(enabled, True)
                style.set_editor_property(destination, value)
                changed.append(prop)
            if changed:
                overrides.append(style)
                differences.append({'part': name, 'widget': widget_name, 'properties': changed})
        if overrides:
            group.set_editor_property('Widgets', overrides)
            appearances.append(group)
        # Transitional assets also remain correct when opened on their own before consolidation.
        unreal.get_default_object(variant.generated_class()).set_editor_property('InventoryPresentation', trade)
        save(variant)
    trade.set_editor_property('Appearance', appearances)
    save(main)
    save(trade)
    (output / 'migrated_style_differences.json').write_text(json.dumps(differences, ensure_ascii=False, indent=2), encoding='utf-8')
    unreal.log('INVENTORY_PRESENTATIONS_PREPARED ' + str(len(differences)) + ' authored widget variants')
else:
    assert len(trade.get_editor_property('Appearance')) == 5, 'Prepare and verify styles before consolidation.'
    pairs = []
    for name, (field, _) in PARTS.items():
        target = asset(ROOT + '/Inventory/WBP_' + name)
        source = asset(ROOT + '/NPC/InventoryShared/WBP_' + name)
        main.set_editor_property(field, target.generated_class())
        trade.set_editor_property(field, target.generated_class())
        if source != target:
            pairs.append((target, source))
    save(main)
    save(trade)
    # Load all UI referencers so consolidation can replace their class/template references as well.
    for path in unreal.EditorAssetLibrary.list_assets(ROOT, recursive=True, include_folder=False):
        unreal.load_asset(path)
    for target, source in pairs:
        old_path = source.get_path_name()
        assert unreal.EditorAssetLibrary.consolidate_assets(target, [source]), old_path
        unreal.log('INVENTORY_WBP_CONSOLIDATED ' + old_path + ' -> ' + target.get_path_name())
    assert unreal.EditorAssetLibrary.save_directory(ROOT, only_if_is_dirty=True, recursive=True)
    unreal.log('INVENTORY_CONSOLIDATION_COMPLETE ' + str(len(pairs)))

# The shop offer embedded the original item WBP even before this migration.
# Preserve that authored preview variant explicitly instead of inferring it from its old folder.
shop = asset(ROOT + '/NPC/WBP_NPCTradeItem')
preview = widgets(shop).get('ItemVisual')
assert isinstance(preview, unreal.PDInventoryItemWidget), 'Shop ItemVisual is missing.'
if preview.get_editor_property('InventoryPresentation') != main:
    preview.set_editor_property('InventoryPresentation', main)
    unreal.BlueprintEditorLibrary.compile_blueprint(shop)
    save(shop)
unreal.log('INVENTORY_SHOP_PREVIEW_MAIN_PRESENTATION_PRESERVED')
