이 문서는 GameAnimationSample UE 5.8의 TPS 멀티플레이 플레이어 포팅에 대한 사전 계획과 실제 인수 기록이다. 최신 대상 D:/Unreal/Projects/NEW_PADO/PADO.uproject로의 이식을 완료했다. 플레이어 담당자는 BP_PADOPlayer 위에 무기·사격·재장전·탄약·피해 로직을 추가하면 된다. 이동과 애니메이션 상태 계산은 C++ 클래스로, 디자이너가 조정할 그래프와 데이터는 에디터 에셋으로 구성했다.





각 사전 계획은 해당 구현 전에 작성했다. ‘구현 완료 및 인수 기록’은 원본 샘플에서 만든 기반을 설명하며, 마지막 ‘NEW_PADO 이식 완료 결과’가 현재 대상 프로젝트의 결과다. 대상 저장소 README에도 최신 실행 절차와 담당자용 안내를 남겼다.

## 구현할 범위

ACharacter와 CharacterMovementComponent 기반의 TPS 캐릭터, 이동 상태와 조준 의도 전달, 멀티플레이 이동에 필요한 예측 처리, 네이티브 애니메이션 상태 수집과 계산, 기존 Motion Matching 에셋 연결, 무기별 애니메이션 설정 데이터, 상체 액션과 전신 액션의 연결 지점을 구현한다. 실제 총기 발사, 탄약 소비, 탄환이나 히트스캔, 피해 판정, 서버 사격 검증, 인벤토리, GAS 전체 프레임워크는 플레이어 담당자가 구현할 영역으로 남긴다. 기존 게임 저장소가 제공되지 않았으므로 현재 샘플 프로젝트에 통합 가능한 기반과 검증용 캐릭터를 만든다.

## C++과 에디터의 책임

| C++로 구현 | 에디터와 Blueprint에 유지 |
| - | - |
| 캐릭터 상태, 이동 속도 정책, 입력 의도, 회전 정책 | 입력 액션과 매핑 컨텍스트의 에셋 연결 |
| 네트워크 이동 예측과 필요한 상태 복제 | 메시, 스켈레톤, 소켓, IK와 리타게터 설정 |
| AnimInstance 상태 스냅샷, 속도와 방향 등 수학 계산 | AnimGraph의 포즈 연결과 블렌드 마스크 |
| 액션 요청과 중단, 상태 전달 인터페이스 | Chooser 조건표, Pose Search DB와 Schema |
| 데이터 기반 무기 애니메이션 프로필 클래스 | 몽타주, AimOffset, 커브, Notify, 블렌드 시간 |

애셋 경로, 무기별 동작, 본 이름, 몽타주 구간과 디자이너 조정값을 C++에 고정하지 않는다. 에셋은 UPROPERTY 또는 DataAsset으로 지정한다. 에디터 변경은 나르샤 MCP로 수행한다. Blueprint의 데이터 선택 로직을 C++ 분기문으로 일괄 복제하지 않는다.

## 제안하는 네이티브 클래스

- TPSCharacterBase는 소유 클라이언트의 입력 의도, 서버가 허용한 캐릭터 상태, CMC와의 연결 및 플레이어 담당자용 API를 제공한다. 기존 플레이어가 확장할 수 있는 기반 클래스로 둔다.

- TPSCharacterMovementComponent는 걷기, 달리기, 조준 이동 속도와 필요한 예측 입력을 처리한다. 이동 결과와 예측 복구를 CMC 체계에 연결하고 별도의 위치 동기화 체계를 만들지 않는다.

- TPSAnimInstance는 게임 스레드에서 안전하게 수집한 상태를 값 구조체로 보관하고, 워커 스레드에서 이동 및 조준 애니메이션에 필요한 값을 계산한다. 기존 Blueprint와 연결되는 지점은 얇은 변환 그래프로 유지할 수 있다.

