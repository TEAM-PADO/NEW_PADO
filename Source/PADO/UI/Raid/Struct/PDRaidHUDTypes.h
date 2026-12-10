#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "GameFramework/OnlineReplStructs.h"
#include "InputCoreTypes.h"
#include "PDRaidHUDTypes.generated.h"

class APlayerState;
class UTexture2D;

/** 승인한 HUD의 공통 색이다. 메뉴 테마의 이전 색을 바꾸지 않고 HUD부터 적용한다. */
USTRUCT(BlueprintType)
struct FPDRaidHUDPresentation
{
	GENERATED_BODY()
	/** Tools/UI/ui_design_rules.json의 Linear RGBA 값. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor Foreground = FLinearColor(.8714f, .8879f, .9047f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor Muted = FLinearColor(.552f, .6105f, .6584f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor Accent = FLinearColor(1.f, .3278f, .0561f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor Negative = FLinearColor(.8879f, .2582f, .2232f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor Positive = FLinearColor(.2384f, .5647f, .3231f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor Surface = FLinearColor(.0437f, .0578f, .0723f, 1.f);
	/** 탄종·탈출구 등 사용자가 펼친 목록에만 쓰는 불투명 읽기 면이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor Tooltip = FLinearColor(.0296f, .0409f, .0529f, 1.f);
	/** Selected ammunition text; the row WBP retains the font family, size and geometry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor AmmoFocusedColor = FLinearColor(1.f, .76473f, .669635f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName AmmoNormalTypeface = TEXT("Medium");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName AmmoFocusedTypeface = TEXT("Bold");
	/** 한 굵기만 든 글꼴(Pretendard 등)은 Typeface 이름으로 굵기를 바꿀 수 없다. 지정하면 Typeface 대신 글꼴 자체를 바꾼다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (AllowedClasses = "/Script/Engine.Font")) TObjectPtr<const UObject> AmmoNormalFont;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (AllowedClasses = "/Script/Engine.Font")) TObjectPtr<const UObject> AmmoFocusedFont;
};

UENUM(BlueprintType)
enum class EPDRaidHUDMemberStatus : uint8
{
	/** Left: 레이드 도중 스스로 나갔다. Disconnected: 서버 명단에서 사라졌다(연결 끊김). */
	Unknown, Alive, Downed, Dead, Extracted, Disconnected, Extracting, Left
};

/** UI용 자료다. 위치와 이용 가능 여부는 탈출 기능 담당이 제공한다. */
USTRUCT(BlueprintType)
struct FPDRaidHUDExtraction
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Location = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAvailable = true;
};

USTRUCT(BlueprintType)
struct FPDRaidHUDMember
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> PlayerState;
	/** 같은 사람 구분값이다. Seamless Travel로 PlayerState가 새로 만들어져도 이어진다. 0이면 PlayerState로 구분한다. */
	UPROPERTY(BlueprintReadOnly) int32 PlayerId = 0;
	/** 온라인 계정 구분값(Steam ID)이다. PlayerId가 달라도 같은 계정이면 한 사람으로 본다. */
	UPROPERTY() FUniqueNetIdRepl UniqueId;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) float Health = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) EPDRaidHUDMemberStatus Status = EPDRaidHUDMemberStatus::Unknown;
	/** 기절 중에만 의미가 있다. 남은 기절 체력은 클라이언트에서도 서버 시각으로 계산된다. */
	UPROPERTY(BlueprintReadOnly) float DownedHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxDownedHealth = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bBeingRevived = false;
	/** 소생받지 못하면 사망까지 남은 초다. 소생 중이거나 알 수 없으면 음수다. */
	UPROPERTY(BlueprintReadOnly) float DownedSeconds = -1.f;
};

USTRUCT(BlueprintType)
struct FPDRaidHUDItem
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGameplayTag ItemId;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<UTexture2D> Icon;
	UPROPERTY(BlueprintReadOnly) int32 Count = 0;
};

/** HUD 키 안내 한 줄이다. 키는 입력 설정에서 실제로 묶인 키다. */
USTRUCT(BlueprintType)
struct FPDRaidHUDKeyHint
{
	GENERATED_BODY()
	FPDRaidHUDKeyHint() = default;
	FPDRaidHUDKeyHint(const FKey& InKey, const FText& InLabel) : Key(InKey), Label(InLabel) {}
	UPROPERTY(BlueprintReadOnly) FKey Key;
	UPROPERTY(BlueprintReadOnly) FText Label;
};
