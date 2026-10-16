"""Read-only dependency audit for the selected player animation delivery."""
import json
from pathlib import Path
import unreal


def run(manifest_path=None):
    root=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
    source=Path(manifest_path) if manifest_path else root/'Plan/기획_PM/GASP포팅/12_검증요약/PlayerAssetSelection.json'
    manifest=json.loads(source.read_text(encoding='utf-8'))
    registry=unreal.AssetRegistryHelpers.get_asset_registry()
    options=unreal.AssetRegistryDependencyOptions(include_soft_package_references=True,
        include_hard_package_references=True,include_searchable_names=False,
        include_soft_management_references=False,include_hard_management_references=False)
    roots=manifest['player_roots'];visited=set();pending=list(roots)
    while pending:
        package=pending.pop()
        if package in visited or not package.startswith('/Game/'):continue
        visited.add(package)
        pending.extend(str(p) for p in (registry.get_dependencies(package,options) or []))
    missing=[p for p in visited if not any((root/(p.replace('/Game/','Content/')+ext)).exists()
        for ext in ('.uasset','.umap'))]
    clips=[]
    for package in sorted(visited):
        assets=registry.get_assets_by_package_name(package) or []
        if any(str(a.asset_class_path.asset_name) in ('AnimSequence','AnimMontage') for a in assets):clips.append(package)
    other_clips=[p for p in clips if not any(p.startswith(prefix) for prefix in manifest['library_package_prefixes'])]
    clips=[p for p in clips if any(p.startswith(prefix) for prefix in manifest['library_package_prefixes'])]
    delivered=set(manifest['new_connected_clip_packages'])
    source_pool=manifest.get('search_pool_mode')=='source'
    expected=set() if source_pool else delivered
    missing_connections=sorted(expected-set(clips))
    unexpected_connections=sorted(delivered & set(clips)) if source_pool else []
    missing_retained=[p for p in delivered if not (root/(p.replace('/Game/','Content/')+'.uasset')).exists()]
    original_clips=set(clips)-delivered
    imc=unreal.load_asset('/Game/PADO/Player/Input/IMC_PADOPlayer')
    mappings=[{'action':m.get_editor_property('action').get_path_name(),
        'key':str(m.get_editor_property('key').get_editor_property('key_name'))}
        for m in imc.get_editor_property('default_key_mappings').get_editor_property('mappings')]
    controller=unreal.get_default_object(unreal.load_class(None,'/Game/PADO/Player/BP_PADOPlayerController.BP_PADOPlayerController_C'))
    player=unreal.get_default_object(unreal.load_class(None,'/Game/PADO/Player/BP_PADOPlayer.BP_PADOPlayer_C'))
    movement=player.get_tps_movement()
    result={'roots':roots,'active_game_packages':len(visited),'missing_packages':missing,
        'original_active_clips':len(original_clips),'new_connected_clips':len(expected & set(clips)),
        'active_clips':len(clips),'other_active_clips':other_clips,'expected_not_reachable':missing_connections,'mappings':mappings,
        'search_pool_mode':'source' if source_pool else 'extended',
        'unexpected_connected_clips':unexpected_connections,'missing_retained_clips':missing_retained,
        'crouch_action':controller.get_editor_property('CrouchAction').get_path_name(),
        'player_movement_speed_defaults':{name:movement.get_editor_property(name) for name in
            ('WalkingSpeed','RunningSpeed','SprintingSpeed','MaxWalkSpeedCrouched')},
        'dirty_content':[p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()],
        'dirty_maps':[p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages()]}
    result['passed']=(not missing and not missing_connections and not unexpected_connections and not missing_retained
        and len(delivered)==58 and len(clips)==(822 if source_pool else 880)
        and len(original_clips)==822 and len(other_clips)==manifest['expected_other_active_clip_count'] and len(mappings)==35)
    output=root/'Saved/GASPPlayerConnection'
    output.mkdir(parents=True,exist_ok=True)
    (output/'FinalAssetAudit.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
    print('ASSET_AUDIT',result['passed'],len(clips),len(expected),len(missing))
    return result
