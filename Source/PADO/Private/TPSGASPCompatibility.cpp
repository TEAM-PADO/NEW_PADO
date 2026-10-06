#include "TPSCharacterBase.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

namespace
{
FString Label(FString Value)
{
    Value.ReplaceInline(TEXT(" "), TEXT(""));
    Value.ReplaceInline(TEXT("_"), TEXT(""));
    return Value.ToLower();
}

FProperty* Field(UStruct* Struct, const TCHAR* Name)
{
    FProperty* Result = nullptr;
    for (TFieldIterator<FProperty> It(Struct); It; ++It)
        if (It->GetName() == Name || It->GetName().StartsWith(FString(Name) + TEXT("_")))
        {
            if (Result) return nullptr;
            Result = *It;
        }
    return Result;
}

struct FSampleWriter
{
    UScriptStruct* Struct;
    TMap<FName, FProperty*> Fields;
    TMap<FName, TMap<FName, uint8>> Enums;

    explicit FSampleWriter(UScriptStruct* InStruct) : Struct(InStruct)
    {
        const TCHAR* Names[] = { TEXT("ActorTransform"), TEXT("Velocity"), TEXT("InputAcceleration"),
            TEXT("CurrentMaxAcceleration"), TEXT("CurrentMaxDeceleration"), TEXT("OrientationIntent"), TEXT("AimingRotation"),
            TEXT("JustLanded"), TEXT("LandVelocity"), TEXT("GroundNormal"), TEXT("GroundLocation"), TEXT("InputState"),
            TEXT("MovementMode"), TEXT("Stance"), TEXT("RotationMode"), TEXT("Gait") };
        for (const TCHAR* Name : Names)
        {
            FProperty* Property = Field(Struct, Name);
            Fields.Add(Name, Property);
            if (const auto* Byte = CastField<FByteProperty>(Property); Byte && Byte->Enum)
                for (int32 Index = 0; Index < Byte->Enum->NumEnums(); ++Index)
                    Enums.FindOrAdd(Name).Add(FName(*Label(Byte->Enum->GetDisplayNameTextByIndex(Index).ToString())), uint8(Byte->Enum->GetValueByIndex(Index)));
        }
        if (const auto* Input = CastField<FStructProperty>(Fields.FindRef(TEXT("InputState"))))
            for (const TCHAR* Name : { TEXT("WantsToWalk"), TEXT("WantsToSprint"), TEXT("WantsToAim"), TEXT("WantsToCrouch"), TEXT("WantsToStrafe") })
                Fields.Add(Name, Field(Input->Struct, Name));
    }

    template<class T> void Value(void* Container, FName Name, const T& Data) const
    {
        const auto* Property = CastField<FStructProperty>(Fields.FindRef(Name));
        if (Property && Property->Struct == TBaseStructure<T>::Get()) *Property->ContainerPtrToValuePtr<T>(Container) = Data;
    }
    void Bool(void* Container, FName Name, bool Data) const
    {
        if (const auto* Property = CastField<FBoolProperty>(Fields.FindRef(Name))) Property->SetPropertyValue_InContainer(Container, Data);
    }
    void Number(void* Container, FName Name, double Data) const
    {
        if (const auto* Property = CastField<FNumericProperty>(Fields.FindRef(Name)); Property && Property->IsFloatingPoint())
            Property->SetFloatingPointPropertyValue(Property->ContainerPtrToValuePtr<void>(Container), Data);
    }
    void Enum(void* Container, FName Name, const TCHAR* Data) const
    {
        const auto* Property = CastField<FByteProperty>(Fields.FindRef(Name));
        const auto* Entries = Enums.Find(Name);
        const auto* Entry = Entries ? Entries->Find(FName(*Label(Data))) : nullptr;
        if (Property && Entry) Property->SetPropertyValue_InContainer(Container, *Entry);
    }
    void Write(void* Output, const FTPSAnimationState& State) const
    {
        Value(Output, TEXT("ActorTransform"), State.ActorTransform);
        Value(Output, TEXT("Velocity"), State.Velocity);
        Value(Output, TEXT("InputAcceleration"), State.Acceleration);
        Number(Output, TEXT("CurrentMaxAcceleration"), State.MaxAcceleration);
        Number(Output, TEXT("CurrentMaxDeceleration"), State.MaxDeceleration);
        Value(Output, TEXT("OrientationIntent"), State.OrientationIntent);
        Value(Output, TEXT("AimingRotation"), State.AimRotation);
        Bool(Output, TEXT("JustLanded"), State.bJustLanded);
        Value(Output, TEXT("LandVelocity"), State.LandVelocity);
        Value(Output, TEXT("GroundNormal"), State.GroundNormal);
        Value(Output, TEXT("GroundLocation"), State.GroundLocation);
        Enum(Output, TEXT("MovementMode"), State.bFalling ? TEXT("InAir") : TEXT("OnGround"));
        Enum(Output, TEXT("Stance"), State.bCrouched ? TEXT("Crouch") : TEXT("Stand"));
        Enum(Output, TEXT("RotationMode"), State.bAiming ? TEXT("Aim") : TEXT("OrientToMovement"));
        Enum(Output, TEXT("Gait"), State.Gait == ETPSGait::Sprint ? TEXT("Sprint") : State.Gait == ETPSGait::Walk ? TEXT("Walk") : TEXT("Run"));
        if (const auto* Input = CastField<FStructProperty>(Fields.FindRef(TEXT("InputState"))))
        {
            void* Address = Input->ContainerPtrToValuePtr<void>(Output);
            Bool(Address, TEXT("WantsToWalk"), State.bWantsToWalk);
            Bool(Address, TEXT("WantsToSprint"), State.bWantsToSprint);
            Bool(Address, TEXT("WantsToAim"), State.bWantsToAim);
            Bool(Address, TEXT("WantsToCrouch"), State.bWantsToCrouch);
            Bool(Address, TEXT("WantsToStrafe"), State.bAiming);
        }
    }
};
}

void ATPSCharacterBase::GetGASPAnimationProperties(int32& OutProperties) const
{
    checkNoEntry(); // The wildcard output is marshalled by the custom thunk.
}

DEFINE_FUNCTION(ATPSCharacterBase::execGetGASPAnimationProperties)
{
    Stack.MostRecentProperty = nullptr;
    Stack.StepCompiledIn<FStructProperty>(nullptr);
    FStructProperty* OutputProperty = CastField<FStructProperty>(Stack.MostRecentProperty);
    void* Output = Stack.MostRecentPropertyAddress;
    P_FINISH;
    if (!OutputProperty || !Output)
    {
        Stack.bArrayContextFailed = true;
        return;
    }
    P_NATIVE_BEGIN;
    P_THIS->WriteGASPAnimationProperties(OutputProperty->Struct, Output);
    P_NATIVE_END;
}

void ATPSCharacterBase::WriteGASPAnimationProperties(UScriptStruct* Schema, void* Output) const
{
    check(IsInGameThread());
    if (!Schema || !Output) return;
    // Game-thread-only interface adapter. Reinstanced UDS schemas get a new weak cache key.
    static TMap<TWeakObjectPtr<UScriptStruct>, TSharedPtr<FSampleWriter>> Writers;
    const TWeakObjectPtr<UScriptStruct> Key(Schema);
    TSharedPtr<FSampleWriter>& Writer = Writers.FindOrAdd(Key);
    if (!Writer) Writer = MakeShared<FSampleWriter>(Schema);
    Schema->ClearScriptStruct(Output);
    Writer->Write(Output, GetAnimationState());
}
