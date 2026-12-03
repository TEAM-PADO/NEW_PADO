#include "PDRangedBrainComponent.h"

#include "Tactics/PDRangedTactic_Advance.h"
#include "Tactics/PDRangedTactic_Alert.h"
#include "Tactics/PDRangedTactic_Ambush.h"
#include "Tactics/PDRangedTactic_CheckOther.h"
#include "Tactics/PDRangedTactic_CoverFight.h"
#include "Tactics/PDRangedTactic_Engage.h"
#include "Tactics/PDRangedTactic_Evade.h"
#include "Tactics/PDRangedTactic_Guard.h"
#include "Tactics/PDRangedTactic_HoldAngle.h"
#include "Tactics/PDRangedTactic_Investigate.h"
#include "Tactics/PDRangedTactic_Patrol.h"
#include "Tactics/PDRangedTactic_Reposition.h"
#include "Tactics/PDRangedTactic_Suppress.h"
#include "Tactics/PDRangedTactic_TurnToShooter.h"

UPDRangedBrainComponent::UPDRangedBrainComponent()
{
	// 하위 객체 이름은 예전 배열 시절과 같다. BP에 저장된 후보별 조정값이 이름으로 다시 연결된다.
	Patrol = CreateDefaultSubobject<UPDRangedTactic_Patrol>(TEXT("Patrol"));
	Alert = CreateDefaultSubobject<UPDRangedTactic_Alert>(TEXT("Alert"));
	Engage = CreateDefaultSubobject<UPDRangedTactic_Engage>(TEXT("Engage"));
	Reposition = CreateDefaultSubobject<UPDRangedTactic_Reposition>(TEXT("Reposition"));
	HoldAngle = CreateDefaultSubobject<UPDRangedTactic_HoldAngle>(TEXT("HoldAngle"));
	Evade = CreateDefaultSubobject<UPDRangedTactic_Evade>(TEXT("Evade"));
	Investigate = CreateDefaultSubobject<UPDRangedTactic_Investigate>(TEXT("Investigate"));
	Guard = CreateDefaultSubobject<UPDRangedTactic_Guard>(TEXT("Guard"));
	CoverFight = CreateDefaultSubobject<UPDRangedTactic_CoverFight>(TEXT("CoverFight"));
	Advance = CreateDefaultSubobject<UPDRangedTactic_Advance>(TEXT("Advance"));
	Ambush = CreateDefaultSubobject<UPDRangedTactic_Ambush>(TEXT("Ambush"));
	Suppress = CreateDefaultSubobject<UPDRangedTactic_Suppress>(TEXT("Suppress"));
	TurnToShooter = CreateDefaultSubobject<UPDRangedTactic_TurnToShooter>(TEXT("TurnToShooter"));
	CheckOther = CreateDefaultSubobject<UPDRangedTactic_CheckOther>(TEXT("CheckOther"));
}

void UPDRangedBrainComponent::GatherOptions(TArray<TObjectPtr<UPDAIUtilityOption>>& OutOptions) const
{
	OutOptions.Append({Patrol, Alert, Engage, Reposition, HoldAngle, Evade, TurnToShooter, CheckOther, CoverFight, Advance, Ambush, Suppress, Investigate, Guard});
}
