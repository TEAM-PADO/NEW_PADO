"""Explicit one-time migration for the reviewed, backed-up adapter BPs.

Run after building PADOEditor and restarting it. Call flatten(path) one asset at
a time, then consolidate() once math parity and Blueprint compilation pass.
The original math baseline and Saved/TPSMigration/InheritanceConsolidation/Before
must exist. This script preserves the existing production player/game mode.
"""
import json
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
if ROOT != Path(__file__).resolve().parents[1]:
    raise RuntimeError('Migration belongs to a different project')
FOLDER = ROOT / 'Saved/TPSMigration/InheritanceConsolidation'
OLD_ANIM = '/Game/PADO/GASP/Blueprints/SandboxCharacter_CMC_ABP'
ANIM = '/Game/PADO/GASP/TPS/Animation/ABP_TPSPlayer'
FINAL_ANIM = '/Game/PADO/Player/ABP_PADOPlayer'
PLAYER = '/Game/PADO/Player/BP_PADOPlayer'
OLD_PLAYER = '/Game/PADO/GASP/TPS/Blueprints/BP_TPSPlayer'
MODE = '/Game/PADO/Player/BP_PADOGameMode'
OLD_MODE = '/Game/PADO/GASP/TPS/Blueprints/BP_TPSGameMode'


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def flatten(path):
    require((FOLDER / 'Before/Content' / (path.removeprefix('/Game/') + '.uasset')).is_file(), 'Missing original asset backup')
    bp = unreal.load_asset(path)
    if path == MODE:
        # The inspected game mode has only default scene roots and parent-call
        # stubs. Unreal's reparent operation retains that component template.
        names = ['default_pawn_class', 'player_controller_class', 'game_state_class', 'player_state_class', 'hud_class',
                 'spectator_class', 'game_session_class', 'start_players_as_spectators', 'use_seamless_travel', 'pauseable']
        cdo = unreal.get_default_object(bp.generated_class())
        defaults = {name: cdo.get_editor_property(name) for name in names}
        unreal.BlueprintEditorLibrary.reparent_blueprint(bp, unreal.GameModeBase.static_class())
        require(bp.get_blueprint_parent_class() == unreal.GameModeBase.static_class(), 'Game mode reparent failed')
        cdo = unreal.get_default_object(bp.generated_class())
        for name, value in defaults.items():
            cdo.set_editor_property(name, value)
        result = 'Reparented existing BP_PADOGameMode directly to GameModeBase; preserved 10 effective game mode defaults and its scene root.'
    else:
        result = (unreal.TPSPortLocomotionLibrary.merge_animation_adapter_defaults(bp)
                  if path == ANIM else unreal.TPSPortLocomotionLibrary.flatten_blueprint_parent(bp))
    require(result is not None, 'Flatten failed; inspect TPS inheritance consolidation in editor log')
    require(unreal.BlueprintEditorLibrary.compile_blueprint(bp) is True, 'Recompile failed: ' + path)
    require('UP_TO_DATE' in str(bp.get_editor_property('status')), 'Blueprint has compiler warnings/errors: ' + path)
    (FOLDER / (path.rsplit('/', 1)[1] + '.json')).write_text(json.dumps({'path': path, 'parent': bp.get_blueprint_parent_class().get_path_name(), 'result': result}, indent=2), encoding='utf-8')
    print(result)


