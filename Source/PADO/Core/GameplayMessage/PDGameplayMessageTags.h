#pragma once

#include "NativeGameplayTags.h"

/**
 * Project-wide message channels.
 *
 * These tags identify local GMS notifications only. They do not represent
 * replicated state or grant authority to change gameplay data.
 */
namespace PADOGameplayMessageTags
{
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(RaidPhaseChangedMessage);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(RaidExtractionStartedMessage);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(RaidExtractionCancelledMessage);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(RaidExtractionCompletedMessage);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(RaidEndedMessage);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PartyMemberReadyChangedMessage);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(PartyJoinRejectedMessage);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(RequestRejectedMessage);
}
