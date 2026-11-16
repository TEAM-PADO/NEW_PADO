# 실행 의뢰 편집 (2026-11-16)

현재 게임 원본은 `ServiceQuests.json`이다. `Quests.csv`의 18개 개편안은 별도 기획이며 자동 적용하지 않는다. 기존 제출 의뢰 9개와 `Quest_Boss_CityHall` ID, 요구량, 보상, 선행 조건을 유지한다. 옛 보스 의뢰는 실제 헌터 처치 목표에 연결했다. 지역 해금은 기존처럼 보상 수령 때 처리한다.

## 편집과 가져오기

1. `ServiceQuests.json`에서 해당 `Name` 행을 편집한다. 기존 `Name`과 `Objectives[].Id`를 바꾸거나 삭제하면 저장 이력 연결이 끊어질 수 있다.
2. 대상이 필요하면 `QuestTargets.csv`에 실제 대상을 등록한다. `Visit`은 실제 배치된 액터 경로와 `ExtractionId` 또는 `TargetId`가 일치해야 한다. `Kill`은 실제 AI 클래스, `Extract`는 실제 지역 ID를 사용한다.
3. 에디터 Python 콘솔에서 실행한다. 이 명령은 원본·에셋만 가져오며 플레이어 저장은 편집하지 않는다.

```python
import sys, importlib
sys.path.insert(0, unreal.Paths.project_dir() + 'Scripts')
import ImportServiceProgress
importlib.reload(ImportServiceProgress)
ImportServiceProgress.main(dry_run=True)  # 전체 검사, 쓰기 없음
ImportServiceProgress.main()              # 검사 후 DT/ST 저장
```

검사에서 모르는 NPC·아이템·지역·대상·텍스트·그림, 음수/잘못된 수량, 중복 ID, 순환 선행 조건, 미지원 필드를 거절한다. `main(source='plan', dry_run=True)`는 개편 CSV를 명시적으로 검사하는 경로다. 아직 배치되지 않은 지점과 제공되지 않은 지역이 포함되어 있으므로 현재는 통과하지 않아야 한다. 이를 피하려고 가짜 지점이나 임시 지역을 만들지 않는다.

`Title`, `Briefing`, `RecordText`, `AcceptLine`, `CompleteLine`은 가져올 때 `ST_Service`의 해당 의뢰 키에 갱신된다. `Briefing`은 NPC 상세·기록실 공통 본문이고, `AcceptLine`/`CompleteLine`은 NPC 응답이다. 완료 기록은 `RecordText`가 비면 `Briefing`을 유지한다. `Artwork`는 `/Game/.../T_Name.T_Name` 형태의 Texture2D 경로다. 비면 WBP의 기본 아틀라스와 UV를 사용한다. 이 항목을 원본에서 유지하면 재가져오기해도 그림·본문·목표가 보존된다.

## 목표 예시

아래는 기존 행의 `Objectives`에 넣을 수 있는 예시다. 현재 실행 데이터에 새 의뢰를 자동 추가하는 예시는 아니다.

두 탈출 지점 중 한 곳 방문:

```json
{"Id":"VisitExit","Type":"Visit","Targets":["Vastatia_Exit_01","Vastatia_Exit_02"],"Count":1,"Description":"탈출 지점을 확인하세요"}
```

지정 일반 적 누적 3회 처치:

```json
{"Id":"VigilanteKills","Type":"Kill","Targets":["Vigilante"],"Count":3,"bPersistOnFailure":true}
```

같은 레이드에서 서로 다른 두 지점 방문 후 개인 탈출:

```json
[
  {"Id":"VisitTwoExits","Type":"Visit","Targets":["Carcass_Exit_01","Carcass_Exit_02"],"Count":2,"bSameRaid":true,"bPersistOnFailure":false},
  {"Id":"ExtractAfterVisits","Type":"Extract","Targets":["Region_Next"],"Count":1,"RequiresObjectives":["VisitTwoExits"],"bSameRaid":true,"bPersistOnFailure":false}
]
```

`Visit`의 `Count`는 서로 다른 대상 수이고 재진입으로 늘지 않는다. `Kill`은 개인 최종 처치자, 보스는 해당 교전의 실제 피해 기여자에게 기록된다. `Extract`는 서버에서 개인 탈출이 확정될 때만 기록한다. UI 열기·전체 파티 복귀는 목표 이벤트가 아니다.

`RequiresObjectives`는 같은 의뢰 안의 안정된 목표 ID를 참조한다. 기본값은 누적(`bSameRaid=false`), 실패 후 보존(`bPersistOnFailure=true`), 수락 전 기록 미반영(`bAllowPriorCompletion=false`)이다. 같은 레이드의 미완성 목표는 다음 레이드에서 초기화된다. 선행 순서가 있거나 실패 초기화/같은 레이드 조건인 목표에는 수락 전 기록을 섞지 못한다.

`Prerequisites`는 그룹 사이 OR, `AllOf` 안 AND이다. `State`는 `Accepted`, `GoalCompleted`(목표 달성), `Completed`(NPC 보상 수령)를 구분한다. `bAutoAccept=true`인 현장 목표 의뢰는 선행 충족 시 자동 수락되며 보상은 NPC에서 수령한다. `RewardMoney`는 기존 제출 트랜잭션에서 물품 보상과 함께 한 번 지급한다. `GoalUnlockRegions`는 목표 달성 때, `UnlockRegions`는 보상 수령 때 해금한다. 원래 지역 제공 여부 검사도 계속 적용한다.

## 디자인 수정 위치

- 홈 목록과 여백: `WBP_StationHub`의 `HubObjectiveScroll`/`HubObjectiveList`/`ObjectiveLine`, 글자 정렬: `Station/Controls/WBP_StationQuestButton`.
- NPC 상세: `WBP_NPCQuestView` 및 `_Station`의 `QuestArtwork`, `QuestBriefing`, `QuestDialogue`, 기존 상세 스크롤/버튼.
- 기록실: `WBP_JournalLayout`의 `JournalStoryImage`, 본문·보상 영역. 그림 전환은 이미지 리소스와 UV만 바꾸므로 크기·틴트·배치는 유지한다.
- 설정 종료: `Settings/WBP_SettingsExitAction`, `BP_SettingsExitActionStyle`, 전원 그림 `M_SettingsPower`. 기존 `WBP_Settings.Button_MainMenu`의 입력/세션 투표 동작은 그대로 사용한다.
- 결과: `Raid/WBP_RaidResult`의 전체 화면 배경, 통계, 물품, 버튼, `OutcomeSweep`/`ResultReveal`/`ResultDismiss` 타임라인과 클래스 기본값의 성공·실패 팔레트. 확인 버튼의 둥근 면·상태별 색은 `Raid/BP_RaidResultContinueStyle`이다. 디자인 변경에 C++ 재빌드는 필요 없다.

현재 등록된 탈출 지점 방문·기존 적 처치·기존 지역 개인 탈출 조합은 데이터로 추가할 수 있다. 새로운 POI는 `PDQuestVisitPoint`의 실제 맵 배치와 `TargetId` 연결이 필요하다. 기록물 회수, 호위 등 새로운 이벤트 종류는 별도 게임 구현이 필요하며 현재 목표로 가장하지 않는다.
