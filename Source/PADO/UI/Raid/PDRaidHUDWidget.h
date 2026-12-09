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
struct FAnchors;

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
	/** 나를 맞힌 적을 기억한다. 그 적이 시야에 있는 동안 머리 위에 표식을 그리고, 시야 밖에 유예 시간보다 오래 있으면 잊는다. */
	bool ShowAttackerMarker(const AActor* Attacker);
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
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
	/** 보이는 적 머리 위 표식 한 개의 위젯이다. 모양·크기·테두리는 이 WBP가 정하고, 코드는 위치·튀어나오는 크기·색만 바꾼다. 아래 가운데가 적 머리를 가리킨다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	TSubclassOf<UUserWidget> AttackerMarkerClass;
	/** 나를 아직 인식하지 못한 적의 표식 색이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	FLinearColor EnemyMarkerUnawareColor = FLinearColor(1.f, .62f, .06f);
	/** 나와 싸우는 중인 적(나를 인식했거나 나를 맞힌 적)의 표식 색이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	FLinearColor EnemyMarkerCombatColor = FLinearColor(1.f, .16f, .09f);
	/** 맞은 방향 꺾쇠 한 개의 위젯이다. 꼭짓점이 위를 향하게 그리고, 코드는 조준점 둘레 위치·회전·크기·투명도만 바꾼다. 1080 높이 화면 기준 크기로 그린다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	TSubclassOf<UUserWidget> DamageDirectionClass;
	/** 가까운 아군 몸 위 상태 표식이다. Image_Downed(기절)와 Image_Dead(사망) 가운데 하나만 보인다. 가운데가 몸 위 점에 온다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	TSubclassOf<UUserWidget> AllyMarkerClass;
	/** 견착 중 탄이 십자선이 가리키는 곳에 닿기 전에 가까운 엄폐물에 막힐 때, 막히는 곳에 띄우는 표식이다. 모양·색·크기는 이 WBP가 정하고 코드는 위치만 바꾼다. 가운데가 막히는 곳에 온다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	TSubclassOf<UUserWidget> ShotObstructionMarkerClass;
	/** 나침반 아래 기절한 아군 표식이다. Text_Distance에 거리가 들어간다. 왼쪽 아이콘 가운데가 아군 방위에 온다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	TSubclassOf<UUserWidget> CompassDownedMarkerClass;
	/** 충전·열림 중인 탈출구 한 줄이다. Text_Label, Text_Tail, Image_Icon(강조색), Image_BarFill(왼쪽 기준 가로 비율)을 갱신한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	TSubclassOf<UUserWidget> FieldExitStatusClass;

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
	float DamageDirectionDuration = 1.4f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor DamageDirectionColor = FLinearColor(1.f, .16f, .09f);
	/** 나를 맞힌 적이 아직 시야에 한 번도 들어오지 않았을 때 기다리는 시간이다. 뒤에서 맞고 돌아볼 틈을 준다. 같은 적에게 다시 맞으면 처음부터 센다. 색은 피격 방향 표시와 같다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0", Units = "s"))
	float AttackerMarkerDuration = 4.f;
	/** 한 번 시야에 들어온 공격자는 보이는 동안만 표식이 남고, 시야를 벗어나면 그 즉시 그리지 않는다. 이 시간만큼 이어서 시야 밖에 있으면 기억도 지운다. 기둥·난간 같은 얇은 가림에 깜빡여 표식이 사라지지 않게 하는 짧은 여유다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0", Units = "s"))
	float AttackerMarkerLostSightGrace = .3f;
	/** 이보다 가까운 공격자는 표시하지 않는다. 붙어 싸우는 적(좀비 근접 공격 등)의 머리를 가리지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0", Units = "cm"))
	float AttackerMarkerMinDistance = 600.f;
	/** 맞지 않았어도 이 거리 안에서 실제로 보이는(화면 안, 벽에 가리지 않은) 적에게 표식을 띄운다. 0이면 나를 맞힌 적만 표시한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0", Units = "cm"))
	float EnemyMarkerMaxDistance = 5000.f;
	/** 한 화면에 그리는 적 표식 최대 개수. 싸우는 중인 적을 먼저, 그다음 가까운 적을 고른다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "1", ClampMax = "8"))
	int32 EnemyMarkerMaxCount = 4;
	/** 탄이 막히는 곳이 플레이어로부터 이 거리 안일 때만 탄 가림 표식을 띄운다. 0이면 띄우지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0", Units = "cm"))
	float ShotObstructionMarkerMaxDistance = 300.f;
	/** 가동 전 탈출구의 콘솔 카드를 이 거리부터 보인다. 콘솔에 손이 닿으면 E 키가 붙는다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Field Exit", meta = (ClampMin = "0", Units = "cm"))
	float FieldExitPreviewDistance = 1200.f;
	/** 충전·열림 중인 탈출구 한 줄의 위치다. 나침반 묶음 위쪽에서 줄 위쪽까지의 거리다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Field Exit")
	float FieldExitStatusTop = 128.f;
	/** 이 거리 이상 떨어진 탈출구는 줄 끝에 거리를 붙인다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Field Exit", meta = (ClampMin = "0", Units = "m"))
	float FieldExitStatusDistanceFrom = 20.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Field Exit")
	FLinearColor FieldExitChargingColor = FLinearColor(FColor(255, 184, 41));
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Field Exit")
	FLinearColor FieldExitOpenColor = FLinearColor(FColor(96, 176, 176));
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
	void RefreshDamageDirectionWidgets(const FGeometry& Geometry);
	UPROPERTY(Transient) TArray<TObjectPtr<UUserWidget>> DamageDirectionWidgets;
	/** 부품 WBP를 캔버스에 Count개가 될 때까지 숨긴 채로 더한다. 위치는 호출한 쪽이 정한다. */
	void FillPartPool(TArray<TObjectPtr<UUserWidget>>& Pool, TSubclassOf<UUserWidget> Class, class UCanvasPanel* Canvas, int32 Count,
		const FAnchors& Anchors, const FVector2D& Alignment, int32 ZOrder);
	struct FAttackerMarker
	{
		TWeakObjectPtr<const AActor> Attacker;
		/** 마지막으로 맞은 뒤 지난 시간이다. 표식이 튀어나오는 효과에 쓴다. */
		float Age = 0.f;
		/** 시야선이 끊긴 채 이어진 시간이다. 맞을 때와 시야에 들어올 때 0이 된다. */
		float OutOfSight = 0.f;
		/** 맞은 뒤 한 번이라도 시야에 들어왔는지. 들어온 뒤에는 유예 시간으로 지운다. */
		bool bSeen = false;
		/** 시야선이 닿는지. 화면 밖이거나 너무 가까워 그리지 않을 때도 참일 수 있다. */
		bool bInSight = false;
		bool bExpired = false;
		bool bVisible = false;
		FVector2D Position = FVector2D::ZeroVector;
	};
	static constexpr int32 MaxAttackerMarkers = 3;
	TArray<FAttackerMarker, TInlineAllocator<MaxAttackerMarkers>> AttackerMarkers;
	TWeakObjectPtr<const APDCharacterBase> AttackerMarkerPawn;
	bool AddAttackerMarker(const APDCharacterBase& Viewer, const AActor* Attacker);
	void AdvanceAttackerMarkers(float DeltaSeconds, const APDCharacterBase* Viewer);
	void RefreshAttackerMarkers(const APDCharacterBase& Viewer, const FVector& Eye, TFunctionRef<bool(const FVector&, FVector2D&)> ProjectPosition);
	void RefreshAttackerMarkerWidgets();
	UPROPERTY(Transient) TArray<TObjectPtr<UUserWidget>> AttackerMarkerWidgets;
	/** 이번 프레임에 그릴 적 표식. 나를 맞힌 적과 그냥 보이는 적을 합쳐 EnemyMarkerMaxCount개까지 고른다. */
	struct FEnemyMarker
	{
		TWeakObjectPtr<const AActor> Enemy;
		FVector2D Position = FVector2D::ZeroVector;
		float Pop = 1.f;
		bool bCombat = false;
		double DistanceSquared = 0.0;
	};
	TArray<FEnemyMarker, TInlineAllocator<8>> EnemyMarkers;
	/** 보이는 적을 마지막으로 확인한 시각. 시선 검사는 0.1초마다 하고, 그 사이와 얇은 가림에는 이 기록으로 표식을 유지한다. */
	TMap<TWeakObjectPtr<const AActor>, double> SightedEnemies;
	double NextEnemySightScan = 0.0;
	void RefreshEnemyMarkers(const APDCharacterBase& Viewer, const FVector& Eye, TFunctionRef<bool(const FVector&, FVector2D&)> ProjectPosition);
	struct FFieldExitStatusLine
	{
		bool bCharging = false;
		float Fraction = 0.f;
		int32 Seconds = 0;
		int32 Meters = 0;
		FText Label;
		FText Tail;
	};
	TOptional<FFieldExitStatusLine> FieldExitStatus;
	UPROPERTY(Transient) TObjectPtr<UWidget> FieldExitStatusAnchor;
	void BindFieldExitStatusAnchor();
	void RefreshFieldExitStatus(const APDCharacterBase* Viewer);
	void RefreshFieldExitStatusWidget();
	UPROPERTY(Transient) TObjectPtr<UUserWidget> FieldExitStatusWidget;
	TSharedPtr<class FPDHUDContrast> AdaptiveContrast;
	void RefreshVisuals(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, bool bPreview = false, float DeltaSeconds = 0.f);
	void BindCompassDownedMarkerAnchor();
	float GetCompassMarkerOffset(const FVector& ViewLocation, float Yaw, const FVector& Location, float& OutMeters) const;
	void RefreshCompassDownedMarkers(TConstArrayView<FPDRaidMapPosition> Positions, const APlayerState& Viewer,
		const FVector& ViewLocation, float Yaw);
	void RefreshCompassDownedMarkerWidgets();
	UPROPERTY(Transient) TArray<TObjectPtr<UUserWidget>> CompassDownedMarkerWidgets;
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
	/** 탄이 막히는 곳의 화면 자리에 표식을 놓는다. bShow가 거짓이거나 그곳이 화면 밖이면 숨긴다. */
	void RefreshShotObstructionMarker(bool bShow, const FVector& WorldLocation, const FGeometry& Geometry);
	UPROPERTY(Transient) TArray<TObjectPtr<UUserWidget>> ShotObstructionMarkerWidgets;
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
	void RefreshAllyMarkerWidgets();
	UPROPERTY(Transient) TArray<TObjectPtr<UUserWidget>> AllyMarkerWidgets;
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
