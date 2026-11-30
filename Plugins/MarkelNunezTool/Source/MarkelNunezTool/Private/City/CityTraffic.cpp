// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityTraffic.h"

namespace
{
	constexpr int32 PhaseCount = 6;
}

FCityTrafficTiming FCityTrafficTiming::MakeSafe() const
{
	FCityTrafficTiming Safe;
	Safe.Green = FMath::Max(Green, 1.0);
	Safe.Amber = FMath::Max(Amber, 0.0);
	Safe.Red = FMath::Max(Red, Safe.Green + Safe.Amber + 2.0 * MinAllRed);
	return Safe;
}

double FCityTrafficTiming::GetAllRed() const
{
	return (Red - Green - Amber) / 2.0;
}

double FCityTrafficTiming::GetPhaseDuration(const ECityTrafficPhase Phase) const
{
	switch (Phase)
	{
	case ECityTrafficPhase::GreenX:
	case ECityTrafficPhase::GreenY:
		return Green;
	case ECityTrafficPhase::AmberX:
	case ECityTrafficPhase::AmberY:
		return Amber;
	default:
		return GetAllRed();
	}
}

double FCityTrafficTiming::GetCycle() const
{
	return Green + Amber + Red;
}

ECityTrafficPhase CityTraffic::GetPhase(const FCityTrafficTiming& Timing, const double LocalTime)
{
	const FCityTrafficTiming Safe = Timing.MakeSafe();
	const double Cycle = Safe.GetCycle();
	double TimeInCycle = FMath::Fmod(LocalTime, Cycle);
	if (TimeInCycle < 0.0)
	{
		TimeInCycle += Cycle;
	}

	for (int32 Index = 0; Index < PhaseCount; ++Index)
	{
		const ECityTrafficPhase Phase = static_cast<ECityTrafficPhase>(Index);
		const double Duration = Safe.GetPhaseDuration(Phase);
		if (TimeInCycle < Duration)
		{
			return Phase;
		}
		TimeInCycle -= Duration;
	}
	return ECityTrafficPhase::AllRedAfterY;
}

ECityLightState CityTraffic::GetLightState(const ECityTrafficPhase Phase, const int32 Group)
{
	switch (Phase)
	{
	case ECityTrafficPhase::GreenX:
		return Group == 0 ? ECityLightState::Green : ECityLightState::Red;
	case ECityTrafficPhase::AmberX:
		return Group == 0 ? ECityLightState::Amber : ECityLightState::Red;
	case ECityTrafficPhase::GreenY:
		return Group == 1 ? ECityLightState::Green : ECityLightState::Red;
	case ECityTrafficPhase::AmberY:
		return Group == 1 ? ECityLightState::Amber : ECityLightState::Red;
	default:
		return ECityLightState::Red;
	}
}

FCityIntersectionController::FCityIntersectionController(const FCityTrafficTiming& InTiming, const double InOffset)
	: Timing(InTiming.MakeSafe())
	, Offset(InOffset)
{
}

bool FCityIntersectionController::Update(const double WorldTime)
{
	const ECityTrafficPhase NewPhase = CityTraffic::GetPhase(Timing, WorldTime - Offset);
	const bool bChanged = !bStarted || NewPhase != Phase;
	Phase = NewPhase;
	bStarted = true;
	return bChanged;
}
