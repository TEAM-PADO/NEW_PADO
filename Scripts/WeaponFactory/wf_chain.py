# WeaponFactory 부품 소켓 사슬(공용 모듈). BuildWFGun.py와 MakeWFPartOffsets.py가 함께 쓴다.
# 칸(slot) → (부모 칸, 부모 소켓). 손잡이(grip)는 반대로 자기 소켓 HullMnt에 본체가 붙는다.
import unreal as u

CHAIN = [
    ("handguard", "hull", "HandguardMnt"),
    ("barrel", "handguard", "BarrelMnt"),
    ("muzzle", "barrel", "MuzzleMnt"),
    ("foregrip", "handguard", "GripMnt"),
    ("butt", "hull", "ButtMnt"),
    ("mag_mount", "hull", "MagMnt"),
    ("mag", "mag_mount", "MagMnt"),
    ("scope", "hull", "ScopeMnt"),
]
SLOTS = ["hull", "grip"] + [c for c, _, _ in CHAIN]
PARENT = dict([(c, p) for c, p, _ in CHAIN] + [("grip", "hull")])
# 예시 BP의 컴포넌트 이름 → 칸
COMP_TO_SLOT = {"Hull": "hull", "GunBase_grip": "grip", "Handguard": "handguard", "Barrel": "barrel", "Muzzle": "muzzle",
                "GripAttachment": "foregrip", "Butt": "butt", "MountMag": "mag_mount", "Mag": "mag", "Scope": "scope"}

def T(d):
    return u.Transform(u.Vector(*d["loc"]), u.Rotator(*d["rot"]), u.Vector(1, 1, 1))

def to_dict(t):
    r = t.rotation.rotator()
    return {"loc": [t.translation.x, t.translation.y, t.translation.z], "rot": [r.roll, r.pitch, r.yaw]}

def cx(a, b):
    """a(자식, b 기준) 다음 b."""
    return u.MathLibrary.compose_transforms(a, b)

def solve(parts, sockets, offsets=None, warn=None):
    """parts: {slot: mesh path}. 본체 기준 각 칸의 변환을 돌려준다. 장착점이 없으면 그 칸은 빠진다."""
    offsets = offsets or {}
    warn = warn or (lambda m: None)
    def sock(slot, name):
        s = sockets.get(parts[slot], {})
        return T(s[name]) if name in s else None
    def off(slot):
        # 부모 부품과 짝으로 구한 보정을 먼저, 없으면 부품만으로 구한 보정, 둘 다 없으면 없음
        par = parts.get(PARENT.get(slot, ""), "")
        o = offsets.get(par + "|" + parts[slot]) or offsets.get(parts[slot])
        return T(o) if o else u.Transform()
    W = {"hull": u.Transform()}
    if parts.get("grip"):
        hm = sock("grip", "HullMnt")
        if hm is None: warn("grip %s에 HullMnt 소켓이 없어 손잡이를 뺍니다" % parts["grip"])
        else: W["grip"] = cx(off("grip"), cx(hm.inverse(), W["hull"]))
    for child, parent, sname in CHAIN:
        if not parts.get(child): continue
        if parent not in W:
            warn("%s: 부모 칸 %s가 없어 뺍니다" % (child, parent)); continue
        s = sock(parent, sname)
        if s is None:
            warn("%s: %s에 %s 장착점이 없어 뺍니다" % (child, parts[parent], sname)); continue
        W[child] = cx(off(child), cx(s, W[parent]))
    return W
