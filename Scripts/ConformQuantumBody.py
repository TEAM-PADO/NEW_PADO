"""Fit the PADO MetaHuman body surface to the Quantum body, then re-rig and re-assemble.

The first migration (MigrateQuantumMetaHuman.py) only imported the Quantum joint
positions. The original body surface stayed in place over those joints, which
stretched the neck and raised the shoulders. This conforms the parametric body
to the vendor body mesh (torso/arm sections only). The conform also re-fits the
face, so restore_face copies the original PADO face back. Then the exact
Quantum joints are re-applied, the character is re-rigged
and re-assembled into the same output paths, so BP_PADOPlayer keeps its
references.

Phase order: conform, restore_face, rerig, wait for can_build_meta_human, assemble (from
MigrateQuantumMetaHuman), inspect, save, refresh_retarget, reconnect,
surface_fit. Use schedule() for long phases so MCP can return first.
"""
from pathlib import Path
import json
import math
import runpy
import shutil
import traceback
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
if ROOT != Path(__file__).resolve().parents[1]:
    raise RuntimeError('Wrong Unreal project')
MIGRATE = runpy.run_path(str(ROOT / 'Scripts/MigrateQuantumMetaHuman.py'))
REPORT_DIR = MIGRATE['REPORT_DIR']
CHARACTER = MIGRATE['CHARACTER']
JOINT_SOURCE = MIGRATE['JOINT_SOURCE']
BODY_TARGET = '/Game/MF_Military_MegaBundle/Mesh/Female/Body/SKM_Vivan_Basemesh'
# The vendor mesh combines head, body, eyes, teeth and brow cards. Only the
# sections that reach below this height (torso, legs, arms in A pose) are body.
BODY_SECTION_MAX_LOW_Z = 120.0
require = MIGRATE['require']
write_report = MIGRATE['write_report']


def subsystem(c):
    s = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    if not s.is_object_added_for_editing(c):
        require(s.try_add_object_to_edit(c), 'Could not register Quantum character')
    return s


def pick(result, cls):
    items = result if isinstance(result, tuple) else (result,)
    return next(x for x in items if isinstance(x, cls))


def body_target():
    """Vertices and triangles of the vendor mesh's body sections, in mesh space."""
    G = unreal
    dm = unreal.DynamicMesh()
    G.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
        unreal.load_asset(BODY_TARGET), dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    positions = pick(G.GeometryScript_MeshQueries.get_all_vertex_positions(dm, False), unreal.GeometryScriptVectorList).convert_vector_list_to_array()
    triangles = pick(G.GeometryScript_MeshQueries.get_all_triangle_indices(dm, False), unreal.GeometryScriptTriangleList).convert_triangle_list_to_array()
    max_id = G.GeometryScript_Materials.get_max_material_id(dm)
    max_id = max_id[0] if isinstance(max_id, tuple) else max_id
    sections = {}
    for material_id in range(int(max_id) + 1):
        ids = pick(G.GeometryScript_Materials.get_triangles_by_material_id(dm, material_id), unreal.GeometryScriptIndexList).convert_index_list_to_array()
        if ids:
            low = min(positions[i].z for t in ids for i in (triangles[t].x, triangles[t].y, triangles[t].z))
            sections[material_id] = (ids, low)
    keep = [m for m, (_, low) in sections.items() if low < BODY_SECTION_MAX_LOW_Z]
    remap, vertices, indices = {}, [], []
    for material_id in keep:
        for t in sections[material_id][0]:
            for i in (triangles[t].x, triangles[t].y, triangles[t].z):
                if i not in remap:
                    remap[i] = len(vertices)
                    p = positions[i]
                    vertices.append(unreal.Vector3f(p.x, p.y, p.z))
                indices.append(remap[i])
    zs = [v.z for v in vertices]
    summary = {'mesh': BODY_TARGET, 'sections_kept': keep, 'sections_low_z': {m: round(low, 1) for m, (_, low) in sections.items()},
               'vertices': len(vertices), 'triangles': len(indices) // 3, 'z_range': [round(min(zs), 1), round(max(zs), 1)]}
    # A MetaHuman body has 30455 vertices. Seam splits between the vendor's two
    # body UV sections may add some; anything far off means the wrong sections.
    require(28000 < len(vertices) < 34000, 'Unexpected body vertex count: ' + json.dumps(summary))
    return vertices, indices, summary


def target_key():
    key = unreal.MetaHumanCharacterTargetMeshKey()
    key.set_editor_property('body_mesh', unreal.load_asset(BODY_TARGET))
    return key


def backup_character():
    source = ROOT / 'Content' / (CHARACTER.removeprefix('/Game/') + '.uasset')
    target = REPORT_DIR / 'BeforeConform/Content' / (CHARACTER.removeprefix('/Game/') + '.uasset')
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)


