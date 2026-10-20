#include "PADO/Character/PDCharacterAbilityData.h"

#include "Misc/DataValidation.h"
#include "PADO/AbilitySystem/Definition/PDAbilityDefinition.h"

#if WITH_EDITOR
EDataValidationResult UPDCharacterAbilityData::IsDataValid(
	FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	FString Error;
	if (!Validate(Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}

	return Result == EDataValidationResult::NotValidated
		? EDataValidationResult::Valid
		: Result;
}
#endif

bool UPDCharacterAbilityData::Validate(FString& OutError) const
{
	OutError.Reset();
	if (!Ability)
	{
		OutError = TEXT("Ability가 비어 있으면 캐릭터에게 부여할 능력이 없습니다.");
		return false;
	}

	FString AbilityError;
	if (!Ability->ValidateWithActionContract(AbilityError))
	{
		OutError = FString::Printf(TEXT("Ability: %s"), *AbilityError);
		return false;
	}

	// 기획은 캐릭터 능력의 쿨다운을 서버 기준으로 세고 중복 요청을 막으라고 한다.
	if (Ability->ActionCooldown.IsEnabled() &&
		!Ability->ActionCooldown.bEnforceOnServer)
	{
		OutError = TEXT("캐릭터 능력의 쿨다운은 Enforce On Server를 켜야 합니다.");
		return false;
	}

	return true;
}
