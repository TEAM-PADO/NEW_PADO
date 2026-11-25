# 약탈자 보스의 부하 소집 외침 음성을 가져와 BP_PDRaiderBoss → FlameAttackState → Backup Call Sound에 연결한다(승인안 §27).
# 에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/ImportRaiderBossBackupCall.py"`
# - 원본: SourceArt/Raider/Audio/S_RaiderBoss_BackupCall.mp3(사용자 제공 ElevenLabs 음성, Victor). 다시 실행하면 같은 에셋을 다시 가져온다.
# - 보스 BP의 FlameAttackState 템플릿만 바꾸고 BP를 컴파일·저장한다. 다른 에셋은 저장하지 않는다.
import os
import unreal

TAG = "[RaiderBackupCall]"
FOLDER = "/Game/PADO/AI/BluePrints/Raider"
NAME = "S_RaiderBoss_BackupCall"
SOURCE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()),
                      "SourceArt", "Raider", "Audio", NAME + ".mp3")
BOSS = FOLDER + "/BP_PDRaiderBoss"

task = unreal.AssetImportTask()
task.set_editor_property("filename", SOURCE)
task.set_editor_property("destination_path", FOLDER)
task.set_editor_property("destination_name", NAME)
task.set_editor_property("automated", True)
task.set_editor_property("replace_existing", True)
task.set_editor_property("save", True)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
sound = unreal.load_asset(f"{FOLDER}/{NAME}")
if not sound:
    raise RuntimeError(f"{TAG} import failed: {SOURCE}")

blueprint = unreal.load_asset(BOSS)
subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
lib = unreal.SubobjectDataBlueprintFunctionLibrary
state = None
for handle in subsystem.k2_gather_subobject_data_for_blueprint(blueprint):
    obj = lib.get_object(subsystem.k2_find_subobject_data_from_handle(handle))
    if obj and obj.get_name().replace("_GEN_VARIABLE", "") == "FlameAttackState":
        state = obj
        break
if not state:
    raise RuntimeError(f"{TAG} FlameAttackState not found on {BOSS}")
state.set_editor_property("backup_call_sound", sound)
unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
unreal.EditorAssetLibrary.save_loaded_asset(blueprint, False)
unreal.log(f"{TAG} {sound.get_name()} {sound.get_editor_property('duration'):.2f}s -> {BOSS} FlameAttackState")
