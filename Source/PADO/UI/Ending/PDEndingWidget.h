#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "Core/Ending/PDEndingTypes.h"
#include "PDEndingWidget.generated.h"

class UMediaPlayer;
class UMediaSource;
class UMediaTexture;
class UMediaSoundComponent;
class UPDProgressBar;
class UImage;
class UTextBlock;
class UVerticalBox;
class UCanvasPanel;

DECLARE_MULTICAST_DELEGATE(FPDEndingFinished);

/**
 * 최종 보스 처치 엔딩 화면입니다. 엔딩 영상 → 크레딧 영상(없으면 크레딧 테이블 글자, 둘 다 없으면 건너뜀) → 대기 순서로 진행합니다.
 * 엔딩 영상: 아무 키(ESC·마우스·게임패드 포함, 콘솔 키 제외)를 길게 누르면 건너뜁니다.
 * 크레딧: 건너뛰지 않고, 아무 키나 누르고 있는 동안 설정의 배속(CreditsFastForwardRate)으로 빨리 감습니다.
 *
 * 화면 디자인은 WBP_Ending(이 클래스를 부모로 하는 WBP)이 맡습니다. 이름으로 찾는 위젯:
 * MovieImage, CreditsCanvas, CreditsBox, WaitingText, SkipGroup, SkipText, SkipBar(UPDProgressBar, 공용 진행 바),
 * FastForwardGroup(크레딧 빨리감기 안내, 예: ⏩ 아이콘).
 * C++는 진행값·누름 여부·단계만 넘기고(OnSkipProgressChanged, OnFastForwardChanged, OnEndingStageChanged) 입력을 처리합니다.
 * WBP를 불러오지 못하면 C++로 만든 기본 화면을 씁니다.
 * 모든 단계가 끝나면 OnFinished를 한 번 알리고, 서버가 파티 전원을 메인 메뉴로 보낼 때까지 대기 문구를 보입니다.
 */
UCLASS()
class PADO_API UPDEndingWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDEndingWidget(const FObjectInitializer& ObjectInitializer);

	/** 활성화 직후 한 번 호출합니다. */
	void StartEnding();
	FPDEndingFinished OnFinished;

	enum class EStage : uint8 { None, Movie, Credits, Waiting };
	EStage GetStage() const { return Stage; }
	/** 시험·디버그용: 지금 단계를 바로 건너뜁니다. */
	void SkipCurrentStage();

	/**
	 * UI 전역 입력 전처리기가 엔딩 중의 키·마우스 버튼 입력을 위젯 포커스와 상관없이 여기로 보냅니다.
	 * 콘솔 키만 처리하지 않고(false), 나머지는 모두 건너뛰기 입력으로 삼켜 메뉴·뒤로 가기가 열리지 않게 합니다.
	 */
	bool HandleSkipInputDown(const FKey& Key, bool bRepeat);
	bool HandleSkipInputUp(const FKey& Key);
	static bool IsConsoleKey(const FKey& Key);
	/** Alt·Windows(Command) 키입니다. 알트탭 등 조합에 쓰이므로 삼키되 건너뛰기·빨리감기 입력으로는 세지 않습니다. */
	static bool IsModifierKey(const FKey& Key);
	/**
	 * 게임 창이 포커스를 잃거나 되찾을 때(알트탭 등) 호출합니다. 엔딩 중에만 Slate 이벤트에 묶여 있습니다.
	 * 잃으면 누름 상태(빨리감기·SKIP 게이지)를 풀고, 되찾으면 멈춘 영상을 다시 재생하고 배속을 다시 맞춥니다.
	 */
	void HandleApplicationActivationChanged(bool bAppActive);

	UFUNCTION(BlueprintPure, Category = "PADO|Ending")
	float GetSkipProgress() const;
	UFUNCTION(BlueprintPure, Category = "PADO|Ending")
	bool IsSkipHeld() const { return !HeldKeys.IsEmpty() && !bRequireRelease; }
	/** 크레딧 중 아무 키를 누르고 있어 빨리 감는 중인지입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Ending")
	bool IsFastForwarding() const { return Stage == EStage::Credits && IsSkipHeld(); }
	/** 지금 실제로 적용된 크레딧 재생 배속입니다(평소 1). */
	UFUNCTION(BlueprintPure, Category = "PADO|Ending")
	float GetCreditsRate() const { return AppliedRate; }

