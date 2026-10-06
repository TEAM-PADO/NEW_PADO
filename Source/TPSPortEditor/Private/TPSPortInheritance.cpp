#include "TPSPortLocomotionLibrary.h"

#include "Animation/AnimBlueprint.h"
#include "TPSAnimInstance.h"
#include "Components/ActorComponent.h"
#include "EdGraphUtilities.h"
#include "Engine/Blueprint.h"
#include "Engine/SimpleConstructionScript.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_Variable.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/ScopeExit.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

namespace
{
using FDefaults = TMap<FName, FString>;

FDefaults CaptureDefaults(UObject* Object)
{
    FDefaults Defaults;
    for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
    {
        FProperty* P = *It;
        if (!P->HasAnyPropertyFlags(CPF_Edit | CPF_BlueprintVisible)
            || P->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated)) continue;
        // Native component pointers belong to the new CDO. Copy their settings separately.
        if (auto* O = CastField<FObjectPropertyBase>(P))
        {
            UObject* Value = O->GetObjectPropertyValue_InContainer(Object);
            if (Value && (Value->IsIn(Object) || Value->HasAnyFlags(RF_DefaultSubObject))) continue;
        }
        P->ExportText_InContainer(0, Defaults.FindOrAdd(P->GetFName()), Object, Object, Object, PPF_None);
    }
    return Defaults;
}

bool RestoreDefaults(UObject* Object, const FDefaults& Defaults, FString& Error)
{
    for (const auto& Pair : Defaults)
    {
        FProperty* P = FindFProperty<FProperty>(Object->GetClass(), Pair.Key);
        if (!P || !P->ImportText_Direct(*Pair.Value, P->ContainerPtrToValuePtr<void>(Object), Object, PPF_None))
        { Error = TEXT("Cannot restore ") + Object->GetPathName() + TEXT(".") + Pair.Key.ToString(); return false; }
        FString Restored;
        P->ExportText_InContainer(0, Restored, Object, Object, Object, PPF_None);
        if (Restored != Pair.Value)
        { Error = TEXT("Default mismatch: ") + Object->GetPathName() + TEXT(".") + Pair.Key.ToString(); return false; }
    }
    return true;
}

bool IsAdapterGraph(UEdGraph* Graph)
{
    for (UEdGraphNode* Node : Graph->Nodes)
    {
        if (Node->IsA<UK2Node_CallParentFunction>() || Node->IsA<UK2Node_Event>()
            || Node->IsA<UK2Node_FunctionEntry>()) continue;
        // A disconnected pure node has no runtime behavior (the inspected child has TryGetPawnOwner).
        auto* Call = Cast<UK2Node_CallFunction>(Node);
        if (!Call || !Call->IsNodePure()) return false;
        for (UEdGraphPin* Pin : Node->Pins) if (!Pin->LinkedTo.IsEmpty()) return false;
    }
    // Every connected entry/event must call the same parent function and stop there.
    for (UEdGraphNode* Node : Graph->Nodes)
    {
        FName Function;
        if (auto* Event = Cast<UK2Node_Event>(Node)) Function = Event->EventReference.GetMemberName();
        else if (auto* Entry = Cast<UK2Node_FunctionEntry>(Node)) Function = Entry->FunctionReference.GetMemberName();
        else continue;
        for (UEdGraphPin* Pin : Node->Pins)
        {
            if (Pin->Direction != EGPD_Output) continue;
            for (UEdGraphPin* Linked : Pin->LinkedTo)
            {
                auto* ParentCall = Cast<UK2Node_CallParentFunction>(Linked->GetOwningNode());
                if (!ParentCall || ParentCall->FunctionReference.GetMemberName() != Function) return false;
            }
        }
    }
    for (UEdGraphNode* Node : Graph->Nodes)
        if (Node->IsA<UK2Node_CallParentFunction>())
            for (UEdGraphPin* Pin : Node->Pins)
                if (Pin->Direction == EGPD_Output && !Pin->LinkedTo.IsEmpty()) return false;
    return Graph->SubGraphs.IsEmpty();
}
}

