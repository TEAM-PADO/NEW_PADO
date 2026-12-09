#include "PDOctoZombieDropPoint.h"

#include "PDOctoFX.h"
#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"

APDOctoZombieDropPoint::APDOctoZombieDropPoint()
{
	PrimaryActorTick.bCanEverTick = false;
	// 예고 멀티캐스트를 받으려면 복제되어야 한다. 몇 개 안 되고 움직이지 않으니 거리와 관계없이 보낸다.
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
#if WITH_EDITORONLY_DATA
	// 에디터에서 떨어지는 방향(아래)을 보여 준다. 게임에서는 보이지 않는다.
	if (UArrowComponent* Arrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Arrow")))
	{
		Arrow->SetupAttachment(GetRootComponent());
		Arrow->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f));
		Arrow->ArrowSize = 2.0f;
		Arrow->ArrowColor = FColor(255, 120, 0);
	}
#endif
}

void APDOctoZombieDropPoint::MulticastPlayWarning_Implementation(UFXSystemAsset* System, const float Scale)
{
	if (!System || GetNetMode() == NM_DedicatedServer) return;
	PDOctoFX::SpawnAtLocation(this, System, GetActorLocation(), GetActorRotation(), Scale);
}
