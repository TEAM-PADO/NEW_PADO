#pragma once

#include "CoreMinimal.h"
#include "Character/Enum/PDLifeState.h"
#include "Fonts/SlateFontInfo.h"
#include "InputCoreTypes.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Raid/Struct/PDRaidHUDTypes.h"
#include "UI/Combat/Enum/PDHitMarkerKind.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "PDRaidHUDWidget.generated.h"

class UPDRaidHUDViewModel;
class APDCharacterBase;
class APDRaidGameState;
class APlayerState;
class UImage;
class UPDInputKeyWidget;
class UPDKeyHintWidget;
class UPDProgressBar;
class UPanelWidget;
class UPDKeyHintWidget;
class UPDProgressBar;
class UPanelWidget;
class UProgressBar;
class UStringTable;
class UTextBlock;
struct FPDLifeStateChangedMessage;
struct FPDRaidExtractionMessage;
struct FPDRaidMapPosition;

UENUM(BlueprintType)
enum class EPDRaidHUDPreview : uint8
{
	Empty, Equipped, Downed, Reviving, AmmoSelection, Extracting, Hit, Headshot, Blocked, HoldBreath
};

/** 카메라 방위와 기존 복제 상태를 표시하는 비차단 HUD. 숫자 키 입력은 전투 코드가 처리한다. */
UCLASS(Blueprintable)
class PADO_API UPDRaidHUDWidget : public UPDActivatableWidget
{
	GENERATED_BODY()
public:
	UPDRaidHUDWidget(const FObjectInitializer& ObjectInitializer);
	UFUNCTION(BlueprintPure, Category = "PADO|UI|Raid")
	UPDRaidHUDViewModel* GetRaidViewModel() const { return ViewModel; }
	bool ShowDamageDirection(const FVector2D& WorldDirection);
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override;
	/** 디자이너에서만 쓰는 예시다. 게임의 체력·수량·상태를 변경하지 않는다. */
	UPROPERTY(EditAnywhere, Category = "PADO|HUD Designer|Preview")
	EPDRaidHUDPreview PreviewState = EPDRaidHUDPreview::Equipped;
	UPROPERTY(EditAnywhere, Category = "PADO|HUD Designer|Preview", meta = (ClampMin = "1", ClampMax = "4"))
	int32 PreviewPartySize = 3;
	UPROPERTY(EditAnywhere, Category = "PADO|HUD Designer|Preview")
	float PreviewYaw = 157.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Compass", meta = (ClampMin = "0.1"))
	float CompassUnitsPerDegree = 4.2f;
	/** WeaponStackFront/Back UMG markers own the two poses; zero disables interpolation. */
	UPROPERTY(EditAnywhere, Category = "PADO|HUD Designer|Weapons", meta = (ClampMin = "0", ClampMax = "1", Units = "s"))
	float WeaponSwapDuration = .2f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Compass", meta = (ClampMin = "1"))
	float CompassPingReach = 250.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Compass")
	FSlateFontInfo CompassDownedDistanceFont;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	TSubclassOf<UUserWidget> DamageNumberClass;