- TPSAnimationProfile은 무기 유형별 레이어, 조준 애니메이션, 몽타주, 소켓 및 IK 설정을 에디터에서 지정할 수 있는 데이터 클래스다. 기본 프로필은 장비가 없을 때도 안전하게 동작한다.

파일명과 세부 API는 실제 Blueprint 타입 및 엔진 API 확인 후 확정하되 책임 경계는 유지한다.

## 슈팅 담당자와의 인터페이스

지속 상태와 한 번 발생하는 액션을 구분한다. 지속 상태에는 조준 의도, 이동 자세, 장비 애니메이션 프로필, 시선 방향이 포함된다. 발사 표현, 재장전, 장비 교체, 피격과 같은 액션은 개별 요청과 완료 또는 중단 결과를 제공한다. 액션에는 식별자를 두어 지연된 종료 이벤트가 새 액션 상태를 해제하지 않도록 한다.

슈팅 담당자는 발사 가능 여부, 탄약, 피해, 사격 승인과 전투 상태의 최종 권한을 소유한다. 애니메이션 재생 성공이나 Notify 발생만으로 피해와 탄약을 확정하지 않는다. 프로필 변경이나 재장전 액션 요청 시 담당자가 내부 AnimBP 변수를 직접 수정할 필요가 없도록 공개 API와 사용 예를 제공한다.

## TPS 애니메이션 구성

Motion Matching을 이동의 기본 포즈로 유지하고 무기 상체 포즈, AimOffset, 발사 반동 및 재장전 슬롯을 확장 가능한 레이어로 연결한다. 상체 액션과 전신 액션은 구분하며, 전신 액션이 있을 때 조준과 손 IK가 충돌하지 않도록 가중치와 중단 규칙을 제공한다. Blend Mask, 본 필터와 곡선은 에디터에서 조정한다.

현재 샘플의 DefaultSlot은 Traversal 등 전신 동작과 연결되어 있으므로 슈팅 동작을 전부 이 슬롯에 넣지 않는다. 총기를 든 자세와 조준 클립이 제공되지 않은 경우 사용자가 지정할 수 있는 연결 지점과 검증용 대체 동작을 만들고, 완성된 총기 애니메이션으로 오인하지 않도록 문서에 남긴다.

## 멀티플레이 설계

일반 이동은 CMC 예측과 서버 보정을 사용한다. 속도에 영향을 주는 달리기와 조준 의도는 저장된 이동과 재실행에서도 일관되도록 처리한다. CMC가 자동 처리하지 않는 장비 및 액션 상태는 명시적인 복제 계약을 둔다. Motion Matching의 매 프레임 선택 결과나 전체 애니메이션 스냅샷을 전송하지 않는다.

소유 플레이어는 입력에 즉시 반응하고 서버는 허용 상태를 검증한다. 원격 플레이어는 복제된 이동과 시선, 장비 및 액션 상태로 표현한다. 몽타주의 시작, 중단, 새로 관련성 범위에 들어오는 플레이어의 상태 복원을 고려한다. 전용 서버에서는 렌더링용 애니메이션 이벤트에 게임 판정을 의존하지 않는다.

## 에셋 변경과 복구

코드 추가 전에 프로젝트 설정과 수정 대상 에셋을 Saved 아래 작업 백업에 보관한다. 샘플의 CMC 구현을 기준으로 사용할 그래프, 인터페이스 및 Chooser 컨텍스트 의존성을 조사하고, 가능한 경우 작업용 에셋을 별도 폴더에 만든다. 원본에 네이티브 부모 연결이 필요한 경우 변경 이유와 복구 대상을 기록한다.

User Defined Struct와 Blueprint Enum을 무조건 없애지 않는다. 기존 Chooser나 그래프가 의존하는 타입은 어댑터로 연결하거나 참조를 함께 검증한 뒤 전환한다. 카메라 선택 UI, 데모 GameMode, 디버그 CVar, MetaHuman 및 사용하지 않는 Mover 기능을 새 플레이어의 필수 의존성으로 추가하지 않는다. Traversal은 슈팅 기반과 분리하고 활성화할 때 별도로 연결한다.

