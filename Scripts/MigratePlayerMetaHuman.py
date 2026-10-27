"""Project-owned migration of the complete player animation pipeline to MetaHuman."""
import json
import importlib.util
import traceback
import shutil
import re
import sys
from collections import Counter
from pathlib import Path
import unreal

ROOT = Path('F:/UE_Project/NEW_PADO')
REPORT = ROOT / 'Saved/MetaHumanNativeMigration'
REPORT.mkdir(parents=True, exist_ok=True)
PLAYER = '/Game/PADO/Player/BP_PADOPlayer'
ANIM = '/Game/PADO/Player/ABP_PADOPlayer'
DEST = '/Game/PADO/Player/Anims/MHC'
SOURCE_MESH = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin'
SOURCE_SKELETON = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SK_UEFN_Mannequin'
SKELETON = DEST + '/SKEL_PADOPlayer'
POST = '/Game/PADO/MHC/Rig/ABP_PDMetaHuman_PostProcess'
DATA_CLASSES = ['PoseSearchDatabase','PoseSearchSchema','PoseSearchNormalizationSet','MirrorDataTable','ChooserTable']
ANIMATION_CLASSES = ['AnimSequence','AnimMontage','AnimComposite','BlendSpace','BlendSpace1D','AimOffsetBlendSpace','AimOffsetBlendSpace1D','PoseAsset']

def path(obj):
    return obj.get_path_name() if obj else None

def write(name, value):
    (REPORT / (name + '.json')).write_text(json.dumps(value, indent=2, ensure_ascii=False), encoding='utf-8')

def export(obj):
    return json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(obj, [], True))

def components(bp):
    sub = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    return [lib.get_object(lib.get_data(h)) for h in sub.k2_gather_subobject_data_for_blueprint(bp)]

def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value

def backup(package):
    src = ROOT / ('Content/' + package.removeprefix('/Game/') + '.uasset')
    dst = REPORT / ('Before/Content/' + package.removeprefix('/Game/') + '.uasset')
    if src.is_file() and not dst.exists():
        dst.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(src,dst)

def save(obj):
    require(unreal.EditorAssetLibrary.save_loaded_asset(obj,only_if_is_dirty=False),'Cannot save '+path(obj))

def destination(p):
    if p.startswith('/Game/PADO/Player/Anims/UEFN/'):
        suffix = 'Weapons/' + p.removeprefix('/Game/PADO/Player/Anims/UEFN/')
    else:
        suffix = 'GASP/' + p.removeprefix('/Game/PADO/GASP/')
    return DEST + '/' + suffix.replace('UEFN_', 'MHC_')

def compile_bp(bp):
    require(unreal.BlueprintEditorLibrary.compile_blueprint(bp),'Compile failed '+path(bp))
    require('UP_TO_DATE' in str(bp.get_editor_property('status')),'Blueprint has compiler errors '+path(bp))

def remap(obj, mapping):
    n = unreal.PDAnimationAuthoringLibrary.remap_asset_references(obj,mapping)
    require(n >= 0,'Reference remap failed '+path(obj))
    return n

