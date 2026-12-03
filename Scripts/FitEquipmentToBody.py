"""Refit vendor equipment meshes from the Quantum body onto another MetaHuman body.

The MF_Military_MegaBundle gear was authored on the vendor's Quantum body. The
PADO Quantum body (MHC_PADO_Quantum, conformed to that vendor body) and any
other MetaHuman body share vertex order and triangles, so the body's shape
change is known per vertex; gear moves by that change averaged smoothly over
the nearby skin (fit / transfer).

Then the gear is tightened: inner gear vertices that face the body with nothing
else in between (not pouches layered on the vest panel) rest at a small
clearance on the locally closest skin, and the pull is smoothed as a vector
field so strap thickness moves as a unit. Compact parts (vest front panel and
pouches, the bag of a backpack) are then replaced by their best rigid motion so
they keep their authored shape; flexible straps blend into them at the joints.

Helmets (fit_helmet) are placed by fitting the vendor head's skull cap onto the
target head (fixed scale from the cap size, ICP for rotation/translation), and
only the chin strap is tightened onto the face.

The result is a new SkeletalMesh on the target body's skeleton with the target
body's bone proportions; vendor skin weights are kept and reindexed by bone
name. Vendor assets are never modified.
"""
import json
import math
from pathlib import Path
import unreal

G = unreal
REPORT_DIR = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'QuantumMigration/Fitting'
SOURCE_BODY = '/Game/PADO/MHC/Quantum/Assembled/PADO_Quantum/Body/SKM_MHC_PADO_Quantum_BodyMesh'
# The character the gear is fitted to (MHC_Echo, assembled into /Game/PADO/MHC/Echo).
CHARACTER_NAME = 'Echo'
TARGET_BODY = '/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh'
OUTPUT_PATH = '/Game/PADO/Item/Equipment/Fitted'


def pick(result, cls):
    items = result if isinstance(result, tuple) else (result,)
    return next(x for x in items if isinstance(x, cls))


def load_mesh(asset):
    dm = unreal.DynamicMesh()
    G.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
        asset, dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    return dm


def positions(dm):
    return list(pick(G.GeometryScript_MeshQueries.get_all_vertex_positions(dm, False), unreal.GeometryScriptVectorList).convert_vector_list_to_array())


def normals(dm):
    return list(pick(G.GeometryScript_Normals.get_mesh_per_vertex_normals(dm, True), unreal.GeometryScriptVectorList).convert_vector_list_to_array())


def triangles(dm):
    return list(pick(G.GeometryScript_MeshQueries.get_all_triangle_indices(dm, False), unreal.GeometryScriptTriangleList).convert_triangle_list_to_array())


def bvh(dm):
    return pick(G.GeometryScript_MeshSpatial.build_bvh_for_mesh(dm), unreal.GeometryScriptDynamicMeshBVH)


class Body:
    def __init__(self, asset, mesh=None):
        self.asset = asset
        self.mesh = mesh or load_mesh(asset)
        self.p = positions(self.mesh)
        self.n = normals(self.mesh)
        self.tris = triangles(self.mesh)
        self.bvh = bvh(self.mesh)


def layered_surface(paths):
    """One surface from several meshes in the same pose (body plus worn clothing).

    Gear fitted with this rests on the outermost layer under it, e.g. a vest on the
    shirt instead of on the skin under the shirt.
    """
    combined = unreal.DynamicMesh()
    for path in paths:
        G.GeometryScript_MeshEdits.append_mesh(combined, load_mesh(unreal.load_asset(path)), unreal.Transform())
    return Body(None, combined)


LIMB_ROOTS = ('upperarm_l', 'upperarm_r')


def limb_weights(dm, roots=LIMB_ROOTS):
    """Per vertex, the share of skin weight on the bones under the given roots (arms by default)."""
    bones = G.GeometryScript_BoneWeights.get_all_bones_info(dm)[1]
    parent = {b.index: b.parent_index for b in bones}
    root_ids = {b.index for b in bones if str(b.name) in roots}
    limb = set()
    for b in bones:
        k = b.index
        while k is not None and k >= 0:
            if k in root_ids:
                limb.add(b.index)
                break
            k = parent.get(k)
    profile = unreal.GeometryScriptBoneWeightProfile()
    out = []
    for v in range(len(positions(dm))):
        weights = pick(G.GeometryScript_BoneWeights.get_vertex_bone_weights(dm, v, profile), (list, unreal.Array))
        total = sum(w.weight for w in weights)
        out.append(sum(w.weight for w in weights if w.bone_index in limb) / total if total > 0.0 else 0.0)
    return out


