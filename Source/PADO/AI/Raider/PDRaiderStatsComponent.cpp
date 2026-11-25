#include "PDRaiderStatsComponent.h"

#include "PDRaiderStatsData.h"
#include "AbilitySystemComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Effect/PDExecCalc_Damage.h"
#include "GameplayEffect.h"
#include "PDRaiderTerritoryController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDRaiderStats, Log, All);

UPDRaiderStatsComponent::UPDRaiderStatsComponent()
{
	SetIsReplicatedByDefault(true);
}

const UPDRaiderStatsData* UPDRaiderStatsComponent::FindStats(const AActor* Raider)
{
	const UPDRaiderStatsComponent* Component = Raider ? Raider->FindComponentByClass<UPDRaiderStatsComponent>() : nullptr;
	return Component ? Component->Stats.Get() : nullptr;
}

int32 UPDRaiderStatsComponent::PickFaceTattoo(const int32 TattooCount, const float NoTattooChance, const FRandomStream& Random)
{
	if (TattooCount <= 0 || Random.FRand() < FMath::Clamp(NoTattooChance, 0.0f, 1.0f)) return INDEX_NONE;
	return Random.RandRange(0, TattooCount - 1);
}

int32 UPDRaiderStatsComponent::ApplyFaceTattoo(USkeletalMeshComponent& Face, const FPDRaiderFaceTattoo& Tattoo)
{
	int32 Changed = 0;
	for (const TPair<FName, TObjectPtr<UMaterialInterface>>& Slot : Tattoo.SlotMaterials)
	{
		if (!Slot.Value || Face.GetMaterialIndex(Slot.Key) == INDEX_NONE)
		{
			UE_LOG(LogPDRaiderStats, Warning, TEXT("%s: face tattoo slot '%s' is missing or has no material"),
				*GetNameSafe(Face.GetOwner()), *Slot.Key.ToString());
			continue;
		}
		// The face's wrinkle curves later turn this material into their own dynamic instance, so the tattoo stays.
		Face.SetMaterialByName(Slot.Key, Slot.Value);
		++Changed;
	}
	return Changed;
}

void UPDRaiderStatsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ThisClass, FaceTattoo, COND_InitialOnly);
}

void UPDRaiderStatsComponent::OnRep_FaceTattoo()
{
	ShowFaceTattoo();
}

void UPDRaiderStatsComponent::ShowFaceTattoo() const
{
	if (!Stats || !Stats->FaceTattoos.IsValidIndex(FaceTattoo) || GetNetMode() == NM_DedicatedServer) return;
	TInlineComponentArray<USkeletalMeshComponent*> Meshes(GetOwner());
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (Mesh->GetFName() == Stats->FaceComponentName)
		{
			ApplyFaceTattoo(*Mesh, Stats->FaceTattoos[FaceTattoo]);
			return;
		}
	}
	UE_LOG(LogPDRaiderStats, Warning, TEXT("%s: no face component named '%s'"), *GetNameSafe(GetOwner()),
		*Stats->FaceComponentName.ToString());
}

void UPDRaiderStatsComponent::BeginPlay()
{
	Super::BeginPlay();
	APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	if (!Raider || !Stats) return;
	if (!Raider->HasAuthority())
	{
		// The replicated tattoo can arrive before BeginPlay; showing it twice is harmless.
		ShowFaceTattoo();
		return;
	}

	FaceTattoo = PickFaceTattoo(Stats->FaceTattoos.Num(), Stats->NoTattooChance, FRandomStream(FMath::Rand()));
	ShowFaceTattoo();

	UAbilitySystemComponent* ASC = Raider->GetAbilitySystemComponent();
	if (!ASC) return;

	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), Stats->MaxHealth);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), Stats->MaxHealth);
	ApplyCombatStats(*ASC);
	if (Stats->bIgnoreRaiderDamage)
	{
		FGameplayEffectApplicationQuery Query = FGameplayEffectApplicationQuery::CreateLambda(
			[](const FActiveGameplayEffectsContainer&, const FGameplayEffectSpec& Spec) { return !IsDamageFromRaider(Spec); });
		AllyDamageQueryHandle = Query.GetHandle();
		ASC->GameplayEffectApplicationQueries.Add(MoveTemp(Query));
	}
	if (const UPDRaiderBossStatsData* Boss = Cast<UPDRaiderBossStatsData>(Stats))
	{
		PartyHealth.Bind(*Raider, Boss->PartyHealthMultipliers);
	}