bool UTPSPortLocomotionLibrary::FlattenBlueprintParent(UBlueprint* BP, FString& OutReport)
{
    OutReport.Reset();
    ON_SCOPE_EXIT { UE_LOG(LogTemp, Display, TEXT("TPS inheritance consolidation: %s"), *OutReport); };
    UBlueprint* Parent = BP && BP->ParentClass ? Cast<UBlueprint>(BP->ParentClass->ClassGeneratedBy) : nullptr;
    if (!IsInGameThread() || !Parent || !BP->GeneratedClass || !Parent->GeneratedClass)
    { OutReport = TEXT("Expected a compiled Blueprint with a Blueprint parent on the game thread"); return false; }
    if (!BP->NewVariables.IsEmpty() || !BP->ImplementedInterfaces.IsEmpty()
        || (BP->SimpleConstructionScript && !BP->SimpleConstructionScript->GetAllNodes().IsEmpty())
        || (Parent->SimpleConstructionScript && !Parent->SimpleConstructionScript->GetAllNodes().IsEmpty()))
    { OutReport = TEXT("Refusing child variables/interfaces or authored SCS components; review manually"); return false; }
    if (BP->IsA<UAnimBlueprint>())
    { OutReport = TEXT("Promote the full AnimBP with MergeAnimationAdapterDefaults; animation compiler extensions must stay with their original graph"); return false; }
    TArray<UEdGraph*> ChildGraphs;
    BP->GetAllGraphs(ChildGraphs);
    for (UEdGraph* Graph : ChildGraphs)
        if ((Graph->GetFName() != TEXT("EventGraph") && Graph->GetFName() != TEXT("UserConstructionScript")) || !IsAdapterGraph(Graph))
        { OutReport = TEXT("Refusing child-authored logic in ") + Graph->GetName(); return false; }

    const FDefaults Defaults = CaptureDefaults(BP->GeneratedClass->GetDefaultObject());
    TMap<FName, FDefaults> ComponentDefaults;
    TArray<UObject*> Subobjects;
    BP->GeneratedClass->GetDefaultObject()->GetDefaultSubobjects(Subobjects);
    for (UObject* Object : Subobjects)
        if (Object->IsA<UActorComponent>()) ComponentDefaults.Add(Object->GetFName(), CaptureDefaults(Object));

    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "FlattenInheritance", "Consolidate game Blueprint inheritance"));
    BP->Modify();
    for (UEdGraph* Graph : ChildGraphs)
        Graph->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
    BP->FunctionGraphs.Reset();
    BP->UbergraphPages.Reset();
    BP->MacroGraphs.Reset();
    BP->DelegateSignatureGraphs.Reset();
    BP->NewVariables = Parent->NewVariables;
    BP->ParentClass = Parent->ParentClass;

    TMap<UEdGraph*, UEdGraph*> GraphCopies;
    auto CopyGraph = [&](UEdGraph* Graph)
    {
        if (UEdGraph** Existing = GraphCopies.Find(Graph)) return *Existing;
        UEdGraph* Copy = FEdGraphUtilities::CloneGraph(Graph, BP);
        Copy->Rename(*Graph->GetName(), BP, REN_DontCreateRedirectors | REN_NonTransactional);
        // CloneGraph preserves graph/node/variable GUIDs and nested animation state machines.
        GraphCopies.Add(Graph, Copy);
        return Copy;
    };
    for (UEdGraph* Graph : Parent->FunctionGraphs) BP->FunctionGraphs.Add(CopyGraph(Graph));
    for (UEdGraph* Graph : Parent->UbergraphPages) BP->UbergraphPages.Add(CopyGraph(Graph));
    for (UEdGraph* Graph : Parent->MacroGraphs) BP->MacroGraphs.Add(CopyGraph(Graph));
    for (UEdGraph* Graph : Parent->DelegateSignatureGraphs) BP->DelegateSignatureGraphs.Add(CopyGraph(Graph));
    BP->ImplementedInterfaces = Parent->ImplementedInterfaces;
    for (FBPInterfaceDescription& Interface : BP->ImplementedInterfaces)
        for (TObjectPtr<UEdGraph>& Graph : Interface.Graphs) Graph = CopyGraph(Graph);

    TArray<UEdGraph*> Graphs;
    BP->GetAllGraphs(Graphs);
    TMap<UObject*, UObject*> ClassReplacements;
    ClassReplacements.Add(Parent->GeneratedClass, BP->GeneratedClass);
    ClassReplacements.Add(Parent->SkeletonGeneratedClass, BP->SkeletonGeneratedClass);
    for (const auto& Pair : GraphCopies)
    {
        FArchiveReplaceObjectRef<UObject> Replace(Pair.Value, ClassReplacements,
            EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::IgnoreArchetypeRef);
    }
    auto Rebind = [Parent](FMemberReference& Member)
    {
        UClass* Owner = Member.GetMemberParentClass();
        if (Member.IsSelfContext() || Owner == Parent->GeneratedClass || Owner == Parent->SkeletonGeneratedClass)
            Member.SetSelfMember(Member.GetMemberName(), Member.GetMemberGuid());
    };
    for (UEdGraph* Graph : Graphs)
        for (UEdGraphNode* Node : Graph->Nodes)
        {
            if (auto* Variable = Cast<UK2Node_Variable>(Node)) Rebind(Variable->VariableReference);
            if (auto* Call = Cast<UK2Node_CallFunction>(Node)) Rebind(Call->FunctionReference);
            if (auto* Entry = Cast<UK2Node_FunctionEntry>(Node)) Rebind(Entry->FunctionReference);
        }
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
    FCompilerResultsLog Results;
    FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::None, &Results);
    if (Results.NumErrors || BP->Status == BS_Error)
    {
        OutReport = FString::Printf(TEXT("%s: %d compile errors"), *BP->GetPathName(), Results.NumErrors);
        for (const auto& Message : Results.Messages)
            if (Message->GetSeverity() == EMessageSeverity::Error) OutReport += TEXT("\n") + Message->ToText().ToString();
        return false;
    }
    UObject* CDO = BP->GeneratedClass->GetDefaultObject();
    if (auto* Anim = Cast<UTPSAnimInstance>(CDO)) Anim->NativeInitializeAnimation();
    if (!RestoreDefaults(CDO, Defaults, OutReport)) return false;
    Subobjects.Reset();
    CDO->GetDefaultSubobjects(Subobjects);
    for (const auto& Pair : ComponentDefaults)
    {
        UObject** Object = Subobjects.FindByPredicate([&Pair](UObject* O) { return O->GetFName() == Pair.Key; });
        if (!Object || !RestoreDefaults(*Object, Pair.Value, OutReport))
        { OutReport += TEXT(" Missing/default mismatch in component ") + Pair.Key.ToString(); return false; }
    }
    BP->MarkPackageDirty();
    OutReport = FString::Printf(TEXT("%s now directly derives from %s. Copied %d graphs, %d variables and %d interfaces; preserved %d class defaults and %d native components. Not saved."),
        *BP->GetPathName(), *BP->ParentClass->GetPathName(), Graphs.Num(), BP->NewVariables.Num(), BP->ImplementedInterfaces.Num(), Defaults.Num(), ComponentDefaults.Num());
    return true;
}

