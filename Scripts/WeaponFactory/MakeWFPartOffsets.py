# WeaponFactory 예시 BP들에서 뽑은 부품 배치(wfNN_parts.json)와 부품 소켓(WF_PartSockets.json)으로
# 부품 보정값(소켓 사슬 위치와 실제 위치의 차이)을 계산해 WF_PartOffsets.json에 저장한다.
# 에디터에서 실행: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/MakeWFPartOffsets.py"
# 보정은 "부모 부품|부품" 짝으로 저장한다(예시에서 본 조합은 정확). 부품만으로 찾는 값은 예시 중 첫 값(다른 부모에 붙이면 어긋날 수 있음).
import unreal as u, json, glob, sys, importlib
HERE = "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory"
sys.path.insert(0, HERE)
import wf_chain; importlib.reload(wf_chain)

SRC = globals().get("mo_src", "C:/Unreal Project/NEW_PADO/Docs/session_tools/wf/wf[0-9][0-9]_parts.json")
S = json.load(open(HERE + "/WF_PartSockets.json"))
offsets, seen, notes = {}, {}, []
# 우선 예시(mo_first, 기본 wf03)를 먼저 넣어 그 조합은 정확히 맞춘다
FIRST = globals().get("mo_first", "wf03_")
files = sorted(glob.glob(SRC), key=lambda f: (FIRST not in f, f))
for f in files:
    P = json.load(open(f))
    parts = {wf_chain.COMP_TO_SLOT[p["comp"]]: p["mesh"] for p in P["parts"] if p["comp"] in wf_chain.COMP_TO_SLOT}
    ref = {wf_chain.COMP_TO_SLOT[p["comp"]]: wf_chain.T(p) for p in P["parts"] if p["comp"] in wf_chain.COMP_TO_SLOT}
    # 부모부터 실제 위치를 기준으로 한 단계씩 보정을 구한다(부모의 보정이 자식에 섞이지 않게)
    for slot, t_ref in ref.items():
        if slot == "hull": continue
        par_slot = wf_chain.PARENT[slot]
        sub = {par_slot: parts[par_slot], slot: parts[slot]} if par_slot != "hull" else {"hull": parts["hull"], slot: parts[slot]}
        sub.setdefault("hull", parts["hull"])
        if slot == "grip":
            chain_t = wf_chain.solve({"hull": parts["hull"], "grip": parts["grip"]}, S).get("grip")
        else:
            sname = [s for c, p, s in wf_chain.CHAIN if c == slot][0]
            sk = S.get(parts[par_slot], {}).get(sname)
            chain_t = wf_chain.cx(wf_chain.T(sk), ref[par_slot]) if sk else None
        if chain_t is None: notes.append("%s: 장착점 없음(%s)" % (slot, f[-15:])); continue
        d = wf_chain.to_dict(wf_chain.cx(t_ref, chain_t.inverse()))
        key = parts[par_slot] + "|" + parts[slot]
        if key in seen and (u.Vector(*seen[key]) - u.Vector(*d["loc"])).length() > 0.1:
            notes.append("%s: 같은 짝인데 예시마다 다름(%.2fcm)" % (key.replace("/Game/WeaponFactory/Meshes/", ""), (u.Vector(*seen[key]) - u.Vector(*d["loc"])).length()))
        seen.setdefault(key, d["loc"])
        offsets.setdefault(key, d)
        offsets.setdefault(parts[slot], d)
json.dump(offsets, open(HERE + "/WF_PartOffsets.json", "w"), indent=1)
u.log("[MakeWFPartOffsets] %d pairs from %d examples; %s" % (len([k for k in offsets if "|" in k]), len(files), notes or "pairs consistent"))
