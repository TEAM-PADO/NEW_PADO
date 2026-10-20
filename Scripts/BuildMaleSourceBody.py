"""Make the male Outfit source body: a MetaHuman reshaped to the vendor male body.

The male vendor clothing (MF_Military_MegaBundle Mesh/Male) was authored on
Mesh/Male/Body/European/SKM_Quantum_Body_Full. Outfit resizing compares the
source body and the target body vertex by vertex, so the source size needs a
MetaHuman-topology body with the vendor body's shape. The vendor body has the
MetaHuman vertex count but a different vertex order, so a MetaHuman copy is
conformed to it instead (as ConformQuantumBody.py did for the female body).

The copy is only a size reference: it is never rigged or assembled, and the
merged head+body mesh is made from its edit state.

  duplicate  copy MHC_Frigate to CHARACTER
  conform    drop the copy's rig, conform its body to the vendor body sections
  body       merged head+body mesh OUTPUT_BODY (Outfit size body)
  check      surface distance to the vendor body, clothing gaps on both bodies
Use schedule(phase) so MCP returns before the long editor work.
"""
import json
import math
import traceback
from pathlib import Path
import unreal

G = unreal
REPORT_DIR = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'QuantumMigration/MaleSourceBody'
SOURCE_CHARACTER = '/Game/PADO/MHC/Frigate/MHC_Frigate'
CHARACTER = '/Game/PADO/MHC/QuantumMale/MHC_QuantumMale'
VENDOR_BODY = '/Game/MF_Military_MegaBundle/Mesh/Male/Body/European/SKM_Quantum_Body_Full'
OUTPUT_BODY = '/Game/PADO/Item/Equipment/Outfit/Bodies/SKM_Body_QuantumMale'
CLOTHING = {
    'Shirt_Combat': '/Game/MF_Military_MegaBundle/Mesh/Male/Cloth/Shirt_Combat/SKM_Shirt_Combat_Bege',
    'Pants_InBoots': '/Game/MF_Military_MegaBundle/Mesh/Male/Pants/Pants_InBoots_Knees/SKM_Pants_InBoots_Bege',
}
# The vendor mesh combines head, body, eyes and teeth. Only the sections that
# reach below this height (torso and legs, arms in A pose) are body.
BODY_SECTION_MAX_LOW_Z = 120.0


def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value


def report(name, value):
    REPORT_DIR.mkdir(parents=True, exist_ok=True)
    (REPORT_DIR / (name + '.json')).write_text(json.dumps(value, indent=1), encoding='utf-8')
    unreal.log('MALE_BODY_' + name.upper() + '=' + json.dumps(value))


def pick(result, cls):
    items = result if isinstance(result, tuple) else (result,)
    return next(x for x in items if isinstance(x, cls))


def subsystem(character):
    s = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    if not s.is_object_added_for_editing(character):
        require(s.try_add_object_to_edit(character), 'Could not register ' + character.get_path_name())
    return s


def load_mesh(path):
    dm = unreal.DynamicMesh()
    G.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
        unreal.load_asset(path), dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    return dm


def positions(dm):
    return list(pick(G.GeometryScript_MeshQueries.get_all_vertex_positions(dm, False), unreal.GeometryScriptVectorList).convert_vector_list_to_array())


def triangles(dm):
    return list(pick(G.GeometryScript_MeshQueries.get_all_triangle_indices(dm, False), unreal.GeometryScriptTriangleList).convert_triangle_list_to_array())


def body_section_vertices(dm):
    """Vertex ids and triangles of the vendor mesh's body sections."""
    p = positions(dm)
    tris = triangles(dm)
    max_id = G.GeometryScript_Materials.get_max_material_id(dm)
    max_id = max_id[0] if isinstance(max_id, tuple) else max_id
    keep, sections = [], {}
    for material_id in range(int(max_id) + 1):
        ids = pick(G.GeometryScript_Materials.get_triangles_by_material_id(dm, material_id), unreal.GeometryScriptIndexList).convert_index_list_to_array()
        if ids:
            low = min(p[i].z for t in ids for i in (tris[t].x, tris[t].y, tris[t].z))
            sections[material_id] = round(low, 1)
            if low < BODY_SECTION_MAX_LOW_Z:
                keep.extend(tris[t] for t in ids)
    return p, keep, sections