def conform():
    backup_character()
    c = require(unreal.load_asset(CHARACTER), 'Quantum character missing')
    s = subsystem(c)
    vertices, indices, summary = body_target()
    mesh = unreal.ConformTargetMesh()
    mesh.set_editor_property('target_parts_type', unreal.TargetPartsType.BODY_ONLY)
    mesh.set_editor_property('body_vertices', vertices)
    mesh.set_editor_property('body_vertex_indices', indices)
    params = unreal.ConformTargetParams()
    params.set_editor_property('conform_target_mesh', mesh)
    settings = params.get_editor_property('body_conform_solve_settings')
    # Body step only, like the editor's "Conform Body" button; the face keeps
    # its identity and is only re-fitted to the new neck.
    settings.set_editor_property('face_iterations', 0)
    params.set_editor_property('body_conform_solve_settings', settings)
    key = target_key()
    require(s.conform_to_target_meshes(c, key, params), 'Body conform solve failed; inspect editor log')
    s.commit_posed_state_as_a_pose(c, key)
    require(unreal.EditorAssetLibrary.save_loaded_asset(c, only_if_is_dirty=False), 'Could not save conformed character')
    write_report('conformed', {'character': CHARACTER, 'target': summary})


def restore_face():
    """Put the original PADO face back after the body conform.

    Committing the conform in A pose re-fits the face to the conformed body: it
    replaces the face model coefficients and resets the head scale and the
    high-frequency detail delta. Copy all three back from the original character.
    """
    c = require(unreal.load_asset(CHARACTER), 'Quantum character missing')
    original = require(unreal.load_asset(MIGRATE['SOURCE']), 'Original character missing')
    s = subsystem(c)
    subsystem(original)
    coefficients = list(s.get_face_model_coefficients(original))
    before = list(s.get_face_model_coefficients(c))
    require(len(coefficients) == len(before), 'Face model coefficient counts differ')
    s.set_face_model_coefficients(c, coefficients)
    s.commit_face_state(c)
    # FaceEvaluationSettings is VisibleAnywhere (read-only to Python) and has no
    # Python commit call. NarshaMCP's ImportText setter writes it on this one
    # object; the edit state reads it from the asset when the character is
    # registered again.
    settings = original.get_editor_property('face_evaluation_settings')
    text = '(GlobalDelta=%.9f,HighFrequencyDelta=%.9f,HeadScale=%.9f)' % (
        settings.global_delta, settings.high_frequency_delta, settings.head_scale)
    result = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(c.get_path_name(), 'FaceEvaluationSettings', text, False))
    require(result.get('success'), 'Setting face evaluation settings failed: ' + json.dumps(result))
    applied = c.get_editor_property('face_evaluation_settings')
    require(all(abs(getattr(applied, f) - getattr(settings, f)) < 1e-5 for f in ('global_delta', 'high_frequency_delta', 'head_scale')),
            'Face evaluation settings were not applied: ' + str(applied.to_dict()))
    s.remove_object_to_edit(original)
    s.remove_object_to_edit(c)
    s = subsystem(c)
    after = list(s.get_face_model_coefficients(c))
    require(max(abs(a - b) for a, b in zip(after, coefficients)) < 1e-4, 'Face model coefficients were not restored')
    kept = c.get_editor_property('face_evaluation_settings')
    require(all(abs(getattr(kept, f) - getattr(settings, f)) < 1e-5 for f in ('global_delta', 'high_frequency_delta', 'head_scale')),
            'Face evaluation settings were reset on registration: ' + str(kept.to_dict()))
    require(unreal.EditorAssetLibrary.save_loaded_asset(c, only_if_is_dirty=False), 'Could not save Quantum character')
    write_report('face_restored', {'character': CHARACTER, 'source': MIGRATE['SOURCE'],
                                   'max_coefficient_change': max(abs(a - b) for a, b in zip(before, coefficients)),
                                   'face_evaluation_settings': str(c.get_editor_property('face_evaluation_settings').to_dict())})