protected:
	/** 건너뛰기 진행값(0~1)이나 누름 상태가 바뀔 때 WBP가 게이지·투명도를 꾸밉니다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "PADO|Ending")
	void OnSkipProgressChanged(float Progress, bool bHolding);
	/** 단계가 바뀔 때 호출합니다. NewStage: None, Movie, Credits, Waiting. */
	UFUNCTION(BlueprintImplementableEvent, Category = "PADO|Ending")
	void OnEndingStageChanged(FName NewStage);
	/** 크레딧 빨리감기가 켜지고 꺼질 때 WBP가 ⏩ 안내를 꾸밉니다. Rate는 실제 적용된 배속입니다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "PADO|Ending")
	void OnFastForwardChanged(bool bActive, float Rate);

	/** 켜 두면 C++가 SkipGroup 투명도를 평소/누름 값으로 맞춥니다. WBP가 직접 꾸미려면 끕니다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Ending|Skip")
	bool bApplySkipOpacity = true;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Ending|Skip", meta = (ClampMin = "0", ClampMax = "1"))
	float SkipIdleOpacity = 0.35f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Ending|Skip", meta = (ClampMin = "0", ClampMax = "1"))
	float SkipHoldingOpacity = 1.f;
	/** 각 단계가 시작된 뒤 이 시간 동안은 건너뛰기 안내를 숨깁니다. 입력은 바로 받습니다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Ending|Skip", meta = (ClampMin = "0"))
	float SkipRevealDelay = 1.f;

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeDestruct() override;
	/** 위젯 스택이 인스턴스를 재사용하므로 비활성화될 때 단계·알림 상태를 처음으로 되돌립니다. */
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual bool HandleScreenBackAction() override { return true; }

