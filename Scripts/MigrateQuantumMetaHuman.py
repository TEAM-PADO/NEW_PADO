"""Stage the existing PADO MetaHuman on the Quantum bind pose.

One-time phase order: prepare, refresh_rig, wait for can_build_meta_human, assemble,
inspect, connect, save. Use schedule() for long phases so MCP can return first.
The rig refresh is essential: an already-rigged duplicate otherwise exports its
old DNA even after a body-state joint edit. Original character and vendor assets
are never changed. Reports and pre-migration production copies live in Saved.
"""
from pathlib import Path
import json
import math
import shutil
import traceback
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
if ROOT != Path(__file__).resolve().parents[1]:
    raise RuntimeError('Wrong Unreal project')
REPORT_DIR = ROOT / 'Saved/QuantumMigration'
SOURCE = '/Game/PADO/MHC/Echo/MHC_Echo'
CHARACTER = '/Game/PADO/MHC/Quantum/Source/MHC_PADO_Quantum'
JOINT_SOURCE = '/Game/MF_Military_MegaBundle/Mesh/Female/Chest_Modules/VestDrops_2_Drops_1/SKM_F_VestDrops_2_Drops_1_Bege'
PLAYER = '/Game/PADO/Player/BP_PADOPlayer'
BUILD_PATH = '/Game/PADO/MHC/Quantum/Assembled'
# Reuse Epic's existing shared rig assets. Duplicating the entire Common tree
# causes UE 5.8 Control Rig sequence bindings to retain the original skeleton.
COMMON_PATH = '/Game/MetaHumans/Common'
ASSEMBLED_BP = BUILD_PATH + '/PADO_Quantum/BP_PADO_Quantum'
RIG_PATH = '/Game/PADO/MHC/Quantum/Rig'


def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value


def write_report(name, value):
    REPORT_DIR.mkdir(parents=True, exist_ok=True)
    (REPORT_DIR / (name + '.json')).write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding='utf-8')
    output = json.dumps(value, ensure_ascii=False)
    print('QUANTUM_' + name.upper() + '=' + (output if len(output) < 2500 else str(REPORT_DIR / (name + '.json'))))


def templates(bp):
    ss = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    seen = set()
    for handle in ss.k2_gather_subobject_data_for_blueprint(bp):
        obj = lib.get_object(lib.get_data(handle))
        if obj and obj.get_path_name() not in seen:
            seen.add(obj.get_path_name())
            yield obj


def snapshot():
    paths = [PLAYER, '/Game/PADO/MHC/Rig/ABP_MetaHuman_Retarget',
             '/Game/PADO/MHC/Rig/RTG_UEFN_to_MetaHuman', '/Game/PADO/MHC/Rig/IK_MetaHuman']
    for path in paths:
        source_file = ROOT / 'Content' / (path.removeprefix('/Game/') + '.uasset')
        target_file = REPORT_DIR / 'Before/Content' / (path.removeprefix('/Game/') + '.uasset')
        require(source_file.is_file(), 'Missing production asset: ' + str(source_file))
        if not target_file.exists():
            target_file.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source_file, target_file)
    bp = require(unreal.load_asset(PLAYER), 'Player not found')
    result = []
    for obj in templates(bp):
        if isinstance(obj, unreal.SkeletalMeshComponent):
            mesh = obj.get_editor_property('skeletal_mesh_asset')
            anim = obj.get_editor_property('anim_class')
            result.append({'component': obj.get_name(), 'object': obj.get_path_name(),
                           'mesh': mesh.get_path_name() if mesh else None,
                           'anim_class': anim.get_path_name() if anim else None})
    write_report('before', {'player': PLAYER, 'components': result})


