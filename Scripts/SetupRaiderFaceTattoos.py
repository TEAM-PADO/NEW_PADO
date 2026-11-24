# 일반 약탈자 스탯 데이터(DA_RaiderStats_Grunt)에 얼굴 문신 6종을 채운다(승인안: Docs/약탈자 프로토타입 작업 승인안.md §22).
# 에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/SetupRaiderFaceTattoos.py"`
# - 문신 재질은 Scripts/CreateRaiderTattooMaterials.py가 만든 MI_RaiderGrunt_Face_<LOD1|LOD3|LOD57>_TattooNN.
# - 서버가 약탈자 시작 때 이 목록에서 하나를 고르고(문신 없음 확률은 같은 데이터의 No Tattoo Chance), 클라이언트도 같은 문신을 받는다.
# - 문신 재질을 다시 만들거나 메타휴먼을 다시 조립하면 이 스크립트를 다시 실행하고 PADO.AI.Raider.FaceTattoo 테스트로 확인한다.
import unreal

TAG = "[RaiderFaceTattoo]"
STATS = "/Game/PADO/AI/BluePrints/Raider/DA_RaiderStats_Grunt"
FOLDER = "/Game/PADO/AI/BluePrints/Raider/Tattoo"
SLOTS = {"head_LOD1_shader_shader": "LOD1", "head_LOD3_shader_shader": "LOD3", "head_LOD57_shader_shader": "LOD57"}
COUNT = 6

stats = unreal.load_asset(STATS)
tattoos = []
for number in range(1, COUNT + 1):
    slot_materials = {}
    for slot, lod in SLOTS.items():
        path = f"{FOLDER}/MI_RaiderGrunt_Face_{lod}_Tattoo{number:02d}"
        material = unreal.load_asset(path)
        if material is None:
            raise RuntimeError(f"{TAG} missing {path}")
        slot_materials[unreal.Name(slot)] = material
    tattoo = unreal.PDRaiderFaceTattoo()
    tattoo.set_editor_property("slot_materials", slot_materials)
    tattoos.append(tattoo)
stats.set_editor_property("face_tattoos", tattoos)
unreal.EditorAssetLibrary.save_loaded_asset(stats, False)
unreal.log(f"{TAG} {stats.get_name()} face_tattoos={len(stats.get_editor_property('face_tattoos'))} "
           f"no_tattoo_chance={stats.get_editor_property('no_tattoo_chance')}")
