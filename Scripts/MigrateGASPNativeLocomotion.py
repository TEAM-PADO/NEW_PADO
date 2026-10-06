"""Apply the native GASP port after building and restarting the editor.

Saved/TPSMigration/NativeLocomotion/Before must contain the reviewed asset backups.
The script saves only after calculation parity and all affected BP compilations pass.
"""
import json
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
if ROOT.resolve() != Path(__file__).resolve().parents[1]:
    raise RuntimeError('Migration script belongs to a different project')

if unreal.EditorAssetLibrary.does_asset_exist('/Game/PADO/Player/ABP_PADOPlayer'):
    raise RuntimeError('The original port is already consolidated. Use VerifyGASPNativeMath.py and VerifyGASPNativePIE.py for current validation.')

BACKUP = ROOT / 'Saved/TPSMigration/NativeLocomotion/Before'
ASSETS = ['PADO/GASP/Blueprints/SandboxCharacter_CMC_ABP', 'PADO/GASP/TPS/Animation/ABP_TPSPlayer',
          'PADO/GASP/TPS/Blueprints/BP_TPSPlayer', 'PADO/Player/BP_PADOPlayer']
for path in ASSETS:
    if not (BACKUP / (path + '.uasset')).is_file():
        raise RuntimeError('Missing pre-migration backup: ' + path)

def load(path):
    asset = unreal.load_asset('/Game/' + path)
    if asset is None:
        raise RuntimeError('Missing asset: ' + path)
    return asset

base, child, player, pado_player = map(load, ASSETS)
message = unreal.TPSPortLocomotionLibrary.migrate_gasp_locomotion(base, [child])
print(message)
if message is None:
    raise RuntimeError('Native migration failed; see GASP native migration in the editor log')
if unreal.TPSPortLocomotionLibrary.build_native_character_adapter(player) is None:
    raise RuntimeError('Native character adapter failed; see the editor log')
if unreal.BlueprintEditorLibrary.compile_blueprint(pado_player) is not True:
    raise RuntimeError('Blueprint compile failed: ' + pado_player.get_path_name())
for bp in [base, child, player, pado_player]:
    if 'ERROR' in str(bp.get_editor_property('status')):
        raise RuntimeError('Blueprint has compiler errors: ' + bp.get_path_name())

GASP_VERIFY_MODE = 'compare'
GASP_VERIFY_BLUEPRINT = '/Game/PADO/GASP/Blueprints/SandboxCharacter_CMC_ABP'
exec(compile((ROOT / 'Scripts/VerifyGASPNativeMath.py').read_text(encoding='utf-8'), 'VerifyGASPNativeMath.py', 'exec'))
for bp in [base, child, player, pado_player]:
    if not unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False):
        raise RuntimeError('Save failed: ' + bp.get_path_name())
report = {'success': True, 'assets': ASSETS, 'native_parent': str(base.get_blueprint_parent_class()),
          'migration': message.replace('Assets have not been saved.', 'Assets saved after parity validation.'),
          'math_parity': str(ROOT / 'Saved/TPSNativeAudit/math_parity.json'), 'backup': str(BACKUP)}
(BACKUP.parent / 'Migration.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
print(json.dumps(report, ensure_ascii=False))