def prepare():
    snapshot()
    require(not unreal.EditorAssetLibrary.does_asset_exist(CHARACTER), 'Quantum character already exists; inspect before rerunning prepare')
    c = require(unreal.EditorAssetLibrary.duplicate_asset(SOURCE, CHARACTER), 'Character duplication failed')
    original = unreal.load_asset(SOURCE)
    require(c.internal_collection != original.internal_collection, 'Duplicated character shares its internal collection')
    s = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    require(s.try_add_object_to_edit(c), 'Could not register duplicated character')
    mesh = require(unreal.load_asset(JOINT_SOURCE), 'Quantum reference mesh not found')
    status, positions, rotations = s.get_joints_for_body_conforming_from_template(mesh)
    require(status == unreal.ImportErrorCode.SUCCESS, 'Joint extraction failed: ' + str(status))
    require(len(positions) == 342, 'Unexpected MetaHuman joint count')
    # UE 5.8 fills rotations in DNA order, but allocates the array to the vendor
    # mesh bone count (353). Only the first 342 entries are initialized. The
    # character setter requires the DNA count, not the vendor's extra IK bones.
    rotations = rotations[:len(positions)]
    require(all(math.isfinite(float(v)) for p in positions for v in (p.x, p.y, p.z)), 'Invalid position data')
    require(all(math.isfinite(float(v)) for p in rotations for v in (p.x, p.y, p.z)), 'Invalid rotation data')
    require(s.set_body_joints(c, positions, rotations, True), 'Quantum joint application failed')
    s.commit_body_state(c)
    require(unreal.EditorAssetLibrary.save_loaded_asset(c, only_if_is_dirty=False), 'Could not save Quantum character')
    write_report('prepared', {'character': CHARACTER, 'joint_source': JOINT_SOURCE,
                             'joints': len(positions), 'import_helper_joints': True,
                             'has_high_resolution_textures': c.has_high_resolution_textures,
                             'can_build': s.can_build_meta_human(c, True)})


def assemble():
    c = require(unreal.load_asset(CHARACTER), 'Prepare the Quantum character first')
    s = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    if not s.is_object_added_for_editing(c):
        require(s.try_add_object_to_edit(c), 'Could not register Quantum character')
    require(s.can_build_meta_human(c, True), 'Character not ready; inspect editor log')
    p = unreal.MetaHumanCharacterEditorBuildParameters()
    p.pipeline_type = unreal.MetaHumanDefaultPipelineType.OPTIMIZED
    p.pipeline_quality = unreal.MetaHumanQualityLevel.HIGH
    p.absolute_build_path = BUILD_PATH
    p.common_folder_path = COMMON_PATH
    p.name_override = 'PADO_Quantum'
    p.enable_wardrobe_item_validation = True
    quantum_path = RIG_PATH + '/SKEL_PADO_Quantum'
    if not unreal.EditorAssetLibrary.does_asset_exist(quantum_path):
        require(unreal.EditorAssetLibrary.duplicate_asset(unreal.load_asset(JOINT_SOURCE).skeleton.get_path_name(), quantum_path),
                'Could not create project-owned Quantum skeleton')
    quantum = require(unreal.load_asset(quantum_path), 'Project Quantum skeleton missing')
    require(unreal.EditorAssetLibrary.save_loaded_asset(quantum, only_if_is_dirty=False), 'Could not save Quantum skeleton')
    # These editor-only properties have no Python snake-case aliases; their
    # reflected C++ names must be used. Preserve this on the authored duplicate.
    c.internal_collection.get_editor_property('Pipeline').get_editor_property('EditorPipeline').set_editor_property('BodySkeleton', quantum)
    # UE 5.8 protects BuildParameters.PipelineOverride from Python. The subsystem
    # constructs its own optimized pipeline from this verified default class.
    # Temporarily supply the desired skeleton to that constructor, restoring
    # the engine default even if assembly reports a native scripting exception.
    default_pipeline = unreal.get_default_object(unreal.load_asset('/MetaHumanCharacter/BuildPipeline/BP_DefaultLegacyPipeline_High').generated_class())
    editor_defaults = default_pipeline.get_editor_property('EditorPipeline')
    previous_skeleton = editor_defaults.get_editor_property('BodySkeleton')
    editor_defaults.set_editor_property('BodySkeleton', quantum)
    try:
        s.build_meta_human(c, p)
    finally:
        editor_defaults.set_editor_property('BodySkeleton', previous_skeleton)
    write_report('assembly_requested', {'character': CHARACTER, 'output': BUILD_PATH,
                                        'common': COMMON_PATH, 'pipeline': 'UE Optimized High'})


