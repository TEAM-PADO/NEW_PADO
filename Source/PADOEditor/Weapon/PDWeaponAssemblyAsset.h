#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDWeaponAssemblyAsset.generated.h"

class UTexture2D;

/** 조립 바탕: WeaponFactory 부품을 사슬로 잇거나, KS1 총에 KS1 부품을 소켓대로 붙인다. */
UENUM()
enum class EPDWeaponAssemblyBase : uint8
{
	WeaponFactory,
	KS1
};

UENUM()
enum class EPDKS1Optic : uint8
{
	None UMETA(DisplayName = "없음"),
	RedDot UMETA(DisplayName = "도트"),
	LPVO UMETA(DisplayName = "LPVO(배율)"),
	Thermal UMETA(DisplayName = "열상(모양만)")
};

UENUM()
enum class EPDKS1Muzzle : uint8
{
	None UMETA(DisplayName = "없음"),
	Compensator UMETA(DisplayName = "소염기"),
	Suppressor UMETA(DisplayName = "소음기")
};

UENUM()
enum class EPDKS1Foregrip : uint8
{
	None UMETA(DisplayName = "없음"),
	Vertical UMETA(DisplayName = "수직"),
	Angled UMETA(DisplayName = "각진")
};

/**
 * @brief WeaponFactory 부품으로 플레이어 총을 조립하는 에디터 전용 에셋입니다.
 * 칸별 부품을 고르고 버튼을 누르면 Scripts/WeaponFactory의 파이썬 스크립트가 메시·아이템 정의·아이콘을 만듭니다.
 * 게임 실행 중에는 쓰지 않으며, 어떤 게임 에셋도 이 에셋을 참조하지 않습니다.
 */
