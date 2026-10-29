#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"

class UAnimMontage;
class UAnimNotify;

namespace PDMontageTiming
{
	/**
	 * 몽타주에서 이 종류의 노티파이를 처음 찍은 시각이다. 노티파이가 없으면 몽타주 전체 길이,
	 * 몽타주가 없으면 0이다. 단계가 끝나는 시점을 숫자로 따로 적지 않고 몽타주가 정하게 한다.
	 * 노티파이를 아직 안 찍은 몽타주도 끝에서 단계가 끝나므로 저작 중에 기능이 멈추지 않는다.
	 */
	float GetNotifyTimeOrLength(const UAnimMontage* Montage, TSubclassOf<UAnimNotify> NotifyClass);
}
