#include "PDHunter.h"

#include "PDHunterAIController.h"
#include "PDHunterCombatComponent.h"
#include "PDHunterTrapComponent.h"
#include "AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AI/Boss/PDBossArena.h"
#include "PADO/AI/RangedEnemy/Equipment/PDAIEquipmentComponent.h"

APDHunter::APDHunter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AIEquipment = CreateDefaultSubobject<UPDAIEquipmentComponent>(TEXT("AIEquipment"));
	Combat = CreateDefaultSubobject<UPDHunterCombatComponent>(TEXT("Combat"));
	WeaponControl = CreateDefaultSubobject<UPDAIWeaponControlComponent>(TEXT("WeaponControl"));
	Traps = CreateDefaultSubobject<UPDHunterTrapComponent>(TEXT("Traps"));
	AIControllerClass = APDHunterAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	MaxHealthByStartingPlayerCount = {1600.0f, 2720.0f, 3840.0f, 4960.0f};
	// 받은 피해는 같은 레이드의 추격·귀환·대기·재교전까지 누적한다.
	bRestoreHealthOnReturn = false;
}

void APDHunter::BeginPlay()
{
	Super::BeginPlay();
	// 인원 미달로 Super에서 삭제됐으면 EndPlay가 끝났다. 장비를 다시 만들지 않는다.
	if (IsActorBeingDestroyed()) return;
	if (HasAuthority()) AIEquipment->RefreshEquipment();
	// 캡슐 중심이 아닌 발 위치를 저장한다. 귀환 이동과 도착 판정이 NavMesh 높이를 기준으로 한다.
	HomeLocation = GetNavAgentLocation();
	HomeRotation = FRotator(0.0f, GetActorRotation().Yaw, 0.0f);
	if (HasAuthority() && !IsValid(Park))
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: Hunter Park is not assigned. Sight engagement is disabled until Park is set; only player damage starts combat."), *GetName());
	}
}

void APDHunter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	if (HasAuthority()) AIEquipment->RefreshEquipment();
}

bool APDHunter::IsInsidePark(const FVector& Location) const
{
	// 공원 참조를 빠뜨린 배치가 맵 어디서든 교전을 시작하지 않도록 공원 밖으로 본다.
	return IsValid(Park) && Park->ContainsLocation2D(Location);
}

EPDAimState APDHunter::GetAimState() const
{
	// 샷건은 견착 상태로 쏜다. 공용 조준 추적이 견착 산탄 반각(5도)을 쓴다.
	switch (Combat->GetPhase())
	{
	case EPDHunterAttackPhase::Idle: return EPDAimState::Idle;
	// 공용 발사 반복은 발마다 이 값을 본다. Idle이면 그 발만 막히고(탄약·반동 없음) 방아쇠와 발 간격은 유지된다.
	// 투척·무기 복귀 중이거나 몸이 조준점에서 크게 벗어났으면 판단 사이의 후속 발도 여기서 막는다.
	case EPDHunterAttackPhase::Shotgun:
		return Combat->IsShotgunShotAllowed() ? EPDAimState::Shouldered : EPDAimState::Idle;
	default: return EPDAimState::Aiming;
	}
}
void APDHunter::StopBossActions_Implementation()
{
	// 사망·귀환 완료·레이드 종료. 귀환 시작은 여기 오지 않는다. 덫을 지우면 각 덫이 속박을 푼다.
	Traps->ClearTraps();
	Combat->ClearTrapShots();
	Combat->StopAttack();
	Super::StopBossActions_Implementation();
}
