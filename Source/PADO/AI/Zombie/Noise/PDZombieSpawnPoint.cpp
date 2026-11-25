#include "PDZombieSpawnPoint.h"

#include "PADO/AI/Zombie/PDZombie.h"
#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"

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
	ZombieClassLoad.Reset();
}

void APDZombieSpawnPoint::PreloadZombieClass()
{
	if (ZombieClass.IsNull() || ZombieClassLoad.IsValid() || !UAssetManager::IsInitialized()) return;
	// 이미 메모리에 있으면 바로 끝난다. 핸들을 들고 있는 동안 클래스가 내려가지 않는다. 생성은 그대로 GetZombieClass로 한다.
	ZombieClassLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(ZombieClass.ToSoftObjectPath());
}

void APDZombieSpawnPoint::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ZombieClassLoad.Reset();
	Super::EndPlay(EndPlayReason);
}
