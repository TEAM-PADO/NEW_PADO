#include "TPSPortLocomotionLibrary.h"

#include "TPSCharacterBase.h"
#include "TPSAnimInstance.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequenceBase.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNodeUtils.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_AnimNodeReference.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CastByteToEnum.h"
#include "K2Node_AnimGetter.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_Variable.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/TokenizedMessage.h"
#include "ScopedTransaction.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"
#include "Chooser.h"
#include "EdGraphUtilities.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
const FString Marker(TEXT("TPS native locomotion adapter: calculations live in TPSAnimInstanceLocomotion.cpp"));

struct FFunctionPort { const TCHAR* Graph; const TCHAR* Function; const TCHAR* NodeParameter = nullptr; };
const FFunctionPort FunctionPorts[] = {
    { TEXT("Update_Trajectory"), TEXT("TPSUpdateTrajectory") },
    { TEXT("Update_EssentialValues"), TEXT("TPSUpdateEssentialValues"), TEXT("OffsetRoot") },
    { TEXT("Update_States"), TEXT("TPSUpdateStates") },
    { TEXT("Update_MovementDirection"), TEXT("TPSUpdateMovementDirection") },
    { TEXT("Update_TargetRotation"), TEXT("TPSUpdateTargetRotation") },
    { TEXT("OnUpdate_TransitionToLocomotion"), TEXT("TPSUpdateTransitionTargetRotation") },
    { TEXT("Update_MotionMatching_PostSelection"), TEXT("TPSUpdateMotionMatchingPostSelection") },
    { TEXT("Update_CVarDrivenVariables"), TEXT("TPSUpdateCVarDrivenVariables") },
    { TEXT("IsMoving"), TEXT("TPSIsMoving") }, { TEXT("IsStarting"), TEXT("TPSIsStarting") },
    { TEXT("IsPivoting"), TEXT("TPSIsPivoting") },
    { TEXT("CalculateRelativeAccelerationAmount"), TEXT("TPSCalculateRelativeAccelerationAmount") },
    { TEXT("ShouldTurnInPlace"), TEXT("TPSShouldTurnInPlace") },
    { TEXT("ShouldSpinTransition"), TEXT("TPSShouldSpinTransition") },
    { TEXT("JustTraversed"), TEXT("TPSJustTraversed") },
    { TEXT("JustLanded_Light"), TEXT("TPSJustLandedLight") }, { TEXT("JustLanded_Heavy"), TEXT("TPSJustLandedHeavy") },
    { TEXT("Enable_AO"), TEXT("TPSEnableAO") }, { TEXT("Get_AOValue"), TEXT("TPSGetAOValue") },
    { TEXT("Get_AO_Yaw"), TEXT("TPSGetAOYaw") }, { TEXT("Get_LeanAmount"), TEXT("TPSGetLeanAmount") },
    { TEXT("Get_TrajectoryTurnAngle"), TEXT("TPSGetTrajectoryTurnAngle") },
    { TEXT("Get_LandVelocity"), TEXT("TPSGetLandVelocity") }, { TEXT("Get_DesiredFacing"), TEXT("TPSGetDesiredFacing") },
    { TEXT("Get_StrafeYawRotationOffset"), TEXT("TPSGetStrafeYawRotationOffset") },
    { TEXT("Get_MMBlendTime"), TEXT("TPSGetMMBlendTime") }, { TEXT("Get_MMInterruptMode"), TEXT("TPSGetMMInterruptMode") },
    { TEXT("Get_OffsetRootRotationMode"), TEXT("TPSGetOffsetRootRotationMode") },
    { TEXT("Get_OffsetRootTranslationMode"), TEXT("TPSGetOffsetRootTranslationMode") },
    { TEXT("Get_OffsetRootTranslationHalfLife"), TEXT("TPSGetOffsetRootTranslationHalfLife") },
    { TEXT("Get_OffsetRootTranslationRadius"), TEXT("TPSGetOffsetRootTranslationRadius") },
    { TEXT("Get_OrientationWarpingWarpingSpace"), TEXT("TPSGetOrientationWarpingSpace") },
    { TEXT("Get_MMNotifyRecencyTimeOut"), TEXT("TPSGetMMNotifyRecencyTimeOut") },
    { TEXT("AllowFootPinning"), TEXT("TPSAllowFootPinning") }, { TEXT("EnableSteering"), TEXT("TPSEnableSteering") },
    { TEXT("IsAnimationAlmostComplete"), TEXT("TPSIsAnimationAlmostComplete"), TEXT("BlendStack") },
    { TEXT("Get_DynamicPlayRate"), TEXT("TPSGetDynamicPlayRate") },
    { TEXT("Get_FootPlacementPlantSettings"), TEXT("TPSGetFootPlacementPlantSettings") },
    { TEXT("Get_FootPlacementInterpolationSettings"), TEXT("TPSGetFootPlacementInterpolationSettings") },
    { TEXT("Get_MovementDirectionThresholds"), TEXT("TPSGetMovementDirectionThresholds") }
};

