// Copyright PADO. All Rights Reserved.

#include "Settings/PDDisplayResolution.h"

#include "Algo/BinarySearch.h"
#include "DynamicRHI.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/KismetSystemLibrary.h"

namespace PDDisplayResolution
{
	constexpr int32 AspectWidth = 16;
	constexpr int32 AspectHeight = 9;
	const FIntPoint Fallback(1280, 720);
	constexpr auto HigherResolution = [](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X > B.X : A.Y > B.Y;
	};

	bool Is16By9(const FIntPoint Resolution)
	{
		// Include common modes whose width is rounded to a whole pixel, such as 1366x768.
		return Resolution.X > 0 && Resolution.Y > 0
			&& FMath::Abs(int64(Resolution.X) * AspectHeight - int64(Resolution.Y) * AspectWidth) <= AspectHeight;
	}

	FIntPoint FitViewport(const FIntPoint Bounds)
	{
		if (Is16By9(Bounds)) return Bounds;
		const int32 Units = FMath::Max(0, FMath::Min(Bounds.X / AspectWidth, Bounds.Y / AspectHeight));
		return FIntPoint(Units * AspectWidth, Units * AspectHeight);
	}

	TArray<FIntPoint> GetOptions(const EWindowMode::Type Mode, const FIntPoint Desktop, const int32 MonitorIndex)
	{
		const FIntPoint FittedDesktop = FitViewport(Desktop);
		if (Mode == EWindowMode::WindowedFullscreen)
		{
			return {FittedDesktop == FIntPoint::ZeroValue ? Fallback : FittedDesktop};
		}

		TArray<FIntPoint> PlatformResolutions;
		if (Mode == EWindowMode::Fullscreen)
		{
			if (GDynamicRHI && FSlateApplication::IsInitialized())
			{
				const auto& Monitors = FSlateApplication::Get().GetCachedDisplayMetricsByRef().MonitorInfo;
				const FMonitorInfo* Monitor = Monitors.IsValidIndex(MonitorIndex) ? &Monitors[MonitorIndex]
					: Monitors.FindByPredicate([](const FMonitorInfo& Info) { return Info.bIsPrimary; });
				FScreenResolutionArray Resolutions;
				if (Monitor && RHIGetAvailableResolutionsForDisplay(Resolutions, true, Monitor->NativeHandle))
				{
					for (const FScreenResolutionRHI& Entry : Resolutions) PlatformResolutions.Emplace(Entry.Width, Entry.Height);
				}
				else
				{
					UKismetSystemLibrary::GetSupportedFullscreenResolutions(PlatformResolutions);
				}
			}
		}
		else
		{
			UKismetSystemLibrary::GetConvenientWindowedResolutions(PlatformResolutions);
		}

		TArray<FIntPoint> Options;
		for (const FIntPoint& Resolution : PlatformResolutions)
		{
			if (Is16By9(Resolution) && (Mode == EWindowMode::Fullscreen || FittedDesktop == FIntPoint::ZeroValue
				|| (Resolution.X <= Desktop.X && Resolution.Y <= Desktop.Y)))
			{
				Options.AddUnique(Resolution);
			}
		}
		if (Mode == EWindowMode::Fullscreen)
		{
			const int32 MinHeight = UKismetSystemLibrary::GetMinYResolutionForUI();
			if (Options.ContainsByPredicate([MinHeight](const FIntPoint& Option) { return Option.Y >= MinHeight; }))
			{
				Options.RemoveAll([MinHeight](const FIntPoint& Option) { return Option.Y < MinHeight; });
			}
		}
		Options.Sort(HigherResolution);
		return Options;
	}

	FIntPoint Resolve(const EWindowMode::Type Mode, FIntPoint Requested, const FIntPoint Desktop, const TConstArrayView<FIntPoint> Options)
	{
		if (Mode == EWindowMode::WindowedFullscreen)
		{
			const FIntPoint FittedDesktop = FitViewport(Desktop);
			return FittedDesktop == FIntPoint::ZeroValue ? Fallback : FittedDesktop;
		}

		if (Requested.X <= 0 || Requested.Y <= 0)
		{
			Requested = Desktop.X > 0 && Desktop.Y > 0 ? Desktop : Fallback;
		}
		if (Mode == EWindowMode::Fullscreen && !Options.IsEmpty())
		{
			for (const FIntPoint& Option : Options)
			{
				if (Option.X <= Requested.X && Option.Y <= Requested.Y) return Option;
			}
			return Options.Last();
		}
		if (Desktop.X > 0 && Desktop.Y > 0)
		{
			Requested = FIntPoint(FMath::Min(Requested.X, Desktop.X), FMath::Min(Requested.Y, Desktop.Y));
		}
		const FIntPoint Fitted = FitViewport(Requested);
		return Fitted == FIntPoint::ZeroValue ? Fallback : Fitted;
	}

	FSelection BuildSelection(const EWindowMode::Type Mode, const FIntPoint Requested, const FIntPoint Desktop, const int32 MonitorIndex)
	{
		TArray<FIntPoint> Options = GetOptions(Mode, Desktop, MonitorIndex);
		const FIntPoint Resolution = Resolve(Mode, Requested, Desktop, Options);
		const int32 Index = Algo::LowerBound(Options, Resolution, HigherResolution);
		if (!Options.IsValidIndex(Index) || Options[Index] != Resolution) Options.Insert(Resolution, Index);
		return {Resolution, MoveTemp(Options)};
	}
}
