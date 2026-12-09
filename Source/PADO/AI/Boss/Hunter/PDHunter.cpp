#include "PDHunter.h"

#include "PDHunterAIController.h"
#include "PDHunterCombatComponent.h"
#include "PDHunterTrapComponent.h"
#include "AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AI/Boss/PDBossArena.h"
#include "PADO/AI/RangedEnemy/Equipment/PDAIEquipmentComponent.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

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
	// 자주 생기는 순간은 길게 쉰다. 조준 고정은 저격마다, 피격은 펠릿마다 온다.
	VoiceLines.FindOrAdd(EPDHunterVoice::Lock).Cooldown = 12.0f;
	VoiceLines.FindOrAdd(EPDHunterVoice::Hit).Cooldown = 10.0f;
	VoiceLines.FindOrAdd(EPDHunterVoice::TrapThrow).Cooldown = 8.0f;
	VoiceLines.FindOrAdd(EPDHunterVoice::Search).Cooldown = 6.0f;
	// 기본 대사(Gravel 목소리, 2026-12-07 확정). BP에서 바꾸면 그 값을 쓴다.
	const auto AddLine = [this](const EPDHunterVoice Voice, const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/PADO/Audio/Hunter/Voice/%s.%s"), Name, Name);
		ConstructorHelpers::FObjectFinder<USoundBase> Sound(*Path);
		if (Sound.Succeeded()) VoiceLines.FindOrAdd(Voice).Sounds.Add(Sound.Object);
	};
	AddLine(EPDHunterVoice::Engage, TEXT("SW_VO_Hunter_Engage_HuntBegins"));
	AddLine(EPDHunterVoice::Engage, TEXT("SW_VO_Hunter_Engage_MyTerritory"));
	AddLine(EPDHunterVoice::Engage, TEXT("SW_VO_Hunter_Engage_InMyTerritory"));
	AddLine(EPDHunterVoice::Engage, TEXT("SW_VO_Hunter_Engage_InMyTerritory_Bolt"));
	AddLine(EPDHunterVoice::Reacquire, TEXT("SW_VO_Hunter_Reacquire"));
	AddLine(EPDHunterVoice::Search, TEXT("SW_VO_Hunter_Search"));
	AddLine(EPDHunterVoice::GiveUp, TEXT("SW_VO_Hunter_GiveUp"));
	AddLine(EPDHunterVoice::Lock, TEXT("SW_VO_Hunter_Lock"));
	AddLine(EPDHunterVoice::TrapThrow, TEXT("SW_VO_Hunter_TrapThrow"));
	AddLine(EPDHunterVoice::TrapCatch, TEXT("SW_VO_Hunter_TrapCatch"));
	AddLine(EPDHunterVoice::TargetDown, TEXT("SW_VO_Hunter_TargetDown"));
	AddLine(EPDHunterVoice::Hit, TEXT("SW_VO_Hunter_Hit_01"));
	AddLine(EPDHunterVoice::Hit, TEXT("SW_VO_Hunter_Hit_02"));
	AddLine(EPDHunterVoice::Death, TEXT("SW_VO_Hunter_Death"));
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

bool APDHunter::PlayVoice(const EPDHunterVoice Voice)
{
	const UWorld* World = GetWorld();
	if (!HasAuthority() || !World) return false;
	const FPDHunterVoiceSet* Set = VoiceLines.Find(Voice);
	if (!Set || Set->Sounds.IsEmpty()) return false;
	const float Now = World->GetTimeSeconds();
	const bool bDeath = Voice == EPDHunterVoice::Death;
	if (!bDeath && (!IsAlive() || Now < NextVoiceTime)) return false;
	if (const float* LineReady = NextVoiceTimeByLine.Find(Voice); LineReady && Now < *LineReady) return false;
	const int32 Index = FMath::RandRange(0, Set->Sounds.Num() - 1);
	USoundBase* Sound = Set->Sounds[Index];
	if (!Sound) return false;
	// 랜덤 큐처럼 길이를 모르는(무한) 소리도 다음 대사를 막지 않게 5초로 자른다.
	const float Duration = FMath::Clamp(Sound->GetDuration(), 0.0f, 5.0f);
	NextVoiceTime = Now + Duration + VoiceMinGapSeconds;
	NextVoiceTimeByLine.Add(Voice, Now + Set->Cooldown);
	MulticastPlayVoice(Voice, static_cast<uint8>(Index));
	return true;
}

void APDHunter::MulticastPlayVoice_Implementation(const EPDHunterVoice Voice, const uint8 Index)
{
	if (GetNetMode() == NM_DedicatedServer) return;
	const FPDHunterVoiceSet* Set = VoiceLines.Find(Voice);
	if (!Set || !Set->Sounds.IsValidIndex(Index) || !Set->Sounds[Index]) return;
	if (IsValid(VoiceAudio)) VoiceAudio->Stop();
	USoundAttenuation* Attenuation = VoiceAttenuation;
	if (!Attenuation)
	{
		if (!DefaultVoiceAttenuation)
		{
			DefaultVoiceAttenuation = NewObject<USoundAttenuation>(this);
			FSoundAttenuationSettings& Settings = DefaultVoiceAttenuation->Attenuation;
			Settings.bAttenuate = true;
			Settings.bSpatialize = true;
			Settings.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
			Settings.AttenuationShape = EAttenuationShape::Sphere;
			Settings.AttenuationShapeExtents = FVector(FMath::Max(0.0f, VoiceInnerRadius), 0.0f, 0.0f);
			Settings.FalloffDistance = FMath::Max(1.0f, VoiceFalloffDistance);
		}
		Attenuation = DefaultVoiceAttenuation;
	}
	// 머리 높이쯤에 붙인다. 사망 뒤 몸이 사라져도 말은 끝까지 들리게 부착 대상 파괴로 멈추지 않는다.
	VoiceAudio = UGameplayStatics::SpawnSoundAttached(Set->Sounds[Index], GetRootComponent(), NAME_None,
		FVector(0.0f, 0.0f, 60.0f), EAttachLocation::KeepRelativeOffset, false, 1.0f, 1.0f, 0.0f, Attenuation);
}