UEdGraph* FindGraph(UBlueprint* Blueprint, FName Name)
{
    TArray<UEdGraph*> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    for (UEdGraph* Graph : Graphs) if (Graph && Graph->GetFName() == Name) return Graph;
    return nullptr;
}

template<class T> T* Node(UEdGraph* Graph, int32 X, int32 Y, TFunctionRef<void(T*)> Configure)
{
    FGraphNodeCreator<T> Creator(*Graph);
    T* Result = Creator.CreateNode();
    Result->NodePosX = X;
    Result->NodePosY = Y;
    Result->NodeComment = Marker;
    Configure(Result);
    Creator.Finalize();
    return Result;
}

bool Wire(UEdGraphPin* Source, UEdGraphPin* Target, FString& Error)
{
    if (Source && Target && Source->GetOwningNode()->GetGraph()->GetSchema()->TryCreateConnection(Source, Target)) return true;
    Error = FString::Printf(TEXT("Cannot connect %s.%s to %s.%s"),
        Source ? *Source->GetOwningNode()->GetName() : TEXT("null"), Source ? *Source->PinName.ToString() : TEXT("null"),
        Target ? *Target->GetOwningNode()->GetName() : TEXT("null"), Target ? *Target->PinName.ToString() : TEXT("null"));
    return false;
}

void Recombine(UEdGraphNode* Node)
{
    const UEdGraphSchema_K2* Schema = CastChecked<UEdGraphSchema_K2>(Node->GetGraph()->GetSchema());
    const TArray<UEdGraphPin*> Pins = Node->Pins;
    for (UEdGraphPin* Pin : Pins)
        if (Pin && Pin->SubPins.Num() > 0) Schema->RecombinePin(Pin->SubPins[0]);
}

UEdGraphPin* FieldPin(UEdGraphNode* Node, const TCHAR* Name)
{
    for (UEdGraphPin* Pin : Node->Pins)
        if (Pin->Direction == EGPD_Input && (Pin->PinName == Name || Pin->PinName.ToString().StartsWith(FString(Name) + TEXT("_")))) return Pin;
    return nullptr;
}