private:
	friend class FPDEndingWidgetTest;
	void BuildTree();
	void BindAuthoredWidgets();
	void SetStage(EStage NewStage);
	void EnterMovie();
	void EnterCredits();
	/** 크레딧 영상이 없거나 열리지 않을 때 크레딧 테이블을 글자로 흘립니다. 내용이 없으면 대기로 갑니다. */
	void EnterTextCredits();
	void EnterWaiting();
	/** 설정의 미디어 에셋을 불러오고, 못 쓰면 Content 기준 예비 파일로 File Media Source를 만듭니다. 둘 다 없으면 null입니다. */
	UMediaSource* ResolveMediaSource(const TSoftObjectPtr<UMediaSource>& Asset, const FString& FallbackFile);
	/** 영상 재생 준비(플레이어·텍스처·소리)를 하고 소스를 엽니다. */
	bool OpenMedia(UMediaSource* Source);
	/** 누름 상태에 맞춰 크레딧 배속을 적용합니다. 플레이어가 그 배속을 지원하지 않으면 가장 가까운 배속, 그것도 안 되면 주기적 탐색으로 감습니다. */
	void UpdateCreditsRate(float DeltaSeconds);
	float ApplyMediaRate(float Wanted);
	void StopMovie();
	void RefreshSkipHint();
	void PublishSkipProgress(bool bForce);
	/** 화면이 바뀐 뒤에도 보스 사망음·전투음이 영상 위로 들리지 않게 월드 소리를 멈춥니다. UI 소리(영상 소리)는 남깁니다. */
	void StopWorldSounds();
	void BindApplicationActivation();
	void UnbindApplicationActivation();
	/** 크레딧 빨리감기(실제 배속 1 초과) 동안 영상 소리를 짧게 페이드해 끄고, 1배속으로 돌아오면 다시 켭니다. */
	void UpdateMovieAudio(float DeltaSeconds);
	/** 1배속 재생 중 재생 시간이 오래 멈추면 현재 위치로 탐색 후 다시 재생을 한 번 시도합니다. */
	void UpdateStallWatch(float DeltaSeconds);
	/** 첫 영상 프레임이 들어오기 전에는 MovieImage를 숨겨 빈(초기화 안 된) 텍스처가 보이지 않게 합니다. */
	void UpdateMovieReveal();
	void TickVideoFrameStats(float DeltaSeconds);

	UFUNCTION()
	void HandleMovieEnded();
	UFUNCTION()
	void HandleMovieOpenFailed(FString FailedUrl);

	UPROPERTY(Transient)
	TObjectPtr<UMediaPlayer> MediaPlayer;
	UPROPERTY(Transient)
	TObjectPtr<UMediaTexture> MediaTexture;
	UPROPERTY(Transient)
	TObjectPtr<UMediaSource> RuntimeSource;
	UPROPERTY(Transient)
	TObjectPtr<UMediaSoundComponent> MediaSound;

	UPROPERTY(Transient)
	TObjectPtr<UImage> MovieImage;
	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> CreditsCanvas;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> CreditsBox;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> WaitingText;
	UPROPERTY(Transient)
	TObjectPtr<UWidget> SkipGroup;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SkipText;
	UPROPERTY(Transient)
	TObjectPtr<UPDProgressBar> SkipBar;
	UPROPERTY(Transient)
	TObjectPtr<UWidget> FastForwardGroup;

	TArray<FPDCreditLine> CreditLines;
	EStage Stage = EStage::None;
	TSet<FKey> HeldKeys;
	float HoldSeconds = 0.f;
	/** 단계가 바뀐 직후 누르고 있던 키로 다음 단계까지 넘어가지 않게 합니다. */
	bool bRequireRelease = false;
	float CreditsOffset = 0.f;
	/** 영상이 열리지 않거나 끝 알림이 오지 않을 때 다음 단계로 넘어가는 남은 시간입니다. */
	float MovieWatchdog = 0.f;
	bool bMovieStarted = false;
	bool bFinishedNotified = false;
	float StageSeconds = 0.f;
	float WorldSoundTimer = 0.f;
	float LastPublishedProgress = -1.f;
	bool bLastPublishedHolding = false;
	/** 지금 미디어 플레이어로 영상(엔딩 또는 크레딧)을 재생 중입니다. */
	bool bPlayingMedia = false;
	/** 크레딧 단계가 영상인지(거짓이면 크레딧 테이블 글자)입니다. */
	bool bCreditsMovie = false;
	float RequestedRate = 1.f;
	float AppliedRate = 1.f;
	/** 플레이어가 배속을 지원하지 않을 때 쓰는 탐색 방식 빨리감기입니다. */
	bool bSeekFastForward = false;
	float SeekFastForwardAccum = 0.f;
	bool bLastPublishedFastForward = false;

	FDelegateHandle ActivationHandle;
	/** 영상 소리 볼륨 배율(페이드 중간값 포함)입니다. */
	float MovieVolume = 1.f;
	bool bMovieAudioMuted = false;
	/** 첫 영상 프레임이 들어와 MovieImage를 보이게 했는지입니다. */
	bool bMovieRevealed = false;
	FTimespan LastObservedMovieTime;
	float StallSeconds = 0.f;
	/** 배속을 바꾼 뒤 1배속에서 재생 시간이 한 번 움직여야 정지 감시를 시작합니다(직후의 낡은 시간으로 되감지 않게). */
	bool bStallWatchArmed = false;
	bool bStallRecoveryTried = false;
	/** 개발 빌드 진단: 화면에 실제로 넘어간 영상 프레임 수를 셉니다. */
	TSharedPtr<class FPDEndingVideoFrameCounter, ESPMode::ThreadSafe> VideoFrameCounter;
	float VideoFrameStatSeconds = 0.f;
};
