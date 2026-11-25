"""Import NPC trade text and update the station screen's table reference."""
from pathlib import Path
import unreal

widget_path = '/Game/PADO/UI/NPC/WBP_NPCTrade_Station'
widget = unreal.load_asset(widget_path)
if widget is None:
    raise RuntimeError('Missing station NPC screen: ' + widget_path)
defaults = unreal.get_default_object(widget.generated_class())
if not isinstance(defaults, unreal.PDNPCTradeWidget):
    raise RuntimeError('WBP_NPCTrade_Station must inherit PDNPCTradeWidget')

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
table_path = '/Game/PADO/UI/Localization/ST_NPCTrade'
table = unreal.load_asset(table_path) if unreal.EditorAssetLibrary.does_asset_exist(table_path) else None
if table is None:
    table = asset_tools.create_asset('ST_NPCTrade', '/Game/PADO/UI/Localization',
                                     unreal.StringTable, unreal.StringTableFactory())
if table is None:
    raise RuntimeError('Could not create ST_NPCTrade')
csv_path = Path(__file__).parent / 'Localization' / 'ST_NPCTrade.csv'
if not unreal.StringTableLibrary.import_table_from_csv_file(
        unreal.StringTableLibrary.get_table_id(table), str(csv_path)):
    raise RuntimeError('Could not import ST_NPCTrade')
if not unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False):
    raise RuntimeError('Could not save ST_NPCTrade')

# A targeted default-property update; the existing WidgetTree is never replaced.
defaults.set_editor_property('trade_text_table', table)
if not unreal.EditorAssetLibrary.save_loaded_asset(widget, only_if_is_dirty=False):
    raise RuntimeError('Could not save NPC trade localization reference')
unreal.log('PADO NPC trade text and widget ready; existing layouts were preserved.')
