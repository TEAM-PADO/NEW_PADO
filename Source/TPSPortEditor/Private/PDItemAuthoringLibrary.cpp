#include "PDItemAuthoringLibrary.h"
#include "UObject/UnrealType.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"

FGameplayAttribute UPDItemAuthoringLibrary::MakeGameplayAttribute(TSubclassOf<UAttributeSet> AttributeSetClass, FName AttributeName)
{
	FProperty* Property = AttributeSetClass ? FindFProperty<FProperty>(AttributeSetClass.Get(), AttributeName) : nullptr;
	const FStructProperty* Struct = CastField<FStructProperty>(Property);
	return Struct && Struct->Struct == FGameplayAttributeData::StaticStruct() ? FGameplayAttribute(Property) : FGameplayAttribute();
}

bool UPDItemAuthoringLibrary::ValidateItemDefinition(UPDItemDefinition* Definition, FString& OutError)
{
	OutError.Reset();
	return IsValid(Definition) && Definition->Validate(OutError);
}

float UPDItemAuthoringLibrary::GetReloadCompleteTime(const UPDItemDefinition* Definition)
{
	const UPDItemMagazineTrait* Magazine = IsValid(Definition) ? Definition->FindTrait<UPDItemMagazineTrait>() : nullptr;
	return Magazine ? Magazine->GetReloadCompleteTime() : 0.0f;
}