def local_growth(source, target, sigma, sample_step=16):
    """Body growth from source to target that is local, not proportion (the bust on a bigger-chested body).

    Growth of body vertex k = its shape change minus the Gaussian (sigma) average of the change around
    it, along the target normal. Evaluated lazily, only for the vertices asked.
    """
    reach = 2.5 * sigma
    cell = reach
    samples = [(p.x, p.y, p.z, q.x - p.x, q.y - p.y, q.z - p.z)
               for p, q in zip(source.p[::sample_step], target.p[::sample_step])]
    grid = {}
    for s in samples:
        grid.setdefault((int(s[0] // cell), int(s[1] // cell), int(s[2] // cell)), []).append(s)
    inv = 1.0 / (2.0 * sigma * sigma)
    cache = {}

    def growth(k):
        if k in cache:
            return cache[k]
        x = source.p[k]
        kx, ky, kz = int(x.x // cell), int(x.y // cell), int(x.z // cell)
        tx = ty = tz = weight = 0.0
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for sx, sy, sz, ux, uy, uz in grid.get((kx + dx, ky + dy, kz + dz), ()):
                        d2 = (sx - x.x) ** 2 + (sy - x.y) ** 2 + (sz - x.z) ** 2
                        if d2 > reach * reach:
                            continue
                        w = math.exp(-d2 * inv)
                        tx += ux * w
                        ty += uy * w
                        tz += uz * w
                        weight += w
        change = target.p[k] - x
        if weight > 1e-6:
            change -= unreal.Vector(tx, ty, tz) * (1.0 / weight)
        cache[k] = change.dot(target.n[k])
        return cache[k]
    return growth


def rest_surface(paths, target, source=None, press=0.0, press_gain=1.5, growth_sigma=10.0, near=None, near_margin=10.0):
    """Surface the gear rests on: worn meshes without sleeves and inner layers, optionally pressed.

    Sleeves (skin on the arm bones of the target body) are left out because arms move freely in play,
    and so are inner layers (folded hems, the inside of a collar), whose normals face the body and read
    as deep penetration. With press > 0, points over local body growth (see local_growth) sink by
    press_gain x growth, capped at press cm: the gear compresses the extra volume instead of riding on it.
    near: points (the gear) that limit where the press is computed, plus near_margin cm.
    """
    body_limb = limb_weights(target.mesh)
    growth = local_growth(source, target, growth_sigma) if press > 0.0 else None
    if near:
        lo = [min(getattr(p, a) for p in near) - near_margin for a in 'xyz']
        hi = [max(getattr(p, a) for p in near) + near_margin for a in 'xyz']
    combined = unreal.DynamicMesh()
    stats = {'removed_triangles': 0, 'pressed_points': 0, 'max_press_cm': 0.0}
    for path in paths:
        dm = load_mesh(unreal.load_asset(path))
        p = positions(dm)
        n = normals(dm)
        bad = set()
        moved = list(p)
        for j, v in enumerate(p):
            tri, bary = nearest(target, v)
            _, nb = surface_point(target, tri, bary)
            corners = ((tri.x, bary.x), (tri.y, bary.y), (tri.z, bary.z))
            limb = sum(body_limb[k] * w for k, w in corners)
            if limb >= 0.5 or n[j].dot(nb) <= 0.0:
                bad.add(j)
                continue
            if growth and (not near or all(lo[a] <= getattr(v, 'xyz'[a]) <= hi[a] for a in range(3))):
                sink = min(press, max(0.0, press_gain * sum(growth(k) * w for k, w in corners))) * (1.0 - limb)
                if sink > 0.0:
                    moved[j] = v - n[j] * sink
                    stats['pressed_points'] += 1
                    stats['max_press_cm'] = max(stats['max_press_cm'], round(sink, 2))
        if growth:
            set_positions(dm, moved)
        remove = [t for t, tri in enumerate(triangles(dm)) if tri.x in bad or tri.y in bad or tri.z in bad]
        G.GeometryScript_MeshEdits.delete_triangles_from_mesh(dm, G.GeometryScript_List.convert_array_to_index_list(remove))
        stats['removed_triangles'] += len(remove)
        G.GeometryScript_MeshEdits.append_mesh(combined, dm, unreal.Transform())
    return Body(None, combined), stats


def unit(v):
    length = v.length()
    return v * (1.0 / length) if length > 1e-8 else v


def rotate_between(a, b, v):
    """Rotate v by the minimal rotation taking unit a onto unit b."""
    k = a.cross(b)
    c = a.dot(b)
    if c < -0.999:
        return v * -1.0
    return v * c + k.cross(v) + k * (k.dot(v) / (1.0 + c))


def surface_point(body, tri, bary):
    a, b, c = tri.x, tri.y, tri.z
    p = body.p[a] * bary.x + body.p[b] * bary.y + body.p[c] * bary.z
    n = unit(body.n[a] * bary.x + body.n[b] * bary.y + body.n[c] * bary.z)
    return p, n


def nearest(body, point):
    hit = pick(G.GeometryScript_MeshSpatial.find_nearest_point_on_mesh(
        body.mesh, body.bvh, point, unreal.GeometryScriptSpatialQueryOptions()), unreal.GeometryScriptTrianglePoint)
    return body.tris[hit.triangle_id], hit.bary_coords


def transfer(points, source, target, sigma=4.0):
    """Move points by the body's shape change, averaged smoothly over the nearby skin.

    Per-point surface anchoring twists parts that sit far off the skin (pouches
    over a curved chest), so the displacement is a Gaussian-weighted average of
    the corresponding body vertex displacements instead; a rigid part then moves
    almost as one piece.
    """
    cell = sigma * 2.0
    indices = range(0, len(source.p), 3)
    grid = grid_of(source.p, indices, cell)
    out = []
    for g in points:
        total = unreal.Vector(0, 0, 0)
        weight = 0.0
        for k in neighbours(grid, g, cell):
            w = math.exp(-((source.p[k] - g).length() ** 2) / (2 * sigma * sigma))
            total += (target.p[k] - source.p[k]) * w
            weight += w
        if weight < 1e-6:
            tri, bary = nearest(source, g)
            ps, _ = surface_point(source, tri, bary)
            pt, _ = surface_point(target, tri, bary)
            out.append(g + (pt - ps))
        else:
            out.append(g + total * (1.0 / weight))
    return out


def bone_move(gear, points, target):
    """Move points with the gear's own skin weights, from its bind pose to the target body's bones.

    Hands and lengthened limbs follow their bones exactly. The body-shape change in
    transfer() only holds where the source body matches the body the gear was made on,
    and the MetaHuman hands do not match the vendor hands.
    """
    gear_bones = {b.index: b for b in G.GeometryScript_BoneWeights.get_all_bones_info(gear)[1]}
    target_bones = {str(b.name): b for b in G.GeometryScript_BoneWeights.get_all_bones_info(target.mesh)[1]}
    profile = unreal.GeometryScriptBoneWeightProfile()
    out = []
    for v, p in enumerate(points):
        total = 0.0
        moved = unreal.Vector(0, 0, 0)
        for w in pick(G.GeometryScript_BoneWeights.get_vertex_bone_weights(gear, v, profile), (list, unreal.Array)):
            bone = gear_bones[w.bone_index]
            to = target_bones.get(str(bone.name))
            if to:
                moved += to.world_transform.transform_location(bone.world_transform.inverse_transform_location(p)) * w.weight
                total += w.weight
        out.append(moved * (1.0 / total) if total > 0.0 else p)
    return out


def set_positions(dm, points):
    G.GeometryScript_MeshEdits.set_all_mesh_vertex_positions(dm, G.GeometryScript_List.convert_array_to_vector_list(points))
    G.GeometryScript_Normals.recompute_normals(dm, unreal.GeometryScriptCalculateNormalsOptions())


def summary(values):
    if not values:
        return None
    return {'count': len(values), 'median': round(values[len(values) // 2], 2),
            'p90': round(values[int(len(values) * .9)], 2), 'max': round(values[-1], 2)}


def contact_gaps(gear, gp, body, contact_max):
    """Gap to the skin of gear vertices that face the body with no other gear layer in between."""
    gn = normals(gear)
    gear_bvh = bvh(gear)
    ray = unreal.GeometryScriptSpatialQueryOptions()
    frames = []
    contact = {}
    for i, g in enumerate(gp):
        tri, bary = nearest(body, g)
        pb, nb = surface_point(body, tri, bary)
        dn = (g - pb).dot(nb)
        frames.append((nb, dn))
        if dn > contact_max or gn[i].dot(nb) > -0.2:
            continue
        if dn > 0.15:
            hit = pick(G.GeometryScript_MeshSpatial.find_nearest_ray_intersection_with_mesh(
                gear, gear_bvh, g - nb * 0.05, nb * -1.0, ray), unreal.GeometryScriptRayHitResult)
            if hit.hit and hit.ray_parameter < dn - 0.1:
                continue
        contact[i] = dn
    return frames, contact


def grid_of(points, indices, cell):
    grid = {}
    for i in indices:
        g = points[i]
        grid.setdefault((int(g.x // cell), int(g.y // cell), int(g.z // cell)), []).append(i)
    return grid


def neighbours(grid, point, cell):
    key = (int(point.x // cell), int(point.y // cell), int(point.z // cell))
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                yield from grid.get((key[0] + dx, key[1] + dy, key[2] + dz), ())


def tighten(gear, gp, body, clearance, contact_max, rest_radius, sigma, subset=None):
    """Move gear onto the skin until its locally closest contact touches, keeping thickness.

    Each contact vertex takes the smallest gap within rest_radius, so a panel
    rests on the highest points under it (chest, shoulder tops) instead of
    being shrink-wrapped into hollows.
    """
    set_positions(gear, gp)
    frames, contact = contact_gaps(gear, gp, body, contact_max)
    if subset is not None:
        contact = {i: v for i, v in contact.items() if i in subset}
    rest_grid = grid_of(gp, contact, rest_radius)
    pull = {}
    for i in contact:
        local = min(contact[k] for k in neighbours(rest_grid, gp[i], rest_radius)
                    if (gp[k] - gp[i]).length() <= rest_radius)
        pull[i] = clearance - local
    # Smooth the pull as a vector field so a pouch takes the motion of the
    # panel under it instead of each vertex following its own skin normal.
    cell = sigma * 3.0
    grid = grid_of(gp, pull, cell)
    moved = []
    floor = clearance * 0.4
    for j, g in enumerate(gp):
        total = unreal.Vector(0, 0, 0)
        weight = 0.0
        for i in neighbours(grid, g, cell):
            w = math.exp(-((gp[i] - g).length() ** 2) / (2 * sigma * sigma))
            total += frames[i][0] * (w * pull[i])
            weight += w
        step = total * (1.0 / weight) if weight > 1e-4 else unreal.Vector(0, 0, 0)
        nb, dn = frames[j]
        new_dn = dn + step.dot(nb)
        if j in contact and new_dn < floor:
            step += nb * (floor - new_dn)
        moved.append(g + step)
    return moved, {'contact_vertices': len(contact), 'gap_before_cm': summary(sorted(contact.values())),
                   'max_pull_cm': round(-min(pull.values()), 2) if pull else 0.0}


def components(dm, count):
    parent = list(range(count))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for t in triangles(dm):
        for u, v in ((t.x, t.y), (t.y, t.z)):
            ru, rv = find(u), find(v)
            if ru != rv:
                parent[ru] = rv
    groups = {}
    for i in range(count):
        groups.setdefault(find(i), []).append(i)
    return list(groups.values())


def diagonal(points, indices):
    xs = [points[i].x for i in indices]
    ys = [points[i].y for i in indices]
    zs = [points[i].z for i in indices]
    return math.sqrt((max(xs) - min(xs)) ** 2 + (max(ys) - min(ys)) ** 2 + (max(zs) - min(zs)) ** 2)


def rigid_groups(points, parts, flexible_min_diagonal, touch=0.5):
    """Merge compact parts that touch (pouch + lid + flap + front panel) into rigid units.

    Long parts (shoulder harness, waist belt) stay flexible so they can wrap the body.
    """
    compact = [c for c in parts if diagonal(points, c) < flexible_min_diagonal]
    label = {}
    for n, c in enumerate(compact):
        for i in c:
            label[i] = n
    parent = list(range(len(compact)))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    grid = grid_of(points, label, touch)
    for i, n in label.items():
        for k in neighbours(grid, points[i], touch):
            m = label[k]
            if m != n and find(m) != find(n) and (points[k] - points[i]).length() <= touch:
                parent[find(m)] = find(n)
    merged = {}
    for n, c in enumerate(compact):
        merged.setdefault(find(n), []).extend(c)
    return list(merged.values())


def behind_rigid_group(points, parts, behind_y=-10.5):
    """One rigid unit for a bag whose straps are welded to it: everything behind the back plane.

    Padded straps vary in thickness, so a thickness test flips along a strap and
    crumples it; the vendor bag sits entirely behind the upper back (y < -10.6
    on the Quantum body), straps run in front of it.
    """
    rigid = []
    for c in parts:
        if len(c) > 1000:
            rigid.extend(i for i in c if points[i].y < behind_y)
        elif sum(points[i].y for i in c) / len(c) < behind_y:
            rigid.extend(c)
    return [rigid]


def best_rigid(P, Q):
    """Least-squares rotation and translation taking points P onto Q (Horn's quaternion method)."""
    cp = sum(P, unreal.Vector(0, 0, 0)) * (1.0 / len(P))
    cq = sum(Q, unreal.Vector(0, 0, 0)) * (1.0 / len(Q))
    s = [[0.0] * 3 for _ in range(3)]
    for p, q in zip(P, Q):
        a, b = p - cp, q - cq
        av, bv = (a.x, a.y, a.z), (b.x, b.y, b.z)
        for r in range(3):
            for c in range(3):
                s[r][c] += av[r] * bv[c]
    (sxx, sxy, sxz), (syx, syy, syz), (szx, szy, szz) = s
    n = [[sxx + syy + szz, syz - szy, szx - sxz, sxy - syx],
         [syz - szy, sxx - syy - szz, sxy + syx, szx + sxz],
         [szx - sxz, sxy + syx, -sxx + syy - szz, syz + szy],
         [sxy - syx, szx + sxz, syz + szy, -sxx - syy + szz]]
    shift = sum(abs(v) for row in n for v in row) + 1.0
    q = [1.0, 0.0, 0.0, 0.0]
    for _ in range(300):
        q = [sum((n[r][c] + (shift if r == c else 0.0)) * q[c] for c in range(4)) for r in range(4)]
        norm = math.sqrt(sum(v * v for v in q))
        q = [v / norm for v in q]
    w, x, y, z = q
    rot = ((w * w + x * x - y * y - z * z, 2 * (x * y - w * z), 2 * (x * z + w * y)),
           (2 * (x * y + w * z), w * w - x * x + y * y - z * z, 2 * (y * z - w * x)),
           (2 * (x * z - w * y), 2 * (y * z + w * x), w * w - x * x - y * y + z * z))
    t = cq - rotate(rot, cp)
    return rot, t


def rotate(rot, v):
    return unreal.Vector(rot[0][0] * v.x + rot[0][1] * v.y + rot[0][2] * v.z,
                         rot[1][0] * v.x + rot[1][1] * v.y + rot[1][2] * v.z,
                         rot[2][0] * v.x + rot[2][1] * v.y + rot[2][2] * v.z)


def rest_rigid(gear, gp, groups, transforms, body, clearance, contact_max):
    """Slide each rigid unit along the skin normal until its closest contact sits at clearance."""
    set_positions(gear, gp)
    frames, contact = contact_gaps(gear, gp, body, contact_max)
    shifts = []
    for g, (rot, t) in zip(groups, transforms):
        gaps = sorted((contact[i], i) for i in g if i in contact)
        if not gaps:
            shifts.append(unreal.Vector(0, 0, 0))
            continue
        low = gaps[max(0, int(len(gaps) * .03))][0]
        direction = unit(sum((frames[i][0] for _, i in gaps), unreal.Vector(0, 0, 0)))
        shifts.append(direction * max(-6.0, min(6.0, clearance - low)))
    return shifts


def fit(gear_path, clearance=0.25, contact_max=6.0, rest_radius=4.0, sigma=4.0, passes=2,
        flexible_min_diagonal=40.0, blend_radius=4.0, rigid_mode='components', save=False, suffix='_' + CHARACTER_NAME,
        target_body=TARGET_BODY, output_path=OUTPUT_PATH, rest_on=None, move='body', name=None,
        torso_only=False, press=0.0, press_gain=1.5, growth_sigma=10.0, rigid_rotation='fit', update=None, bones_from=None):
    """rest_on: meshes the gear rests on (e.g. body + worn clothing); default is the target body.

    move: how the gear reaches the target before resting on it, 'body' by the body shape
    change (transfer) or 'bones' by its own skin weights (bone_move).
    name: result asset name; default is the gear's name + suffix.
    torso_only: leave sleeves and inner layers of rest_on out of the surface (see rest_surface).
    press: cm the gear may sink where the target body grew locally past the source body (the bust),
    press_gain x that growth (growth_sigma: cm scale that counts as proportion, not local). Needs rest_on.
    rigid_rotation: 'fit' turns rigid units like the tightened gear; 'transfer' keeps their turn from the
    body shape change only, so a pouch block stands as authored instead of tilting over the bust.
    update / bones_from: see finish.
    """
    gear_asset = unreal.load_asset(gear_path)
    target = Body(unreal.load_asset(target_body))
    gear = load_mesh(gear_asset)
    original = positions(gear)
    source = None
    if move == 'bones':
        gp = bone_move(gear, original, target)
    else:
        source = Body(unreal.load_asset(SOURCE_BODY))
        require_same = len(source.p) == len(target.p)
        if not require_same:
            raise RuntimeError('Source and target bodies do not share MetaHuman topology')
        gp = transfer(original, source, target)
    transferred = list(gp)
    stats = {'gear': gear_path, 'vertices': len(gp), 'rest_on': rest_on or [target_body], 'move': move, 'passes': []}
    if rest_on and (torso_only or press > 0.0):
        if press > 0.0 and source is None:
            source = Body(unreal.load_asset(SOURCE_BODY))
        surface, stats['rest_surface'] = rest_surface(rest_on, target, source, press, press_gain, growth_sigma, near=gp)
        stats['press'] = {'max_cm': press, 'gain': press_gain, 'growth_sigma': growth_sigma}
    else:
        surface = layered_surface(rest_on) if rest_on else target
    for _ in range(passes):
        gp, pass_stats = tighten(gear, gp, surface, clearance, contact_max, rest_radius, sigma)
        stats['passes'].append(pass_stats)

    # Rigid units keep their authored shape: best rigid motion of the free-form
    # result, then rest on the skin. Flexible parts blend into them near joints.
    parts = components(gear, len(original))
    if rigid_mode == 'behind':
        groups = behind_rigid_group(original, parts)
    else:
        groups = rigid_groups(original, parts, flexible_min_diagonal)
    transforms = []
    for g in groups:
        if rigid_rotation == 'transfer':
            rot, _ = best_rigid([original[i] for i in g], [transferred[i] for i in g])
            centre = sum((gp[i] for i in g), unreal.Vector(0, 0, 0)) * (1.0 / len(g))
            start = sum((original[i] for i in g), unreal.Vector(0, 0, 0)) * (1.0 / len(g))
            transforms.append((rot, centre - rotate(rot, start)))
        else:
            transforms.append(best_rigid([original[i] for i in g], [gp[i] for i in g]))
    for g, (rot, t) in zip(groups, transforms):
        for i in g:
            gp[i] = rotate(rot, original[i]) + t
    shifts = rest_rigid(gear, gp, groups, transforms, surface, clearance, contact_max)
    owner = {}
    for n, g in enumerate(groups):
        for i in g:
            gp[i] = gp[i] + shifts[n]
            owner[i] = n
    rigid_grid = grid_of(original, owner, blend_radius)
    for j in range(len(gp)):
        if j in owner:
            continue
        best = None
        for k in neighbours(rigid_grid, original[j], blend_radius):
            d = (original[k] - original[j]).length()
            if d <= blend_radius and (best is None or d < best[0]):
                best = (d, owner[k])
        if best:
            rot, t = transforms[best[1]]
            rigid_pos = rotate(rot, original[j]) + t + shifts[best[1]]
            w = 0.5 * (1.0 + math.cos(math.pi * best[0] / blend_radius))
            gp[j] = gp[j] * (1.0 - w) + rigid_pos * w
    stats['rigid_units'] = [{'vertices': len(g), 'rest_shift_cm': round(s.length(), 2)} for g, s in zip(groups, shifts)]
    set_positions(gear, gp)
    _, final = contact_gaps(gear, gp, surface, contact_max)
    stats['final_gap_cm'] = summary(sorted(final.values()))
    return finish(gear, gear_asset, target, stats, save, suffix, output_path, name, update, bones_from)


VENDOR_BODY = '/Game/MF_Military_MegaBundle/Mesh/Female/Body/SKM_Vivan_Basemesh'
TARGET_FACE = '/Game/PADO/MHC/Echo/Face/SKM_MHC_Echo_FaceMesh'


def best_similarity(P, Q):
    """Rotation, uniform scale and translation taking P onto Q (Umeyama on top of Horn)."""
    rot, _ = best_rigid(P, Q)
    cp = sum(P, unreal.Vector(0, 0, 0)) * (1.0 / len(P))
    cq = sum(Q, unreal.Vector(0, 0, 0)) * (1.0 / len(Q))
    num = sum((q - cq).dot(rotate(rot, p - cp)) for p, q in zip(P, Q))
    den = sum((p - cp).dot(p - cp) for p in P)
    scale = num / den
    return rot, scale, cq - rotate(rot, cp) * scale


def vendor_skull():
    """Scalp points of the vendor head the helmets were authored on."""
    dm = load_mesh(unreal.load_asset(VENDOR_BODY))
    p = positions(dm)
    tris = triangles(dm)
    head = set()
    # Section 2 is the MetaHuman-topology head (24049 vertices); 3+ are eyes, brows, teeth.
    for t in pick(G.GeometryScript_Materials.get_triangles_by_material_id(dm, 2), unreal.GeometryScriptIndexList).convert_index_list_to_array():
        head.update((tris[t].x, tris[t].y, tris[t].z))
    top = max(p[i].z for i in head)
    return [p[i] for i in sorted(head) if p[i].z > top - 11.0][::4]


def fit_helmet(gear_path, strap_below=160.5, clearance=0.2, contact_max=4.0, rest_radius=1.5, sigma=1.5,
               blend_radius=3.0, save=False, suffix='_' + CHARACTER_NAME, target_face=TARGET_FACE, target_body=TARGET_BODY,
               output_path=OUTPUT_PATH, name=None):
    """Place the helmet on the target head like it sat on the vendor head, then snug the chin strap.

    A strap_below above the gear makes every part a strap, for gear that wraps the face (a mask).
    """
    gear_asset = unreal.load_asset(gear_path)
    face = Body(unreal.load_asset(target_face))
    body = Body(unreal.load_asset(target_body))
    gear = load_mesh(gear_asset)
    original = positions(gear)

    skull = vendor_skull()
    # Scale from the skull-cap width and depth ratio; free scale in ICP collapses
    # the cap onto a smaller patch of the head.
    head = [p for p in face.p if p.z > max(v.z for v in face.p) - 11.0]
    extent = lambda pts, axis: max(getattr(p, axis) for p in pts) - min(getattr(p, axis) for p in pts)
    scale = 0.5 * (extent(head, 'x') / extent(skull, 'x') + extent(head, 'y') / extent(skull, 'y'))
    scaled = [p * scale for p in skull]
    top_shift = max(v.z for v in face.p) - max(p.z for p in scaled)
    rot, t = ((1, 0, 0), (0, 1, 0), (0, 0, 1)), unreal.Vector(0, 0, top_shift)
    for _ in range(30):
        moved = [rotate(rot, p) + t for p in scaled]
        matched = []
        for q in moved:
            tri, bary = nearest(face, q)
            matched.append(surface_point(face, tri, bary)[0])
        rot, t = best_rigid(scaled, matched)
    residual = sorted((rotate(rot, p) + t - q).length() for p, q in zip(scaled, matched))
    gp = [rotate(rot, p * scale) + t for p in original]

    # Chin strap pieces reach below the jaw; they wrap the face, the rest stays rigid.
    parts = components(gear, len(original))
    strap = set()
    for c in parts:
        if min(original[i].z for i in c) < strap_below:
            strap.update(c)
    set_positions(gear, gp)
    stats = {'gear': gear_path, 'vertices': len(gp), 'scale': round(scale, 4),
             'skull_fit_cm': summary(residual), 'strap_vertices': len(strap), 'passes': []}
    for _ in range(2):
        tightened, pass_stats = tighten(gear, gp, face, clearance, contact_max, rest_radius, sigma, subset=strap)
        rigid = [i for i in range(len(gp)) if i not in strap]
        rigid_grid = grid_of(gp, rigid, blend_radius)
        for j in strap:
            near = min(((gp[k] - gp[j]).length() for k in neighbours(rigid_grid, gp[j], blend_radius)), default=blend_radius)
            w = 0.5 * (1.0 + math.cos(math.pi * min(near, blend_radius) / blend_radius)) if near < blend_radius else 0.0
            gp[j] = tightened[j] * (1.0 - w) + gp[j] * w
        stats['passes'].append(pass_stats)
    set_positions(gear, gp)
    _, final = contact_gaps(gear, gp, face, contact_max)
    stats['final_strap_gap_cm'] = summary(sorted(v for i, v in final.items() if i in strap))
    return finish(gear, gear_asset, body, stats, save, suffix, output_path, name)


def finish(gear, gear_asset, body, stats, save, suffix, output_path=OUTPUT_PATH, name=None, update=None, bones_from=None):
    """Give the result the body's bones, then save it as a new asset (save) and/or into existing meshes (update).

    update: SkeletalMesh paths that take the result in place: geometry, skin weights and reference
    skeleton change; path, materials (by slot order) and Skeleton asset stay, so references and
    per-asset material edits survive.
    bones_from: mesh whose bones (hierarchy and bind pose) the result gets; default the body. A mesh
    on another Skeleton asset needs a bone source on that skeleton with the body's proportions, e.g.
    Outfit/Bodies/SKM_Body_<body> for meshes on metahuman_base_skel.
    """
    copy_options = unreal.GeometryScriptCopyBonesFromMeshOptions()
    copy_options.set_editor_property('reindex_weights', True)
    bone_source = load_mesh(unreal.load_asset(bones_from)) if bones_from else body.mesh
    G.GeometryScript_BoneWeights.copy_bones_from_mesh(bone_source, gear, copy_options)
    stats['bones_after'] = len(G.GeometryScript_BoneWeights.get_all_bones_info(gear)[1])
    if update:
        write = unreal.GeometryScriptCopyMeshToAssetOptions()
        write.set_editor_property('enable_recompute_normals', False)
        write.set_editor_property('enable_recompute_tangents', True)
        write.set_editor_property('bone_hierarchy_mismatch_handling',
                                  unreal.GeometryScriptBoneHierarchyMismatchHandling.CREATE_NEW_REFERENCE_SKELETON)
        for path in update:
            asset = unreal.load_asset(path)
            if len(asset.materials) != len(gear_asset.materials):
                raise RuntimeError(path + ' has a different material slot count than ' + gear_asset.get_path_name())
            G.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(gear, asset, write, unreal.GeometryScriptMeshWriteLOD())
            if not unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
                raise RuntimeError('Could not save ' + path)
        stats['updated'] = list(update)
    if save:
        materials, slot_names = gear_material_slots(gear_asset)
        options = unreal.GeometryScriptCreateNewSkeletalMeshAssetOptions()
        options.set_editor_property('use_mesh_bone_proportions', True)
        options.set_editor_property('enable_recompute_normals', False)
        options.set_editor_property('enable_recompute_tangents', True)
        options.set_editor_property('materials', {name: mat for name, mat in zip(slot_names, materials)})
        path = output_path + '/' + (name or gear_asset.get_name() + suffix)
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            unreal.EditorAssetLibrary.delete_asset(path)
        mesh = pick(G.GeometryScript_NewAssetUtils.create_new_skeletal_mesh_asset_from_mesh(
            gear, body.asset.skeleton, path, options), unreal.SkeletalMesh)
        # save_loaded_asset left freshly created meshes unsaved; save by path and check.
        if not unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
            raise RuntimeError('Could not save ' + path)
        stats['asset'] = mesh.get_path_name()
    REPORT_DIR.mkdir(parents=True, exist_ok=True)
    (REPORT_DIR / (gear_asset.get_name() + '.json')).write_text(json.dumps(stats, indent=1), encoding='utf-8')
    print('FIT=' + json.dumps(stats))
    return stats


def gear_material_slots(asset):
    materials = []
    names = []
    for slot in asset.materials:
        materials.append(slot.material_interface)
        names.append(slot.material_slot_name)
    return materials, names
