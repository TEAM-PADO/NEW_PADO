"""Create the body-light action and wire the production controller after a native build.

Run after a native build/restart, in the editor or with -run=pythonscript -script=<this file>.
Does not save or modify BP_PADOPlayer or its animation/skeleton assets.
"""
import json
import shutil
from pathlib import Path
import unreal

ROOT = Path(__file__).resolve().parents[1]
REPORT_DIR = ROOT / 'Saved/Flashlight'
ACTION_PATH = '/Game/PADO/Player/Input/IA_Flashlight'
CONTEXT_PATH = '/Game/PADO/Player/Input/IMC_PADOPlayer'
CONTROLLER_PATH = '/Game/PADO/Player/BP_PADOPlayerController'


def mappings_of(context):
    return list(context.get_editor_property('default_key_mappings').get_editor_property('mappings'))


def snapshot(mappings):
    return [(m.get_editor_property('action').get_path_name(),
             str(m.get_editor_property('key').get_editor_property('key_name')),
             [x.get_path_name() for x in m.get_editor_property('modifiers')],
             [x.get_path_name() for x in m.get_editor_property('triggers')])
            for m in mappings if m.get_editor_property('action').get_path_name().split('.')[0] != ACTION_PATH]


def configure():
    assert Path(unreal.Paths.project_dir()).resolve() == ROOT.resolve(), 'Wrong project'
    REPORT_DIR.mkdir(parents=True, exist_ok=True)
    for path in [CONTEXT_PATH, CONTROLLER_PATH]:
        relative = Path(path.removeprefix('/Game/') + '.uasset')
        backup = REPORT_DIR / 'BeforeAssets' / relative
        backup.parent.mkdir(parents=True, exist_ok=True)
        if not backup.exists():
            shutil.copy2(ROOT / 'Content' / relative, backup)

    context = unreal.load_asset(CONTEXT_PATH)
    controller = unreal.load_asset(CONTROLLER_PATH)
    assert context and controller, 'Missing production input assets'
    before = snapshot(mappings_of(context))
    action = unreal.load_asset(ACTION_PATH) if unreal.EditorAssetLibrary.does_asset_exist(ACTION_PATH) else None
    if action is None:
        action = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            'IA_Flashlight', '/Game/PADO/Player/Input', unreal.InputAction, unreal.InputAction_Factory())
    assert action, 'Cannot create flashlight action'
    action.set_editor_property('value_type', unreal.InputActionValueType.BOOLEAN)
    action.set_editor_property('triggers', [])
    settings = action.get_editor_property('player_mappable_key_settings')
    if settings is None:
        settings = unreal.new_object(unreal.PlayerMappableKeySettings, outer=action)
    settings.set_editor_property('name', unreal.Name('Flashlight'))
    settings.set_editor_property('display_name', unreal.Text('플래시라이트'))
    action.set_editor_property('player_mappable_key_settings', settings)
    existing = [m for m in mappings_of(context) if m.get_editor_property('action') == action]
    if not existing:
        assert not any(str(m.get_editor_property('key').get_editor_property('key_name')) == 'V'
                       for m in mappings_of(context)), 'V is already used by another action'
        key = unreal.Key()
        key.set_editor_property('key_name', unreal.Name('V'))
        context.map_key(action, key)
    rows = [m for m in mappings_of(context) if m.get_editor_property('action') == action]
    assert len(rows) == 1 and str(rows[0].get_editor_property('key').get_editor_property('key_name')) == 'V'
    assert snapshot(mappings_of(context)) == before, 'Existing input behavior changed'
    cdo = unreal.get_default_object(controller.generated_class())
    cdo.set_editor_property('flashlight_action', action)
    assert unreal.BlueprintEditorLibrary.compile_blueprint(controller), 'Controller compile failed'
    assert unreal.get_default_object(controller.generated_class()).get_editor_property('flashlight_action') == action
    for asset in [action, context, controller]:
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), asset.get_path_name()

    player = unreal.load_asset('/Game/PADO/Player/BP_PADOPlayer')
    assert unreal.BlueprintEditorLibrary.compile_blueprint(player), 'Player compile failed'
    pawn = unreal.get_default_object(player.generated_class())
    light = pawn.get_editor_property('flashlight')
    assert light and light.get_editor_property('mobility') == unreal.ComponentMobility.MOVABLE
    assert pawn.get_editor_property('mesh').does_socket_exist(pawn.get_editor_property('flashlight_socket'))
    assert not pawn.is_flashlight_on(), 'Light must start off'
    report = {'success': True, 'saved': [x.get_path_name() for x in [action, context, controller]],
              'existing_mappings_unchanged': True, 'mount': str(pawn.get_editor_property('flashlight_socket')),
              'light_offset': str(light.get_editor_property('relative_location')),
              'intensity_lumens': light.get_editor_property('intensity'),
              'radius_cm': light.get_editor_property('attenuation_radius')}
    (REPORT_DIR / 'Setup.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print('FLASHLIGHT_SETUP=' + json.dumps(report, ensure_ascii=False))


configure()