def migrate():
    write('PythonAPI',{'authoring':dir(unreal.PDAnimationAuthoringLibrary),'batch_inputs':unreal.IKRetargetBatchOperationInputs.__doc__,'skeletal_mesh_methods':[n for n in dir(unreal.SkeletalMesh) if 'skeleton' in n],'component_reference':unreal.ComponentReference.__doc__})
    require(not (REPORT/'Applied.json').exists(),'Migration already applied; use validate instead.')
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    reg.search_all_assets(True)
    inv = json.loads((REPORT/'Inventory.json').read_text(encoding='utf-8'))
    src_skeleton = require(unreal.load_asset(SOURCE_SKELETON),'Source skeleton missing')
    src_mesh = require(unreal.load_asset(SOURCE_MESH),'Source mesh missing')
    bp = require(unreal.load_asset(PLAYER),'Player missing')
    authored = {o.get_name():o for o in components(bp) if o}
    body = require(authored.get('Body_GEN_VARIABLE'),'Visible Body missing')
    target_mesh = require(body.get_editor_property('skeletal_mesh_asset'),'Visible mesh missing')
    initial_body=next(c for c in inv['components'] if c['name']=='Body_GEN_VARIABLE')
    old_target_skeleton = require(unreal.load_asset(initial_body['skeleton'].split('.')[0]),'Original MetaHuman skeleton missing')
    animations = [a for a in inv['assets'] if a['class'] in ANIMATION_CLASSES and SOURCE_SKELETON in a['skeleton'] and (a['path'].startswith('/Game/PADO/GASP/') or a['path'].startswith('/Game/PADO/Player/Anims/UEFN/'))]
    resources = [a for a in inv['assets'] if a['class'] in DATA_CLASSES and a['path'].startswith('/Game/PADO/GASP/')]
    for data in reg.get_assets_by_path('/Game/PADO/GASP',recursive=True):
        if str(data.asset_class_path.asset_name)=='PoseSearchNormalizationSet':
            resources.append({'path':str(data.package_name),'class':'PoseSearchNormalizationSet'})
    resources.sort(key=lambda a:({'MirrorDataTable':0,'PoseSearchSchema':1,'PoseSearchNormalizationSet':2,'ChooserTable':3,'PoseSearchDatabase':4}[a['class']],a['path']))
    mapping_paths = {a['path']:destination(a['path']) for a in animations+resources}
    require(len(set(mapping_paths.values())) == len(mapping_paths),'Destination naming collision')
    # Only active player consumers are rewired; sample originals and unrelated AI keep their own skeletons.
    obsolete=[a for a in inv['assets'] if a['path'].startswith(DEST+'/')]
    obsolete_mapping={}
    for old in obsolete:
        matches=[a for a in animations if a['path'].rsplit('/',1)[1].replace('UEFN_','MHC_')==old['path'].rsplit('/',1)[1]]
        require(len(matches)==1,'Cannot resolve old MHC experiment '+old['path'])
        obsolete_mapping[old['path']]=mapping_paths[matches[0]['path']]
    refs = set()
    for p in list(mapping_paths)+list(obsolete_mapping):
        refs.update(str(r) for r in reg.get_referencers(p,unreal.AssetRegistryDependencyOptions(include_soft_package_references=True,include_hard_package_references=True)))
    external = sorted(p for p in refs if p.startswith('/Game/PADO/') and p not in mapping_paths and not p.startswith(('/Game/PADO/GASP/','/Game/PADO/AI/','/Game/PADO/Player/Anims/MHC/')))
    # The active gameplay definitions also live under GASP. Stop at animation/data
    # bank assets, but follow the player's other dependencies to find their users.
    pending, visited = [PLAYER], set()
    options = unreal.AssetRegistryDependencyOptions(include_soft_package_references=True, include_hard_package_references=True)
    while pending:
        consumer = pending.pop()
        if consumer in visited or not consumer.startswith('/Game/PADO/'):
            continue
        visited.add(consumer)
        dependencies = [str(p) for p in reg.get_dependencies(consumer, options)]
        if any(p in mapping_paths for p in dependencies) and consumer not in mapping_paths:
            external.append(consumer)
        pending.extend(p for p in dependencies if p not in mapping_paths)
    external = sorted(set(external))
    write('Preflight',{'target_mesh':path(target_mesh),'previous_target_skeleton':path(old_target_skeleton),'animation_count':len(animations),'resource_count':len(resources),'external_consumers':external,'mapping':mapping_paths})
    for p in [PLAYER,ANIM,POST]+external:
        backup(p)
    body_paths = ['/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh','/Game/PADO/MHC/Frigate/Body/SKM_MHC_Frigate_BodyMesh','/Game/PADO/MHC/Quantum/Assembled/PADO_Quantum/Body/SKM_MHC_PADO_Quantum_BodyMesh']
    for p in body_paths:
        backup(p)
    # Generate in fresh subfolders, remap old experiment users, then remove obsolete assets.
    canonical = unreal.load_asset(SKELETON) if unreal.EditorAssetLibrary.does_asset_exist(SKELETON) else unreal.EditorAssetLibrary.duplicate_asset(path(old_target_skeleton).split('.')[0],SKELETON)
    require(canonical,'Cannot create player-owned MetaHuman skeleton')
    source_modifier=unreal.SkeletonModifier()
    require(source_modifier.set_skeletal_mesh(src_mesh),'Cannot inspect source attachment marker')
    attach_parent=source_modifier.get_parent_name('attach')
    attach_transform=source_modifier.get_bone_transform('attach',False)
    body_meshes=[]
    for p in body_paths:
        mesh = unreal.load_asset(p)
        if mesh:
            require(unreal.PDAnimationAuthoringLibrary.assign_native_skeleton(mesh,canonical),'Cannot assign player skeleton '+p)
            modifier=unreal.SkeletonModifier()
            require(modifier.set_skeletal_mesh(mesh),'Cannot load target skeleton modifier '+p)
            if 'attach' not in [str(n) for n in modifier.get_all_bone_names()]:
                require(modifier.add_bone('attach',attach_parent,attach_transform),'Cannot add GASP attachment marker '+p)
                require(modifier.commit_skeleton_to_skeletal_mesh(),'Cannot commit attachment marker '+p)
            body_meshes.append(mesh)
    error=unreal.PDAnimationAuthoringLibrary.configure_native_skeleton(src_skeleton,canonical)
    require(not error,error)
    canonical.add_compatible_skeleton_soft(old_target_skeleton)
    save(canonical)
    # Offline baking uses the same existing calibrated MetaHuman retargeter.
    rig_path=DEST+'/Rig/IK_MHC_Player'
    rig=unreal.load_asset(rig_path) if unreal.EditorAssetLibrary.does_asset_exist(rig_path) else unreal.EditorAssetLibrary.duplicate_asset('/Game/PADO/MHC/Rig/IK_MetaHuman',rig_path)
    require(rig,'Cannot duplicate target IK Rig')
    require(unreal.IKRigController.get_controller(rig).set_skeletal_mesh(target_mesh),'Cannot assign native target to IK Rig')
    rtg_path=DEST+'/Rig/RTG_UEFN_to_MHC'
    retargeter=unreal.load_asset(rtg_path) if unreal.EditorAssetLibrary.does_asset_exist(rtg_path) else unreal.EditorAssetLibrary.duplicate_asset('/Game/PADO/MHC/Rig/RTG_UEFN_to_MetaHuman',rtg_path)
    require(retargeter,'Cannot duplicate retargeter')
    rtc=unreal.IKRetargeterController.get_controller(retargeter)
    rtc.set_ik_rig(unreal.RetargetSourceOrTarget.TARGET,rig)
    # UE 5.8 does not propagate SetIKRig(Target) to the retarget operations.
    rtc.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.SOURCE,unreal.load_asset('/Game/PADO/MHC/Rig/IK_UEFN_Mannequin'))
    rtc.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.TARGET,rig)
    rtc.auto_map_chains(unreal.AutoMapChainType.EXACT,True)
    rtc.set_retarget_op_enabled(2,True)
    ik_controller=rtc.get_op_controller(2)
    ik_settings=ik_controller.get_settings()
    chains=list(ik_settings.get_editor_property('chains'))
    for chain in chains:
        chain.set_editor_property('enable_ik','Leg' in str(chain.get_editor_property('target_chain_name')))
    ik_settings.set_editor_property('chains',chains)
    ik_controller.set_settings(ik_settings)
    # MetaHuman helper virtual bones are generated from the resulting pose.
    # Pin Bones in this source asset addresses absent raw mannequin IK bones.
    rtc.set_retarget_op_enabled(5,False)
    rtc.set_preview_mesh(unreal.RetargetSourceOrTarget.TARGET,target_mesh)
    speed_spec=importlib.util.spec_from_file_location('pd_native_speed_units',str(ROOT/'Scripts/RepairNativeSpeedCurves.py'))
    speed_module=importlib.util.module_from_spec(speed_spec)
    speed_spec.loader.exec_module(speed_module)
    native_speed_scale=speed_module.distance_scale(rtc,src_mesh,target_mesh)
    save(rig)
    save(retargeter)
    # Small batches bound peak memory. All cross-batch/base-pose references are repaired below.
    groups={}
    for a in animations:
        groups.setdefault(mapping_paths[a['path']].rsplit('/',1)[0],[]).append(a)
    completed=[]
    for folder,group in sorted(groups.items()):
        for offset in range(0,len(group),32):
            batch=[]
            for a in group[offset:offset+32]:
                if unreal.EditorAssetLibrary.does_asset_exist(mapping_paths[a['path']]):
                    completed.append(a['path'])
                else:
                    batch.append(a)
            if not batch:
                continue
            args=unreal.IKRetargetBatchOperationInputs()
            args.set_editor_property('assets_to_retarget',[reg.get_asset_by_object_path(a['path']+'.'+a['path'].rsplit('/',1)[1]) for a in batch])
            args.set_editor_property('source_mesh',src_mesh)
            args.set_editor_property('target_mesh',target_mesh)
            args.set_editor_property('ik_retarget_asset',retargeter)
            args.set_editor_property('search','UEFN_')
            args.set_editor_property('replace','MHC_')
            args.set_editor_property('target_path',folder)
            args.set_editor_property('include_referenced_assets',False)
            args.set_editor_property('overwrite_existing_files',False)
            args.set_editor_property('retain_additive_flags',True)
            result=unreal.IKRetargetBatchOperation.run_batch_retarget(args)
            require(len(result)==len(batch),'Batch output count mismatch '+folder)
            for a in batch:
                obj=require(unreal.load_asset(mapping_paths[a['path']]),'Missing retarget result '+a['path'])
                require(obj.get_editor_property('skeleton')==canonical,'Wrong output skeleton '+path(obj))
                save(obj)
                completed.append(a['path'])
            write('Progress',{'completed':len(completed),'total':len(animations),'folder':folder})
            print('MHC_BAKE',len(completed),'/',len(animations),folder)
            unreal.SystemLibrary.collect_garbage()
    for a in resources:
        if not unreal.EditorAssetLibrary.does_asset_exist(mapping_paths[a['path']]):
            require(unreal.EditorAssetLibrary.duplicate_asset(a['path'],mapping_paths[a['path']]),'Cannot duplicate '+a['path'])
    objects={unreal.load_asset(old):require(unreal.load_asset(new),'Missing '+new) for old,new in mapping_paths.items()}
    objects[src_skeleton]=canonical
    objects[old_target_skeleton]=canonical
    for old,new in obsolete_mapping.items():
        objects[unreal.load_asset(old)]=unreal.load_asset(new)
    # Blend profiles are skeleton-owned objects and are not separate registry assets.
    raw=export(src_skeleton)
    for o in raw.get('owned_objects',[]):
        if o['class']=='/Script/Engine.BlendProfile':
            name=o['path'].rsplit(':',1)[-1]
            old=unreal.find_object(None,o['path'])
            new=unreal.find_object(None,path(canonical)+':'+name)
            require(old and new,'Missing migrated blend profile '+name)
            objects[old]=new
    rewired=[]
    marker_tracks=[]
    marker_receipt=REPORT/'AttachmentTracks.json'
    done_markers=set(json.loads(marker_receipt.read_text(encoding='utf-8')) if marker_receipt.exists() else [])
    for a in animations:
        if a['class']=='AnimSequence' and a['path'] not in done_markers:
            target=objects[unreal.load_asset(a['path'])]
            speed_changed=unreal.PDAnimationAuthoringLibrary.rescale_native_speed_curve(unreal.load_asset(a['path']),target,native_speed_scale)
            require(speed_changed>=0,'Cannot convert native speed curve '+a['path'])
            changed=unreal.PDAnimationAuthoringLibrary.copy_traversal_attachment_track(unreal.load_asset(a['path']),target)
            require(changed>=0,'Cannot preserve attachment track '+a['path'])
            if changed or speed_changed:
                save(target)
            if changed:
                marker_tracks.append(a['path'])
            done_markers.add(a['path'])
    marker_receipt.write_text(json.dumps(sorted(done_markers)),encoding='utf-8')
    for p in dict.fromkeys(list(mapping_paths.values())+external+[ANIM,POST]):
        obj=require(unreal.load_asset(p),'Missing remap consumer '+p)
        count=remap(obj,objects)
        if isinstance(obj,unreal.AnimBlueprint):
            obj.set_editor_property('target_skeleton',canonical)
            # Rebind mannequin IK helper references to the MetaHuman virtual bones.
            before=export(obj)
            for owned in before.get('owned_objects',[]):
                for prop in owned.get('properties',[]):
                    if prop['name']!='Node':
                        continue
                    value=prop['value']
                    for helper in ['ik_foot_root','ik_foot_l','ik_foot_r','ik_hand_root','ik_hand_gun','ik_hand_l','ik_hand_r']:
                        value=value.replace('BoneName="'+helper+'"','BoneName="VB '+helper+'"')
                    if value!=prop['value']:
                        result=json.loads(unreal.CURemoteLibrary.set_object_property_by_path(owned['path'],'Node',value,False))
                        require(result.get('success'),str(result))
            compile_bp(obj)
        elif isinstance(obj,unreal.PoseSearchSchema):
            # Re-finalize skeleton-dependent bone indices after the reference archive.
            obj.set_editor_property('skeletons',obj.get_editor_property('skeletons'))
        if count or not isinstance(obj,unreal.AnimationAsset):
            save(obj)
        rewired.append({'path':p,'replacements':count})
    # The former visible Body replaces the native mannequin; all gameplay keeps using GetMesh().
    body.set_editor_property('anim_class',unreal.load_asset(ANIM).generated_class())
    error=unreal.PDAnimationAuthoringLibrary.promote_meta_human_body(bp)
    require(not error,error)
    cdo=unreal.get_default_object(bp.generated_class())
    native=cdo.get_editor_property('mesh')
    held=cdo.get_component_by_class(unreal.PDHeldItemComponent)
    health=cdo.get_component_by_class(unreal.PDHealthComponent)
    reference=unreal.ComponentReference()
    reference.set_editor_property('component_property','Mesh')
    held.set_editor_property('attachment_component',reference)
    health.set_editor_property('ragdoll_mesh_component',reference)
    # MetaHuman LODSync addresses components by object name, rather than property name.
    for obj in components(bp):
        if isinstance(obj,unreal.LODSyncComponent):
            sync=list(obj.get_editor_property('components_to_sync'))
            for item in sync:
                if str(item.get_editor_property('name'))=='Body':
                    item.set_editor_property('name','CharacterMesh0')
            obj.set_editor_property('components_to_sync',sync)
            lod=dict(obj.get_editor_property('custom_lod_mapping'))
            for key in list(lod):
                if str(key)=='Body':
                    lod[unreal.Name('CharacterMesh0')]=lod.pop(key)
                obj.set_editor_property('custom_lod_mapping',lod)
    compile_bp(bp)
    save(bp)
    for mesh in body_meshes:
        save(mesh)
    write('Connected',{'mapping':mapping_paths,'rewired':rewired,'animations':len(animations),'resources':len(resources),'skeleton':path(canonical),'target_mesh':path(target_mesh)})
    for old in obsolete_mapping:
        require(unreal.EditorAssetLibrary.delete_asset(old),'Cannot remove superseded MHC experiment '+old)
    indexes=[]
    for a in resources:
        if a['class']=='PoseSearchDatabase':
            db=unreal.load_asset(mapping_paths[a['path']])
            poses=unreal.PDAnimationAuthoringLibrary.build_pose_search_index(db)
            require(poses>=0,'Motion Matching index failed '+path(db))
            indexes.append({'path':path(db),'poses':poses})
    write('Applied',{'success':True,'target_mesh':path(target_mesh),'skeleton':path(canonical),'native_speed_scale':native_speed_scale,'animations':len(animations),'resources':len(resources),'rewired':rewired,'indexes':indexes,'mapping':mapping_paths})
    print('MHC_MIGRATION_APPLIED',len(animations),len(resources))

