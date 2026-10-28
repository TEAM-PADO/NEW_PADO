"""Repair active runtime references and restore the existing character's grooms.

Uses the migration mapping and the assembled Echo Blueprint already supplying the
player's body, face and clothing. Never regenerates animation or changes gameplay.
"""
import json
import shutil
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT / 'Saved/MetaHumanNativeMigration/RecoveryAudit'
PLAYER = '/Game/PADO/Player/BP_PADOPlayer'
APPEARANCE = '/Game/PADO/MHC/Echo/BP_Echo'


def components(bp):
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    library = unreal.SubobjectDataBlueprintFunctionLibrary
    values = [library.get_object(library.get_data(h))
              for h in subsystem.k2_gather_subobject_data_for_blueprint(bp)]
    return {obj.get_name(): obj for obj in values if obj}


def backup(package):
    relative = Path('Content') / (package.removeprefix('/Game/') + '.uasset')
    destination = REPORT / 'BeforeRepair' / relative
    if not destination.exists():
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / relative, destination)


def runtime_legacy_edges(mapping):
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    # The editor registry can still report a just-saved asset's previous edges.
    changed = [str(ROOT/'Content/PADO/Player/BP_PADOPlayer.uasset'),
               str(ROOT/'Content/PADO/GASP/Traversal/DA_PDTraversal_Default.uasset')]
    reg.scan_modified_asset_files(changed)
    options = unreal.AssetRegistryDependencyOptions(include_soft_package_references=True,
                                                    include_hard_package_references=True)
    roots = [PLAYER] + [str(a.package_name) for a in reg.get_assets_by_path('/Game/PADO/Item/Definition', True)]
    pending, visited, edges = list(roots), set(), []
    while pending:
        consumer = pending.pop()
        if consumer in visited or not consumer.startswith('/Game/PADO/'):
            continue
        visited.add(consumer)
        for dep in reg.get_dependencies(consumer, options):
            source = str(dep)
            if source in mapping:
                edges.append({'consumer': consumer, 'source': source, 'target': mapping[source]})
            elif not source.startswith('/Game/PADO/Player/Anims/MHC/Rig/'):
                pending.append(source)
    return edges


def run():
    REPORT.mkdir(parents=True, exist_ok=True)
    mapping = json.loads((REPORT.parent/'Applied.json').read_text(encoding='utf-8'))['mapping']
    edges = runtime_legacy_edges(mapping)
    repairs = []
    for consumer in sorted({edge['consumer'] for edge in edges}):
        backup(consumer)
        asset = unreal.load_asset(consumer)
        replacements = {unreal.load_asset(e['source']): unreal.load_asset(e['target'])
                        for e in edges if e['consumer'] == consumer}
        assert all(replacements) and all(replacements.values()), consumer
        count = unreal.PDAnimationAuthoringLibrary.remap_asset_references(asset, replacements)
        assert count > 0, 'Reference repair did not apply: ' + consumer
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), consumer
        repairs.append({'consumer': consumer, 'references': count})

    backup(PLAYER)
    bp = unreal.load_asset(PLAYER)
    originals = components(unreal.load_asset(APPEARANCE))
    player_parts = components(bp)
    assert player_parts['Face_GEN_VARIABLE'].get_editor_property('skeletal_mesh_asset') == originals['Face_GEN_VARIABLE'].get_editor_property('skeletal_mesh_asset'), 'Appearance source must match the existing face'
    grooms = []
    for name, original in originals.items():
        if not isinstance(original, unreal.GroomComponent):
            continue
        target = player_parts.get(name)
        assert isinstance(target, unreal.GroomComponent), 'Missing original groom component: ' + name
        target.modify()
        target.set_groom_asset(original.get_editor_property('groom_asset'))
        target.set_binding_asset(original.get_editor_property('binding_asset'))
        for prop in ['override_materials', 'groom_groups_desc', 'attachment_name',
                     'bounds_scale', 'use_attach_parent_bound', 'visible', 'hidden_in_game']:
            target.set_editor_property(prop, original.get_editor_property(prop))
        grooms.append(name)
    assert unreal.BlueprintEditorLibrary.compile_blueprint(bp), 'Player compilation failed'
    assert 'UP_TO_DATE' in str(bp.get_editor_property('status')), 'Player compiler status'
    effective = components(bp)
    for name in grooms:
        for prop in ['groom_asset', 'binding_asset', 'override_materials', 'attachment_name']:
            assert effective[name].get_editor_property(prop) == originals[name].get_editor_property(prop), (name, prop)
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False), 'Cannot save player'
    remaining = runtime_legacy_edges(mapping)
    result = {'reference_repairs': repairs, 'appearance_source': APPEARANCE, 'grooms_restored': grooms,
              'remaining_legacy_edges': remaining, 'animations_regenerated': False}
    (REPORT/'RepairApplied.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    assert not remaining, remaining
    print('NATIVE_REPAIR_APPLIED', repairs, grooms)


def repair_animation_metadata():
    """Preserve authored notify timing and point native preview data at the body."""
    mapping = json.loads((REPORT.parent/'Applied.json').read_text(encoding='utf-8'))['mapping']
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    source_path = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin'
    target_path = '/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh'
    source_mesh, target_mesh = unreal.load_asset(source_path), unreal.load_asset(target_path)
    candidates = set(mapping.values()) | {'/Game/PADO/Player/ABP_PADOPlayer'}
    references = {str(x) for x in reg.get_referencers(source_path, unreal.AssetRegistryDependencyOptions(
        include_hard_package_references=True, include_soft_package_references=True))}
    changed, notify_repairs = [], []
    for package in sorted(candidates & references):
        backup(package)
        asset = unreal.load_asset(package)
        count = unreal.PDAnimationAuthoringLibrary.remap_asset_references(asset, {source_mesh: target_mesh})
        if count:
            assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), package
            changed.append(package)
    fidelity = json.loads((REPORT/'DataFidelity.json').read_text(encoding='utf-8'))
    for result in fidelity['results']:
        if 'Notifies' not in result['differences']:
            continue
        old, new = result['source'], result['target']
        backup(new)
        source, target = unreal.load_asset(old), unreal.load_asset(new)
        raw = json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(source, ['Notifies'], False))
        value = raw['object']['properties'][0]['value']
        for a, b in mapping.items():
            value = value.replace(a+'.'+a.rsplit('/', 1)[-1], b+'.'+b.rsplit('/', 1)[-1])
        reply = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(target.get_path_name(), 'Notifies', value, False))
        assert reply.get('success'), reply
        assert unreal.EditorAssetLibrary.save_loaded_asset(target, only_if_is_dirty=False), new
        after = json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(target, ['Notifies'], False))
        assert after['object']['properties'][0]['value'] == value, 'Notify timing did not survive: '+new
        notify_repairs.append(new)
    packages = changed + notify_repairs
    reg.scan_modified_asset_files([str(ROOT/'Content'/(p.removeprefix('/Game/')+'.uasset')) for p in packages])
    result = {'native_preview_references_repaired': changed, 'authored_notify_timing_restored': notify_repairs,
              'remaining_legacy_edges': runtime_legacy_edges(mapping)}
    (REPORT/'MetadataRepairApplied.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print('NATIVE_METADATA_REPAIRED', len(changed), len(notify_repairs), result['remaining_legacy_edges'])
