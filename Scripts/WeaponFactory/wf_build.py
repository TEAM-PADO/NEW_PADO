# 조립 설정 읽기(공용). 총 조립 에셋(wf_asset = 에셋 경로) 또는 조립 파일(JSON, wf_build = 파일 경로)을 같은 dict로 돌려준다.
import unreal as u, json

HERE = "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory"
SLOT_PROPS = {"hull": "hull", "grip": "grip", "handguard": "handguard", "barrel": "barrel", "muzzle": "muzzle",
              "foregrip": "foregrip", "butt": "butt", "mag_mount": "mag_mount", "mag": "mag", "scope": "scope"}

def _v(x): return [x.x, x.y, x.z]

def load(g):
    """g = 호출한 스크립트의 globals(). wf_asset이 있으면 에셋, 아니면 wf_build 또는 기본 JSON."""
    asset_path = g.get("wf_asset")
    if not asset_path:
        return json.load(open(g.get("wf_build") or HERE + "/WFRifle03_Build.json", encoding="utf-8"))
    a = u.load_asset(asset_path)
    if a is None: raise RuntimeError("[wf_build] 총 조립 에셋 %s를 찾지 못했습니다" % asset_path)
    parts = {}
    for slot, prop in SLOT_PROPS.items():
        n = str(a.get_editor_property(prop))
        parts[slot] = None if n in ("None", "") else n
    paint = None
    if a.get_editor_property("use_paint"):
        c = lambda p: (lambda l: [l.r, l.g, l.b, l.a])(a.get_editor_property(p))
        tile = a.get_editor_property("paint_tile")
        paint = {"textures": {"Tile": tile.get_path_name() if tile else None},
                 "vectors": {"Paint_Tint": c("paint_tint"), "PlasticTint": c("plastic_tint")},
                 "scalars": {"PaintClamp": a.get_editor_property("paint_clamp")}}
    return {
        "name": a.get_editor_property("output_name"),
        "display_name": str(a.get_editor_property("display_name")) or None,
        "parts": parts,
        "paint": paint,
        "scale": "auto" if a.get_editor_property("auto_scale") and parts.get("foregrip") else a.get_editor_property("scale"),
        "right_hand": _v(a.get_editor_property("right_hand")),
        "foregrip_hand": _v(a.get_editor_property("foregrip_hand")),
        "lh_rot": None,
        "lh_rot_add": _v(a.get_editor_property("foregrip_hand_rotation")),
        "rifle_pose": True,                      # 앞손잡이가 없으면 기존 라이플과 같은 왼손 자세
        "rifle_pose_offset": _v(a.get_editor_property("rifle_pose_offset")),
        "first_person_aim": a.get_editor_property("first_person_aim"),
        "base_kind": str(a.get_editor_property("base_kind")).split(".")[-1].split(":")[0].upper(),
        "ks1": {"optic": str(a.get_editor_property("ks1_optic")).split(".")[-1].split(":")[0].upper(), "muzzle": str(a.get_editor_property("ks1_muzzle")).split(".")[-1].split(":")[0].upper(),
                "foregrip": str(a.get_editor_property("ks1_foregrip")).split(".")[-1].split(":")[0].upper(), "light": a.get_editor_property("ks1_light"),
                "iron_sights": a.get_editor_property("ks1_iron_sights"), "magazine": a.get_editor_property("ks1_magazine")},
        "foregrip_color": (lambda l: [l.r, l.g, l.b, l.a])(a.get_editor_property("foregrip_color")) if a.get_editor_property("foregrip_own_color") else None,
        "eye_relief": a.get_editor_property("eye_relief"),
        "scope_magnification": a.get_editor_property("scope_magnification"),
        "magazine_swap": a.get_editor_property("magazine_swap"),
        "hand_magazine_offset": a.get_editor_property("hand_magazine_offset"),
        "crosshair_reticle": a.get_editor_property("crosshair_reticle"),
        "scope_view_fov": a.get_editor_property("scope_view_field_of_view"),
        "aim_in_speed": a.get_editor_property("aim_in_speed"),
        "dot_radius": a.get_editor_property("dot_radius"),
        "dot_color": (lambda l: [l.r, l.g, l.b, l.a])(a.get_editor_property("dot_color")),
    }