bool UTPSPortLocomotionLibrary::MergeAnimationAdapterDefaults(UAnimBlueprint* Child, FString& OutReport)
{
    OutReport.Reset();
    ON_SCOPE_EXIT { UE_LOG(LogTemp, Display, TEXT("TPS animation consolidation: %s"), *OutReport); };
    auto* Parent = Child && Child->ParentClass ? Cast<UAnimBlueprint>(Child->ParentClass->ClassGeneratedBy) : nullptr;
    if (!IsInGameThread() || !Parent || !Parent->GeneratedClass || !Child->GeneratedClass
        || Parent->ParentClass != UTPSAnimInstance::StaticClass() || !Child->NewVariables.IsEmpty()
        || !Child->ImplementedInterfaces.IsEmpty() || !Child->ParentAssetOverrides.IsEmpty())
    { OutReport = TEXT("Expected a compiled animation adapter with no variables, interfaces or asset overrides"); return false; }
    TArray<UEdGraph*> Graphs;
    Child->GetAllGraphs(Graphs);
    for (UEdGraph* Graph : Graphs)
        if (Graph->GetFName() != TEXT("EventGraph") || !IsAdapterGraph(Graph))
        { OutReport = TEXT("Refusing child animation logic in ") + Graph->GetName(); return false; }
    const FDefaults Defaults = CaptureDefaults(Child->GeneratedClass->GetDefaultObject());
    const FScopedTransaction Transaction(NSLOCTEXT("TPSPort", "PromoteAnimation", "Promote existing game animation graph"));
    Parent->Modify();
    if (!RestoreDefaults(Parent->GeneratedClass->GetDefaultObject(), Defaults, OutReport)) return false;
    Parent->MarkPackageDirty();
    OutReport = FString::Printf(TEXT("Promoted %s, preserving its complete animation graphs and compiler extensions; merged %d effective class defaults from %s. Not saved."),
        *Parent->GetPathName(), Defaults.Num(), *Child->GetPathName());
    return true;
}

bool UTPSPortLocomotionLibrary::PrepareAnimationMathVerification(UAnimBlueprint* Blueprint)
{
    if (!IsInGameThread() || !Blueprint || !Blueprint->GeneratedClass) return false;
    auto* CDO = Cast<UTPSAnimInstance>(Blueprint->GeneratedClass->GetDefaultObject());
    if (!CDO) return false;
    const FDefaults Defaults = CaptureDefaults(CDO);
    CDO->NativeInitializeAnimation();
    FString Error;
    const bool Restored = RestoreDefaults(CDO, Defaults, Error);
    if (!Restored) UE_LOG(LogTemp, Error, TEXT("Animation verification setup: %s"), *Error);
    return Restored;
}
