#include "TPSPortAnimationLibrary.h"
#include "TPSAnimInstance.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/Skeleton.h"
#include "AnimationGraph.h"
#include "AnimationGraphSchema.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_LinkedAnimLayer.h"
#include "AnimGraphNode_LinkedInputPose.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "EdGraphSchema_K2.h"
#include "ScopedTransaction.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"

bool UTPSPortAnimationLibrary::RemoveAnimGraphNodes(UAnimBlueprint* Blueprint, const TArray<FName>& NodeNames, FString& OutError)
{
    OutError.Reset();
    UEdGraph* Graph = nullptr;
    if (Blueprint)
        for (UEdGraph* Candidate : Blueprint->FunctionGraphs)
            if (Candidate && Candidate->GetFName() == TEXT("AnimGraph")) { Graph = Candidate; break; }
    if (!Graph) { OutError = TEXT("Main AnimGraph not found."); return false; }
    TArray<UEdGraphNode*> Nodes;
    for (FName Name : NodeNames)
    {
        const auto* Found = Graph->Nodes.FindByPredicate([Name](UEdGraphNode* Node)
            { return Node && Node->GetFName() == Name; });
        if (!Found || Nodes.Contains(*Found))
        {
            OutError = FString::Printf(TEXT("Missing or duplicate node: %s"), *Name.ToString());
            return false;
        }
        Nodes.Add(*Found);
    }
    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "RemoveReviewedAnimNodes", "Remove reviewed animation nodes"));
    Blueprint->Modify();
    Graph->Modify();
    for (UEdGraphNode* Node : Nodes)
    {
        Node->Modify();
        Node->BreakAllNodeLinks();
        Graph->RemoveNode(Node);
    }
    FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
    return true;
}

namespace TPSPort
{
template<class T> T* Node(UEdGraph* Graph, int32 X, int32 Y)
{
    T* Result = NewObject<T>(Graph, NAME_None, RF_Transactional);
    Graph->AddNode(Result, false, false);
    Result->CreateNewGuid();
    Result->NodePosX = X;
    Result->NodePosY = Y;
    return Result;
}
UEdGraphPin* PosePin(UEdGraphNode* Node, EEdGraphPinDirection Direction)
{
    for (UEdGraphPin* Pin : Node->Pins)
        if (Pin->Direction == Direction && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct)
            return Pin;
    return nullptr;
}
bool Wire(UEdGraphPin* A, UEdGraphPin* B, FString& Error)
{
    if (A && B && A->GetOwningNode()->GetGraph()->GetSchema()->TryCreateConnection(A, B)) return true;
    Error = FString::Printf(TEXT("Cannot connect %s.%s to %s.%s"),
        A ? *A->GetOwningNode()->GetName() : TEXT("null"), A ? *A->PinName.ToString() : TEXT("null"),
        B ? *B->GetOwningNode()->GetName() : TEXT("null"), B ? *B->PinName.ToString() : TEXT("null"));
    return false;
}
}