def body_target():
    """Body-section vertices and triangle indices of the vendor mesh, for the conform solve."""
    p, tris, sections = body_section_vertices(load_mesh(VENDOR_BODY))
    remap, vertices, indices = {}, [], []
    for t in tris:
        for i in (t.x, t.y, t.z):
            if i not in remap:
                remap[i] = len(vertices)
                vertices.append(unreal.Vector3f(p[i].x, p[i].y, p[i].z))
            indices.append(remap[i])
    summary = {'mesh': VENDOR_BODY, 'sections_low_z': sections, 'vertices': len(vertices), 'triangles': len(indices) // 3}
    # A MetaHuman body has 30455 vertices; the vendor body sections have exactly that.
    require(28000 < len(vertices) < 34000, 'Unexpected body vertex count: ' + json.dumps(summary))
    return vertices, indices, summary


def duplicate():
    if not unreal.EditorAssetLibrary.does_asset_exist(CHARACTER):
        require(unreal.EditorAssetLibrary.duplicate_asset(SOURCE_CHARACTER, CHARACTER), 'Could not copy ' + SOURCE_CHARACTER)
    require(unreal.EditorAssetLibrary.save_asset(CHARACTER, only_if_is_dirty=False), 'Could not save ' + CHARACTER)
    report('duplicate', {'source': SOURCE_CHARACTER, 'character': CHARACTER})


def conform():
    c = require(unreal.load_asset(CHARACTER), 'Run duplicate first')
    s = subsystem(c)
    # A rigged character reports measurements from its DNA, which would still be
    # Frigate's; without the rig they come from the conformed edit state.
    s.remove_face_rig(c)
    vertices, indices, summary = body_target()
    mesh = unreal.ConformTargetMesh()
    mesh.set_editor_property('target_parts_type', unreal.TargetPartsType.BODY_ONLY)
    mesh.set_editor_property('body_vertices', vertices)
    mesh.set_editor_property('body_vertex_indices', indices)
    params = unreal.ConformTargetParams()
    params.set_editor_property('conform_target_mesh', mesh)
    settings = params.get_editor_property('body_conform_solve_settings')
    settings.set_editor_property('face_iterations', 0)
    params.set_editor_property('body_conform_solve_settings', settings)
    key = unreal.MetaHumanCharacterTargetMeshKey()
    key.set_editor_property('body_mesh', unreal.load_asset(VENDOR_BODY))
    require(s.conform_to_target_meshes(c, key, params), 'Body conform solve failed; see the editor log')
    s.commit_posed_state_as_a_pose(c, key)
    require(unreal.EditorAssetLibrary.save_loaded_asset(c, only_if_is_dirty=False), 'Could not save ' + CHARACTER)
    report('conform', {'character': CHARACTER, 'target': summary})


def body():
    c = require(unreal.load_asset(CHARACTER), 'Run duplicate and conform first')
    subsystem(c)
    mesh = require(unreal.PDOutfitAuthoringLibrary.create_combined_face_and_body_mesh(c, OUTPUT_BODY), 'Could not create ' + OUTPUT_BODY)
    require(unreal.EditorAssetLibrary.save_asset(OUTPUT_BODY, only_if_is_dirty=False), 'Could not save ' + OUTPUT_BODY)
    report('body', {'character': CHARACTER, 'body': mesh.get_path_name(), 'vertices': len(positions(load_mesh(OUTPUT_BODY)))})


class Surface:
    def __init__(self, dm):
        self.mesh = dm
        self.p = positions(dm)
        self.n = list(pick(G.GeometryScript_Normals.get_mesh_per_vertex_normals(dm, True), unreal.GeometryScriptVectorList).convert_vector_list_to_array())
        self.tris = triangles(dm)
        self.bvh = pick(G.GeometryScript_MeshSpatial.build_bvh_for_mesh(dm), unreal.GeometryScriptDynamicMeshBVH)

    def signed_distance(self, point):
        """Distance to the surface along its normal; negative inside the body."""
        hit = pick(G.GeometryScript_MeshSpatial.find_nearest_point_on_mesh(
            self.mesh, self.bvh, point, unreal.GeometryScriptSpatialQueryOptions()), unreal.GeometryScriptTrianglePoint)
        t, b = self.tris[hit.triangle_id], hit.bary_coords
        surface = self.p[t.x] * b.x + self.p[t.y] * b.y + self.p[t.z] * b.z
        normal = self.n[t.x] * b.x + self.n[t.y] * b.y + self.n[t.z] * b.z
        distance = (point - surface).length()
        return distance if (point - surface).dot(normal) >= 0 else -distance


def summary(values):
    values = sorted(values)
    if not values:
        return None
    return {'count': len(values), 'p10': round(values[int(len(values) * .1)], 2), 'median': round(values[len(values) // 2], 2),
            'p90': round(values[int(len(values) * .9)], 2), 'inside_percent': round(100.0 * sum(v < 0 for v in values) / len(values), 1)}


def check():
    """How well the new body stands in for the vendor body the clothes were made on."""
    new_body = Surface(load_mesh(OUTPUT_BODY))
    vendor_dm = load_mesh(VENDOR_BODY)
    vendor = Surface(vendor_dm)
    p, tris, _ = body_section_vertices(vendor_dm)
    body_ids = sorted({i for t in tris for i in (t.x, t.y, t.z)})
    rows = {'torso_legs': [], 'arms': []}
    for i in body_ids[::5]:
        rows['arms' if abs(p[i].x) > 20 and p[i].z > 80 else 'torso_legs'].append(abs(new_body.signed_distance(p[i])))
    result = {'vendor_to_new_body_cm': {k: summary(v) for k, v in rows.items()}, 'clothing_gap_cm': {}}
    for item, path in CLOTHING.items():
        cloth = positions(load_mesh(path))[::2]
        result['clothing_gap_cm'][item] = {'on_vendor_body': summary([vendor.signed_distance(g) for g in cloth]),
                                           'on_new_body': summary([new_body.signed_distance(g) for g in cloth])}
    report('check', result)
    return result


PHASES = {'duplicate': duplicate, 'conform': conform, 'body': body, 'check': check}


def schedule(phase):
    state = {'elapsed': 0.0}

    def run(delta_seconds):
        state['elapsed'] += delta_seconds
        if state['elapsed'] < .5:
            return
        unreal.unregister_slate_post_tick_callback(state['handle'])
        try:
            PHASES[phase]()
        except Exception:
            report(phase + '_error', {'error': traceback.format_exc()})
            unreal.log_error(traceback.format_exc())

    state['handle'] = unreal.register_slate_post_tick_callback(run)
    print('Scheduled male source body phase: ' + phase)
