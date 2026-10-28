#include "PDWeaponPoseAuthoringLibrary.h"

#include "TPSAnimInstance.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimSequence.h"
#include "AnimationStateMachineGraph.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_StateMachine.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "AnimGraphNode_TransitionResult.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_EnumEquality.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/UnrealType.h"

namespace
{
template <typename T>
T* AddNode(UEdGraph* Graph, const TCHAR* Name, int32 X, int32 Y)
{
    T* Node = NewObject<T>(Graph, FName(Name), RF_Transactional);
    Graph->AddNode(Node, false, false);
    Node->CreateNewGuid();
    Node->NodePosX = X;
    Node->NodePosY = Y;
    return Node;
}

bool HasAssetOption(UAnimGraphNode_Base* Node, FName Property)
{
    return Node->ShowPinForProperties.ContainsByPredicate(
        [Property](const FOptionalPinFromProperty& Pin) { return Pin.PropertyName == Property; });
}

void UseAssetDefault(UAnimGraphNode_Base* Node, FName Property)
{
    Node->Modify();
    if (UEdGraphPin* Pin = Node->FindPin(Property)) Pin->BreakAllPinLinks();
    for (FOptionalPinFromProperty& Pin : Node->ShowPinForProperties)
        if (Pin.PropertyName == Property) Pin.bShowPin = false;
    Node->ReconstructNode();
}

struct FWeaponBranch
{
    EPDHeldPose Pose;
    const TCHAR* MachineName;
    const TCHAR* StateName;
    UAimOffsetBlendSpace* AO;
    UAnimSequence* Base;
    UAnimGraphNode_StateMachine* Machine = nullptr;
    UAnimGraphNode_SaveCachedPose* Cache = nullptr;
    UAnimStateNode* State = nullptr;
    UAnimStateTransitionNode* Entry = nullptr;
    UAnimGraphNode_TransitionResult* Result = nullptr;
    UAnimGraphNode_RotationOffsetBlendSpace* AimNode = nullptr;
    UAnimGraphNode_SequencePlayer* BaseNode = nullptr;
    UAnimGraphNode_UseCachedPose* Reader = nullptr;
};
}

