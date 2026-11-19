#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Character/PDPlayerState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDCombatDebug, Log, All);

namespace PDCombatDebug
{
	void SetGunDamageBonus(const TArray<FString>& Args, UWorld* World)
	{
		float Percent = 0.0f;
		if (Args.Num() != 1 || !Args[0].IsNumeric() || !LexTryParseString(Percent, *Args[0]) ||
			!FMath::IsFinite(Percent) || Percent < 0.0f)
		{
			UE_LOG(LogPDCombatDebug, Warning, TEXT("Usage: PD.Combat.GunDamageBonus <NonNegativePercent>"));
			return;
		}

		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		const APDPlayerState* PlayerState = Controller && Controller->IsLocalController() && Controller->HasAuthority()
			? Controller->GetPlayerState<APDPlayerState>() : nullptr;
		UAbilitySystemComponent* AbilitySystem = PlayerState ? PlayerState->GetAbilitySystemComponent() : nullptr;
		const FGameplayAttribute Attribute = UPDCombatAttributeSet::GetGunDamageBonusAttribute();
		if (!AbilitySystem || !AbilitySystem->HasAttributeSetForAttribute(Attribute))
		{
			UE_LOG(LogPDCombatDebug, Warning, TEXT("PD.Combat.GunDamageBonus requires a local host with combat attributes."));
			return;
		}

		AbilitySystem->SetNumericAttributeBase(Attribute, Percent / 100.0f);
		UE_LOG(LogPDCombatDebug, Display, TEXT("Gun damage bonus base: %.2f%%, effective: %.2f%%"),
			Percent, AbilitySystem->GetNumericAttribute(Attribute) * 100.0f);
	}

	FAutoConsoleCommandWithWorldAndArgs GunDamageBonusCommand(
		TEXT("PD.Combat.GunDamageBonus"),
		TEXT("Sets the local host's base gun damage bonus: PD.Combat.GunDamageBonus <NonNegativePercent>. Use 0 to reset."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetGunDamageBonus));
}

#endif
