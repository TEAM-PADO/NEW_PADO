"""Assign option key-binding IDs without changing keys, modifiers, or triggers (UE 5.8)."""
import json
import shutil
from pathlib import Path
import unreal

ROOT = Path(__file__).resolve().parents[1]
IMC_PATH = '/Game/PADO/Player/Input/IMC_PADOPlayer'
ACTION_NAMES = {
    '/Game/PADO/GASP/Input/IA_Jump': 'Jump',
    '/Game/PADO/GASP/Input/IA_Sprint': 'Sprint',
    '/Game/PADO/GASP/Input/IA_Interact': 'Interact',
    '/Game/PADO/Player/Input/IA_Attack': 'Attack',
    '/Game/PADO/Player/Input/IA_Reload': 'Reload',
    '/Game/PADO/Player/Input/IA_Drop': 'Drop',
    '/Game/PADO/Player/Input/IA_Flashlight': 'Flashlight',
    '/Game/PADO/Player/Input/IA_Aim_Hold': 'Aim',
    '/Game/PADO/Player/Input/IA_Aim_Toggle': 'Aim',
}
MOVEMENT_NAMES = {'W': 'MoveForward', 'S': 'MoveBackward', 'A': 'MoveLeft', 'D': 'MoveRight'}
REPORT_DIR = ROOT / 'Saved/OptionInputReview'


def mappings_of(context):
    return list(context.get_editor_property('default_key_mappings').get_editor_property('mappings'))


def snapshot(mappings):
    return [
        {'action': m.get_editor_property('action').get_path_name(),
         'key': str(m.get_editor_property('key').get_editor_property('key_name')),
         'modifiers': [x.get_path_name() for x in m.get_editor_property('modifiers')],
         'triggers': [x.get_path_name() for x in m.get_editor_property('triggers')]}
        for m in mappings
    ]


def backup_asset(path):
    relative = Path(path.removeprefix('/Game/') + '.uasset')
    source = ROOT / 'Content' / relative
    backup = REPORT_DIR / 'BeforeAssets' / relative
    assert source.is_file(), f'Missing asset file: {source}'
    backup.parent.mkdir(parents=True, exist_ok=True)
    if not backup.exists():
        shutil.copy2(source, backup)


def configure():
    assert Path(unreal.Paths.project_dir()).resolve() == ROOT.resolve(), 'Wrong project'
    actions = {path: unreal.load_asset(path) for path in ACTION_NAMES}
    assert all(actions.values()), 'Missing input action'
    context = unreal.load_asset(IMC_PATH)
    assert context is not None, 'Missing player mapping context'
    mappings = mappings_of(context)
    before = snapshot(mappings)
    movement_rows = [m for m in mappings if m.get_editor_property('action').get_name() == 'IA_Move'
                     and str(m.get_editor_property('key').get_editor_property('key_name')) in MOVEMENT_NAMES]
    assert len(movement_rows) == 4, 'Expected exactly four W/S/A/D mappings'
    assert not context.get_editor_property('mapping_profile_overrides'), 'Review profile overrides before changing defaults'
    for path in [*ACTION_NAMES, IMC_PATH]:
        backup_asset(path)

    for path, action in actions.items():
        settings = action.get_editor_property('player_mappable_key_settings')
        if settings is None:
            settings = unreal.new_object(unreal.PlayerMappableKeySettings, outer=action)
        settings.set_editor_property('name', unreal.Name(ACTION_NAMES[path]))
        action.set_editor_property('player_mappable_key_settings', settings)

    for mapping in movement_rows:
        key = str(mapping.get_editor_property('key').get_editor_property('key_name'))
        settings = mapping.get_editor_property('player_mappable_key_settings')
        if settings is None:
            settings = unreal.new_object(unreal.PlayerMappableKeySettings, outer=context)
        settings.set_editor_property('name', unreal.Name(MOVEMENT_NAMES[key]))
        mapping.set_editor_property('setting_behavior', unreal.PlayerMappableKeySettingBehaviors.OVERRIDE_SETTINGS)
        mapping.set_editor_property('player_mappable_key_settings', settings)
    data = context.get_editor_property('default_key_mappings')
    data.set_editor_property('mappings', mappings)
    context.set_editor_property('default_key_mappings', data)
    assert snapshot(mappings_of(context)) == before, 'Input behavior changed unexpectedly'

    rows = []
    for mapping in mappings_of(context):
        action = mapping.get_editor_property('action')
        key = str(mapping.get_editor_property('key').get_editor_property('key_name'))
        behavior = mapping.get_editor_property('setting_behavior')
        settings = mapping.get_editor_property('player_mappable_key_settings') if behavior == unreal.PlayerMappableKeySettingBehaviors.OVERRIDE_SETTINGS else action.get_editor_property('player_mappable_key_settings')
        name = str(settings.get_editor_property('name')) if settings else None
        path = action.get_path_name().split('.')[0]
        if path in ACTION_NAMES:
            assert behavior == unreal.PlayerMappableKeySettingBehaviors.INHERIT_SETTINGS_FROM_ACTION
            assert name == ACTION_NAMES[path]
        if action.get_name() == 'IA_Move' and key in MOVEMENT_NAMES:
            assert behavior == unreal.PlayerMappableKeySettingBehaviors.OVERRIDE_SETTINGS
            assert name == MOVEMENT_NAMES[key]
        rows.append({'action': path, 'key': key, 'mapping_name': name, 'behavior': str(behavior)})

    saved = []
    for asset in [*actions.values(), context]:
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), f'Save failed: {asset.get_path_name()}'
        saved.append(asset.get_path_name())
    report = {'success': True, 'saved': saved, 'input_behavior_unchanged': True, 'rows': rows}
    REPORT_DIR.mkdir(parents=True, exist_ok=True)
    (REPORT_DIR / 'Configured.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print('PLAYER_MAPPABLE_KEYS=' + json.dumps(report, ensure_ascii=False))


configure()