bool UPDWeaponPoseAuthoringLibrary::ConfigureWeaponAimVariants(UAnimBlueprint* Blueprint,
    UAimOffsetBlendSpace* ShotgunAO, UAnimSequence* ShotgunBase,
    UAimOffsetBlendSpace* SniperAO, UAnimSequence* SniperBase, FString& OutError)
{
    OutError.Reset();
    auto* RifleAO = LoadObject<UAimOffsetBlendSpace>(nullptr,
        TEXT("/Game/PADO/Player/Anims/UEFN/Rifle/UEFN_AO_Rifle_Player.UEFN_AO_Rifle_Player"));
    auto* RifleBase = LoadObject<UAnimSequence>(nullptr,
        TEXT("/Game/PADO/Player/Anims/UEFN/Rifle/UEFN_MF_Rifle_Idle_ADS.UEFN_MF_Rifle_Idle_ADS"));
    if (!Blueprint || !RifleAO || !RifleBase || !ShotgunAO || !ShotgunBase || !SniperAO || !SniperBase)
    { OutError = TEXT("Missing player blueprint or per-weapon aim assets."); return false; }

    FWeaponBranch Branches[] = {
        {EPDHeldPose::AssaultRifle, TEXT("RiflePose"), TEXT("Rifle"), RifleAO, RifleBase},
        {EPDHeldPose::Shotgun, TEXT("Shotgun"), TEXT("Shotgun"), ShotgunAO, ShotgunBase},
        {EPDHeldPose::SniperRifle, TEXT("SniperPose"), TEXT("Sniper"), SniperAO, SniperBase}
    };
    TArray<UEdGraph*> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    UEdGraph* Main = nullptr;
    UAnimationStateMachineGraph* Upper = nullptr;
    for (UEdGraph* Graph : Graphs)
    {
        if (Graph->GetFName() == TEXT("AnimGraph")) Main = Graph;
        if (Graph->GetFName() == TEXT("UpperBodyPose")) Upper = Cast<UAnimationStateMachineGraph>(Graph);
    }
    if (!Main || !Upper)
    { OutError = TEXT("Player AnimGraph/UpperBodyPose not found."); return false; }

    // Resolve the user's existing independent states before editing any graph.
    for (FWeaponBranch& Branch : Branches)
    {
        for (UEdGraphNode* Node : Main->Nodes)
            if (auto* Machine = Cast<UAnimGraphNode_StateMachine>(Node))
                if (Machine->EditorStateMachineGraph && Machine->EditorStateMachineGraph->GetName() == Branch.MachineName)
                    Branch.Machine = Machine;
        for (UEdGraphNode* Node : Upper->Nodes)
            if (auto* State = Cast<UAnimStateNode>(Node))
                if (State->GetStateName() == Branch.StateName) Branch.State = State;
        if (!Branch.Machine || !Branch.State)
        { OutError = FString::Printf(TEXT("Existing %s state/machine not found."), Branch.StateName); return false; }
        for (UEdGraphNode* Node : Main->Nodes)
            if (auto* Cache = Cast<UAnimGraphNode_SaveCachedPose>(Node))
            {
                const UEdGraphPin* Input = Cache->FindPin(TEXT("Pose"));
                if (Input && Input->LinkedTo.Num() == 1 && Input->LinkedTo[0]->GetOwningNode() == Branch.Machine)
                    Branch.Cache = Cache;
            }
        for (UEdGraph* Graph : Graphs)
            if (Graph->IsIn(Branch.Machine))
                for (UEdGraphNode* Node : Graph->Nodes)
                    if (auto* Aim = Cast<UAnimGraphNode_RotationOffsetBlendSpace>(Node))
                    {
                        if (Branch.AimNode)
                        { OutError = TEXT("More than one aim node in a weapon machine."); return false; }
                        Branch.AimNode = Aim;
                    }
        UEdGraphPin* Input = Branch.AimNode ? Branch.AimNode->FindPin(TEXT("BasePose")) : nullptr;
        if (Input && Input->LinkedTo.Num() == 1)
            Branch.BaseNode = Cast<UAnimGraphNode_SequencePlayer>(Input->LinkedTo[0]->GetOwningNode());
        if (Branch.State->BoundGraph)
            for (UEdGraphNode* Node : Branch.State->BoundGraph->Nodes)
                if (auto* Reader = Cast<UAnimGraphNode_UseCachedPose>(Node)) Branch.Reader = Reader;
        for (UEdGraphNode* Node : Upper->Nodes)
            if (auto* Transition = Cast<UAnimStateTransitionNode>(Node))
                if (Transition->GetNextState() == Branch.State)
                {
                    if (Branch.Entry)
                    { OutError = TEXT("More than one entry rule for a weapon state."); return false; }
                    Branch.Entry = Transition;
                }
        if (Branch.Entry && Branch.Entry->BoundGraph)
            for (UEdGraphNode* Node : Branch.Entry->BoundGraph->Nodes)
                if (auto* Result = Cast<UAnimGraphNode_TransitionResult>(Node)) Branch.Result = Result;
        if (!Branch.Cache || !Branch.Reader || !Branch.BaseNode || !Branch.Result
            || !HasAssetOption(Branch.AimNode, TEXT("BlendSpace")) || !HasAssetOption(Branch.BaseNode, TEXT("Sequence")))
        { OutError = FString::Printf(TEXT("Incomplete %s cache, aim input, or entry rule."), Branch.StateName); return false; }
        if (Branch.AO->GetSkeleton() != Blueprint->TargetSkeleton || Branch.Base->GetSkeleton() != Blueprint->TargetSkeleton)
        { OutError = TEXT("Weapon aim assets use a different skeleton."); return false; }
    }

    Blueprint->Modify();
    for (FWeaponBranch& Branch : Branches)
    {
        UEdGraph* AimGraph = Branch.AimNode->GetGraph();
        AimGraph->Modify();
        UseAssetDefault(Branch.AimNode, TEXT("BlendSpace"));
        UseAssetDefault(Branch.BaseNode, TEXT("Sequence"));
        Branch.AimNode->Node.SetBlendSpace(Branch.AO);
        Branch.BaseNode->Node.SetSequence(Branch.Base);
        const TArray<TObjectPtr<UEdGraphNode>> OldAimNodes = AimGraph->Nodes;
        for (UEdGraphNode* Node : OldAimNodes)
            if (Node->GetName() == TEXT("PDWeapon_AimAO") || Node->GetName() == TEXT("PDWeapon_AimBase")
                || Node->GetName() == TEXT("PDWeapon_HeldPose"))
            {
                Node->Modify();
                Node->BreakAllNodeLinks();
                AimGraph->RemoveNode(Node);
            }

        Branch.Reader->Modify();
        Branch.Reader->SaveCachedPoseNode = Branch.Cache;
        Branch.Reader->Node.CachePoseName = FName(*Branch.Cache->CacheName);
        FStrProperty* CacheName = FindFProperty<FStrProperty>(Branch.Reader->GetClass(), TEXT("NameOfCache"));
        check(CacheName);
        CacheName->SetPropertyValue_InContainer(Branch.Reader, Branch.Cache->CacheName);

        UEdGraph* RuleGraph = Branch.Entry->BoundGraph;
        RuleGraph->Modify();
        const TArray<TObjectPtr<UEdGraphNode>> OldRuleNodes = RuleGraph->Nodes;
        for (UEdGraphNode* Node : OldRuleNodes)
            if (Node != Branch.Result && Node->IsA<UK2Node>())
            {
                Node->Modify();
                Node->BreakAllNodeLinks();
                RuleGraph->RemoveNode(Node);
            }
        Branch.Result->Modify();
        Branch.Result->FindPin(TEXT("bCanEnterTransition"))->BreakAllPinLinks();
        auto* Held = AddNode<UK2Node_VariableGet>(RuleGraph, TEXT("PDWeapon_HeldPose"), -480, 100);
        Held->VariableReference.SetSelfMember(GET_MEMBER_NAME_CHECKED(UTPSAnimInstance, HeldPose));
        Held->AllocateDefaultPins();
        auto* Equal = AddNode<UK2Node_EnumEquality>(RuleGraph, TEXT("PDWeapon_MatchHeldPose"), -220, 100);
        Equal->AllocateDefaultPins();
        const UEdGraphSchema* Schema = RuleGraph->GetSchema();
        if (!Schema->TryCreateConnection(Held->FindPin(TEXT("HeldPose")), Equal->GetInput1Pin()))
        { OutError = TEXT("Cannot connect the weapon enum comparison."); return false; }
        const FString EnumName = StaticEnum<EPDHeldPose>()->GetNameStringByValue(static_cast<int64>(Branch.Pose));
        Schema->TrySetDefaultValue(*Equal->GetInput2Pin(), EnumName);
        if (Equal->GetInput2Pin()->DefaultValue != EnumName
            || !Schema->TryCreateConnection(Equal->GetReturnValuePin(), Branch.Result->FindPin(TEXT("bCanEnterTransition"))))
        { OutError = TEXT("Cannot connect the weapon's own enum entry rule."); return false; }
        RuleGraph->Rename(*(TEXT("TransitionTo") + EnumName), nullptr, REN_DontCreateRedirectors);
    }
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    return true;
}