UCLASS(BlueprintType, meta = (DisplayName = "총 조립"))
class UPDWeaponAssemblyAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 결과 이름. SKM_<이름>, DA_Item_<이름>, T_Icon_<이름>이 되며 아이템 ID 태그 Item.Id.Weapon.<이름>이 등록돼 있어야 합니다. */
	UPROPERTY(EditAnywhere, Category = "출력")
	FString OutputName = TEXT("WFRifle03");

	/** 인벤토리에 보이는 이름. */
	UPROPERTY(EditAnywhere, Category = "출력")
	FText DisplayName;

	/** 켜면 값을 바꿀 때마다(드래그 중 제외) 자동으로 총을 굽고 스켈레탈 메시 편집기 뷰포트에 띄웁니다. */
	UPROPERTY(EditAnywhere, Category = "조립")
	bool bLivePreview = true;

	/** 조립 바탕. WeaponFactory = 부품을 사슬로 잇는 조립 소총, KS1 = KS1 총에 KS1 부품을 소켓대로 붙임. */
	UPROPERTY(EditAnywhere, Category = "조립")
	EPDWeaponAssemblyBase BaseKind = EPDWeaponAssemblyBase::WeaponFactory;

	UPROPERTY(EditAnywhere, Category = "KS1 부품", meta = (DisplayName = "조준경", EditCondition = "BaseKind == EPDWeaponAssemblyBase::KS1", EditConditionHides))
	EPDKS1Optic KS1Optic = EPDKS1Optic::RedDot;

	UPROPERTY(EditAnywhere, Category = "KS1 부품", meta = (DisplayName = "총구", EditCondition = "BaseKind == EPDWeaponAssemblyBase::KS1", EditConditionHides))
	EPDKS1Muzzle KS1Muzzle = EPDKS1Muzzle::Compensator;

	UPROPERTY(EditAnywhere, Category = "KS1 부품", meta = (DisplayName = "앞손잡이", EditCondition = "BaseKind == EPDWeaponAssemblyBase::KS1", EditConditionHides))
	EPDKS1Foregrip KS1Foregrip = EPDKS1Foregrip::None;

	UPROPERTY(EditAnywhere, Category = "KS1 부품", meta = (DisplayName = "라이트", EditCondition = "BaseKind == EPDWeaponAssemblyBase::KS1", EditConditionHides))
	bool bKS1Light = false;

	UPROPERTY(EditAnywhere, Category = "KS1 부품", meta = (DisplayName = "가늠자·가늠쇠", EditCondition = "BaseKind == EPDWeaponAssemblyBase::KS1", EditConditionHides))
	bool bKS1IronSights = false;

	UPROPERTY(EditAnywhere, Category = "KS1 부품", meta = (DisplayName = "탄창", EditCondition = "BaseKind == EPDWeaponAssemblyBase::KS1", EditConditionHides))
	bool bKS1Magazine = true;

	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "본체(필수)", GetOptions = "GetHullOptions"))
	FName Hull;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "손잡이(오른손)", GetOptions = "GetGripOptions"))
	FName Grip;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "손덮개", GetOptions = "GetHandguardOptions"))
	FName Handguard;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "총열", GetOptions = "GetBarrelOptions"))
	FName Barrel;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "소염기", GetOptions = "GetMuzzleOptions"))
	FName Muzzle;

	/** 있으면 왼손이 앞손잡이를 쥐고, 없으면 기존 라이플과 같은 자세로 손덮개를 쥡니다. */
	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "앞손잡이(왼손)", GetOptions = "GetForegripOptions"))
	FName Foregrip;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "개머리판", GetOptions = "GetButtOptions"))
	FName Butt;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "탄창 결합부", GetOptions = "GetMagMountOptions"))
	FName MagMount;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "탄창", GetOptions = "GetMagOptions"))
	FName Mag;

	UPROPERTY(EditAnywhere, Category = "부품", meta = (EditCondition = "BaseKind == EPDWeaponAssemblyBase::WeaponFactory", EditConditionHides,DisplayName = "조준경", GetOptions = "GetScopeOptions"))
	FName Scope;

	/** 끄면 부품 기본 재질을 씁니다. */
	UPROPERTY(EditAnywhere, Category = "도색")
	bool bUsePaint = true;

	UPROPERTY(EditAnywhere, Category = "도색", meta = (EditCondition = "bUsePaint"))
	TObjectPtr<UTexture2D> PaintTile;

	UPROPERTY(EditAnywhere, Category = "도색", meta = (EditCondition = "bUsePaint"))
	FLinearColor PaintTint = FLinearColor(0.501f, 0.501f, 0.501f, 0.0f);

	UPROPERTY(EditAnywhere, Category = "도색", meta = (EditCondition = "bUsePaint"))
	FLinearColor PlasticTint = FLinearColor(0.104167f, 0.053296f, 0.043837f, 0.0f);

	UPROPERTY(EditAnywhere, Category = "도색", meta = (EditCondition = "bUsePaint", ClampMin = "0", ClampMax = "1"))
	float PaintClamp = 1.0f;

	/** 켜면 앞손잡이만 무늬 없이 아래 색으로 칠합니다(총의 다른 부품은 위 도색 그대로). */
	UPROPERTY(EditAnywhere, Category = "도색")
	bool bForegripOwnColor = false;

	/** 앞손잡이 색(무늬 없음). 어두운 회색에 가까울수록 금속·플라스틱 부품과 어울립니다. */
	UPROPERTY(EditAnywhere, Category = "도색", meta = (EditCondition = "bForegripOwnColor"))
	FLinearColor ForegripColor = FLinearColor(0.02f, 0.02f, 0.022f, 0.0f);

	/** 켜면 왼손 자리(기존 라이플 왼손)가 앞손잡이에 오도록 배율을 자동으로 정합니다. 앞손잡이가 없으면 쓰지 않습니다. */
	UPROPERTY(EditAnywhere, Category = "크기")
	bool bAutoScale = false;

	UPROPERTY(EditAnywhere, Category = "크기", meta = (EditCondition = "!bAutoScale", ClampMin = "0.1", ClampMax = "3"))
	float Scale = 0.731f;

	/** 손잡이 부품 원점 기준 오른손 위치(cm, 배율 전). */
	UPROPERTY(EditAnywhere, Category = "손")
	FVector RightHand = FVector(0.0, 0.547, -2.951);

	/** 앞손잡이 원점 기준 왼손 위치(cm, 배율 전). x 옆(+ 왼쪽), y 앞뒤, z 위아래. */
	UPROPERTY(EditAnywhere, Category = "손")
	FVector ForegripHand = FVector(3.5, -0.4, -8.5);

	/** 앞손잡이를 쥘 때 기존 라이플 왼손 방향에 총 기준으로 더하는 회전(Roll, Pitch, Yaw 순서는 X·Y·Z). */
	UPROPERTY(EditAnywhere, Category = "손")
	FVector ForegripHandRotation = FVector(0.0, 90.0, 30.0);

	/** 앞손잡이가 없을 때 기존 라이플 자세의 왼손 위치에 더하는 값(cm, 배율 후). 손이 손덮개에 뜨거나 파묻히면 조절합니다. */
	UPROPERTY(EditAnywhere, Category = "손")
	FVector RiflePoseOffset = FVector::ZeroVector;

	/** 켜면 조준경이 있을 때 정조준(Aiming)을 사수 화면만 1인칭으로 보여 줍니다(First Person Aim Trait). 조준경이 없으면 꺼집니다. */
	UPROPERTY(EditAnywhere, Category = "정조준")
	bool bFirstPersonAim = true;

	/** 조준경 뒤끝에서 눈까지 거리(cm, 배율 후). 크면 조준경이 작고 멀게, 작으면 크게 보입니다. */
	UPROPERTY(EditAnywhere, Category = "정조준", meta = (EditCondition = "bFirstPersonAim", ClampMin = "0", Units = "cm"))
	float EyeRelief = 6.0f;

	/** 조준경 배율. 1이면 확대 없음(도트·홀로그램), 4면 정조준 화면이 4배로 확대됩니다(감도도 그만큼 낮아짐). */
	UPROPERTY(EditAnywhere, Category = "정조준", meta = (EditCondition = "bFirstPersonAim", ClampMin = "1", ClampMax = "12"))
	float ScopeMagnification = 1.0f;

	/** 정조준 때 총·조준경을 그리는 화각(도). 작을수록 조준경이 화면에 크게 보입니다. 0이면 기본값. */
	UPROPERTY(EditAnywhere, Category = "정조준", meta = (EditCondition = "bFirstPersonAim", ClampMin = "0", ClampMax = "120", Units = "deg"))
	float ScopeViewFieldOfView = 0.0f;

	/** 정조준으로 들어가는 속도. 작을수록 느립니다(배율 조준경 밸런스, 플레이어 기본 6). 0이면 플레이어 값. */
	UPROPERTY(EditAnywhere, Category = "정조준", meta = (EditCondition = "bFirstPersonAim", ClampMin = "0"))
	float AimInSpeed = 0.0f;

	/** 켜면 도트 대신 가는 십자 조준선(가운데 점 포함)을 씁니다. 배율 조준경에 어울립니다. */
	UPROPERTY(EditAnywhere, Category = "정조준", meta = (EditCondition = "bFirstPersonAim"))
	bool bCrosshairReticle = false;

	/** 도트 크기(판 대비 반지름 0~0.5). */
	UPROPERTY(EditAnywhere, Category = "정조준", meta = (EditCondition = "bFirstPersonAim", ClampMin = "0.01", ClampMax = "0.5"))
	float DotRadius = 0.12f;

	/** 도트 색. */
	UPROPERTY(EditAnywhere, Category = "정조준", meta = (EditCondition = "bFirstPersonAim"))
	FLinearColor DotColor = FLinearColor(1.0f, 0.02f, 0.02f, 1.0f);

	/** 켜면 재장전 때 탄창을 빼서 손에 들었다가 다시 꽂는 모습을 보입니다(Magazine Visual Trait + 탄창 교체 몽타주). */
	UPROPERTY(EditAnywhere, Category = "재장전")
	bool bMagazineSwap = true;

	/** 왼손 기준 손 탄창 위치·회전. 측정 스크립트(reload_hand_calib.py)가 탄창을 꽂는 순간에 맞춰 채웁니다. */
	UPROPERTY(EditAnywhere, Category = "재장전", meta = (EditCondition = "bMagazineSwap"))
	FTransform HandMagazineOffset = FTransform::Identity;

	/** 메시·소켓·재질을 굽습니다. */
	UFUNCTION(CallInEditor, Category = "조립")
	void BuildGun();

	/** 아이템 정의(DA_Item_<이름>)를 만들거나 표시 이름·외형·아이콘을 갱신합니다. */
	UFUNCTION(CallInEditor, Category = "조립")
	void UpdateItemDefinition();

	/** 구운 총을 옆에서 찍어 인벤토리 아이콘(T_Icon_<이름>)을 만듭니다. */
	UFUNCTION(CallInEditor, Category = "조립")
	void CaptureIcon();

	/** 굽기 → 아이콘 → 아이템 정의를 차례로 합니다. */
	UFUNCTION(CallInEditor, Category = "조립")
	void BuildAll();