bool ReplaceBody(UBlueprint* Blueprint, const FFunctionPort& Port, FString& Error)
{
    UEdGraph* Graph = FindGraph(Blueprint, Port.Graph);
    UFunction* Function = UTPSAnimInstance::StaticClass()->FindFunctionByName(Port.Function);
    if (!Graph || !Function) { Error = FString::Printf(TEXT("Missing graph/native function %s/%s"), Port.Graph, Port.Function); return false; }
    UK2Node_FunctionEntry* Entry = nullptr;
    UK2Node_FunctionResult* Result = nullptr;
    UK2Node_AnimNodeReference* Reference = nullptr;
    for (UEdGraphNode* Candidate : Graph->Nodes)
    {
        if (auto* E = Cast<UK2Node_FunctionEntry>(Candidate)) Entry = E;
        if (!Result) Result = Cast<UK2Node_FunctionResult>(Candidate);
        if (Port.NodeParameter) if (auto* R = Cast<UK2Node_AnimNodeReference>(Candidate)) Reference = R;
    }
    if (!Entry || (Port.NodeParameter && !Reference)) { Error = FString::Printf(TEXT("Missing entry/tagged reference in %s"), Port.Graph); return false; }
    Graph->Modify();
    const TArray<TObjectPtr<UEdGraphNode>> Original = Graph->Nodes;
    for (UEdGraphNode* Candidate : Original)
    {
        Candidate->Modify();
        Candidate->BreakAllNodeLinks();
        if (Candidate != Entry && Candidate != Result && Candidate != Reference) Graph->RemoveNode(Candidate);
    }
    Entry->LocalVariables.Reset();
    Recombine(Entry);
    if (Result) Recombine(Result);
    // Collapsed pivot conditions were removed with their composite nodes.
    Graph->SubGraphs.Reset();
    Entry->NodePosX = 0;
    Entry->NodePosY = 0;
    if (Result) { Result->NodePosX = 650; Result->NodePosY = 0; }
    auto* Call = Node<UK2Node_CallFunction>(Graph, 300, 0, [Function](UK2Node_CallFunction* N)
    {
        N->SetFromFunction(Function);
    });
    Call->bCommentBubbleVisible = true;
    UEdGraphPin* EntryExec = Entry->FindPin(UEdGraphSchema_K2::PN_Then);
    UEdGraphPin* CallExec = Call->FindPin(UEdGraphSchema_K2::PN_Execute);
    if (CallExec)
    {
        if (!Wire(EntryExec, CallExec, Error)) return false;
        if (Result && !Wire(Call->FindPin(UEdGraphSchema_K2::PN_Then), Result->FindPin(UEdGraphSchema_K2::PN_Execute), Error)) return false;
    }
    else if (Result && !Wire(EntryExec, Result->FindPin(UEdGraphSchema_K2::PN_Execute), Error)) return false;
    for (UEdGraphPin* Pin : Call->Pins)
    {
        if (Pin->Direction != EGPD_Input || Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec || Pin->PinName == UEdGraphSchema_K2::PN_Self) continue;
        if (UEdGraphPin* Parameter = Entry->FindPin(Pin->PinName, EGPD_Output))
            if (!Wire(Parameter, Pin, Error)) return false;
        if (Pin->PinName == TEXT("Value"))
        {
            const TCHAR* Alias = FString(Port.Graph).Contains(TEXT("InteractionTransform")) ? TEXT("InteractionTransform")
                : FCString::Strcmp(Port.Graph, TEXT("Set_NotifyTransition_ReTransition")) == 0 ? TEXT("ReTransition") : TEXT("ToLoop");
            if (UEdGraphPin* Parameter = Entry->FindPin(Alias, EGPD_Output))
                if (!Wire(Parameter, Pin, Error)) return false;
        }
    }
    if (Reference)
    {
        Reference->NodePosX = 0;
        Reference->NodePosY = 180;
        UEdGraphPin* Value = nullptr;
        for (UEdGraphPin* Pin : Reference->Pins) if (Pin->Direction == EGPD_Output) Value = Pin;
        if (!Wire(Value, Call->FindPin(Port.NodeParameter), Error)) return false;
    }
    if (Result)
    {
        UEdGraphPin* Return = Result->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Input);
        if (!Return)
            for (UEdGraphPin* P : Result->Pins)
                if (P->Direction == EGPD_Input && P->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec)
                { Return = P; break; }
        if (FCString::Strcmp(Port.Graph, TEXT("Get_MovementDirectionThresholds")) == 0)
        {
            UScriptStruct* Struct = Return ? Cast<UScriptStruct>(Return->PinType.PinSubCategoryObject.Get()) : nullptr;
            if (!Struct) { Error = TEXT("Movement direction thresholds output is not a struct"); return false; }
            auto* Make = Node<UK2Node_MakeStruct>(Graph, 500, 180, [Struct](UK2Node_MakeStruct* N) { N->StructType = Struct; });
            for (const TCHAR* Field : { TEXT("FL"), TEXT("FR"), TEXT("BL"), TEXT("BR") })
                if (!Wire(Call->FindPin(Field, EGPD_Output), FieldPin(Make, Field), Error)) return false;
            UEdGraphPin* Output = nullptr;
            for (UEdGraphPin* Pin : Make->Pins) if (Pin->Direction == EGPD_Output) Output = Pin;
            if (!Wire(Output, Return, Error)) return false;
        }
        else if (Return && Return->PinType.PinCategory == UEdGraphSchema_K2::PC_Byte && Return->PinType.PinSubCategoryObject.IsValid()
            && Call->GetReturnValuePin() && !Call->GetReturnValuePin()->PinType.PinSubCategoryObject.IsValid())
        {
            auto* Enum = Cast<UEnum>(Return->PinType.PinSubCategoryObject.Get());
            auto* CastNode = Node<UK2Node_CastByteToEnum>(Graph, 500, 150, [Enum](UK2Node_CastByteToEnum* N) { N->Enum = Enum; N->bSafe = false; });
            if (!Wire(Call->GetReturnValuePin(), CastNode->FindPin(TEXT("Byte")), Error)
                || !Wire(CastNode->FindPin(UEdGraphSchema_K2::PN_ReturnValue), Return, Error)) return false;
        }
        else if (Return && !Wire(Call->GetReturnValuePin(), Return, Error)) return false;
    }
    return true;
}

