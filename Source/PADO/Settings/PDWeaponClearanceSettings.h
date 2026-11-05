#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "PDWeaponClearanceSettings.generated.h"

/** 모든 총기의 벽 밀착 판정에 적용하는 공통 여유다. 무기 길이는 각 메시/소켓에서 자동 계산한다. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "무기 벽 감지 (Weapon Clearance)"))
class PADO_API UPDWeaponClearanceSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("PADO"); }

	/** 총열 주변을 함께 검사할 반지름(cm)이다. 0.1 이상이며 작을수록 코너를 스칠 때 덜 차단된다. 변경 즉시 모든 총기의 다음 판정에 반영되며 C++ 빌드는 필요 없다. */
	UPROPERTY(Config, EditAnywhere, Category = "벽 밀착 판정",
		meta = (DisplayName = "총열 여유 반지름 (Weapon Clearance Radius)", ClampMin = "0.1", Units = "cm"))
	float WeaponClearanceRadius = 2.0f;

	/** 자동 계산한 총 길이에 더할 전방 여유(cm)다. 0 이상이며 작을수록 벽에 가까이 총을 들 수 있다. 변경 즉시 모든 총기에 반영된다. 무기별 길이를 수동으로 입력하는 값은 아니다. */
	UPROPERTY(Config, EditAnywhere, Category = "벽 밀착 판정",
		meta = (DisplayName = "벽 앞 여유 거리 (Weapon Clearance Margin)", ClampMin = "0.0", Units = "cm"))
	float WeaponClearanceMargin = 0.0f;

	/** 내린 총을 다시 들 때 추가로 필요한 전방 거리(cm)다. 0 이상이며 작으면 빨리 복귀하고 크면 경계에서 자세가 덜 반복된다. 변경 즉시 모든 총기의 다음 판정에 반영된다. */
	UPROPERTY(Config, EditAnywhere, Category = "벽 밀착 판정",
		meta = (DisplayName = "자세 복귀 여유 (Weapon Clearance Hysteresis)", ClampMin = "0.0", Units = "cm"))
	float WeaponClearanceHysteresis = 2.0f;
};