def inspect_assembly():
    bp = require(unreal.load_asset(ASSEMBLED_BP), 'Assembly Blueprint not found')
    objects = []
    for obj in templates(bp):
        row = {'name': obj.get_name(), 'class': obj.get_class().get_name(), 'path': obj.get_path_name()}
        if isinstance(obj, unreal.SkeletalMeshComponent):
            mesh = obj.get_editor_property('skeletal_mesh_asset')
            row['mesh'] = mesh.get_path_name() if mesh else None
            row['anim_class'] = str(obj.get_editor_property('anim_class'))
        if isinstance(obj, unreal.GroomComponent):
            row['groom'] = str(obj.get_editor_property('groom_asset'))
            row['binding'] = str(obj.get_editor_property('binding_asset'))
        objects.append(row)
    body_row = require(next((r for r in objects if r['name'].startswith('Body_') and r.get('mesh')), None), 'Assembled Body missing')
    body = unreal.load_asset(body_row['mesh'])
    source = unreal.load_asset(JOINT_SOURCE)
    comps = []
    poses = []
    parents = []
    for mesh in [body, source]:
        comp = unreal.new_object(unreal.SkeletalMeshComponent)
        comp.set_skeletal_mesh_asset(mesh)
        comps.append(comp)
        poses.append({str(comp.get_bone_name(i)): comp.get_ref_pose_transform(i) for i in range(comp.get_num_bones())})
        parents.append({str(comp.get_bone_name(i)): str(comp.get_parent_bone(comp.get_bone_name(i))) for i in range(comp.get_num_bones())})
    mismatches = []
    for bone, actual in poses[0].items():
        expected = poses[1].get(bone)
        if expected is None:
            mismatches.append({'bone': bone, 'missing_in_quantum': True})
            continue
        a, b = actual.translation, expected.translation
        delta = math.sqrt((a.x-b.x)**2 + (a.y-b.y)**2 + (a.z-b.z)**2)
        a, b = actual.rotation, expected.rotation
        dot = abs(a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w)
        angle = math.degrees(2 * math.acos(min(1.0, dot)))
        if delta > .02 or angle > .15 or parents[0][bone] != parents[1][bone]:
            mismatches.append({'bone': bone, 'translation_delta_cm': delta, 'rotation_delta_deg': angle,
                               'parent_match': parents[0][bone] == parents[1][bone]})
    # MetaHuman's regenerated twist/corrective rig slightly normalizes helper
    # placement. Keep a strict bound on those specific helpers; core joints
    # must meet the tighter numerical comparison above.
    helper_adjustments = [r for r in mismatches if not r.get('missing_in_quantum')
                          and any(token in r['bone'] for token in ['twist', 'correctiveRoot', 'bicep', 'tricep'])
                          and r['parent_match'] and r['translation_delta_cm'] <= .2 and r['rotation_delta_deg'] <= .5]
    blocking = [r for r in mismatches if r not in helper_adjustments]
    write_report('assembly_inspection', {'blueprint': ASSEMBLED_BP, 'components': objects,
                                         'body_skeleton': body.skeleton.get_path_name(),
                                         'body_bones': len(poses[0]), 'reference_pose_mismatches': mismatches,
                                         'helper_adjustments': helper_adjustments, 'blocking_pose_mismatches': blocking})


def save_assembly():
    paths = ['/Game/PADO/MHC/Quantum/Source', RIG_PATH, BUILD_PATH]
    for path in paths:
        require(unreal.EditorAssetLibrary.save_directory(path, only_if_is_dirty=True, recursive=True),
                'Saving generated Quantum packages failed: ' + path)
    write_report('saved', {'roots': paths})


def refresh_rig():
    c = require(unreal.load_asset(CHARACTER), 'Quantum character missing')
    s = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    require(s.is_object_added_for_editing(c), 'Quantum character not registered')
    # A rigged duplicate retains its old Body DNA. Rebuild that DNA from the
    # edited body state instead of exporting the original bind pose again.
    s.remove_face_rig(c)
    status, positions, rotations = s.get_joints_for_body_conforming_from_template(unreal.load_asset(JOINT_SOURCE))
    require(status == unreal.ImportErrorCode.SUCCESS, 'Quantum joint extraction failed')
    require(s.set_body_joints(c, positions, rotations[:len(positions)], True), 'Reapplying joints failed')
    s.commit_body_state(c)
    request_rig()