bool Compile(UBlueprint* Blueprint, FString& Error)
{
    FCompilerResultsLog Results;
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Results);
    if (Results.NumErrors == 0 && Blueprint->Status != BS_Error) return true;
    Error += FString::Printf(TEXT("\n%s: %d compile errors"), *Blueprint->GetPathName(), Results.NumErrors);
    for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
        if (Message->GetSeverity() == EMessageSeverity::Error) Error += TEXT("\n") + Message->ToText().ToString();
    return false;
}
}

bool UTPSPortLocomotionLibrary::MigrateGASPLocomotion(UAnimBlueprint* Blueprint, const TArray<UBlueprint*>& DependentBlueprints, FString& OutReport)
{
    OutReport.Reset();
    ON_SCOPE_EXIT { UE_LOG(LogTemp, Display, TEXT("GASP native migration: %s"), *OutReport); };
    if (!IsInGameThread() || !Blueprint || !Blueprint->GeneratedClass || !Blueprint->ParentClass->IsChildOf(UTPSAnimInstance::StaticClass()))
    { OutReport = TEXT("Expected a compiled GASP AnimBlueprint derived from TPSAnimInstance on the game thread"); return false; }
    TSet<FName> MigratedProperties;
    for (TFieldIterator<FProperty> It(UTPSAnimInstance::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
    {
        FProperty* Existing = FindFProperty<FProperty>(Blueprint->GeneratedClass, It->GetFName());
        if (!Existing) continue;
        if (!Existing->SameType(*It))
        { OutReport = FString::Printf(TEXT("Property type mismatch for %s (%s -> %s)"), *It->GetName(), *Existing->GetCPPType(), *It->GetCPPType()); return false; }
        MigratedProperties.Add(It->GetFName());
    }
    for (const FFunctionPort& Port : FunctionPorts)
        if (!FindGraph(Blueprint, Port.Graph) || !UTPSAnimInstance::StaticClass()->FindFunctionByName(Port.Function))
        { OutReport = FString::Printf(TEXT("Preflight: missing %s/%s"), Port.Graph, Port.Function); return false; }

    UAnimSequenceBase* StrafeOffset = nullptr;
    if (const auto* Native = Cast<UTPSAnimInstance>(Blueprint->GeneratedClass->GetDefaultObject()))
        StrafeOffset = Native->StrafeOffsetAnimation;
    for (UEdGraphNode* Candidate : FindGraph(Blueprint, TEXT("Get_StrafeYawRotationOffset"))->Nodes)
        if (auto* Call = Cast<UK2Node_CallFunction>(Candidate))
            if (Call->FunctionReference.GetMemberName() == TEXT("GetCurveValueFromAnimation"))
                if (UEdGraphPin* Animation = Call->FindPin(TEXT("Animation")))
                    StrafeOffset = Cast<UAnimSequenceBase>(Animation->DefaultObject);

    TArray<UBlueprint*> Blueprints = { Blueprint };
    for (UBlueprint* Child : DependentBlueprints)
        if (Child && Child->GeneratedClass && Child->GeneratedClass->IsChildOf(Blueprint->GeneratedClass)) Blueprints.AddUnique(Child);
    TMap<UBlueprint*, TMap<FName, FString>> Defaults;
    for (UBlueprint* BP : Blueprints)
        for (FName Name : MigratedProperties)
            if (FProperty* Property = FindFProperty<FProperty>(BP->GeneratedClass, Name))
            {
                UObject* CDO = BP->GeneratedClass->GetDefaultObject();
                // Identical(data, nullptr) suppresses zero/false values. Export against
                // the same address so every default is explicitly preserved.
                Property->ExportText_InContainer(0, Defaults.FindOrAdd(BP).FindOrAdd(Name), CDO, CDO, CDO, PPF_None);
            }

    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "NativeLocomotion", "Move GASP calculations and variables to C++"));
    Blueprint->Modify();
    int32 RemovedVariables = Blueprint->NewVariables.RemoveAll([&MigratedProperties](const FBPVariableDescription& V) { return MigratedProperties.Contains(V.VarName); });
    Blueprint->ParentClass = UTPSAnimInstance::StaticClass();
    for (UBlueprint* BP : Blueprints)
    {
        BP->Modify();
        TArray<UEdGraph*> Graphs;
        BP->GetAllGraphs(Graphs);
        for (UEdGraph* Graph : Graphs)
            for (UEdGraphNode* Candidate : Graph->Nodes)
                if (auto* Variable = Cast<UK2Node_Variable>(Candidate))
                    if (MigratedProperties.Contains(Variable->VariableReference.GetMemberName()) && Variable->VariableReference.IsSelfContext())
                    {
                        Variable->Modify();
                        Variable->VariableReference.SetSelfMember(Variable->VariableReference.GetMemberName());
                    }
    }
    int32 OriginalNodes = 0, NativeNodes = 0;
    for (const FFunctionPort& Port : FunctionPorts)
    {
        OriginalNodes += FindGraph(Blueprint, Port.Graph)->Nodes.Num();
        if (!ReplaceBody(Blueprint, Port, OutReport)) return false;
        NativeNodes += FindGraph(Blueprint, Port.Graph)->Nodes.Num();
    }
    for (UBlueprint* BP : Blueprints)
    {
        if (!Compile(BP, OutReport)) return false;
        UObject* CDO = BP->GeneratedClass->GetDefaultObject();
        if (auto* Native = Cast<UTPSAnimInstance>(CDO)) Native->NativeInitializeAnimation();
        for (const auto& Pair : Defaults.FindChecked(BP))
        {
            FProperty* Property = FindFProperty<FProperty>(BP->GeneratedClass, Pair.Key);
            if (!Property || !Property->ImportText_Direct(*Pair.Value, Property->ContainerPtrToValuePtr<void>(CDO), CDO, PPF_None))
            { OutReport += TEXT("Could not restore default for ") + Pair.Key.ToString(); return false; }
        }
        CastChecked<UTPSAnimInstance>(CDO)->StrafeOffsetAnimation = StrafeOffset;
        BP->MarkPackageDirty();
    }
    OutReport = FString::Printf(TEXT("Moved %d Blueprint variables to native properties; replaced %d calculation functions (%d -> %d nodes). Preserved defaults for %d AnimBlueprints. Assets have not been saved."),
        RemovedVariables, UE_ARRAY_COUNT(FunctionPorts), OriginalNodes, NativeNodes, Blueprints.Num());
    return true;
}