bool UTPSPortAnimationLibrary::BuildPresentationGraph(UAnimBlueprint* Blueprint, FName UpperBodyBone,
    FName UpperBodySlot, FName PulseSlot, FName FullBodySlot, FString& OutError)
{
    using namespace TPSPort;
    OutError.Reset();
    bool bSucceeded = false;
    ON_SCOPE_EXIT { if (!bSucceeded) UE_LOG(LogTemp, Error, TEXT("TPS presentation setup: %s"), *OutError); };
    if (!Blueprint || !Blueprint->TargetSkeleton || !Blueprint->ParentClass->IsChildOf(UTPSAnimInstance::StaticClass()))
    { OutError = TEXT("Expected an AnimBlueprint derived from TPSAnimInstance with a skeleton."); return false; }
    if (Blueprint->TargetSkeleton->GetReferenceSkeleton().FindBoneIndex(UpperBodyBone) == INDEX_NONE)
    { OutError = TEXT("Upper-body bone is not in the selected skeleton."); return false; }

    TArray<UEdGraph*> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    UEdGraph* Main = nullptr;
    UEdGraph* DebugUpdate = nullptr;
    for (UEdGraph* Graph : Graphs)
    {
        if (Graph->GetFName() == TEXT("AnimGraph")) Main = Graph;
        if (Graph->GetFName() == TEXT("Update_CVarDrivenVariables")) DebugUpdate = Graph;
        if (Graph->GetFName() == TEXT("TPSWeaponPose"))
        { OutError = TEXT("TPSWeaponPose already exists; refusing duplicate setup."); return false; }
    }
    UAnimGraphNode_Slot* ExistingSlot = nullptr;
    if (Main)
        for (UEdGraphNode* N : Main->Nodes)
            if (auto* Slot = Cast<UAnimGraphNode_Slot>(N))
                if (Slot->Node.SlotName == TEXT("DefaultSlot")) ExistingSlot = Slot;
    UEdGraphPin* ExistingInput = ExistingSlot ? ExistingSlot->FindPin(TEXT("Source")) : nullptr;
    if (!Main || !ExistingInput || ExistingInput->LinkedTo.Num() != 1)
    { OutError = TEXT("Expected one existing DefaultSlot source in the sample AnimGraph."); return false; }
    UEdGraphPin* Source = ExistingInput->LinkedTo[0];

    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "PresentationGraph", "Add TPS presentation graph"));
    Blueprint->Modify();
    Main->Modify();
    Blueprint->TargetSkeleton->Modify();
    for (const FName SlotName : { UpperBodySlot, PulseSlot, FullBodySlot })
    {
        Blueprint->TargetSkeleton->RegisterSlotNode(SlotName);
        Blueprint->TargetSkeleton->SetSlotGroupName(SlotName, FName(*(SlotName.ToString() + TEXT("Group"))));
    }

    // A normal editable animation layer. By default it passes the locomotion pose through.
    UEdGraph* LayerGraph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("TPSWeaponPose"),
        UAnimationGraph::StaticClass(), UAnimationGraphSchema::StaticClass());
    FBlueprintEditorUtils::AddDomainSpecificGraph(Blueprint, LayerGraph);
    UAnimGraphNode_Root* LayerRoot = nullptr;
    for (UEdGraphNode* N : LayerGraph->Nodes) if (auto* R = Cast<UAnimGraphNode_Root>(N)) LayerRoot = R;
    if (!LayerRoot) { OutError = TEXT("Layer graph has no root."); return false; }
    auto* LayerInput = Node<UAnimGraphNode_LinkedInputPose>(LayerGraph, -250, 0);
    LayerInput->Node.Name = TEXT("LocomotionPose");
    LayerInput->AllocateDefaultPins();
    if (!Wire(PosePin(LayerInput, EGPD_Output), PosePin(LayerRoot, EGPD_Input), OutError)) return false;
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FKismetEditorUtilities::CompileBlueprint(Blueprint);
    if (Blueprint->Status == BS_Error) { OutError = TEXT("Passthrough layer failed to compile."); return false; }

    // Asset-authored branch filters/slots remain visible in the editor for the animation owner.
    auto* Layer = Node<UAnimGraphNode_LinkedAnimLayer>(Main, -500, -800);
    Layer->Node.Layer = TEXT("TPSWeaponPose");
    // The editor node's setter is not exported by AnimGraph in installed builds.
    FStructProperty* FunctionProperty = FindFProperty<FStructProperty>(Layer->GetClass(), TEXT("FunctionReference"));
    if (!FunctionProperty) { OutError = TEXT("Linked layer node has no FunctionReference property."); return false; }
    FunctionProperty->ContainerPtrToValuePtr<FMemberReference>(Layer)->SetSelfMember(TEXT("TPSWeaponPose"));
    Layer->AllocateDefaultPins();
    auto* Cache = Node<UAnimGraphNode_SaveCachedPose>(Main, -150, -800);
    Cache->CacheName = TEXT("TPS Locomotion With Weapon Pose");
    Cache->Node.CachePoseName = FName(*Cache->CacheName);
    Cache->AllocateDefaultPins();
    auto* Base = Node<UAnimGraphNode_UseCachedPose>(Main, 100, -800);
    Base->SaveCachedPoseNode = Cache;
    Base->AllocateDefaultPins();
    auto* Upper = Node<UAnimGraphNode_UseCachedPose>(Main, 100, -500);
    Upper->SaveCachedPoseNode = Cache;
    Upper->AllocateDefaultPins();
    auto* Action = Node<UAnimGraphNode_Slot>(Main, 350, -500);
    Action->Node.SlotName = UpperBodySlot;
    Action->AllocateDefaultPins();
    auto* Pulse = Node<UAnimGraphNode_Slot>(Main, 600, -500);
    Pulse->Node.SlotName = PulseSlot;
    Pulse->AllocateDefaultPins();
    auto* Blend = Node<UAnimGraphNode_LayeredBoneBlend>(Main, 900, -800);
    Blend->Node.bMeshSpaceRotationBlend = true;
    FBranchFilter Filter;
    Filter.BoneName = UpperBodyBone;
    Filter.BlendDepth = 3;
    Blend->Node.LayerSetup[0].BranchFilters.Add(Filter);
    Blend->AllocateDefaultPins();
    auto* FullBody = Node<UAnimGraphNode_Slot>(Main, 1200, -800);
    FullBody->Node.SlotName = FullBodySlot;
    FullBody->AllocateDefaultPins();
    ExistingInput->BreakAllPinLinks();
    if (!Wire(Source, PosePin(Layer, EGPD_Input), OutError)
        || !Wire(PosePin(Layer, EGPD_Output), Cache->FindPin(TEXT("Pose")), OutError)
        || !Wire(PosePin(Base, EGPD_Output), Blend->FindPin(TEXT("BasePose")), OutError)
        || !Wire(PosePin(Upper, EGPD_Output), Action->FindPin(TEXT("Source")), OutError)
        || !Wire(PosePin(Action, EGPD_Output), Pulse->FindPin(TEXT("Source")), OutError)
        || !Wire(PosePin(Pulse, EGPD_Output), Blend->FindPin(TEXT("BlendPoses_0")), OutError)
        || !Wire(PosePin(Blend, EGPD_Output), FullBody->FindPin(TEXT("Source")), OutError)
        || !Wire(PosePin(FullBody, EGPD_Output), ExistingInput, OutError)) return false;

    // The TPS player uses authored class defaults, independent of the sample UI/CVars.
    if (DebugUpdate)
    {
        UK2Node_FunctionEntry* Entry = nullptr;
        for (UEdGraphNode* N : DebugUpdate->Nodes) if (auto* E = Cast<UK2Node_FunctionEntry>(N)) Entry = E;
        UEdGraphPin* Start = Entry ? Entry->FindPin(UEdGraphSchema_K2::PN_Then) : nullptr;
        if (Start && Start->LinkedTo.Num() == 1)
        {
            UEdGraphPin* Original = Start->LinkedTo[0];
            auto* Branch = Node<UK2Node_IfThenElse>(DebugUpdate, Entry->NodePosX + 220, Entry->NodePosY);
            Branch->AllocateDefaultPins();
            auto* IsTPS = Node<UK2Node_VariableGet>(DebugUpdate, Entry->NodePosX, Entry->NodePosY + 180);
            IsTPS->VariableReference.SetSelfMember(GET_MEMBER_NAME_CHECKED(UTPSAnimInstance, bTPSCharacterOwner));
            IsTPS->AllocateDefaultPins();
            Start->BreakAllPinLinks();
            if (!Wire(Start, Branch->GetExecPin(), OutError)
                || !Wire(IsTPS->GetValuePin(), Branch->GetConditionPin(), OutError)
                || !Wire(Branch->GetElsePin(), Original, OutError)) return false;
            Branch->NodeComment = TEXT("TPS: use editable defaults; sample owners keep debug CVar behavior");
            Branch->bCommentBubbleVisible = true;
        }
    }
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    Blueprint->TargetSkeleton->MarkPackageDirty();
    FKismetEditorUtilities::CompileBlueprint(Blueprint);
    if (Blueprint->Status == BS_Error) { OutError = TEXT("Presentation graph failed to compile; inspect compiler messages."); return false; }
    bSucceeded = true;
    return true;
}
