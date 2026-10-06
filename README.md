# NEW_PADO

UE 5.8 기반 TPS 멀티플레이 플레이어 프로젝트입니다. GameAnimationSample의 이동 애니메이션을 이식하고, 게임 로직에 적합한 부분을 기존 `PADO` C++ 모듈에 통합했습니다.

사전 계획·구현 기록: [TPS 멀티플레이 플레이어 C++ 포팅 계획 및 인수 문서](https://chatgpt.com/space/page_45abe1a50cb4819190094a77bddd1c02)

## 바로 실행하기

1. `PADO.uproject`를 UE 5.8로 엽니다.
2. 기존 `/Game/PADO/Levels/L_NewMap`에서 Play를 누릅니다.
3. 기본 플레이어는 `/Game/PADO/Player/BP_PADOPlayer`, 게임 모드는 `/Game/PADO/Player/BP_PADOGameMode`입니다.

시작 맵과 기존 바닥·조명은 유지했습니다. 멀티플레이 검증을 위해 PlayerStart를 하나 추가했습니다. 기본 프로필 `/Game/PADO/GASP/TPS/Data/DA_TPSDefault`에는 무기 액션이 없습니다.

## 플레이어 담당자의 확장 지점

`BP_PADOPlayer → ATPSCharacterBase → ACharacter` 구조입니다. 캐릭터 기능은 기존 `ATPSCharacterBase`에 추가하거나 기능별 컴포넌트로 구성합니다. 전투 컴포넌트는 서버 요청 RPC, 발사·탄약·장전·피해·이동 제한을 소유하고 아래 API를 호출할 수 있습니다.

| 파일 / API | 책임 |
|---|---|
| `Source/PADO/Public/TPSCharacterBase.h` | 입력, 카메라, 프로필과 액션의 공개 인터페이스 |
| `Source/PADO/Public/TPSCharacterMovementComponent.h` | 이동 속도 정책, 조준·질주 의도의 CMC 예측/재실행 |
| `Source/PADO/Public/TPSAnimInstance.h` | 상태 스냅샷, 이동 계산, Motion Matching 입력 갱신 |
| `Source/PADO/Public/TPSAnimationProfile.h` | 에디터에서 지정하는 무기 레이어와 액션 데이터 |
| `SetAnimationProfile(Profile)` | 서버 장착 처리에서 프로필 교체·복제 |
| `PlayAnimationAction(Name)` | 서버에서 지속 액션 시작, 성공 시 0이 아닌 토큰 반환 |
| `CancelAnimationAction(Token)` | 해당 액션만 취소. 과거 토큰은 새 액션을 취소하지 않음 |
| `PlayAnimationPulse(Name)` | 서버에서 짧은 표현 이벤트 전달. Unreliable이므로 손실 가능 |
| `OnAnimationActionFinished` | 서버 타이머의 완료/중단 결과 |

예를 들어 서버가 장전을 승인하면 프로필에 등록한 `Reload`를 `PlayAnimationAction`으로 재생하고 토큰을 저장합니다. 취소 시 그 토큰을 전달합니다. `Reload`와 `Fire`는 제공된 기본 액션 이름이 아니므로 프로필에 실제 몽타주를 먼저 등록해야 합니다. Notify나 애니메이션 재생 성공만으로 탄약과 피해를 확정하지 마세요.

## 애니메이션 담당자가 편집할 부분

- `/Game/PADO/Player/ABP_PADOPlayer`가 CMC Motion Matching 그래프와 무기 표현 그래프를 직접 소유합니다. 부모는 `UTPSAnimInstance`이며 C++에서는 `UAnimInstance`를 직접 상속합니다. Chooser, Pose Search DB/Schema, 클립, 블렌드와 발 IK는 에디터 에셋입니다.
- `TPSWeaponPose`는 기본적으로 입력 포즈를 통과시키는 확장 지점입니다. 프로필의 WeaponAnimationLayer에 호환 레이어를 지정하고 실제 무기 자세를 작성합니다.
- `TPSUpperBody`, `TPSPulse`, `TPSFullBody` 슬롯에 각각 지속 상체 액션, 짧은 표현, 전신 액션을 작성합니다. 전신 액션은 프로필의 `bFullBody`도 맞춥니다.
- 실제 총기 자세·AimOffset·반동·장전 클립·왼손 IK는 아직 제공되지 않았습니다. AimOffset와 조준/손 IK 가중치는 연결할 데이터이며 그래프에서 소비해야 합니다.
- `/Game/PADO/GASP/TPS/Tests`의 몽타주는 API 검증용 idle 대체 동작입니다. 완성된 총기 애니메이션이 아닙니다.

지속 액션은 동시에 하나이며 유한 길이·순차 섹션·비루트모션 몽타주를 지원합니다. 루프, 섹션 점프, TimeStretch, 루트모션은 이 액션 API에서 거부합니다. 전신 액션은 조준/손 IK 가중치를 억제하지만 이동이나 사격을 잠그지는 않습니다. 게임별 잠금과 허용 조건은 전투 시스템이 구현해야 합니다.

## 이식 범위와 에디터 의존성

Unreal Migrate를 MCP로 실행해 `/Game` 패키지 1,216개(약 1.08 GB)를 의존성과 함께 옮겼습니다. `PADO` Primary Game Module은 유지했고 API 매크로·Core Redirects·필요한 플러그인과 GameplayTag만 추가했습니다. 기존 렌더링 설정은 유지했습니다.

`Mover`는 옮겨진 샘플 에셋의 참조 때문에 활성화되어 있지만 이 플레이어의 이동 구현은 CharacterMovementComponent입니다. `TPSPortEditor`, PythonScriptPlugin, EditorScriptingUtilities, NarshaMCP는 편집·검증용입니다. 다른 개발자 PC에서 MCP를 사용하려면 NarshaMCP 엔진 플러그인을 설치해야 합니다. 사용하지 않으면 `.uproject`의 해당 Editor 플러그인 항목만 비활성화할 수 있습니다.

대상에 복사된 `SandboxCharacter_CMC_ABP`에서는 PostEvaluate의 `Debug_ExperimentalStateMachine` 호출을 분리했습니다. 샘플 DDCvar가 없는 새 프로젝트에서 매 프레임 경고가 발생하던 디버그 경로이며 이동·포즈 갱신 경로는 유지했습니다. 이 정리는 에디터 MCP로 수행했습니다.

## 검증과 증거

- PADOEditor 전체 C++ 빌드와 플레이어·AnimBP·게임 모드 6개 컴파일/저장 성공. Game 타깃의 PADO 런타임 모듈 컴파일도 성공(패키징/쿠킹 검증은 아님).
- `PADO.TPS` 자동화 검사 5개 통과.
- 단독 플레이에서 실제 `BP_PADOPlayer` 생성 및 기존 IA_Move 입력으로 약 497cm 이동 확인.
- 한 프로세스 PIE 전용 서버 1개 + 클라이언트 2개에서 조준 250 / 질주 650 / 해제 후 기본 속도 정책 450, 조준각, 상체·전신 액션 재생/취소/종료 확인.
- 서버와 양쪽 클라이언트에 100ms 지연·2% 패킷 손실을 적용한 시나리오 통과. 정지 후 위치 수렴 확인.
- 앉기·기립·점프·착지, 클라이언트의 지속 액션 직접 요청 거부, 양쪽 클라이언트의 Pulse 재생/종료 확인.
- 디버그 경로 정리 후 에디터 재시작과 전용 서버 검사를 다시 통과. 기본 GameMode·맵·프로필 복원 및 샘플 CVar/이전 네이티브 패키지 누락 경고 해소 확인.

패키징/쿠킹, 별도 프로세스 전용 서버, listen server, 중도 접속/관련성 복귀, 장시간 부하, 실제 무기 애니메이션은 아직 검증하지 않았습니다.

이식·빌드·에셋 검사 증거와 백업은 `Saved/TPSMigration`, PIE 상태는 `Saved/TPSPort/PADO_*.json`에 있습니다. Saved는 Git에서 제외되므로 인수 시 필요하면 별도로 보관합니다. 검증용 Saved 파일은 커밋에 포함되지 않습니다.

## 편집 도구

`Scripts/SetupPADOPlayer.py`는 통합된 기존 BP·GameMode·맵 연결을 설정합니다. 스크립트 위치로 프로젝트 신원을 확인하며 중간 파생 BP를 만들지 않습니다. 기존 사용자 지정 GameMode/맵 연결을 다시 설정할 수 있어 일반 실행에는 재실행할 필요가 없습니다. 게임 실행 코드는 이 절대 경로에 의존하지 않습니다.

`Scripts/TPSNetworkProbe.py`는 활성 PIE에만 테스트 입력과 예제 프로필을 적용합니다. `QueueServerPulse`는 Unreal 에디터 Python의 RPC 로컬 실행 제한을 피하도록 다음 서버 월드 틱에서 호출하는 검증 도구입니다. 기본 플레이어 프로필을 테스트 프로필로 바꾸지 않습니다.

## GASP 폴더 구성

이동 전 계획을 기록한 뒤 이식된 Audio, Blueprints, Characters, Input, Misc, TPS의 1,216개 에셋을 Content/PADO/GASP 아래 같은 하위 폴더 구조로 정리했습니다. PADO/Player와 PADO/Levels는 게임 전용 위치를 유지합니다. Unreal AssetTools를 MCP로 호출해 참조를 갱신했고, 스크립트와 이 문서의 경로도 맞췄습니다.

이동 전 에셋·스크립트·문서 백업은 Saved/TPSMigration/GASPOrganization/BeforeMove, 이동 목록과 결과는 같은 상위 폴더에 보관합니다.

```text
Content/PADO/
├─ GASP/
│  ├─ Audio/
│  ├─ Blueprints/
│  ├─ Characters/
│  ├─ Input/
│  ├─ Misc/
│  └─ TPS/
├─ Levels/
└─ Player/
```

이동 후 누락 에셋, 이전 경로 참조, 리다이렉터는 모두 0개입니다. 재시작 후 포스트프로세스 AnimBP를 포함한 블루프린트 7개를 컴파일·저장했고 새 IA_Move 경로로 약 497cm 이동했습니다. 실제 기본 플레이어는 기존 PADO/Player/BP_PADOPlayer이며 부모·메시·AnimBP·프로필·입력만 새 GASP 위치를 참조합니다.

이동 중 이전 경로로 재로드된 원본 11개는 새 에셋과 외부 참조가 분리된 중복임을 확인한 뒤 에디터 API로 정리했습니다. 원본 백업은 유지했습니다. FinalValidation.json과 BlueprintValidation.json을 최종 결과로 사용하며, 첫 이동의 Result.json은 이 중간 상태를 기록한 파일입니다. 과거 포팅 증거의 옛 경로는 당시 실행 기록이므로 변경하지 않았습니다.
폴더 정리 후 한 프로세스 PIE 전용 서버와 두 클라이언트에서 GASP 경로의 프로필·AnimBP·몽타주를 사용한 이동과 액션 재생·취소·자연 종료도 통과했습니다. 최종 완료 상태는 Saved/TPSMigration/GASPOrganization/Completion.json에 기록했습니다.

## GASP 계산·변수 갱신의 C++ 이식

기존 GASP 계산을 `UTPSAnimInstance`로 통합했습니다. 최종 상속 구조는 `ABP_PADOPlayer → UTPSAnimInstance → UAnimInstance`입니다. 기존 이름과 타입을 유지한 46개 변수를 C++ UPROPERTY로 옮겨 Chooser와 Property Access 바인딩을 유지했습니다.

`Source/PADO/Private/TPSAnimInstanceLocomotion.cpp`가 40개 함수의 실제 계산과 갱신을 담당합니다. 궤적 생성, 속도·가속도와 이전 프레임 값, 이동/회전/보행/자세 상태, 피벗·출발·착지 판정, AO·Lean, 방향 임계값, 목표 회전과 전환 보간, 루트 오프셋·워핑·발 배치·재생 속도, Motion Matching 선택 결과 저장, CVar 설정 갱신을 포함합니다. 해당 BP 함수 본문은 C++ 호출 어댑터로 교체되어 632개 노드가 117개로 줄었습니다. 기존 기본값과 StrafeOffsetCurveContainer 참조도 보존했습니다.

`BP_PADOPlayer.Get_PropertiesForAnimation`은 `ATPSCharacterBase.GetGASPAnimationProperties`를 호출하는 3개 노드로 바뀌었습니다. `Source/PADO/Private/TPSGASPCompatibility.cpp`가 네이티브 상태를 GASP의 에셋 구조체와 enum으로 변환합니다. AnimGraph, 상태 머신, Chooser/BlendStack 에셋 선택과 연결, 인터페이스, 비활성 샘플 디버그 그래프는 BP에 남습니다. 에셋 enum과 사용자 정의 구조체를 읽는 C++ 바인딩은 초기화 시 캐시하며, 계산은 C++에서 수행합니다.

`Scripts/MigrateGASPNativeLocomotion.py`는 통합 전의 1회성 포팅 기록이며 현재 구조에서는 재실행을 차단합니다. `Scripts/ConsolidateTPSInheritance.py`와 에디터 전용 `TPSPortLocomotionLibrary`는 기본값 보존·그래프 병합·참조 갱신을 담당하는 1회성 변환 도구입니다. 게임 실행에는 필요하지 않습니다.

`Scripts/VerifyGASPNativeMath.py`로 114개 입력 조합의 4,218개 결과를 기존 BP와 비교했습니다. float/double 수치의 상대·절대 허용 오차는 1e-5이며 bool, enum과 구조체 필드명은 일치해야 합니다. 비교 결과는 `Saved/TPSNativeAudit/math_parity.json`, 에셋 구조 검사는 `asset_validation.json`에 있습니다. `PADO.TPS` 자동화 검사 8개도 통과했으며 `automation_validation.json`에 기록했습니다. 에디터 재시작 후 저장된 상속 구조·곡선 참조·BP 상태를 재확인한 결과는 `reload_validation.json`에 있습니다. `Scripts/VerifyGASPNativePIE.py`는 전용 서버와 두 클라이언트의 실제 플레이어를 대상으로 앉기·기립·점프·착지·조준·질주 및 새 네이티브 변수 갱신을 검사했고, `pie_validation.json`에 결과를 보관했습니다. 이 증거와 백업은 Git에서 제외되는 Saved에 있으므로 필요하면 별도로 보관합니다.

## 게임용 클래스 통합

캐릭터는 `BP_PADOPlayer → ATPSCharacterBase → ACharacter`, 애니메이션은 `ABP_PADOPlayer → UTPSAnimInstance → UAnimInstance`, 게임 모드는 `BP_PADOGameMode → AGameModeBase`입니다. 기존 게임용 에셋을 수정하고 기존 AnimBP를 `PADO/Player/ABP_PADOPlayer`로 옮겼습니다. 중간 BP_TPSPlayer, BP_TPSGameMode, SandboxCharacter_CMC_ABP 및 UTPSLocomotionAnimInstance 클래스는 제거했습니다. 이전 네이티브 클래스명은 CoreRedirects로 처리하며 별도 중간 클래스를 유지하지 않습니다.

AnimGraph·상태 머신·함수 GUID·태그·에셋 enum/UDS 바인딩, TPSWeaponPose와 세 액션 슬롯을 병합했습니다. Chooser 컨텍스트와 Notify의 클래스 참조도 통합 AnimBP로 갱신합니다. 기본 메시, 카메라, CMC, 입력, 프로필과 자식 BP의 실제 기본값은 변환 전에 캡처하고 이식 후 대조합니다. 원본 및 참조 에셋 백업과 통합 검증은 `Saved/TPSMigration/InheritanceConsolidation`에 보관합니다.

통합 후 PADOEditor 전체 빌드와 `PADO.TPS` 검사 8개가 통과했습니다. BP/에셋 검사는 주요 기본값 66개 일치, 애니메이션 그래프 101개 보존, 제거한 에셋/잔여 참조 0개를 확인합니다. 기존 BP 기준 계산 4,218개도 일치했습니다. 전용 서버 1개와 클라이언트 2개의 이동·앉기·점프·착지·조준·질주 및 실제 Motion Matching 에셋 선택을 검증했습니다. 최종 검증과 백업은 `Saved/TPSMigration/InheritanceConsolidation`에 있습니다.

같은 전용 서버 PIE에서 조준 속도 250, 질주 속도 650과 상체/전신 액션의 복제·재생·취소·자연 종료도 확인했습니다. 최종 에디터 재시작 후에도 세 BP의 직접 부모·컴파일 상태·기본값 66개를 확인했고, 전용 서버와 두 클라이언트의 7단계 이동/애니메이션 검사를 다시 통과했습니다. `ReloadValidation.json`, `ColdPIEValidation.json`, `Completion.json`에 결과를 기록했습니다. 원본 백업은 유지했으며, 통합 결과의 코드·에셋은 검토 가능한 작업 트리에 남겨 두었습니다.