## 작업 순서

1. 현재 문서를 저장하고 사용자에게 링크를 제공한다.

2. 나르샤 연결과 프로젝트 신원을 확인하고 CMC 캐릭터, AnimBP, 입력 및 조준 흐름의 상세 자료와 백업을 확보한다.

3. C++ 프로젝트 모듈과 네이티브 클래스, 데이터 프로필, 공개 API 및 필요한 자동화 검사를 구현한다.

4. 프로젝트 C++ 모듈을 빌드하고 나르샤 MCP로 부모 클래스, 변환 그래프, 상체 레이어, 슬롯, 프로필과 검증용 캐릭터를 연결한다.

5. 컴파일과 에셋 유효성, 단일 플레이 동작, 서버와 두 클라이언트의 상태 전달을 검증한다.

6. 완료된 항목, 실행한 검사, 아직 검증하지 못한 항목, 담당자가 연결할 API와 에셋을 인수 문서로 정리한다.

## 인수 기준

- 프로젝트가 UE 5.8 환경에서 C++ 빌드되고 수정된 Blueprint가 컴파일된다.

- 작업용 캐릭터가 기본 이동, 앉기, 점프, 착지와 조준 이동 상태를 제공한다.

- 무기 프로필과 상체 액션을 외부 코드에서 요청할 수 있으며 locomotion 내부 변수를 직접 수정하지 않는다.

- 재장전 등 액션 중단과 교체 시 조준, IK, 이동 제한이 남지 않는다.

- 두 클라이언트에서 이동과 조준 상태의 일관성을 확인하고 지연 및 서버 보정 경계의 결과를 기록한다.

- 새 무기 프로필은 C++ 분기 추가 없이 에디터 데이터로 지정할 수 있다.

- 테스트하지 못한 사항과 실제 무기 애니메이션이 필요한 부분을 완료 주장과 분리해 기록한다.

## 설계 근거

현재 샘플에서 CMC는 ACharacter 기반이며 AnimBP는 Chooser에서 검색 DB를 선택하고 Motion Matching, Blend Stack, AimOffset, DefaultSlot 및 발 IK를 연결한다. 에셋 타입과 저장 참조를 확인했고 나르샤의 editor_live 응답으로 핵심 그래프 연결을 검증했다.