def inspect():
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    reg.search_all_assets(True)
    assets = reg.get_assets_by_path('/Game/PADO', recursive=True)
    selected = []
    for data in assets:
        p = str(data.package_name)
        cls = str(data.asset_class_path.asset_name)
        if cls in ANIMATION_CLASSES+DATA_CLASSES+['AnimBlueprint']:
            selected.append({'path':p,'class':cls,'skeleton':str(data.get_tag_value('Skeleton'))})
    bp = unreal.load_asset(PLAYER)
    parts = []
    for obj in components(bp):
        if isinstance(obj, unreal.SkeletalMeshComponent):
            mesh = obj.get_editor_property('skeletal_mesh_asset')
            parts.append({'name':obj.get_name(),'path':path(obj),'mesh':path(mesh),'skeleton':path(mesh.skeleton) if mesh else None,'anim':path(obj.get_editor_property('anim_class')),'relative_location':str(obj.get_editor_property('relative_location')),'relative_rotation':str(obj.get_editor_property('relative_rotation')),'hidden':obj.get_editor_property('hidden_in_game'),'visible':obj.get_editor_property('visible')})
    write('Inventory',{'assets':selected,'components':parts,'classes':dict(Counter(a['class'] for a in selected)),'batch_docs':unreal.IKRetargetBatchOperation.run_batch_retarget.__doc__,'inputs_docs':unreal.IKRetargetBatchOperationInputs.__doc__})
    for p in [PLAYER,ANIM,'/Game/PADO/MHC/Quantum/Rig/RTG_UEFN_to_Quantum','/Game/PADO/MHC/Rig/RTG_UEFN_to_MetaHuman','/Game/PADO/MHC/Quantum/Rig/SKEL_PADO_Quantum','/Game/PADO/MHC/Character/SKEL_PADO_MetaHuman']:
        obj = unreal.load_asset(p)
        if obj:
            write(obj.get_name() + '_Before',export(obj))
    print('MHC_INSPECT_COMPLETE',len(selected),parts)

if __name__ == '__main__':
    try:
        migrate() if '-mhc-migrate' in unreal.SystemLibrary.get_command_line() else inspect()
    except Exception:
        write('Failure',{'traceback':traceback.format_exc()})
        raise
