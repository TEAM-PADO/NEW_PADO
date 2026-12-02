#include "UI/Map/PDMapStyle.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
EDataValidationResult UPDMapStyle::IsDataValid(FDataValidationContext& Context) const
{
	bool bValid = true;
	const auto Fail = [&](const TCHAR* Message) { Context.AddError(FText::FromString(Message)); bValid = false; };
	if (!FMath::IsFinite(GridSpacing) || GridSpacing <= 0.f || !FMath::IsFinite(GridThickness) || GridThickness < 0.f)
		Fail(TEXT("Map grid spacing must be positive and thickness must not be negative."));
	for (const auto* Marker : {&Teammate, &Ping, &Extraction, &CaveCharge, &InstalledCaveCharge, &Player, &PlayerCenter})
	{
		const FVector2D Size = Marker->Brush.ImageSize;
		if (!FMath::IsFinite(Size.X) || !FMath::IsFinite(Size.Y) || Size.X < 0.f || Size.Y < 0.f
			|| !FMath::IsFinite(Marker->RotationDegrees) || Marker->BorderPadding.ContainsNaN()
			|| Marker->BorderPadding.X < 0.f || Marker->BorderPadding.Y < 0.f)
			Fail(TEXT("Map marker sizes, rotation and border padding must be finite and valid."));
		if (Marker->Label.bVisible && (!Marker->Label.Font.FontObject || Marker->Label.Font.Size < 1))
			Fail(TEXT("Visible map labels require an authored font and a positive font size."));
	}
	return bValid ? EDataValidationResult::Valid : EDataValidationResult::Invalid;
}
#endif