def consolidate():
    require((ROOT / 'Saved/TPSNativeAudit/math_parity.json').is_file(), 'Missing math verification')
    parity = json.loads((ROOT / 'Saved/TPSNativeAudit/math_parity.json').read_text())
    require(parity.get('success') is True, 'Math parity failed')
    assets = {path: unreal.load_asset(path) for path in [ANIM, OLD_ANIM, PLAYER, OLD_PLAYER, MODE, OLD_MODE]}
    for path in [OLD_ANIM, PLAYER, MODE]:
        require(assets[path].get_blueprint_parent_class().get_path_name().startswith('/Script/'), 'Not flattened: ' + path)
        require(unreal.EditorAssetLibrary.save_loaded_asset(assets[path], only_if_is_dirty=False), 'Save failed: ' + path)
    # Consolidation rewrites Blueprint generated-class references, including Chooser contexts.
    for final, old in [(OLD_ANIM, ANIM), (PLAYER, OLD_PLAYER)]:
        if isinstance(assets[old], unreal.Blueprint) and assets[old] != assets[final]:
            require(unreal.EditorAssetLibrary.consolidate_assets(assets[final], [assets[old]]), 'Reference consolidation failed: ' + old)
    # The sample game mode is used only by its integration map. Update that
    # explicit world setting before deleting the redundant BP; no class merge is needed.
    integration = '/Game/PADO/GASP/TPS/Maps/L_TPSIntegration'
    refs = list(unreal.EditorAssetLibrary.find_package_referencers_for_asset(OLD_MODE, True))
    require(all(p == integration for p in refs), 'Unexpected sample game mode references: ' + str(refs))
    world = unreal.load_asset(integration)
    world.get_world_settings().set_editor_property('default_game_mode', assets[MODE].generated_class())
    require(unreal.EditorAssetLibrary.save_loaded_asset(world, only_if_is_dirty=False), 'Integration map save failed')
    require(not unreal.EditorAssetLibrary.find_package_referencers_for_asset(OLD_MODE, True), 'Sample game mode still referenced')
    require(unreal.EditorAssetLibrary.delete_asset(OLD_MODE), 'Redundant game mode deletion failed')
    graph = unreal.BlueprintEditorLibrary.find_event_graph(assets[PLAYER])
    unreal.BlueprintEditorLibrary.rename_graph(graph, 'EventGraph')
    require(unreal.EditorAssetLibrary.rename_asset(OLD_ANIM, FINAL_ANIM), 'AnimBP rename failed')
    repair_chooser_context_links(FINAL_ANIM)
    retire_redirectors()
    for path in [FINAL_ANIM, PLAYER, MODE]:
        asset = unreal.load_asset(path)
        require(unreal.BlueprintEditorLibrary.compile_blueprint(asset) is True, 'Final compile failed: ' + path)
        require(unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), 'Final save failed: ' + path)
    result = {'success': True, 'player': PLAYER, 'anim': FINAL_ANIM, 'game_mode': MODE, 'retired': [OLD_ANIM, OLD_PLAYER, OLD_MODE, ANIM]}
    (FOLDER / 'Migration.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps(result))


def repair_chooser_context_links(path):
    bp = unreal.load_asset(path)
    # Chooser input names derive from the context class name. Reconstructing
    # after a rename can leave a linked orphan pin with the previous name.
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    context_name = bp.generated_class().get_name()
    graphs = json.loads(unreal.CURemoteLibrary.get_blueprint_graphs(path))['graphs']
    for graph in graphs:
        data = json.loads(unreal.CURemoteLibrary.get_blueprint_graph_data(path, graph['name']))
        for node in data.get('nodes', []):
            if 'EvaluateChooser' not in node.get('node_class', ''):
                continue
            target = next((p for p in node['pins'] if p['pin_name'] == context_name and p['direction'] == 'input'), None)
            if not target:
                continue
            for link in data.get('connections', []):
                if link['target_node'] == node['node_guid'] and link['target_pin'] == 'SandboxCharacter_CMC_ABP_C':
                    unreal.CURemoteLibrary.disconnect_pins(path, link['source_pin_id'], link['target_pin_id'])
                    unreal.CURemoteLibrary.connect_pins(path, link['source_pin_id'], target['pin_id'])
    require(unreal.BlueprintEditorLibrary.compile_blueprint(bp) is True, 'Chooser context repair failed')


def retire_redirectors():
    # Rename/consolidation already resaved the referencers. Remove only packages
    # that the registry proves contain exclusively unreferenced redirectors.
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    for path in [OLD_ANIM, OLD_PLAYER, OLD_MODE, ANIM]:
        file = ROOT / 'Content' / (path.removeprefix('/Game/') + '.uasset')
        if not file.exists():
            continue
        entries = list(registry.get_assets_by_package_name(path))
        require(entries and all(str(a.asset_class_path.asset_name) == 'ObjectRedirector' for a in entries), 'Package contains a real asset: ' + path)
        require(not unreal.EditorAssetLibrary.find_package_referencers_for_asset(path, True), 'Redirector still referenced: ' + path)
        require(file.resolve().is_relative_to(ROOT / 'Content'), 'Path outside project Content')
        objects = [a.get_asset() for a in entries]
        require(all(o and o.get_class().get_name() == 'ObjectRedirector' for o in objects), 'Loaded object is not a redirector: ' + path)
        require(unreal.EditorAssetLibrary.delete_loaded_assets(objects), 'Redirector deletion failed: ' + path)
    registry.scan_paths_synchronous(['/Game/PADO/GASP/Blueprints', '/Game/PADO/GASP/TPS/Animation', '/Game/PADO/GASP/TPS/Blueprints'], True)