	/** 상태 색상·이미지를 코드 수정 없이 바꿀 수 있다. 칸 크기는 WBP가 소유한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid|Presentation")
	FPDRaidHUDPresentation Presentation;
	/** None keeps the HUD WBP's authored ammo label color for that state. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	EPDUIChromeColor AmmoLabelColorRole = EPDUIChromeColor::None;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	EPDUIChromeColor AmmoFocusedColorRole = EPDUIChromeColor::None;
	/** Display time per marker kind; configured by the HUD WBP, not by its ViewModel. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0"))
	TMap<EPDHitMarkerKind, float> HitMarkerDurations;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	TArray<FLinearColor> AmmoGradeColors;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	FSlateBrush BulletIcon;
	/** 키 안내에 글자 대신 그릴 아이콘이다(예: 좌클릭·우클릭). 지정하지 않은 키는 이름을 글자로 보인다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	TMap<FKey, FSlateBrush> KeyIcons;
	/** 무기 HUD 위 키 안내 한 줄의 위젯이다. WBP의 "Key_Hints" 패널에 안내 수만큼 만들어 넣는다. 모양은 이 WBP가 정한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	TSubclassOf<UPDKeyHintWidget> KeyHintClass;
	/** 숨을 참지 않을 때(회복·대기) 숨 참기 게이지의 불투명도다. 참는 동안은 1이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid", meta = (ClampMin = "0", ClampMax = "1"))
	float BreathIdleOpacity = .55f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor HitMarkerColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor HeadshotMarkerColor = FLinearColor(1.f, .16f, .12f);
	/** 막힘(◇)은 회색이다. 관통 흰색, 머리 빨강(기획 15번 5-4). */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor BlockedMarkerColor = FLinearColor(.62f, .64f, .66f);
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0", ClampMax = "1"))
	float HitSoundVolume = .5f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	TObjectPtr<class USoundBase> HitSound;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	TObjectPtr<class USoundBase> HeadshotSound;
	/** 막힘 확정 결과에 재생할 명중음이다. 비우면 일반 명중음을 사용한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	TObjectPtr<class USoundBase> BlockedSound;
	/** 헤드 음량은 유지하고 일반·방어 명중음만 조정한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0"))
	float NonHeadHitSoundGain = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	TObjectPtr<class USoundBase> KillSound;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0"))
	float KillSoundVolume = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0"))
	float KillFeedbackDuration = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "1"))
	float KillStartScale = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0"))
	float KillFadeSeconds = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor KillMarkerColor;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0"))
	float NormalHitScaleBoost = .25f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0"))
	float HeadHitScaleBoost = .45f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0"))
	float HitFadeSeconds = .06f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	float DamageNumberRise = 18.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0.001"))
	float DamageNumberDuration = .8f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0", Units = "s"))
	float DamageDirectionDuration = .65f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor DamageDirectionColor = FLinearColor(1.f, .16f, .09f);
	/** 소프트 경로만 쓰면 cook에서 빠질 수 있으므로 기본 클래스가 테이블을 참조한다. */
	UPROPERTY() TObjectPtr<UStringTable> TextTable;
	UPROPERTY(Transient) TObjectPtr<UPDRaidHUDViewModel> ViewModel;
private:
	struct FDamageDirection
	{
		FVector2D WorldDirection;
		float Remaining;
	};
	TArray<FDamageDirection, TInlineAllocator<8>> DamageDirections;
	TWeakObjectPtr<const APDCharacterBase> DamageDirectionPawn;
	const APDCharacterBase* GetDamageDirectionPawn() const;
	void AdvanceDamageDirections(float DeltaSeconds);
	TSharedPtr<class FPDHUDContrast> AdaptiveContrast;
	void RefreshVisuals(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, bool bPreview = false, float DeltaSeconds = 0.f);
	void BindCompassDownedMarkerAnchor();
	float GetCompassMarkerOffset(const FVector& ViewLocation, float Yaw, const FVector& Location, float& OutMeters) const;
	void RefreshCompassDownedMarkers(TConstArrayView<FPDRaidMapPosition> Positions, const APlayerState& Viewer,
		const FVector& ViewLocation, float Yaw);
	int32 PaintCompassDownedMarkers(FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style) const;
	struct FCompassDownedMarker
	{
		float Offset;
		FText Distance;
		FVector2D LabelSize;
	};
	TArray<FCompassDownedMarker, TInlineAllocator<3>> CompassDownedMarkers;
	UPROPERTY(Transient) TObjectPtr<UWidget> CompassDownedMarkerAnchor;
	struct FMemberRow
	{
		void Bind(UUserWidget* InRow, UWidget* InContainer);
		void SetVisible(bool bVisible) const;
		void Refresh(const FText& Name, float Health, float Maximum, const FText& Status, bool bHealthVisible,
			const FLinearColor& IdentityColor, TOptional<FLinearColor> StateColor, const FLinearColor& Muted);