def rerig():
    c = require(unreal.load_asset(CHARACTER), 'Quantum character missing')
    s = subsystem(c)
    # A rigged character keeps exporting its old body DNA; drop the rig first.
    s.remove_face_rig(c)
    status, positions, rotations = s.get_joints_for_body_conforming_from_template(unreal.load_asset(JOINT_SOURCE))
    require(status == unreal.ImportErrorCode.SUCCESS, 'Quantum joint extraction failed')
    # The surface now matches the Quantum body, so pinning the exact Quantum
    # joints only removes the solver's small estimation error.
    require(s.set_body_joints(c, positions, rotations[:len(positions)], True), 'Applying Quantum joints failed')
    s.commit_body_state(c)
    MIGRATE['request_rig']()


def refresh_retarget():
    rig = MIGRATE['RIG_PATH']
    retargeter = require(unreal.load_asset(rig + '/RTG_UEFN_to_Quantum'), 'Quantum retargeter missing')
    controller = unreal.IKRetargeterController.get_controller(retargeter)
    controller.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
    animation = require(unreal.load_asset(rig + '/ABP_PADO_Quantum_Retarget'), 'Quantum retarget AnimBP missing')
    require(unreal.BlueprintEditorLibrary.compile_blueprint(animation), 'Quantum retarget AnimBP compilation failed')
    player = require(unreal.load_asset(MIGRATE['PLAYER']), 'Player Blueprint missing')
    require(unreal.BlueprintEditorLibrary.compile_blueprint(player), 'PADOPlayer compilation failed')
    require('UP_TO_DATE' in str(player.get_editor_property('status')), 'PADOPlayer has compiler issues')
    for asset in [retargeter, animation]:
        require(unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), 'Saving failed: ' + asset.get_name())
    write_report('retarget_refreshed', {'retargeter': retargeter.get_path_name()})


def reconnect():
    """Point BP_PADOPlayer at the re-assembled assets.

    Re-assembly replaces the Body/Face/groom binding objects at the same paths
    and moves the old ones to /Engine/Transient. The loaded player Blueprint
    keeps pointing at those transient objects (and loses its groom bindings)
    until its templates are set again.
    """
    templates = MIGRATE['templates']
    assembled = require(unreal.load_asset(MIGRATE['ASSEMBLED_BP']), 'Assembly Blueprint missing')
    source = {obj.get_name(): obj for obj in templates(assembled)}
    body = source['Body_GEN_VARIABLE'].get_editor_property('skeletal_mesh_asset')
    face = source['Face_GEN_VARIABLE']
    skeleton = require(unreal.load_asset(MIGRATE['RIG_PATH'] + '/SKEL_PADO_Quantum'), 'Canonical Quantum skeleton missing')
    require(body.skeleton == skeleton, 'Assembly did not use the project Quantum skeleton')
    player = require(unreal.load_asset(MIGRATE['PLAYER']), 'Player Blueprint missing')
    for obj in templates(player):
        other = source.get(obj.get_name())
        if obj.get_name() == 'Body_GEN_VARIABLE':
            obj.set_editor_property('skeletal_mesh_asset', body)
        elif obj.get_name() == 'Face_GEN_VARIABLE':
            obj.set_editor_property('skeletal_mesh_asset', face.get_editor_property('skeletal_mesh_asset'))
            obj.set_editor_property('anim_class', face.get_editor_property('anim_class'))
        elif other and isinstance(obj, unreal.GroomComponent):
            for prop in ['groom_asset', 'binding_asset', 'override_materials']:
                obj.set_editor_property(prop, other.get_editor_property(prop))
        elif other and isinstance(obj, unreal.LODSyncComponent):
            for prop in ['num_lods', 'min_lod', 'forced_lod', 'components_to_sync', 'custom_lod_mapping']:
                obj.set_editor_property(prop, other.get_editor_property(prop))
    require(unreal.BlueprintEditorLibrary.compile_blueprint(player), 'PADOPlayer compilation failed')
    require('UP_TO_DATE' in str(player.get_editor_property('status')), 'PADOPlayer has compiler issues')
    references = {}
    for obj in templates(player):
        if isinstance(obj, unreal.SkeletalMeshComponent):
            mesh = obj.get_editor_property('skeletal_mesh_asset')
            references[obj.get_name()] = mesh.get_path_name() if mesh else None
        elif isinstance(obj, unreal.GroomComponent):
            binding = obj.get_editor_property('binding_asset')
            references[obj.get_name()] = binding.get_path_name() if binding else None
    stale = {k: v for k, v in references.items() if v and v.startswith('/Engine/Transient')}
    require(not stale, 'Player still references replaced assets: ' + json.dumps(stale))
    require(references.get('Body_GEN_VARIABLE') == body.get_path_name(), 'Body assignment lost during compilation')
    require(unreal.EditorAssetLibrary.save_loaded_asset(player, only_if_is_dirty=False), 'Could not save PADOPlayer')
    write_report('reconnected', {'player': MIGRATE['PLAYER'], 'references': references})


