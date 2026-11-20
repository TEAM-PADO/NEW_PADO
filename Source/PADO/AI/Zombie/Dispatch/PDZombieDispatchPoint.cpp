#include "PDZombieDispatchPoint.h"

#include "PDZombieDispatchSubsystem.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/Character/PDCharacterBase.h"
#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Kismet/GameplayStatics.h"

namespace PDZombieDispatchPointRules
{
	/** 같은 회차에 여러 마리가 나올 때 옆으로 비키는 간격. */
	constexpr float SpawnSideSpacing = 120.0f;
}

APDZombieDispatchPoint::APDZombieDispatchPoint()
{
	PrimaryActorTick.bCanEverTick = false;
	// 예고 포효를 모든 기기에 보내야 해서 복제한다. 동굴은 플레이어와 멀 수 있어 거리와 관계없이 전달한다.
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(1.0f);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
#if WITH_EDITORONLY_DATA
	if (UArrowComponent* Arrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Arrow")))
	{
		Arrow->SetupAttachment(RootComponent);
		Arrow->ArrowColor = FColor::Green;
	}
#endif
	// 경로만 기억하고 실제 로드는 생성 시점에 한다(엔진 시작 중 애님 BP 로드 방지).
	ZombieClass = TSoftClassPtr<APDZombie>(FSoftObjectPath(TEXT("/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie_Disruptor.BP_PDZombie_Disruptor_C")));
}

TSubclassOf<APDZombie> APDZombieDispatchPoint::GetZombieClass() const
{
	return ZombieClass.LoadSynchronous();
}

void APDZombieDispatchPoint::SetZombieClass(TSubclassOf<APDZombie> InClass)
{
	ZombieClass = InClass.Get();
	ZombieClassLoad.Reset();
}

void APDZombieDispatchPoint::PreloadZombieClass()
{
	if (ZombieClass.IsNull() || ZombieClassLoad.IsValid() || !UAssetManager::IsInitialized()) return;
	// 이미 메모리에 있으면 바로 끝난다. 핸들을 들고 있는 동안 클래스가 내려가지 않는다. 생성은 그대로 GetZombieClass로 한다.
	ZombieClassLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(ZombieClass.ToSoftObjectPath());
}

bool APDZombieDispatchPoint::IsBigOneAlive() const
{
	return IsValid(BigOne) && BigOne->IsAlive();
}

bool APDZombieDispatchPoint::GetExitLocation(FVector& OutLocation) const
{
	if (ExitLocation.IsNearlyZero()) return false;
	OutLocation = GetActorTransform().TransformPosition(ExitLocation);
	return true;
}

FVector APDZombieDispatchPoint::GetSpawnLocation(const int32 Index) const
{
	// 0, +1, -1, +2 … 순서로 가운데에서 양옆으로 번갈아 세운다.
	const int32 Step = (Index + 1) / 2;
	const float Side = (Index % 2 == 1 ? 1.0f : -1.0f) * Step * PDZombieDispatchPointRules::SpawnSideSpacing;
	return GetActorLocation() + GetActorRightVector() * Side;
}

void APDZombieDispatchPoint::MulticastPlayWarning_Implementation()
{
	if (GetNetMode() == NM_DedicatedServer || !WarningSound) return;
	UGameplayStatics::PlaySoundAtLocation(this, WarningSound, GetActorLocation(), GetActorRotation(), 1.0f, 1.0f, 0.0f, WarningAttenuation);
}

void APDZombieDispatchPoint::BeginPlay()
{
	Super::BeginPlay();
	if (UPDZombieDispatchSubsystem* Dispatch = UPDZombieDispatchSubsystem::Get(this)) Dispatch->RegisterPoint(*this);
}

void APDZombieDispatchPoint::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPDZombieDispatchSubsystem* Dispatch = UPDZombieDispatchSubsystem::Get(this)) Dispatch->UnregisterPoint(*this);
	ZombieClassLoad.Reset();
	Super::EndPlay(EndPlayReason);
}
