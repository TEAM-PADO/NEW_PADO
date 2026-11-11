#include "PDZombieSpawnPoint.h"

#include "PADO/AI/Zombie/PDZombie.h"
#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"

APDZombieSpawnPoint::APDZombieSpawnPoint()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
#if WITH_EDITORONLY_DATA
	if (UArrowComponent* Arrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Arrow")))
	{
		Arrow->SetupAttachment(RootComponent);
		Arrow->ArrowColor = FColor::Red;
	}
#endif
	// 경로만 기억하고 실제 로드는 생성 시점에 한다(엔진 시작 중 애님 BP 로드 방지).
	ZombieClass = TSoftClassPtr<APDZombie>(FSoftObjectPath(TEXT("/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie.BP_PDZombie_C")));
}

TSubclassOf<APDZombie> APDZombieSpawnPoint::GetZombieClass() const
{
	return ZombieClass.LoadSynchronous();
}

void APDZombieSpawnPoint::SetZombieClass(TSubclassOf<APDZombie> InClass)
{
	ZombieClass = InClass.Get();
}
