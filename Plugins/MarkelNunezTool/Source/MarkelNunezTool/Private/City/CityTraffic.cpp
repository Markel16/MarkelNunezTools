// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityTraffic.h"

FCityTrafficTiming FCityTrafficTiming::MakeSafe() const
{
	FCityTrafficTiming Safe;
	Safe.Groups = FMath::Max(Groups, 2);
	Safe.Green = FMath::Max(Green, 1.0);
	Safe.Amber = FMath::Max(Amber, 0.0);
	Safe.Red = FMath::Max(Red, (Safe.Groups - 1) * (Safe.Green + Safe.Amber) + Safe.Groups * MinAllRed);
	return Safe;
}

double FCityTrafficTiming::GetAllRed() const
{
	return (Red - (Groups - 1) * (Green + Amber)) / Groups;
}

double FCityTrafficTiming::GetPhaseDuration(const int32 Phase) const
{
	switch (Phase % 3)
	{
	case 0:
		return Green;
	case 1:
		return Amber;
	default:
		return GetAllRed();
	}
}

double FCityTrafficTiming::GetCycle() const
{
	return Green + Amber + Red;
}

int32 CityTraffic::GetPhase(const FCityTrafficTiming& Timing, const double LocalTime)
{
	const FCityTrafficTiming Safe = Timing.MakeSafe();
	const double Cycle = Safe.GetCycle();
	double TimeInCycle = FMath::Fmod(LocalTime, Cycle);
	if (TimeInCycle < 0.0)
	{
		TimeInCycle += Cycle;
	}

	for (int32 Phase = 0; Phase < Safe.GetPhaseCount(); ++Phase)
	{
		const double Duration = Safe.GetPhaseDuration(Phase);
		if (TimeInCycle < Duration)
		{
			return Phase;
		}
		TimeInCycle -= Duration;
	}
	return Safe.GetPhaseCount() - 1;
}

ECityLightState CityTraffic::GetLightState(const int32 Phase, const int32 Group)
{
	if (Group < 0 || Phase / 3 != Group)
	{
		return ECityLightState::Red;
	}
	switch (Phase % 3)
	{
	case 0:
		return ECityLightState::Green;
	case 1:
		return ECityLightState::Amber;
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
	const int32 NewPhase = CityTraffic::GetPhase(Timing, WorldTime - Offset);
	const bool bChanged = !bStarted || NewPhase != Phase;
	Phase = NewPhase;
	bStarted = true;
	return bChanged;
}
