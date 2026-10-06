#include "Core/GameplayMessage/PDGameplayMessageTags.h"

namespace PADOGameplayMessageTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RaidPhaseChangedMessage, "Message.Raid.PhaseChanged", "The replicated raid phase changed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RaidExtractionStartedMessage, "Message.Raid.Extraction.Started", "A player started extraction.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RaidExtractionCancelledMessage, "Message.Raid.Extraction.Cancelled", "An active extraction was cancelled.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RaidExtractionCompletedMessage, "Message.Raid.Extraction.Completed", "A player completed extraction.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RaidEndedMessage, "Message.Raid.Ended", "The raid reached its resolved result.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(PartyMemberReadyChangedMessage, "Message.Party.MemberReadyChanged", "A party member's ready state changed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(PartyJoinRejectedMessage, "Message.Party.JoinRejected", "A party join request was rejected.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RequestRejectedMessage, "Message.Request.Rejected", "A server-authoritative gameplay request was rejected.");
}