		TWeakObjectPtr<UWidget> Row;
		TWeakObjectPtr<UWidget> Container;
		TWeakObjectPtr<UTextBlock> NameLabel;
		TWeakObjectPtr<UTextBlock> HealthLabel;
		TWeakObjectPtr<UTextBlock> StatusLabel;
		TWeakObjectPtr<UImage> Identity;
		TWeakObjectPtr<UProgressBar> HealthBar;
		TOptional<FLinearColor> AuthoredBarColor;
		TOptional<FIntPoint> DisplayedHealth;
		TOptional<bool> bDisplayedHealthVisible;
	};
	void BindMemberRows();
	void RefreshMemberRows(const UPDRaidHUDViewModel& Data, bool bPreview);
	FMemberRow TeamRows[3];
	FMemberRow SelfRow;

	struct FItemSlot
	{
		void Bind(UUserWidget* SlotWidget);
		void Refresh(const FPDRaidHUDItem* Item, bool bSelected, bool bWeapon);

		TWeakObjectPtr<UTextBlock> Key;
		TWeakObjectPtr<UWidget> Count, Selected, Default, Missing;
		TWeakObjectPtr<UImage> Icon, Shadow, Accent;
		TOptional<int32> DisplayedCount;
	};

	struct FChoiceRow
	{
		void Bind(UUserWidget* Widget);

		TWeakObjectPtr<UWidget> Row, Selection;
		TWeakObjectPtr<UTextBlock> Name, Value, Status;
		TWeakObjectPtr<UImage> Loaded;
		TOptional<int32> DisplayedCount;
	};

	void BindEquipmentAndLists();
	void RefreshEquipmentAndLists(const UPDRaidHUDViewModel& Data, bool bSpectating, bool bShowExitList,
		bool bPreview, float DeltaSeconds);
	void RefreshExitGauge(const UPDRaidHUDViewModel& Data, const FNumberFormattingOptions& Decimal);
	void UpdateWeaponStack(const UPDRaidHUDViewModel& Data, float DeltaSeconds, bool bImmediate);
	void BindKeyHints();
	void RefreshKeyHints(const UPDRaidHUDViewModel& Data);
	void RefreshBreathGauge(const UPDRaidHUDViewModel& Data, bool bSpectating);
	TWeakObjectPtr<UPanelWidget> KeyHintList;
	UPROPERTY(Transient) TArray<TObjectPtr<UPDKeyHintWidget>> KeyHintEntries;
	TWeakObjectPtr<UWidget> BreathGauge;
	TWeakObjectPtr<UPDProgressBar> BreathBar;
	TWeakObjectPtr<UPDKeyHintWidget> BreathHint;

	FItemSlot QuickSlots[4], WeaponSlots[2];
	FChoiceRow AmmoRows[5], ExitRows[6];
	TWeakObjectPtr<UWidget> WeaponSizes[2], WeaponFrontPose, WeaponBackPose;
	TWeakObjectPtr<UWidget> ItemGroup, AmmoArea, ReloadText, AmmoList, ExitList, ExitGauge;
	TWeakObjectPtr<UTextBlock> AmmoCountText, AmmoTitle, AmmoHint, ExitCountdown;
	TWeakObjectPtr<UPDInputKeyWidget> AmmoKey;
	TWeakObjectPtr<UImage> AmmoBullet;
	TWeakObjectPtr<UWidget> ExitProgress;
	TOptional<FIntPoint> DisplayedAmmoCount;
	TOptional<FKey> DisplayedAmmoHintKey;
	TOptional<float> DisplayedExitTime;

