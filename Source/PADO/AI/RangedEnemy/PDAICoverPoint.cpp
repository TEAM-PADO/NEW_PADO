#include "PDAICoverPoint.h"
#include "Components/ArrowComponent.h"

APDAICoverPoint::APDAICoverPoint()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	// 화살표는 에디터에서만 보인다. 게임 중에는 위치만 읽는다.
	HidePosition = CreateDefaultSubobject<UArrowComponent>(TEXT("HidePosition"));
	HidePosition->SetupAttachment(RootComponent);
	HidePosition->SetArrowColor(FLinearColor::Green);
	FirePosition = CreateDefaultSubobject<UArrowComponent>(TEXT("FirePosition"));
	FirePosition->SetupAttachment(RootComponent);
	FirePosition->SetArrowColor(FLinearColor::Red);
	FirePosition->SetRelativeLocation(FVector(0.0f, 150.0f, 0.0f));
}

FVector APDAICoverPoint::GetHideLocation() const
{
	return HidePosition->GetComponentLocation();
}

FVector APDAICoverPoint::GetFireLocation() const
{
	return FirePosition->GetComponentLocation();
}
