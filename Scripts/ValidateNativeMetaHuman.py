"""Read back the saved native MetaHuman animation graph and all migrated animation metadata."""
import json
import traceback
from pathlib import Path
import unreal

ROOT=Path('F:/UE_Project/NEW_PADO')
REPORT=ROOT/'Saved/MetaHumanNativeMigration'
SOURCE='/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SK_UEFN_Mannequin'

def require(value,message):
    if not value: raise RuntimeError(message)

def export(obj,names=None,owned=False):
    return json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(obj,names or [],owned))

def run():
    receipt=json.loads((REPORT/'Applied.json').read_text(encoding='utf-8'))
    mapping=receipt['mapping']
    canonical=unreal.load_asset(receipt['skeleton'])
    reg=unreal.AssetRegistryHelpers.get_asset_registry()
    reg.search_all_assets(True)
    legacy=set(mapping)
    failures=[]
    metadata_fields=['RateScale','AdditiveAnimType','RefPoseType','RefFrameIndex','bEnableRootMotion','bForceRootLock','RootMotionRootLock']
    sequences=0
    for old,new in mapping.items():
        src=unreal.load_asset(old)
        dst=unreal.load_asset(new)
        if not dst:
            failures.append({'path':new,'error':'missing'})
            continue
        if isinstance(dst,unreal.AnimationAsset):
            if dst.get_editor_property('skeleton')!=canonical: failures.append({'path':new,'error':'wrong skeleton'})
        if isinstance(dst,unreal.AnimSequence):
            sequences+=1
            a=export(src,metadata_fields)['object']['properties']
            b=export(dst,metadata_fields)['object']['properties']
            if a!=b: failures.append({'path':new,'error':'playback/additive/root motion metadata changed','source':a,'target':b})
            if abs(src.get_play_length()-dst.get_play_length())>0.0001:
                failures.append({'path':new,'error':'duration changed'})
        deps=set(str(p) for p in reg.get_dependencies(new,unreal.AssetRegistryDependencyOptions(include_soft_package_references=True,include_hard_package_references=True)))
        remaining=sorted(deps&legacy)
        if remaining: failures.append({'path':new,'error':'legacy animation dependency','references':remaining})
    bp=unreal.load_asset('/Game/PADO/Player/BP_PADOPlayer')
    anim=unreal.load_asset('/Game/PADO/Player/ABP_PADOPlayer')
    require(anim.get_editor_property('target_skeleton')==canonical,'Main AnimBP still uses source skeleton')
    graph=export(anim,owned=True)
    text=json.dumps(graph)
    require('AnimGraphNode_RetargetPoseFromMesh' not in text,'Main graph still retargets a source mesh')
    for old in legacy|{SOURCE}:
        if old+'.' in text: failures.append({'path':anim.get_path_name(),'error':'legacy graph reference','reference':old})
    subsystem=unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    lib=unreal.SubobjectDataBlueprintFunctionLibrary
    objects=[lib.get_object(lib.get_data(h)) for h in subsystem.k2_gather_subobject_data_for_blueprint(bp)]
    require(not any(o and o.get_name()=='Body_GEN_VARIABLE' for o in objects),'Old Body component remains')
    native=next(o for o in objects if o and o.get_name()=='CharacterMesh0')
    require(native.get_editor_property('skeletal_mesh_asset').skeleton==canonical,'Native character mesh is not MetaHuman')
    require(native.get_editor_property('anim_class')==anim.generated_class(),'Native character mesh uses wrong AnimBP')
    require(native.get_editor_property('visible'),'Native body is hidden')
    motion_samples=[]
    for old,new in mapping.items():
        if '/Walk/' not in old:
            continue
        seq=unreal.load_asset(new)
        if not isinstance(seq,unreal.AnimSequence) or seq.get_play_length()<0.3:
            continue
        frames=unreal.AnimationLibrary.get_num_frames(seq)
        a=unreal.AnimationLibrary.get_bone_pose_for_frame(seq,'calf_l',0,False)
        b=unreal.AnimationLibrary.get_bone_pose_for_frame(seq,'calf_l',max(1,frames//3),False)
        delta=max(abs(getattr(a.rotation,k)-getattr(b.rotation,k)) for k in ['x','y','z','w'])
        motion_samples.append({'animation':new,'calf_rotation_delta':delta})
        if delta>0.001: break
    require(any(s['calf_rotation_delta']>0.001 for s in motion_samples),'Baked walking pose contains no skeletal motion')
    for p in [bp,anim,unreal.load_asset('/Game/PADO/MHC/Rig/ABP_PDMetaHuman_PostProcess')]:
        require('UP_TO_DATE' in str(p.get_editor_property('status')),'Blueprint compile status '+p.get_path_name())
    result={'success':not failures,'sequences_checked':sequences,'assets_checked':len(mapping),'native_mesh':native.get_editor_property('skeletal_mesh_asset').get_path_name(),'native_anim':native.get_editor_property('anim_class').get_path_name(),'skeleton':canonical.get_path_name(),'motion_samples':motion_samples,'failures':failures}
    (REPORT/'ReadbackValidation.json').write_text(json.dumps(result,indent=2,ensure_ascii=False),encoding='utf-8')
    require(not failures,'Readback found '+str(len(failures))+' migration issues')
    print('MHC_READBACK_OK',len(mapping),sequences)

if __name__=='__main__':
    try: run()
    except Exception:
        (REPORT/'ValidationFailure.json').write_text(json.dumps({'traceback':traceback.format_exc()},indent=2),encoding='utf-8')
        raise