def request_rig():
    c = require(unreal.load_asset(CHARACTER), 'Quantum character missing')
    s = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    p = unreal.MetaHumanCharacterAutoRiggingRequestParams()
    p.blocking = False
    p.report_progress = False
    p.rig_type = unreal.MetaHumanRigType.JOINTS_AND_BLEND_SHAPES
    s.request_auto_rigging(c, p)
    write_report('rig_requested', {'character': CHARACTER, 'rig': 'joints_and_blendshapes', 'can_build': s.can_build_meta_human(c)})


def connect():
    inspection = json.loads((REPORT_DIR / 'assembly_inspection.json').read_text(encoding='utf-8'))
    require(not inspection['blocking_pose_mismatches'], 'Generated bind pose does not match Quantum; refusing to modify player')
    assembled = require(unreal.load_asset(ASSEMBLED_BP), 'Assembly Blueprint missing')
    source_components = {obj.get_name(): obj for obj in templates(assembled)}
    body_template = source_components['Body_GEN_VARIABLE']
    body = body_template.get_editor_property('skeletal_mesh_asset')
    face_template = source_components['Face_GEN_VARIABLE']

    def duplicate(source, destination):
        require(not unreal.EditorAssetLibrary.does_asset_exist(destination), 'Destination already exists: ' + destination)
        return require(unreal.EditorAssetLibrary.duplicate_asset(source, destination), 'Could not duplicate ' + source)

    quantum_skeleton = require(unreal.load_asset(RIG_PATH + '/SKEL_PADO_Quantum'), 'Canonical Quantum skeleton missing')
    require(body.skeleton == quantum_skeleton, 'Assembly did not use the project Quantum skeleton')
    target_rig = duplicate('/Game/PADO/MHC/Rig/IK_MetaHuman', RIG_PATH + '/IK_PADO_Quantum')
    require(unreal.IKRigController.get_controller(target_rig).set_skeletal_mesh(body), 'Quantum IK Rig rejected body mesh')
    retargeter = duplicate('/Game/PADO/MHC/Rig/RTG_UEFN_to_MetaHuman', RIG_PATH + '/RTG_UEFN_to_Quantum')
    controller = unreal.IKRetargeterController.get_controller(retargeter)
    controller.set_ik_rig(unreal.RetargetSourceOrTarget.TARGET, target_rig)
    controller.set_preview_mesh(unreal.RetargetSourceOrTarget.TARGET, body)
    controller.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
    animation = duplicate('/Game/PADO/MHC/Rig/ABP_MetaHuman_Retarget', RIG_PATH + '/ABP_PADO_Quantum_Retarget')
    animation.set_editor_property('target_skeleton', quantum_skeleton)
    node = require(unreal.find_object(None, animation.get_path_name() + ':AnimGraph.AnimGraphNode_RetargetPoseFromMesh_0'),
                   'Expected retarget AnimGraph node is missing')
    node_data = node.get_editor_property('Node')
    node_data.set_editor_property('IKRetargeterAsset', retargeter)
    node.set_editor_property('Node', node_data)
    require(unreal.BlueprintEditorLibrary.compile_blueprint(animation), 'Quantum retarget AnimBP compilation failed')
    require('UP_TO_DATE' in str(animation.get_editor_property('status')), 'Quantum retarget AnimBP has compiler issues')
    for asset in [quantum_skeleton, body, target_rig, retargeter, animation]:
        require(unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), 'Saving Quantum rig failed: ' + asset.get_name())

    player = require(unreal.load_asset(PLAYER), 'Player Blueprint missing')
    changes = []
    for obj in templates(player):
        other = source_components.get(obj.get_name())
        if obj.get_name() == 'Body_GEN_VARIABLE':
            obj.set_editor_property('skeletal_mesh_asset', body)
            obj.set_editor_property('anim_class', animation.generated_class())
            obj.set_editor_property('override_materials', [])
            changes.append({'component': obj.get_name(), 'mesh': body.get_path_name(), 'anim': animation.get_path_name()})
        elif obj.get_name() == 'Face_GEN_VARIABLE':
            mesh = face_template.get_editor_property('skeletal_mesh_asset')
            obj.set_editor_property('skeletal_mesh_asset', mesh)
            obj.set_editor_property('anim_class', face_template.get_editor_property('anim_class'))
            obj.set_editor_property('override_materials', [])
            changes.append({'component': obj.get_name(), 'mesh': mesh.get_path_name()})
        elif other and isinstance(obj, unreal.GroomComponent):
            for prop in ['groom_asset', 'binding_asset', 'override_materials']:
                obj.set_editor_property(prop, other.get_editor_property(prop))
            changes.append({'component': obj.get_name(), 'binding': str(obj.get_editor_property('binding_asset'))})
        elif other and isinstance(obj, unreal.LODSyncComponent):
            for prop in ['num_lods', 'min_lod', 'forced_lod', 'components_to_sync', 'custom_lod_mapping']:
                obj.set_editor_property(prop, other.get_editor_property(prop))
    require(unreal.BlueprintEditorLibrary.compile_blueprint(player), 'PADOPlayer compilation failed')
    require('UP_TO_DATE' in str(player.get_editor_property('status')), 'PADOPlayer has compiler issues')
    effective = {obj.get_name(): obj for obj in templates(player)}
    require(effective['Body_GEN_VARIABLE'].get_editor_property('skeletal_mesh_asset') == body, 'Body assignment lost during compilation')
    require(effective['Body_GEN_VARIABLE'].get_editor_property('anim_class') == animation.generated_class(), 'Animation assignment lost during compilation')
    require(unreal.EditorAssetLibrary.save_loaded_asset(player, only_if_is_dirty=False), 'Could not save PADOPlayer')
    write_report('connected', {'player': PLAYER, 'canonical_skeleton': quantum_skeleton.get_path_name(),
                                'retargeter': retargeter.get_path_name(), 'changes': changes})


