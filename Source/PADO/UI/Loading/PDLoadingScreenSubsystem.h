// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "PDLoadingScreenSubsystem.generated.h"

class SWidget;
class UPDLoadingScreenWidget;
class UUserWidget;
struct FWorldContext;

/**
 * 맵 이동 로딩창을 띄우고 내린다. 맵 읽기, Seamless Travel, 서버 접속 대기, 새 맵 준비 전에는 로딩창을 유지한다.
 * 로딩창은 맵에 묶이지 않도록 게임 화면 위층(Viewport)에 직접 올린다. 레이드 도착 뒤의 참가자 대기는 S04 화면이 이어받는다.
 */
UCLASS()
class PADO_API UPDLoadingScreenSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual void Tick(float DeltaTime) override;
	virtual ETickableTickType GetTickableTickType() const override;
	virtual bool IsTickable() const override;
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override;
	virtual UWorld* GetTickableGameObjectWorld() const override;

	bool IsShowing() const { return bShowing; }

	/**
	 * 맵 이동을 부른 바로 그 프레임에 로딩창을 띄우고 한 번 그린다. 이동 요청과 실제 맵 읽기 사이에
	 * 지금 월드가 한 프레임이라도 보이지 않게 한다(예: 튜토리얼 시네마틱이 끝나고 메인 메뉴로 갈 때).
	 */
	void ShowForTravel(const FString& MapName);
	bool RememberRaidResult(UWorld* RaidWorld, bool bExtracted);
	void AcknowledgeRaidResult(const UWorld* RaidWorld);
	bool IsShowingRaidReturn() const;

	/** 디자인 확인용으로 로딩창을 강제로 띄우거나 내린다. MapName이 비어 있으면 기본 문구를 쓴다. */
	void SetPreview(bool bEnable, const FString& MapName = FString());

	/** 도착 맵 이름으로 로딩창 문구 키를 고른다. PIE 접두사와 옵션은 무시한다. */
	static const TCHAR* DestinationKey(const FString& MapName, bool bReturningToStation = false);
	/** 로딩창 문구 키다. 게임을 처음 켜서 첫 맵을 읽는 중이면 도착지와 관계없이 시작 문구를 쓴다. */
	static const TCHAR* TextKey(bool bStartup, const FString& MapName, bool bReturningToStation = false);
	/** 이동 주소의 도착 맵이다. 서버 주소(방 참가)면 정거장 맵을 돌려준다. */
	static FString DestinationFromTravelURL(const FString& TravelURL);
	/** 코어 설정의 정거장 맵 패키지 이름이다. */
	static FString StationMapName();

private:
	friend class FPDRaidResultTransitionTest;
	void HandlePreLoadMap(const FWorldContext& Context, const FString& MapName);
	void HandlePostLoadMap(UWorld* World);
	void HandleSeamlessTravelStart(UWorld* World, const FString& MapName);
	/** 이동 중이거나 새 맵이 아직 준비되지 않았으면 참이다. 목적지를 알면 OutMapName에 채운다. */
	bool IsLoading(FString& OutMapName) const;
	bool IsReturningToStation() const;
	void Show(const FString& MapName);
	void Hide();
	bool PresentUnreadResultAtStation();
	void SetDestination(const FString& MapName);

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> Screen;

	TSharedPtr<SWidget> ScreenSlate;
	FString DestinationMap;
	TWeakObjectPtr<UWorld> RaidResultWorld;
	TOptional<bool> RaidResult;
	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle SeamlessTravelHandle;
	double ShownAt = 0.0;
	double ReadyAt = 0.0;
	bool bShowing = false;
	bool bRaidResultAcknowledged = false;
	bool bInLoadMap = false;
	bool bPreview = false;
	/** 게임을 켠 뒤 첫 맵이 준비되었는지 여부다. 그 전의 로딩은 처음 실행 로딩으로 본다. */
	bool bFirstMapReady = false;
};
