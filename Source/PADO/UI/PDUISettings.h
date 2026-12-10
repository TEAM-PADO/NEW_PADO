#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "PDUISettings.generated.h"

class UInputAction;
class UInputMappingContext;
class UPDPrimaryLayoutWidget;
class UPDUITheme;
class UCommonActivatableWidget;
class UPDConfirmDialogWidget;
class UPDNPCTradeWidget;
class UDataTable;
class UUserWidget;
class UPDMapData;
class USoundBase;
class UPDTutorialHUDWidget;

UENUM()
enum class EPDUIFeedbackSound : uint8
{
	ItemAction,
	Window,
	Discovery,
	DiscoveryRare,
	ActionSuccess,
	ActionFailure,
	MapPing,
	Deployment,
	VoteStart,
	VoteAgree,
	VoteRejected,
	ExtractionStart,
	ExtractionProgress,
	ExtractionSuccess,
	VoteApproved
};

/** Project-wide UI setup, shown under Project Settings > Game > PADO UI. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO UI"))
class PADO_API UPDUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override;

	/** Local UI feedback. Waves use the UI sound class so the UI volume setting applies. */
	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TMap<EPDUIFeedbackSound, TSoftObjectPtr<USoundBase>> FeedbackSounds;

	/** Root layout created for every local player. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout")
	TSoftClassPtr<UPDPrimaryLayoutWidget> PrimaryLayoutClass;

	/** Mapping context for UI actions such as confirm and back, added for every local player. */
	UPROPERTY(Config, EditAnywhere, Category = "Input")
	TSoftObjectPtr<UInputMappingContext> UIInputMapping;

	UPROPERTY(Config, EditAnywhere, Category = "Input")
	int32 UIInputMappingPriority = 1;

	UPROPERTY(Config, EditAnywhere, Category = "Presentation")
	TSoftObjectPtr<UPDUITheme> Theme;

	/** Only this map opens the frontend automatically; gameplay maps retain their input. */
	UPROPERTY(Config, EditAnywhere, Category = "FrontEnd")
	FName MainMenuMap = TEXT("L_MainMenu");

	UPROPERTY(Config, EditAnywhere, Category = "FrontEnd")
	TSoftClassPtr<UCommonActivatableWidget> MainMenuClass;

	/** 첫 실행에서 메인 메뉴 대신 한 번 여는 튜토리얼 맵이다. 비우면 첫 실행 튜토리얼을 건너뛴다. */
	UPROPERTY(Config, EditAnywhere, Category = "FrontEnd")
	FName TutorialMap = TEXT("L_Tutorial");

	/** 첫 실행에서 메인 메뉴 대신 TutorialMap으로 보낼지다. 튜토리얼이 완성되기 전까지 기본으로 끈다. */
	UPROPERTY(Config, EditAnywhere, Category = "FrontEnd")
	bool bEnableFirstRunTutorial = false;

	/** 튜토리얼 맵에서 레이드 HUD 위에 따로 올리는 무전 자막·키 안내 층이다(UPDTutorialHUDWidget을 부모로 한 WBP). 없으면 C++ 기본 레이아웃을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "FrontEnd")
	TSoftClassPtr<class UPDTutorialHUDWidget> TutorialHUDClass = TSoftClassPtr<UPDTutorialHUDWidget>(FSoftObjectPath(TEXT("/Game/PADO/UI/Tutorial/WBP_TutorialHUD.WBP_TutorialHUD_C")));

	/** 튜토리얼 무전 대사 표(행 구조 FPDTutorialLine, 행 이름 = 대본 id)다. 트리거는 id만 가진다. */
	UPROPERTY(Config, EditAnywhere, Category = "FrontEnd", meta = (RequiredAssetDataTags = "RowStructure=/Script/PADO.PDTutorialLine"))
	TSoftObjectPtr<UDataTable> TutorialLineTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/PADO/Levels/Tutorial/Data/DT_TutorialLines.DT_TutorialLines")));

	UPROPERTY(Config, EditAnywhere, Category = "GameMenu")
	TSoftClassPtr<UCommonActivatableWidget> GameMenuClass;

	/** 메뉴 밖(레이드 로딩 등)에서 띄우는 공용 확인창이다. 비우면 /Game/PADO/UI/Common/WBP_ConfirmDialog를 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "GameMenu")
	TSoftClassPtr<UPDConfirmDialogWidget> ConfirmDialogClass;

	/** 정거장 맵에서 HUD 레이어에 띄우는 화면이다. 비우면 C++ 기본 화면(UPDStationHUDWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Station")
	TSoftClassPtr<UCommonActivatableWidget> StationHUDClass;

	/** 정거장에서 출격 준비 키로 여는 창이다. 비우면 C++ 기본 화면(UPDStationPrepWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Station")
	TSoftClassPtr<UCommonActivatableWidget> StationPrepClass;
	/** 코어 Regions의 실제 RegionId → 썸네일. 지역 추가 시 이 목록에 이미지 연결만 추가한다. */
	UPROPERTY(Config, EditAnywhere, Category = "Station")
	TMap<FName, TSoftObjectPtr<class UTexture2D>> StationRegionThumbnails;

	/** 참가자의 준비/취소 입력이다. 비우면 /Game/PADO/UI/Input/IA_UI_StationPrep을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Station")
	TSoftObjectPtr<UInputAction> StationPrepAction;

	/** 맵 이동 로딩창이다. 비우면 C++ 기본 화면(UPDLoadingScreenWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading")
	TSoftClassPtr<UUserWidget> LoadingScreenClass;

	/** 로딩창을 띄운 뒤 최소한 보여 주는 시간(초)이다. 짧은 이동에서 화면이 깜빡이지 않게 한다. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "0"))
	float MinimumLoadingScreenSeconds = 0.5f;

	/** 새 맵이 준비된 뒤 로딩창을 더 유지하는 시간(초)이다. 텍스처가 늦게 올라오는 것을 가린다. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "0"))
	float LoadingScreenHoldSeconds = 0.3f;

	/** 게임을 처음 켤 때 "게임을 불러오는 중" 로딩창을 띄운다. 시작 로고 영상(Project Settings > Movies)을 넣으면 끈다. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading")
	bool bShowLoadingScreenOnStartup = true;

	/** 맵을 통째로 읽기 직전에 로딩창을 한 번 강제로 그린다. 에디터에서 문제가 생기면 끈다. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading")
	bool bDrawLoadingScreenBeforeMapLoad = true;

	/** 거점 NPC가 여는 멀티플레이 창(방 만들기·참가)이다. 비우면 C++ 기본 화면(UPDMultiplayerWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Multiplayer")
	TSoftClassPtr<UCommonActivatableWidget> MultiplayerClass;

	/** 서비스 NPC의 창이다. 비우면 현재 정거장 서비스 창을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC")
	TSoftClassPtr<UPDNPCTradeWidget> NPCServiceScreenClass;

	/** NPC 창에서 이전 탭으로 옮기는 키다. 탭 줄 왼쪽에 안내가 보인다. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC")
	FKey NPCPreviousTabKey = EKeys::Q;

	/** NPC 창에서 다음 탭으로 옮기는 키다. 탭 줄 오른쪽에 안내가 보인다. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC")
	FKey NPCNextTabKey = EKeys::E;

	/** NPC 창을 닫는 키다(Esc도 닫는다). 인벤토리처럼 Tab으로 닫는다. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC")
	FKey NPCCloseKey = EKeys::Tab;

	/** 캠프 NPC 데이터(`FPDNPCData`, `Plan/데이터/NPCs.csv`에서 가져옴)다. 비우면 /Game/PADO/NPC/DT_NPCs를 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC", meta = (RequiredAssetDataTags = "RowStructure=/Script/PADO.PDNPCData"))
	TSoftObjectPtr<UDataTable> NPCDataTable;

	/** NPC 이름표가 보이는 거리(cm)다. 가려지지 않아야 보인다. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC", meta = (ClampMin = "0", Units = "cm"))
	float NPCNameTagDistance = 1000.f;

	/** NPC와 상호작용("[E] 대화")할 수 있는 거리(cm)다. 시험값이다. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC", meta = (ClampMin = "0", Units = "cm"))
	float NPCInteractDistance = 200.f;

	/** NPC 데이터 표다. 설정이 비었으면 기본 경로를 불러온다. 없으면 null이다. */
	const UDataTable* LoadNPCDataTable() const;

	/** 레이드 맵에서 전원이 로딩을 마칠 때까지 띄우는 화면이다. 비우면 C++ 기본 화면(UPDRaidLoadingWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid")
	TSoftClassPtr<UCommonActivatableWidget> RaidLoadingClass;

	/** 비우면 C++ 기본 HUD를 쓴다. HUD 모양은 이 클래스의 파생 Blueprint로 교체 가능하다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid|HUD")
	TSoftClassPtr<UCommonActivatableWidget> RaidHUDClass;

	UPROPERTY(Config, EditAnywhere, Category = "Raid|End")
	TSoftClassPtr<class UPDRaidEndWidget> RaidOutcomeClass;
	UPROPERTY(Config, EditAnywhere, Category = "Raid|End")
	TSoftClassPtr<class UPDRaidEndWidget> RaidSpectatorClass;
	UPROPERTY(Config, EditAnywhere, Category = "Raid|End")
	TSoftClassPtr<class UPDRaidEndWidget> RaidDebriefClass;
	UPROPERTY(Config, EditAnywhere, Category = "Raid|End", meta = (ClampMin = "0"))
	float RaidEndSceneHoldSeconds = 0.8f;

	UPROPERTY(Config, EditAnywhere, Category = "Raid|HUD")
	FKey ExtractionListKey = EKeys::O;
	UPROPERTY(Config, EditAnywhere, Category = "Raid|HUD")
	FKey AmmoListKey = EKeys::T;
	/** 탄종 키를 이 시간(초)보다 짧게 누르면 다음 탄종으로 바로 바꾸고, 더 오래 누르면 탄종 목록을 연다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid|HUD", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float AmmoListHoldSeconds = 0.25f;
	UPROPERTY(Config, EditAnywhere, Category = "Raid|HUD", meta = (ClampMin = "0.1"))
	float ExtractionListFoldSeconds = 2.5f;
	/** 탄종의 실제 등급은 선택 순서와 별개다. 미지정 탄종은 흰색을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid|HUD", meta = (ClampMin = "0", ClampMax = "4"))
	TMap<FGameplayTag, int32> AmmoGradeIndices;
	/** Serialized compatibility only. HUD size is now authored in its 1080 WBP and uses viewport DPI. */
	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Raid|HUD|Legacy", meta = (DeprecatedProperty, DeprecationMessage = "Edit HUD sizes in WBP_RaidHUD; viewport DPI applies the user UI scale."))
	float RaidHUDScale = 0.73f;

	/** 레이드 지도(UI 문서 §12)를 열고 닫는 키입니다. 캠프에는 지도가 없습니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid|Map")
	FKey MapKey = EKeys::M;
	/** 레이드 맵별 지도입니다. 레벨 담당의 이미지·기준점(L-20)이 오면 같은 에셋을 갱신합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid|Map")
	TArray<TSoftObjectPtr<UPDMapData>> Maps = {TSoftObjectPtr<UPDMapData>(FSoftObjectPath(TEXT("/Game/PADO/UI/Map/DA_Map_TestBlockOut.DA_Map_TestBlockOut")))};
	/** 핑 색입니다. 레이드 참가자 순서대로 씁니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid|Map")
	TArray<FLinearColor> MapPingColors = {FLinearColor(1.f, .72f, .16f), FLinearColor(.25f, .82f, 1.f), FLinearColor(.96f, .38f, .78f), FLinearColor(.52f, .9f, .36f)};
	/** 지도 최대 확대 배율입니다. 1은 지도 전체가 화면에 들어오는 크기입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid|Map", meta = (ClampMin = "1"))
	float MapMaxZoom = 4.f;
	/** 자기 핑에서 이 거리(화면 픽셀) 안을 우클릭하면 핑을 취소합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid|Map", meta = (ClampMin = "4"))
	float MapPingCancelRadius = 18.f;

	/** 퀵슬롯 0~3번의 입력이다. 키 안내와 인벤토리의 키 등록이 재지정된 키를 따른다. 비우면 /Game/PADO/Player/Input/IA_Quickslot1~4를 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Input")
	TArray<TSoftObjectPtr<UInputAction>> QuickslotActions;

	/** 손에 든 아이템을 자신에게 쓰는 입력이다. HUD 키 안내가 재지정된 키를 따른다. 비우면 /Game/PADO/Player/Input/IA_Attack을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Input")
	TSoftObjectPtr<UInputAction> HeldItemSelfUseAction;

	/** 손에 든 아이템을 동료에게 쓰는 입력이다. 비우면 /Game/PADO/Player/Input/IA_UseOnTeammate를 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Input")
	TSoftObjectPtr<UInputAction> HeldItemTeammateUseAction;
};