[CMC 네트워크 이동](https://dev.epicgames.com/documentation/unreal-engine/understanding-networked-movement-in-the-character-movement-component-for-unreal-engine?lang=en-US), [상하체 애니메이션 혼합](https://dev.epicgames.com/documentation/unreal-engine/using-layered-animations-in-unreal-engine), [Lyra의 무기별 애니메이션 레이어](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-in-lyra-sample-game-in-unreal-engine)는 이번 책임 분리의 참고 자료다. 이 문서의 클래스 구성과 인수 범위는 현재 프로젝트에 대한 설계 제안이다.

## 구현 완료 및 인수 기록 — 2026-10-05

이하 내용은 위 사전 계획에 따라 실제 구현·검증한 결과다. 작업 대상은 D:/Unreal/Projects/GameAnimationSample이며 UE 5.8.2에서 확인했다. 현재 샘플 프로젝트에 재사용할 플레이어 기반을 만들었고, 별도 게임 저장소로의 이식은 아직 수행하지 않았다.

### 제공하는 코드와 에셋

| 항목 | 실제 역할 |
| - | - |
| ATPSCharacterBase | TPS 카메라, Enhanced Input 연결, 조준 시선·프로필·액션 복제와 외부 호출 API |
| UTPSCharacterMovementComponent | 걷기·달리기·조준 속도 정책, 회전 정책, CMC SavedMove/압축 입력/서버 보정 재실행 |
| UTPSAnimInstance / FTPSAnimationState | 게임 스레드에서 상태와 수학값을 수집·계산하고 AnimBP가 읽는 값 스냅샷 제공 |
| UTPSAnimationProfile | 무기 레이어 클래스, AimOffset 참조, 조준·왼손 IK 가중치, 이름별 몽타주 데이터 |
| TPSPortEditor | 에셋 구성과 검증을 위한 에디터 전용 모듈. 게임 로직은 의존하지 않음 |

주요 API는 [TPSCharacterBase.h](D:/Unreal/Projects/GameAnimationSample/Source/GameAnimationSample/Public/TPSCharacterBase.h), 이동 정책은 [TPSCharacterMovementComponent.h](D:/Unreal/Projects/GameAnimationSample/Source/GameAnimationSample/Public/TPSCharacterMovementComponent.h), 설정 항목은 [TPSAnimationProfile.h](D:/Unreal/Projects/GameAnimationSample/Source/GameAnimationSample/Public/TPSAnimationProfile.h)에서 확인한다.

| 에디터 경로 | 용도 |
| - | - |
| /Game/TPS/Blueprints/BP_TPSPlayer | 네이티브 기반 플레이어, 메시·입력·AnimBP 지정, 기존 인터페이스용 변환 그래프 |
| /Game/TPS/Animation/ABP_TPSPlayer | 기존 CMC AnimBP를 상속하는 플레이어용 AnimBP |
| /Game/TPS/Data/DA_TPSDefault | 무기 없는 기본 프로필. Actions는 비어 있음 |
| /Game/TPS/Blueprints/BP_TPSGameMode | 검증용 게임 모드 |
| /Game/TPS/Maps/L_TPSIntegration | 기본 이동과 멀티플레이 검증 맵 |
| /Game/TPS/Tests/DA_TPSExampleOnly | idle 몽타주 3개를 연결한 API 검증용 프로필 |

Chooser, Pose Search DB/Schema, 원본 애니메이션 클립, 포즈 블렌딩과 발 IK는 에셋으로 유지했다. C++ 런타임에 샘플 에셋 경로나 특정 무기 동작을 하드코딩하지 않았다. 에디터 구성 스크립트에 있는 경로·본 이름은 에셋을 작성하기 위한 값이며 생성된 에셋에서 조정할 수 있다.

기존 Chooser가 SandboxCharacter_CMC_ABP 타입을 컨텍스트로 사용하므로 원본 CMC AnimBP의 부모를 TPSAnimInstance로 바꾸고 그 아래에 ABP_TPSPlayer를 만들었다. 원본에는 TPSWeaponPose 레이어와 TPSUpperBody/TPSPulse/TPSFullBody 슬롯 경로를 추가했고, 기존 DefaultSlot과 발 IK 경로를 유지했다. TPS 플레이어는 데모 CVar 대신 자식 AnimBP의 설정을 사용하며 원래 샘플 캐릭터는 기존 CVar 경로를 사용한다.

### 플레이어 담당자가 시작하는 순서

1. L_TPSIntegration을 열어 실행한다. 프로젝트의 기본 시작 맵은 변경하지 않았다.

2. BP_TPSPlayer의 자식 Blueprint 또는 ATPSCharacterBase의 C++ 파생 클래스를 실제 게임 플레이어로 만든다. 무기·전투 컴포넌트를 여기에 붙인다.

3. 해당 GameMode의 DefaultPawnClass를 실제 게임 플레이어로 지정한다.

4. 무기별 TPSAnimationProfile과 실제 애니메이션 에셋을 만들고 서버 장착 로직에서 SetAnimationProfile을 호출한다.

5. 전투 규칙을 서버에서 검증한 뒤 공개 애니메이션 API를 호출한다. AnimBP 내부 변수를 외부에서 직접 덮어쓸 필요가 없다.

| 외부 호출 | 계약 |
| - | - |
| Move, Look, SetAimIntent, SetSprintIntent, SetWalkIntent, SetCrouchIntent | 로컬 입력을 전달. 기본 입력 액션 바인딩도 제공 |
| SetAnimationProfile(Profile) | 서버 장착 처리에서 호출. 활성 액션을 정리하고 프로필을 복제 |
| PlayAnimationAction(Name) | 서버에서 지속 액션 시작. 성공하면 0이 아닌 토큰 반환 |
| CancelAnimationAction(Token) | 해당 토큰 액션만 취소. 과거 토큰으로 새 액션을 취소할 수 없음 |
| PlayAnimationPulse(Name) | 서버에서 짧은 표현 이벤트 전달. Unreliable이므로 손실될 수 있음 |
| OnAnimationActionFinished | 서버 타이머의 완료·중단 결과. Revision/Action/bInterrupted 제공 |

예를 들어 서버가 장전을 승인하면 PlayAnimationAction(TEXT("Reload"))의 토큰을 저장하고, 장전 취소 시 그 토큰으로 CancelAnimationAction을 호출한다. 승인된 발사에 대한 반동 표현은 PlayAnimationPulse(TEXT("Fire"))로 요청한다. Reload와 Fire는 제공된 기본 액션이 아니므로 먼저 프로필 Actions에 직접 등록해야 한다. 탄약·피해·장전 완료의 게임 규칙은 전투 시스템이 소유하며, 애니메이션 Notify를 권한 판정의 근거로 삼지 않는다.

지속 액션은 현재 한 채널이다. 상체 몽타주는 TPSUpperBody, 짧은 펄스는 별도 그룹 TPSPulse, 전신 몽타주는 TPSFullBody 슬롯에 저작한다. bFullBody는 전신 액션에 맞춰 지정하며 슬롯과 일치시켜야 한다. 지원 계약은 유한 길이·순차 섹션의 비루트모션 몽타주다. 루트모션, 섹션 루프/점프, TimeStretch, 잘못된 재생률은 거부한다. 루트모션 Traversal 동기화는 별도 이동 액션으로 구현해야 한다.

### 실제 무기 에셋을 연결할 부분

TPSWeaponPose는 현재 입력 포즈를 그대로 통과시키는 연결 지점이다. 무기별 AnimBP 레이어에 동일한 레이어 시그니처와 호환 스켈레톤을 마련하고 프로필 WeaponAnimationLayer로 지정한다. 실제 총기 자세, 무기 AimOffset, 반동 클립, 왼손 소켓과 IK 그래프는 아직 제공되지 않았다. Profile.AimOffset, TPSAimWeight, TPSLeftHandIKWeight는 이를 연결할 데이터이며 현재 생성 그래프가 무기 조준과 손 IK를 자동 완성하지는 않는다.

전신 액션은 native 조준·IK 가중치를 0으로 제공한다. 실제 무기 그래프에서 해당 값을 소비하고 장전 커브로 손을 해제해야 시각 효과가 적용된다. 최종 반동·몽타주 이후 손 정렬이 필요하면 슬롯 뒤에 IK 패스도 구성한다. Tests 폴더의 몽타주는 전부 idle 대체 동작이며 완성된 발사·장전 애니메이션이 아니다.

### 검증한 범위

- Editor C++ 모듈 컴파일·링크 성공. Game 타깃에서는 런타임 모듈 컴파일 성공(실행 파일 패키징·쿠킹 검증은 아님).

- 원본 CMC AnimBP, ABP_TPSPlayer, BP_TPSPlayer, BP_TPSGameMode 컴파일 및 저장 성공.

- 자동화 5개 통과: Movement.IntentPolicy, Movement.CompressedIntent, Actions.Lifecycle, Actions.ProfileReplacement, Actions.Validation.

- 단일 플레이에서 기본 프로필·AnimBP 적용 및 기존 IA_Move 입력 주입으로 약 497cm 실제 이동 확인.

- 단일 프로세스 PIE의 전용 서버 1개와 실제 클라이언트 2개에서 조준 이동 250, 질주 650, 입력 해제 후 기본 속도 정책 450 복원 확인.

- 서버와 각 클라이언트 네트워크 드라이버에 지연 100ms·패킷 손실 2% 설정 후 동일 상태 전달 확인. 이동 중 위치차가 발생했고 정지 후 관찰 사례의 위치차는 약 0.6cm였다.

- 양쪽 클라이언트에서 상체·전신 몽타주 실제 재생, 취소, 과거 토큰 거부, 자연 종료 확인.

- 앉기·일어서기·점프·착지 상태가 서버와 두 클라이언트에 전달되는 것을 확인.

- 서버의 네이티브 월드 타이머에서 PlayAnimationPulse를 호출하고 양쪽 클라이언트의 실제 몽타주 재생과 종료를 확인했다. 증거는 NativePulse_Pulse.json과 NativePulse_Final.json이다.

검증 도구 주의: Unreal의 에디터 Python은 GAllowActorScriptExecutionInEditor 때문에 RPC 호출을 로컬로 제한한다. 따라서 펄스 검사는 QueueServerPulse를 통해 에디터 스크립트 밖의 서버 월드 틱에서 실행한다. 앞선 Python 직접 호출 기록의 미재생 결과는 최종 RPC 검증 결과로 사용하지 않는다.

주요 증거는 Saved/TPSPort/AutomationResults.txt, Build.log, FinalEditorBuild.log, RuntimeBuild.log, SetupCorrectedResult.json, DedicatedCorrected\_*.json, LagDriver0\~2.json, Lagged\_*.json, LaggedPosture\_*.json, StandaloneInitial.json, StandaloneAfterInput.json, NativePulse\_*.json에 있다. 화면 기록은 Saved/TPSPort/TPSViewport.png다. 초기 실패를 수정한 뒤의 결과 파일을 기준으로 판단한다.

아직 확인하지 않은 범위: 별도 프로세스·패키징된 전용 서버, listen server, 중도 접속/관련성 이탈 후 복귀, 장시간 부하, 실제 무기 레이어의 장착·해제와 최종 손 IK, 원본 샘플의 모든 데모 기능 회귀. 서버 전투 규칙에 따른 이동 제한·입력 거부와 사격 판정은 실제 게임에서 추가해야 한다. 현재 CMC는 이동 속도 정책을 계산하지만 재장전·스태미나 등 게임별 허용 조건을 갖고 있지는 않다.

### 다른 게임 프로젝트로 옮기기

이 절은 샘플 기반을 다른 프로젝트로 옮길 때의 일반 절차다. NEW_PADO의 실제 이식 결과는 마지막 절에 있다. 실제 이식 시 먼저 C++ 클래스와 런타임 의존성(Core/CoreUObject/Engine/InputCore/EnhancedInput)을 대상 모듈에 넣고 API 매크로를 맞춘다. 네이티브 모듈명을 바꾸면 저장된 /Script/GameAnimationSample 클래스 참조가 바뀌므로 에셋을 열기 전에 클래스별 Core Redirects를 추가하거나 에디터에서 참조·부모를 함께 재연결한다. 기존 프로젝트에 두 번째 Primary Game Module을 그대로 추가하지 않는다.

에셋은 Unreal의 Migrate 기능으로 TPS 플레이어부터 의존성까지 옮긴다. TPS 폴더만 파일 복사하면 원본 CMC AnimBP, Blueprint 인터페이스·타입, Chooser, Pose Search DB/Schema, 메시·스켈레톤·애니메이션 참조가 누락된다. 대상 프로젝트에서 PoseSearch·Chooser와 실제 그래프가 사용하는 애니메이션 플러그인을 활성화하고, 필요한 가속도 복제 설정도 확인한다. 프로젝트 전체 Config를 덮어쓰지 않는다.

### 에디터 작업 재현과 복구

[SetupTPSPlayer.py](D:/Unreal/Projects/GameAnimationSample/Scripts/SetupTPSPlayer.py)는 최초 구성용이다. 재실행하면 BP_TPSPlayer의 메시·입력·프로필 및 검증 맵 설정을 기본값으로 다시 지정하므로 게임별 수정은 자식 BP에 두는 것이 좋다. [SetupTPSExamples.py](D:/Unreal/Projects/GameAnimationSample/Scripts/SetupTPSExamples.py)는 테스트용 idle 에셋을 만든다. [TPSNetworkProbe.py](D:/Unreal/Projects/GameAnimationSample/Scripts/TPSNetworkProbe.py)는 활성 PIE 인스턴스에만 테스트 입력과 프로필을 적용한다.

에셋 변경은 프로젝트 신원을 확인한 Narsha MCP 연결을 통해 수행했다. Scripts와 TPSPortEditor는 편집·검증 도구이며 런타임 에셋을 코드로 매 프레임 구성하지 않는다. PythonScriptPlugin과 EditorScriptingUtilities는 Editor 타깃에만 활성화했다.

원본 수정 대상은 Content/Blueprints/SandboxCharacter_CMC_ABP.uasset와 Content/Characters/UEFN_Mannequin/Meshes/SK_UEFN_Mannequin.uasset다. 작업 전 사본과 해시 목록은 Saved/TPSPort/Backup/Content 및 manifest.json에 있고 프로젝트 설정 사본도 Backup/GameAnimationSample.uproject에 있다. 복구할 때는 에디터를 닫고 해당 사본을 사용하되, 새 TPS 자식 에셋이 수정된 부모에 의존하므로 관련 변경을 일관되게 되돌려야 한다.

## NEW_PADO 실제 프로젝트 이식 사전 계획

대상은 D:/Unreal/Projects/NEW_PADO/PADO.uproject다. 사용자가 2026-10-05 이식을 승인했다. 이전 D:/PADO 경로는 이번 작업 대상이 아니다. 이 절은 대상 파일을 수정하기 전에 작성했다.

대상은 UE 5.8의 PADO 런타임 모듈과 L_NewMap만 있는 새 프로젝트이며, 기존 플레이어 구현과 충돌하는 항목은 현재 조사에서 발견하지 못했다. 기존 설정·맵과 Git 변경 상태를 보관하고 아래 순서로 진행한다.

1. TPS 런타임 클래스를 기존 PADO 모듈에 추가한다. API 매크로를 PADO_API로 바꾸고 클래스 4개·구조체 3개·enum 1개의 Core Redirects로 기존 에셋의 네이티브 참조를 연결한다. Primary Game Module은 기존 PADO를 유지한다.

2. TPSPortEditor를 에디터 전용 모듈로 옮기고 PADO를 참조하게 한다. 에셋이 실제 사용하는 애니메이션 플러그인, Narsha MCP, Python 편집 기능을 활성화한다. 전체 렌더링 설정을 덮어쓰지 않고 가속도 복제 등 필요한 항목만 추가한다.

3. 소스 에디터에서 TPS 에셋의 의존성과 대상 경로 충돌을 먼저 기록한다. 저장되지 않은 관련 없는 에셋이 없는지 확인한 뒤 MCP를 통해 Unreal Migrate를 실행한다. 애니메이션 그래프·DB·Chooser·메시·스켈레톤·입력은 에셋으로 유지한다.

4. 대상에서 모든 네이티브 참조를 로드·컴파일하고 PADO용 플레이어 자식 BP와 GameMode를 만든다. 기존 L_NewMap의 형상과 렌더 설정을 보존하며 해당 게임에서 새 플레이어를 사용할 수 있게 연결한다.

5. 대상 프로젝트에서 C++ 빌드, Blueprint 컴파일, 단일 플레이 입력, 전용 서버와 두 클라이언트의 상태·액션 전달을 다시 확인한다. 테스트 프로필의 idle은 무기 애니메이션으로 취급하지 않는다.

실제 총기·장전 클립, 왼손 IK, 발사·탄약·피해 시스템은 이전 인수 범위대로 게임 담당자가 추가할 부분이다. 현재 조사에서 사용자만 수행할 수 있는 필수 단계는 보이지 않는다. 검증 결과와 정확히 옮긴 파일·의존성은 완료 후 이 문서에 추가한다.

## NEW_PADO 이식 완료 결과

D:/Unreal/Projects/NEW_PADO/PADO.uproject로 이식을 완료했다. 기존 PADO 모듈에 TPS C++ 클래스를 통합하고 MCP의 Unreal Migrate로 /Game 패키지 1,216개(약 1.08 GB)를 의존성과 함께 옮겼다. 기존 L_NewMap에서 BP_PADOGameMode와 BP_PADOPlayer를 사용하도록 연결했다. 이전 D:/PADO 경로는 수정하지 않았다.

PADOEditor 빌드, Game 타깃의 PADO 모듈 컴파일, Blueprint 6개 컴파일·저장, PADO.TPS 자동화 검사 5개를 통과했다. 단독 입력 이동과 한 프로세스 PIE 전용 서버 1개·클라이언트 2개에서 이동·조준·상체/전신 액션·취소·종료·앉기·점프·착지를 확인했다. 100ms 지연·2% 손실 환경도 확인했다. 샘플 디버그 CVar 경고를 발생시키던 별도 호출을 MCP로 분리하고, 에디터 재시작 후 기본 게임 모드·맵·프로필 복원과 멀티플레이 재검증을 완료했다.

최신 실행 절차와 담당자용 API·제약·검증 기록은 대상 저장소 D:/Unreal/Projects/NEW_PADO/README.md에 정리했다. BP_PADOPlayer에 복제되는 C++ 전투 컴포넌트를 붙여 서버 요청과 사격·탄약·피해를 구현하는 구성을 권장한다. 실제 무기 클립·AimOffset·왼손 IK는 담당자가 연결할 부분이다. 지속 액션은 동시 하나이며 비루트모션·유한 길이·순차 섹션 계약이다.

사용자가 직접 수행해야 할 추가 이식 단계는 없다. 패키징/쿠킹, 별도 프로세스 서버, listen server, 중도 참가, 장시간 부하와 실제 무기 레이어는 아직 검증하지 않았다. 작업 증거와 백업은 대상 Saved/TPSMigration, PIE 상태 기록은 Saved/TPSPort/PADO\_\*.json에 있다. 코드와 에셋은 아직 커밋하지 않았다.

## NEW_PADO GASP 폴더 정리

이식 에셋 1,216개를 Content/PADO/GASP 아래 Audio, Blueprints, Characters, Input, Misc, TPS 폴더로 모았다. PADO/Player와 PADO/Levels는 유지했다. 위의 샘플 기록에 나온 /Game/TPS, /Game/Characters 등의 경로는 NEW_PADO에서 /Game/PADO/GASP/TPS, /Game/PADO/GASP/Characters로 대응한다. 구성·검증 스크립트와 대상 README도 새 경로로 갱신했다.

MCP의 Unreal AssetTools로 참조를 갱신했다. 최종 누락 에셋·이전 경로 참조·리다이렉터는 0개이며, 에디터 재시작 후 포스트프로세스 AnimBP를 포함한 Blueprint 7개가 컴파일됐다. 새 입력 경로로 약 497cm 이동했고 한 프로세스 PIE 전용 서버와 두 클라이언트에서 조준·달리기 및 상체·전신 몽타주 재생·취소·종료를 확인했다. 사전 계획·백업·최종 검증은 Saved/TPSMigration/GASPOrganization, 플레이 기록은 Saved/TPSPort/GASP\_\*.json에 있다.
