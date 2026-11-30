// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CityTraffic.generated.h"

// The traffic light cycle, in plain C++ so the tests can check it without a world.
// Each crossing has two groups of lights: group 0 controls the traffic along X and group 1 the traffic along Y.
// Their flows cross, so they must never be allowed to move at the same time.

UENUM(BlueprintType)
enum class ECityLightState : uint8
{
	Red,
	Amber,
	Green,
};

// The phases one crossing goes through, in order. Each phase lets at most one group move, and between the two
// groups there is a moment with both red so the crossing empties before the other flow starts.
UENUM(BlueprintType)
enum class ECityTrafficPhase : uint8
{
	GreenX,
	AmberX,
	AllRedAfterX,
	GreenY,
	AmberY,
	AllRedAfterY,
};

// How long, in seconds, one light shows each color.
struct MARKELNUNEZTOOL_API FCityTrafficTiming
{
	double Green = 10.0;
	double Amber = 3.0;
	double Red = 15.0;

	// Seconds both groups stay red at each change.
	static constexpr double MinAllRed = 1.0;

	// While one group is red, the other one goes through green and amber, so red can never be shorter than
	// Green + Amber + 2 * MinAllRed. Returns a copy with red raised to that if needed, green of at least 1 s
	// and amber of at least 0 s.
	FCityTrafficTiming MakeSafe() const;

	// Valid on a safe timing: seconds of each all-red moment, of each phase and of the whole cycle (green + amber + red).
	double GetAllRed() const;
	double GetPhaseDuration(ECityTrafficPhase Phase) const;
	double GetCycle() const;
};

namespace CityTraffic
{
	// The phase of a crossing whose clock reads LocalTime seconds. Any value works: the cycle repeats forever.
	MARKELNUNEZTOOL_API ECityTrafficPhase GetPhase(const FCityTrafficTiming& Timing, double LocalTime);

	// What the lights of a group show during a phase. Only the group the phase belongs to can be green or amber,
	// which is what keeps crossing flows from being green together.
	MARKELNUNEZTOOL_API ECityLightState GetLightState(ECityTrafficPhase Phase, int32 Group);
}

// Runs the cycle of one crossing. Its clock is the world time minus the crossing's offset, so every crossing
// runs the same cycle and neighbouring ones follow each other with a fixed delay.
class MARKELNUNEZTOOL_API FCityIntersectionController
{
public:
	FCityIntersectionController() = default;
	FCityIntersectionController(const FCityTrafficTiming& InTiming, double InOffset);

	// Moves the crossing to WorldTime. Returns true when the phase changed.
	bool Update(double WorldTime);

	ECityTrafficPhase GetPhase() const { return Phase; }
	ECityLightState GetLightState(const int32 Group) const { return CityTraffic::GetLightState(Phase, Group); }
	const FCityTrafficTiming& GetTiming() const { return Timing; }
	double GetOffset() const { return Offset; }

private:
	FCityTrafficTiming Timing;
	double Offset = 0.0;
	ECityTrafficPhase Phase = ECityTrafficPhase::GreenX;
	bool bStarted = false;
};
