"""Targeted localization import; only create a widget when missing."""
from pathlib import Path
import unreal

tools = unreal.AssetToolsHelpers.get_asset_tools()
table_path = '/Game/PADO/UI/Localization/ST_NPCQuest'
table = unreal.load_asset(table_path) if unreal.EditorAssetLibrary.does_asset_exist(table_path) else None
if table is None:
    table = tools.create_asset('ST_NPCQuest', '/Game/PADO/UI/Localization', unreal.StringTable, unreal.StringTableFactory())
if not table or not unreal.StringTableLibrary.import_table_from_csv_file(
        unreal.StringTableLibrary.get_table_id(table), str(Path(__file__).parent / 'Localization' / 'ST_NPCQuest.csv')):
    raise RuntimeError('Quest localization import failed')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
path = '/Game/PADO/UI/NPC/WBP_NPCQuest'
if not unreal.EditorAssetLibrary.does_asset_exist(path):
    factory = unreal.WidgetBlueprintFactory()
    factory.set_editor_property('parent_class', unreal.PDNPCQuestWidget)
    widget = tools.create_asset('WBP_NPCQuest', '/Game/PADO/UI/NPC', unreal.WidgetBlueprint, factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(widget)
widget = unreal.load_asset(path)
unreal.get_default_object(widget.generated_class()).set_editor_property('quest_text_table', table)
if not unreal.EditorAssetLibrary.save_loaded_asset(widget, only_if_is_dirty=False):
    raise RuntimeError('Quest widget save failed')
unreal.log('PADO quest localization/widget ready')