private:
	UFUNCTION()
	TArray<FName> GetHullOptions() const { return ListParts({ TEXT("Hull") }); }
	UFUNCTION()
	TArray<FName> GetGripOptions() const { return ListParts({ TEXT("Grip") }); }
	UFUNCTION()
	TArray<FName> GetHandguardOptions() const { return ListParts({ TEXT("Handguard") }); }
	UFUNCTION()
	TArray<FName> GetBarrelOptions() const { return ListParts({ TEXT("Barrel") }); }
	UFUNCTION()
	TArray<FName> GetMuzzleOptions() const { return ListParts({ TEXT("Muzzle") }); }
	UFUNCTION()
	TArray<FName> GetForegripOptions() const { return ListParts({ TEXT("GripAtt") }); }
	UFUNCTION()
	TArray<FName> GetButtOptions() const { return ListParts({ TEXT("Butt") }); }
	UFUNCTION()
	TArray<FName> GetMagMountOptions() const { return ListParts({ TEXT("MagMntMed"), TEXT("MagMountSm") }); }
	UFUNCTION()
	TArray<FName> GetMagOptions() const { return ListParts({ TEXT("MagMed"), TEXT("MagSmall") }); }
	UFUNCTION()
	TArray<FName> GetScopeOptions() const { return ListParts({ TEXT("Scope") }); }

	/** Content/WeaponFactory/Meshes/<폴더>의 SK_ 스켈레탈 메시 이름 목록. 맨 앞은 "없음"(None). */
	static TArray<FName> ListParts(std::initializer_list<const TCHAR*> Folders);

	/** Scripts/WeaponFactory/<Script>를 이 에셋 경로를 넘겨 실행합니다. */
	void RunScript(const TCHAR* Script) const;
};
