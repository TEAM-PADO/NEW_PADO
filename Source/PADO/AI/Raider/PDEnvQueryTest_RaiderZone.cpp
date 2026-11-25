#include "PDEnvQueryTest_RaiderZone.h"

#include "PDRaiderZone.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryOption.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_VectorBase.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"

UPDEnvQueryTest_RaiderZone::UPDEnvQueryTest_RaiderZone()
{
	Cost = EEnvTestCost::Low;
	ValidItemType = UEnvQueryItemType_VectorBase::StaticClass();
	TestPurpose = EEnvTestPurpose::Filter;
	FilterType = EEnvTestFilterType::Match;
	SetWorkOnFloatValues(false);
	BoolValue.DefaultValue = true;
}

void UPDEnvQueryTest_RaiderZone::RunTest(FEnvQueryInstance& QueryInstance) const
{
	// 질의자는 원거리 적 컨트롤러다(폰이어도 된다). 구역에 속하지 않으면 거르지 않는다.
	UObject* Querier = QueryInstance.Owner.Get();
	const APawn* Pawn = Cast<APawn>(Querier);
	if (const AController* Controller = Cast<AController>(Querier)) Pawn = Controller->GetPawn();
	const APDRaiderZone* Zone = APDRaiderZone::FindZoneForPawn(Pawn);
	if (!Zone) return;
	BoolValue.BindData(Querier, QueryInstance.QueryID);
	const bool bWantInside = BoolValue.GetValue();
	for (FEnvQueryInstance::ItemIterator It(this, QueryInstance); It; ++It)
	{
		const bool bInside = Zone->ContainsLocation(GetItemLocation(QueryInstance, It.GetIndex()), -EdgeInset);
		It.SetScore(TestPurpose, FilterType, bInside, bWantInside);
	}
}

bool UPDEnvQueryTest_RaiderZone::AddToQuery(UEnvQuery* Query)
{
	if (!Query) return false;
	bool bAdded = false;
	for (UEnvQueryOption* Option : Query->GetOptionsMutable())
	{
		if (!Option || Option->Tests.ContainsByPredicate([](const UEnvQueryTest* Test) { return Test && Test->IsA<UPDEnvQueryTest_RaiderZone>(); })) continue;
		UPDEnvQueryTest_RaiderZone* Test = NewObject<UPDEnvQueryTest_RaiderZone>(Option);
		Test->TestOrder = Option->Tests.Num();
		Option->Tests.Add(Test);
		bAdded = true;
	}
	if (bAdded) Query->MarkPackageDirty();
	return bAdded;
}

FText UPDEnvQueryTest_RaiderZone::GetDescriptionTitle() const
{
	return NSLOCTEXT("PDRaider", "ZoneTestTitle", "Inside raider zone");
}

FText UPDEnvQueryTest_RaiderZone::GetDescriptionDetails() const
{
	return FText::Format(NSLOCTEXT("PDRaider", "ZoneTestDetails", "keep items {0} cm inside the querier's raider zone"), FText::AsNumber(EdgeInset));
}
