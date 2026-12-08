#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "PDTutorialSubsystem.generated.h"

/**
 * 튜토리얼을 게임 전체에서 한 번만 보여 준다.
 * 완료 여부는 프로필 슬롯이 아니라 PC의 GameUserSettings.ini(UPDGameUserSettings)에 둔다.
 * 그래서 프로필을 새로 만들거나 지워도 튜토리얼이 다시 열리지 않는다.
 *
 * UPDUISettings::bEnableFirstRunTutorial이 켜져 있으면, 프로세스에서 메인 메뉴가 처음 열릴 때 완료 기록이 없을 때 튜토리얼 맵으로 보낸다.
 * 같은 실행 안에서는 다시 판정하지 않는다. 튜토리얼 도중 메뉴로 나가도 바로 되돌려 보내지 않고 다음 실행에 다시 연다.
 */
UCLASS()
class PADO_API UPDTutorialSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 완료를 기록·저장하고 메인 메뉴로 돌아간다. 마지막 시네마틱 종료와 메뉴의 "튜토리얼 건너뛰기"가 호출한다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Tutorial", meta = (WorldContext = "WorldContextObject"))
	static void CompleteTutorialAndReturnToMenu(const UObject* WorldContextObject);

	/** 이 PC에서 튜토리얼을 마쳤는지다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Tutorial")
	static bool IsTutorialCompleted();

	/** 이 월드가 UPDUISettings::TutorialMap인지다. ESC 메뉴의 "튜토리얼 건너뛰기" 표시에 쓴다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Tutorial", meta = (WorldContext = "WorldContextObject"))
	static bool IsTutorialWorld(const UObject* WorldContextObject);

	/** 첫 실행 튜토리얼로 보낼지 판정에 쓰는 조건들이다(테스트에서 경우별로 확인한다). */
	struct FFirstRunConditions
	{
		bool bEnabled = false;
		bool bGameWorld = true;
		bool bStandalone = true;
		bool bPIE = false;
		bool bAllowInPIE = false;
		bool bEditorProcess = false;
		bool bUnattendedOrNoTutorial = false;
		bool bCompleted = false;
		bool bHasTutorialMap = true;
	};
	static bool ShouldRedirect(const FFirstRunConditions& Conditions);

	/** 대사 id 목록을 튜토리얼 HUD에 넣는다(트리거와 같다). 한 번 띄운 id는 같은 맵에서 다시 띄우지 않는다. 시퀀스 이벤트·BP에서 부른다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Tutorial", meta = (WorldContext = "WorldContextObject"))
	static void PlayTutorialLines(const UObject* WorldContextObject, const TArray<FName>& LineIds);

	/** 무전이 끊기는 연출: 튜토리얼 음성·자막·키 안내를 바로 내린다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Tutorial", meta = (WorldContext = "WorldContextObject"))
	static void CutTutorialRadio(const UObject* WorldContextObject);

	/** 메인 메뉴의 튜토리얼 버튼: 완료 여부와 상관없이 로딩창을 띄우고 튜토리얼 맵을 처음부터 연다. 맵을 열지 못하면 false다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Tutorial", meta = (WorldContext = "WorldContextObject"))
	static bool StartTutorialFromMenu(const UObject* WorldContextObject);

	/** 튜토리얼에서 플레이어가 쓰러지면 부른다. RestartDelaySeconds 뒤 로딩창을 띄우고 튜토리얼 맵을 처음부터 다시 연다. 대사·목표 상태는 새 맵에서 처음부터 시작한다. */
	static void RestartTutorialAfterDeath(const UObject* WorldContextObject, float RestartDelaySeconds = 2.5f);

	/** 맵 이름이 튜토리얼 맵 이름과 같은지다. PIE 접두사(UEDPIE_0_)는 무시한다. */
	static bool IsTutorialMapName(const FString& MapName, FName TutorialMap);

	/** 설정의 맵 이름(짧은 이름 또는 /Game 경로)을 패키지 경로로 바꾼다. 짧은 이름 디스크 검색이 안 되는 패키징 게임에서도 동작한다. */
	static bool ResolveMapPackageName(FName MapName, FString& OutPackageName);

	/** 이 플레이어의 튜토리얼 무전 HUD를 찾거나 만든다. UPDUISettings::TutorialHUDClass가 없으면 nullptr이다. */
	class UPDTutorialHUDWidget* FindOrCreateHUD(APlayerController* PlayerController);

	/** 대사 표에서 id 순서대로 대사를 찾는다. 없는 id는 경고하고 건너뛴다. Table이 없으면 설정의 TutorialLineTable을 쓴다. */
	static TArray<struct FPDTutorialLine> ResolveLines(const TArray<FName>& LineIds, const class UDataTable* Table = nullptr);

private:
	TWeakObjectPtr<class UPDTutorialHUDWidget> HUD;

	void HandlePostLoadMap(UWorld* LoadedWorld);

	/** 첫 실행 튜토리얼로 보내야 하는 메인 메뉴 월드인지 판정한다. */
	bool ShouldRedirectToTutorial(const UWorld* World) const;

	static bool OpenConfiguredMap(const UObject* WorldContextObject, FName MapName);
	/** PlayTutorialLines로 띄운 대사 id(맵이 바뀌면 비운다). */
	TSet<FName> PlayedLineIds;
	TWeakObjectPtr<UWorld> PlayedLinesWorld;

	FDelegateHandle PostLoadMapHandle;

	/** 이번 실행에서 메인 메뉴 첫 진입 판정을 이미 했는지다. */
	bool bFirstMenuChecked = false;
};