def surface_fit():
    """Distance from the assembled body's vertices to the Quantum body surface (vertex proxy)."""
    inspection = json.loads((REPORT_DIR / 'assembly_inspection.json').read_text(encoding='utf-8'))
    body_path = next(r['mesh'] for r in inspection['components'] if r['name'].startswith('Body_') and r.get('mesh'))
    G = unreal
    dm = unreal.DynamicMesh()
    G.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
        unreal.load_asset(body_path), dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    body = list(pick(G.GeometryScript_MeshQueries.get_all_vertex_positions(dm, False), unreal.GeometryScriptVectorList).convert_vector_list_to_array())
    target, _, _ = body_target()
    cell = 2.0
    grid = {}
    for p in target:
        grid.setdefault((int(p.x // cell), int(p.y // cell), int(p.z // cell)), []).append(p)
    rows = {'torso_legs': [], 'arms': []}
    for p in body[::7]:
        key = (int(p.x // cell), int(p.y // cell), int(p.z // cell))
        best = 99.0
        for r in range(4):
            for dx in range(-r, r + 1):
                for dy in range(-r, r + 1):
                    for dz in range(-r, r + 1):
                        for q in grid.get((key[0] + dx, key[1] + dy, key[2] + dz), ()):
                            best = min(best, math.sqrt((p.x - q.x) ** 2 + (p.y - q.y) ** 2 + (p.z - q.z) ** 2))
            if best < cell * r:
                break
        # Arms are posed by the solver, so report them apart from the torso.
        rows['arms' if abs(p.x) > 20 and p.z > 80 else 'torso_legs'].append(best)
    result = {}
    for name, values in rows.items():
        values.sort()
        result[name] = {'samples': len(values), 'median_cm': round(values[len(values) // 2], 2),
                        'p90_cm': round(values[int(len(values) * .9)], 2), 'max_cm': round(values[-1], 2)}
    write_report('surface_fit', {'body': body_path, 'target': BODY_TARGET, 'distance': result})


PHASES = {'conform': conform, 'restore_face': restore_face, 'rerig': rerig, 'refresh_retarget': refresh_retarget, 'reconnect': reconnect, 'surface_fit': surface_fit,
          'assemble': MIGRATE['assemble'], 'inspect': MIGRATE['inspect_assembly'], 'save': MIGRATE['save_assembly']}


def schedule(phase):
    """Return to the MCP transport before running a long native editor task."""
    state = {'elapsed': 0.0}

    def run_next_tick(delta_seconds):
        state['elapsed'] += delta_seconds
        if state['elapsed'] < .5:
            return
        unreal.unregister_slate_post_tick_callback(state['handle'])
        try:
            PHASES[phase]()
        except Exception:
            write_report(phase + '_error', {'error': traceback.format_exc()})
            unreal.log_error(traceback.format_exc())

    state['handle'] = unreal.register_slate_post_tick_callback(run_next_tick)
    print('Scheduled Quantum conform phase: ' + phase)