def cleanup_attempt():
    shadow = '/Game/PADO/MHC/Quantum/Common'
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    assets = registry.get_assets_by_path(shadow, recursive=True) or []
    options = unreal.AssetRegistryDependencyOptions(include_hard_package_references=True, include_soft_package_references=True)
    external = [(str(a.package_name), str(r)) for a in assets
                for r in (registry.get_referencers(a.package_name, options) or [])
                if not str(r).startswith(shadow + '/')]
    require(not external, 'Unused Common copy still has incoming references: ' + str(external))
    # This exact folder did not exist before the migration and is no longer
    # referenced after switching assembly to Epic's existing shared Common.
    if assets:
        require(unreal.EditorAssetLibrary.delete_directory(shadow), 'Could not remove unused Common attempt')
    attempts = REPORT_DIR / 'Attempts'
    attempts.mkdir(exist_ok=True)
    for name in ['assemble_error', 'connect_error', 'refresh_rig_error']:
        path = REPORT_DIR / (name + '.json')
        if path.exists() and not (attempts / path.name).exists():
            path.rename(attempts / path.name)
    write_report('cleanup', {'removed_unreferenced_attempt_assets': len(assets), 'shadow_folder': shadow})


def schedule(phase):
    """Return to the MCP transport before running a long native editor task."""
    state = {'elapsed': 0.0}

    def run_next_tick(delta_seconds):
        state['elapsed'] += delta_seconds
        if state['elapsed'] < .5:
            return
        unreal.unregister_slate_post_tick_callback(state['handle'])
        try:
            {'prepare': prepare, 'assemble': assemble, 'inspect': inspect_assembly, 'save': save_assembly,
             'refresh_rig': refresh_rig, 'connect': connect, 'cleanup_attempt': cleanup_attempt}[phase]()
        except Exception:
            write_report(phase + '_error', {'error': traceback.format_exc()})
            unreal.log_error(traceback.format_exc())

    state['handle'] = unreal.register_slate_post_tick_callback(run_next_tick)
    print('Scheduled Quantum phase: ' + phase)


if __name__ == '__main__':
    {'snapshot': snapshot, 'prepare': prepare, 'assemble': assemble, 'inspect': inspect_assembly, 'save': save_assembly,
     'refresh_rig': refresh_rig, 'connect': connect, 'cleanup_attempt': cleanup_attempt}[globals().get('PHASE', 'snapshot')]()