	bool bWeaponStackInitialized = false;
	int32 WeaponStackFront = INDEX_NONE;
	int32 WeaponStackZFront = 0;
	float WeaponSwapElapsed = 0.f;
	float WeaponDepth[2] = {0.f, 1.f};
	float WeaponDepthStart[2] = {0.f, 1.f};
	void RefreshDesignerPreview();
	void BindReticleWidgets();
	void RefreshReticle(float DisplayHalfAngleDegrees, float DeltaSeconds, bool bCircular = false,
		bool bUseReferenceFOV = false, bool bHidden = false);
	struct FReticleArm
	{
		TWeakObjectPtr<UImage> Image;
		FVector2D AuthoredTranslation = FVector2D::ZeroVector;
		ESlateVisibility AuthoredVisibility = ESlateVisibility::HitTestInvisible;
	};
	FReticleArm ReticleArms[8];
	TWeakObjectPtr<UImage> CircularReticleImage;
	float DisplayedReticleSpread = 0.f;
	void RefreshCombat(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, float Scale, bool bPreview, float DeltaSeconds = 0.f);
	UPROPERTY(Transient) TArray<TObjectPtr<UUserWidget>> DamageNumberWidgets;
	TMap<TWeakObjectPtr<UWidget>, FVector2D> AuthoredScales;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Interaction")
	TSubclassOf<UUserWidget> LootPromptLayoutClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Interaction", meta = (ClampMin = "0", Units = "cm"))
	float LootPreviewDistance = 500.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Interaction", meta = (ClampMin = "0", Units = "cm"))
	float CaveChargePreviewDistance = 800.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts", meta = (ClampMin = "0", Units = "cm"))
	float AllyMarkerPreviewDistance = 500.f;

	struct FWorldPromptView;
	void RefreshWorldPrompts(const FGeometry& Geometry, float DeltaSeconds);
	void RefreshLootPrompt(const FWorldPromptView& View, float DeltaSeconds);
	void RefreshTeammateName(const FWorldPromptView& View);
	void RefreshAllyMarkers(const APDRaidGameState& Raid, const APDCharacterBase& Viewer, const FVector& Eye,
		TFunctionRef<bool(const FVector&, FVector2D&)> ProjectPosition);
	struct FAllyMarker
	{
		TWeakObjectPtr<const APDCharacterBase> Body;
		FVector2D Position;
		EPDLifeState LifeState;
	};
	TArray<FAllyMarker, TInlineAllocator<3>> AllyMarkers;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TeammateName;
	void PositionLootPrompt(FVector2D Position, const FVector2D& Size);
	void HideLootPrompt();
	UPROPERTY(Transient) TObjectPtr<class UPDInteractionPromptWidget> LootPrompt;
	TWeakObjectPtr<AActor> LootPromptTarget;
	TWeakObjectPtr<const APDCharacterBase> LootPromptPawn;
	FVector LootPromptAnchorOffset = FVector::ZeroVector;
	FText LootPromptName;
	FText LootPromptAction;
	float LootPromptRefreshRemaining = 0.f;
	friend class FPDLootInteractionPromptTest;
	friend class FPDRaidAllyMarkerTest;
	void HandleConfirmedHit();
	float GetHitMarkerSeconds(EPDHitMarkerKind Kind) const;
	FDelegateHandle HitFeedbackHandle;
	TArray<FGameplayMessageListenerHandle, TInlineAllocator<3>> ExtractionAudioHandles;
	TWeakObjectPtr<class UAudioComponent> ExtractionAudio;
	TMap<TWeakObjectPtr<class APlayerState>, uint32> HeardMapPings;
	void HandleExtractionAudio(FGameplayTag Tag, const FPDRaidExtractionMessage& Message);
	void StopExtractionAudio();
	void RefreshMapPingAudio();
	FGameplayMessageListenerHandle LifeStateHandle;
	void HandleLifeStateMessage(FGameplayTag Channel, const FPDLifeStateChangedMessage& Message);
	float KillFeedbackRemaining = 0.f;
	float RefreshRemaining = 0.f;
	friend class FPDRaidHUDRenderTest;
};
