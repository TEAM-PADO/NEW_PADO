#pragma once

#include "CoreMinimal.h"

/** Shared positive-quantity bounds for dialogs and inline trade controls. Zero maximum means unavailable. */
struct FPDQuantityRange
{
	int32 Min;
	int32 Max;
	explicit FPDQuantityRange(int32 InMax, int32 InMin = 1) : Min(FMath::Max(1, InMin)), Max(InMax) {}
	bool IsAvailable() const { return Max >= Min; }
	bool HasChoice() const { return Max > Min; }
	bool Contains(int32 Value) const { return IsAvailable() && Value >= Min && Value <= Max; }
	int32 Clamp(int64 Value) const { return IsAvailable() ? int32(FMath::Clamp<int64>(Value, Min, Max)) : INDEX_NONE; }
	int32 Step(int32 Value, int32 Delta) const { return Clamp(int64(Value) + Delta); }
	TOptional<int32> Read(const FString& Text) const
	{
		if (Text.IsEmpty() || !IsAvailable()) return {};
		int64 Value = 0;
		for (TCHAR C : Text)
		{
			if (C < TEXT('0') || C > TEXT('9')) return {};
			Value = FMath::Min<int64>(MAX_int32, Value * 10 + C - TEXT('0'));
		}
		return Clamp(Value);
	}
	static FString Digits(const FString& Text)
	{
		FString Result;
		for (TCHAR C : Text) if (C >= TEXT('0') && C <= TEXT('9')) Result.AppendChar(C);
		return Result;
	}
};