bool UTPSPortLocomotionLibrary::BuildNativeCharacterAdapter(UBlueprint* Blueprint, FString& OutError)
{
    OutError.Reset();
    ON_SCOPE_EXIT { if (!OutError.IsEmpty()) UE_LOG(LogTemp, Error, TEXT("GASP character adapter: %s"), *OutError); };
    if (!IsInGameThread() || !Blueprint || !Blueprint->ParentClass->IsChildOf(ATPSCharacterBase::StaticClass()))
    { OutError = TEXT("Expected a TPS character Blueprint on the game thread"); return false; }
    UEdGraph* Graph = FindGraph(Blueprint, TEXT("Get_PropertiesForAnimation"));
    UK2Node_FunctionEntry* Entry = nullptr;
    UK2Node_FunctionResult* Result = nullptr;
    if (Graph) for (UEdGraphNode* Candidate : Graph->Nodes)
    {
        if (auto* E = Cast<UK2Node_FunctionEntry>(Candidate)) Entry = E;
        if (!Result) Result = Cast<UK2Node_FunctionResult>(Candidate);
    }
    if (!Entry || !Result) { OutError = TEXT("Missing animation interface terminals"); return false; }
    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "NativeCharacterAdapter", "Use C++ GASP character adapter"));
    Blueprint->Modify();
    Graph->Modify();
    const auto Original = Graph->Nodes;
    for (UEdGraphNode* Candidate : Original)
    {
        Candidate->Modify();
        Candidate->BreakAllNodeLinks();
        if (Candidate != Entry && Candidate != Result) Graph->RemoveNode(Candidate);
    }
    Recombine(Result);
    Entry->NodePosX = 0;
    Entry->NodePosY = 0;
    Result->NodePosX = 650;
    Result->NodePosY = 0;
    UFunction* Function = ATPSCharacterBase::StaticClass()->FindFunctionByName(TEXT("GetGASPAnimationProperties"));
    auto* Call = Node<UK2Node_CallFunction>(Graph, 300, 0, [Function](UK2Node_CallFunction* N) { N->SetFromFunction(Function); });
    if (!Wire(Call->FindPin(TEXT("OutProperties"), EGPD_Output), Result->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Input), OutError)) return false;
    if (Call->FindPin(UEdGraphSchema_K2::PN_Execute))
    {
        if (!Wire(Entry->FindPin(UEdGraphSchema_K2::PN_Then), Call->FindPin(UEdGraphSchema_K2::PN_Execute), OutError)
            || !Wire(Call->FindPin(UEdGraphSchema_K2::PN_Then), Result->FindPin(UEdGraphSchema_K2::PN_Execute), OutError)) return false;
    }
    else if (!Wire(Entry->FindPin(UEdGraphSchema_K2::PN_Then), Result->FindPin(UEdGraphSchema_K2::PN_Execute), OutError)) return false;
    return Compile(Blueprint, OutError);
}