#if WITH_EDITOR
	StatsEditedHandle = UPDRaiderStatsData::OnEdited.AddUObject(this, &ThisClass::HandleStatsEdited);
#endif
}

void UPDRaiderStatsComponent::ApplyCombatStats(UAbilitySystemComponent& ASC) const
{
	// A reaction run raises the move speed base for a moment; end it before replacing the base.
	if (const APawn* Raider = Cast<APawn>(GetOwner()))
	{
		if (APDRaiderTerritoryController* AI = Cast<APDRaiderTerritoryController>(Raider->GetController())) AI->StopReactionRun();
	}
	ASC.SetNumericAttributeBase(UPDMovementAttributeSet::GetMoveSpeedAttribute(),
		UPDMovementAttributeSet::DefaultMoveSpeed * Stats->MoveSpeedMultiplier);
	ASC.SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), Stats->HeadArmorGrade);
	ASC.SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), Stats->BodyArmorGrade);
	if (const UPDRaiderRifleStatsData* Rifle = Cast<UPDRaiderRifleStatsData>(Stats))
	{
		ASC.SetNumericAttributeBase(UPDCombatAttributeSet::GetGunDamageBonusAttribute(),
			Rifle->RifleDamageBonusPercent / 100.0f);
	}
}

#if WITH_EDITOR
void UPDRaiderStatsComponent::HandleStatsEdited(const UPDRaiderStatsData& Edited)
{
	// Like the zombie stats: editing the data asset during play re-applies health (keeping the current ratio),
	// movement, and armor. Territory and weapon values are read when used, so they apply on their own.
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	UAbilitySystemComponent* ASC = Raider ? Raider->GetAbilitySystemComponent() : nullptr;
	if (&Edited != Stats || !ASC || !Raider->HasAuthority() || !Raider->IsAlive()) return;
	const float OldMax = ASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute());
	const float Ratio = OldMax > 0.0f ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) / OldMax : 1.0f;
	const float MaxHealth = Stats->MaxHealth * PartyHealth.GetMultiplier();
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealth);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), FMath::Max(1.0f, MaxHealth * Ratio));
	ApplyCombatStats(*ASC);
}
#endif

void UPDRaiderStatsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if WITH_EDITOR
	UPDRaiderStatsData::OnEdited.Remove(StatsEditedHandle);
#endif
	PartyHealth.Unbind();
	if (AllyDamageQueryHandle.IsValid())
	{
		const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
		if (UAbilitySystemComponent* ASC = Raider ? Raider->GetAbilitySystemComponent() : nullptr)
		{
			ASC->GameplayEffectApplicationQueries.RemoveAll([this](const FGameplayEffectApplicationQuery& Query)
			{
				return Query.GetHandle() == AllyDamageQueryHandle;
			});
		}
		AllyDamageQueryHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

bool UPDRaiderStatsComponent::IsDamageFromRaider(const FGameplayEffectSpec& Spec)
{
	const UGameplayEffect* Def = Spec.Def.Get();
	if (!Def) return false;
	bool bDamage = Def->Modifiers.ContainsByPredicate([](const FGameplayModifierInfo& Modifier)
	{
		return Modifier.Attribute == UPDHealthAttributeSet::GetDamageAttribute();
	});
	bDamage = bDamage || Def->Executions.ContainsByPredicate([](const FGameplayEffectExecutionDefinition& Execution)
	{
		return Execution.CalculationClass && Execution.CalculationClass->IsChildOf(UPDExecCalc_Damage::StaticClass());
	});
	if (!bDamage) return false;

	const FGameplayEffectContextHandle& Context = Spec.GetEffectContext();
	auto IsRaider = [](const AActor* Actor)
	{
		return Actor && (Actor->FindComponentByClass<UPDRaiderStatsComponent>() || APDRaiderTerritoryController::IsRaiderPawn(Actor));
	};
	const AActor* Causer = Context.GetEffectCauser();
	return IsRaider(Context.GetInstigator()) || IsRaider(Context.GetOriginalInstigator()) || (Causer && IsRaider(Causer->GetOwner()));
}
