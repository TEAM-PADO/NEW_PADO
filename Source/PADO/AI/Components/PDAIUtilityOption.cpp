#include "PDAIUtilityOption.h"

FString UPDAIUtilityOption::GetDebugLabel() const
{
	FString Label = GetClass()->GetName();
	Label.RemoveFromEnd(TEXT("_C"));
	int32 Separator = INDEX_NONE;
	if (Label.FindLastChar(TEXT('_'), Separator)) Label.RightChopInline(Separator + 1);
	return Label;
}