bool UTPSPortLocomotionLibrary::MigrateRemainingGASPLocomotion(UAnimBlueprint* Blueprint, FString& OutReport)
{
    OutReport.Reset();
    ON_SCOPE_EXIT { UE_LOG(LogTemp, Display, TEXT("GASP residual port: %s"), *OutReport); };
    if (!IsInGameThread() || !Blueprint || Blueprint->ParentClass != UTPSAnimInstance::StaticClass())
    { OutReport = TEXT("Expected the consolidated game AnimBP"); return false; }
    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "ResidualLogic", "Move remaining animation control to C++"));
    Blueprint->Modify();
    const FFunctionPort Ports[] = {
        {TEXT("PlayLand"), TEXT("TPSPlayLand")}, {TEXT("PlayMovingLand"), TEXT("TPSPlayMovingLand")},
        {TEXT("Update_Logic"), TEXT("TPSUpdateLogic")},
        {TEXT("Update_PropertiesFromCharacter"), TEXT("TPSUpdatePropertiesFromCharacter")},
        {TEXT("Update_MotionMatching"), TEXT("TPSUpdateMotionMatching")},
        {TEXT("SetBlendStackAnimFromChooser"), TEXT("TPSSetBlendStackAnimFromChooser")},
        {TEXT("Get_InteractionTransform"), TEXT("TPSGetInteractionTransform")},
        {TEXT("GetInteractionTransform_Old"), TEXT("TPSGetInteractionTransform")},
        {TEXT("Set_InteractionTransform"), TEXT("TPSSetInteractionTransform")},
        {TEXT("SetInteractionTransform_Old"), TEXT("TPSSetInteractionTransform")},
        {TEXT("Set_NotifyTransition_ReTransition"), TEXT("TPSSetNotifyTransitionReTransition")},
        {TEXT("Set_NotifyTransition_ToLoop"), TEXT("TPSSetNotifyTransitionToLoop")},
        {TEXT("Get_Gait"), TEXT("TPSGetGait")}, {TEXT("Get_Trajectory"), TEXT("TPSGetTrajectory")},
        {TEXT("Get_PoseHistory"), TEXT("TPSGetPoseHistory")}, {TEXT("Get_PoseHistory_Old"), TEXT("TPSGetPoseHistory")},
        {TEXT("Get_PoseHistoryReference"), TEXT("TPSGetPoseHistory")}
    };
    int32 Before = 0, After = 0;
    for (const auto& Port : Ports)
    {
        UEdGraph* Graph = FindGraph(Blueprint, Port.Graph);
        if (!Graph) { OutReport = FString(TEXT("Missing graph ")) + Port.Graph; return false; }
        Before += Graph->Nodes.Num();
        if (!ReplaceBody(Blueprint, Port, OutReport)) return false;
        After += Graph->Nodes.Num();
    }
    const TCHAR* Entries[] = {TEXT("IdleLoop"), TEXT("TransitionToIdle"), TEXT("LocomotionLoop"),
        TEXT("TransitionToLocomotion"), TEXT("InAirLoop"), TEXT("TransitionToInAir"),
        TEXT("IdleBreak"), TEXT("SlideLoop"), TEXT("TransitionToSlide")};
    for (const TCHAR* Entry : Entries)
    {
        const FString Name = FString(TEXT("OnStateEntry_")) + Entry;
        UEdGraph* Graph = FindGraph(Blueprint, *Name);
        if (!Graph) { OutReport = TEXT("Missing state callback ") + Name; return false; }
        UEnum* StateEnum = nullptr;
        int64 StateValue = INDEX_NONE;
        bool ForceBlend = false;
        for (UEdGraphNode* N : Graph->Nodes)
            if (auto* Call = Cast<UK2Node_CallFunction>(N); Call && Call->FunctionReference.GetMemberName() == TEXT("SetBlendStackAnimFromChooser"))
            {
                UEdGraphPin* State = Call->FindPin(TEXT("StateMachineState"));
                StateEnum = State ? Cast<UEnum>(State->PinType.PinSubCategoryObject.Get()) : nullptr;
                StateValue = StateEnum ? StateEnum->GetValueByNameString(State->DefaultValue) : INDEX_NONE;
                UEdGraphPin* Force = Call->FindPin(TEXT("ForceBlend"));
                ForceBlend = Force && Force->DefaultValue == TEXT("true");
            }
        if (StateValue == INDEX_NONE) { OutReport = TEXT("Cannot preserve state enum in ") + Name; return false; }
        Before += Graph->Nodes.Num();
        if (!ReplaceBody(Blueprint, {*Name, TEXT("TPSOnStateEntry")}, OutReport)) return false;
        for (UEdGraphNode* N : Graph->Nodes)
            if (auto* Call = Cast<UK2Node_CallFunction>(N))
            {
                Call->FindPin(TEXT("StateMachineState"))->DefaultValue = FString::FromInt(StateValue);
                Call->FindPin(TEXT("ForceBlend"))->DefaultValue = ForceBlend ? TEXT("true") : TEXT("false");
                Call->FindPin(TEXT("CaptureTargetRotation"))->DefaultValue =
                    (Name == TEXT("OnStateEntry_LocomotionLoop") || Name == TEXT("OnStateEntry_TransitionToLocomotion")) ? TEXT("true") : TEXT("false");
            }
        After += Graph->Nodes.Num();
    }
    // Keep engine state clocks connected so state/machine indices continue to
    // be resolved by the animation compiler after future graph edits.
    TArray<UEdGraph*> AllGraphs;
    Blueprint->GetAllGraphs(AllGraphs);
    const TSet<int32> ReviewedRules = {0, 1, 18, 22, 4, 12, 19, 20, 24, 15, 26, 21, 6, 16, 17, 23, 10};
    int32 TransitionCount = 0;
    for (UEdGraph* Graph : AllGraphs)
    {
        FString Owner = Graph->GetOuter()->GetName();
        if (!Owner.RemoveFromStart(TEXT("AnimStateTransitionNode_"))) continue;
        const int32 Rule = FCString::Atoi(*Owner);
        if (!ReviewedRules.Contains(Rule)) continue; // Custom pose transition graphs are retained.
        UEdGraphNode* Result = nullptr;
        UK2Node_AnimGetter* Clock = nullptr;
        UK2Node_CallFunction* Complete = nullptr;
        for (UEdGraphNode* N : Graph->Nodes)
        {
            if (N->GetClass()->GetName() == TEXT("AnimGraphNode_TransitionResult")) Result = N;
            if (auto* Getter = Cast<UK2Node_AnimGetter>(N); Getter && Getter->FunctionReference.GetMemberName() == TEXT("GetInstanceCurrentStateElapsedTime"))
                if (Getter->GetReturnValuePin() && !Getter->GetReturnValuePin()->LinkedTo.IsEmpty()) Clock = Getter;
            if (auto* Call = Cast<UK2Node_CallFunction>(N); Call && Call->FunctionReference.GetMemberName() == TEXT("IsAnimationAlmostComplete")) Complete = Call;
        }
        if (!Result) continue;
        Before += Graph->Nodes.Num();
        const auto Original = Graph->Nodes;
        for (UEdGraphNode* N : Original)
        {
            N->Modify(); N->BreakAllNodeLinks();
            if (N != Result && N != Clock && N != Complete) Graph->RemoveNode(N);
        }
        UFunction* Predicate = UTPSAnimInstance::StaticClass()->FindFunctionByName(TEXT("TPSEvaluateStateTransition"));
        auto* Call = Node<UK2Node_CallFunction>(Graph, 250, 0, [Predicate](UK2Node_CallFunction* N) { N->SetFromFunction(Predicate); });
        Call->FindPin(TEXT("Rule"))->DefaultValue = FString::FromInt(Rule);
        if (Clock && !Wire(Clock->GetReturnValuePin(), Call->FindPin(TEXT("ElapsedTime")), OutReport)) return false;
        if (Complete && !Wire(Complete->GetReturnValuePin(), Call->FindPin(TEXT("AnimationAlmostComplete")), OutReport)) return false;
        if (!Wire(Call->GetReturnValuePin(), Result->FindPin(TEXT("bCanEnterTransition")), OutReport)) return false;
        After += Graph->Nodes.Num();
        ++TransitionCount;
    }
    if (TransitionCount != ReviewedRules.Num()) { OutReport = TEXT("State transition inventory changed; review before migrating"); return false; }
    // Frame scheduling now runs in NativeUpdateAnimation / NativeThreadSafeUpdateAnimation.
    // These sample debug graphs have no gameplay outputs; their only consumer is the debug event graph.
    for (const TCHAR* Name : {TEXT("BlueprintThreadSafeUpdateAnimation"), TEXT("Debug_ExperimentalStateMachine")})
        if (UEdGraph* Graph = FindGraph(Blueprint, Name))
        { Before += Graph->Nodes.Num(); FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph, EGraphRemoveFlags::Default); }
    for (UEdGraph* Graph : Blueprint->UbergraphPages)
    {
        Before += Graph->Nodes.Num();
        const auto Nodes = Graph->Nodes;
        for (UEdGraphNode* N : Nodes) { N->BreakAllNodeLinks(); Graph->RemoveNode(N); }
        Graph->SubGraphs.Reset();
    }
    if (!Compile(Blueprint, OutReport)) return false;
    auto* CDO = CastChecked<UTPSAnimInstance>(Blueprint->GeneratedClass->GetDefaultObject());
    CDO->DatabaseChooser = LoadObject<UChooserTable>(nullptr, TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/CHT_PoseSearchDatabases.CHT_PoseSearchDatabases"));
    CDO->StateAnimationChooser = LoadObject<UChooserTable>(nullptr, TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/ExperimentalStateMachineData/CHT_CMCCharacterAnimations.CHT_CMCCharacterAnimations"));
    if (!CDO->DatabaseChooser || !CDO->StateAnimationChooser) { OutReport = TEXT("Missing original chooser assets"); return false; }
    Blueprint->MarkPackageDirty();
    OutReport = FString::Printf(TEXT("Moved 26 remaining function bodies, %d transition predicates and frame scheduling to TPSAnimInstance; %d -> %d function/control nodes. Removed disconnected sample debug logic. Existing graph signatures and chooser assets preserved. Not saved."), TransitionCount, Before, After);
    return true;
}

FString UTPSPortLocomotionLibrary::DescribeGASPGraphs(UBlueprint* Blueprint)
{
    TArray<TSharedPtr<FJsonValue>> Items;
    TArray<UEdGraph*> Graphs;
    if (Blueprint) Blueprint->GetAllGraphs(Graphs);
    for (UEdGraph* Graph : Graphs)
    {
        auto Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("path"), Graph->GetPathName());
        Item->SetStringField(TEXT("name"), Graph->GetName());
        Item->SetStringField(TEXT("class"), Graph->GetClass()->GetName());
        TArray<TSharedPtr<FJsonValue>> Nodes;
        TSet<UObject*> Export;
        for (UEdGraphNode* N : Graph->Nodes)
        {
            Export.Add(N);
            auto Data = MakeShared<FJsonObject>();
            Data->SetStringField(TEXT("id"), N->NodeGuid.ToString());
            Data->SetStringField(TEXT("class"), N->GetClass()->GetName());
            Data->SetStringField(TEXT("title"), N->GetNodeTitle(ENodeTitleType::FullTitle).ToString());
            if (auto* Call = Cast<UK2Node_CallFunction>(N)) Data->SetStringField(TEXT("function"), Call->FunctionReference.GetMemberName().ToString());
            if (auto* Var = Cast<UK2Node_Variable>(N)) Data->SetStringField(TEXT("variable"), Var->VariableReference.GetMemberName().ToString());
            TArray<TSharedPtr<FJsonValue>> Pins;
            for (UEdGraphPin* P : N->Pins)
            {
                auto Pin = MakeShared<FJsonObject>();
                Pin->SetStringField(TEXT("id"), P->PinId.ToString());
                Pin->SetStringField(TEXT("name"), P->PinName.ToString());
                Pin->SetBoolField(TEXT("input"), P->Direction == EGPD_Input);
                Pin->SetStringField(TEXT("default"), P->DefaultValue);
                Pin->SetStringField(TEXT("type"), P->PinType.PinCategory.ToString());
                if (UObject* Subtype = P->PinType.PinSubCategoryObject.Get()) Pin->SetStringField(TEXT("subtype"), Subtype->GetPathName());
                TArray<TSharedPtr<FJsonValue>> Links;
                for (UEdGraphPin* L : P->LinkedTo) Links.Add(MakeShared<FJsonValueString>(L->PinId.ToString()));
                Pin->SetArrayField(TEXT("links"), Links);
                Pins.Add(MakeShared<FJsonValueObject>(Pin));
            }
            Data->SetArrayField(TEXT("pins"), Pins);
            Nodes.Add(MakeShared<FJsonValueObject>(Data));
        }
        Item->SetArrayField(TEXT("nodes"), Nodes);
        FString Text;
        FEdGraphUtilities::ExportNodesToText(Export, Text);
        Item->SetStringField(TEXT("t3d"), Text);
        Items.Add(MakeShared<FJsonValueObject>(Item));
    }
    auto Root = MakeShared<FJsonObject>();
    Root->SetArrayField(TEXT("graphs"), Items);
    FString Result;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Result));
    return Result;
}
