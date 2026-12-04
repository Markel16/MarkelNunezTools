// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CityTraffic.generated.h"

// The traffic light cycle, in plain C++ so the tests can check it without a world.
// Each intersection has one group of lights per flow (a street crossing it: two segments that continue each
// other, or a single one). Flows cross each other, so only one of them may move at a time: the groups take turns.

UENUM(BlueprintType)
enum class ECityLightState : uint8
{
	Red,
	Amber,
	Green,
};

// How long, in seconds, one light shows each color, and how many groups take turns at the intersection.
struct MARKELNUNEZTOOL_API FCityTrafficTiming
{
	double Green = 10.0;
	double Amber = 3.0;
	double Red = 15.0;
	int32 Groups = 2;

	// Seconds every group stays red between two turns, so the intersection empties.
	static constexpr double MinAllRed = 1.0;

	// While one group is red, every other group goes through its green and amber, so red can never be shorter
	// than (Groups - 1) * (Green + Amber) + Groups * MinAllRed. Returns a copy with red raised to that if needed,
	// green of at least 1 s, amber of at least 0 s and at least 2 groups.
	FCityTrafficTiming MakeSafe() const;

	// Valid on a safe timing: seconds of each all-red moment, of each phase and of the whole cycle (green + amber + red).
	double GetAllRed() const;
	double GetPhaseDuration(int32 Phase) const;
	double GetCycle() const;
	int32 GetPhaseCount() const { return 3 * Groups; }
};

// The phases of an intersection, in order: for each group, its green, its amber and an all-red moment.
// Phase 3 * G is group G's green, 3 * G + 1 its amber and 3 * G + 2 the all-red that follows.
namespace CityTraffic
{
	// The phase of an intersection whose clock reads LocalTime seconds. Any value works: the cycle repeats forever.
	MARKELNUNEZTOOL_API int32 GetPhase(const FCityTrafficTiming& Timing, double LocalTime);

	// What the lights of a group show during a phase. Only the group the phase belongs to can be green or amber,
	// which is what keeps crossing flows from moving together.
	MARKELNUNEZTOOL_API ECityLightState GetLightState(int32 Phase, int32 Group);
}

// Runs the cycle of one intersection. Its clock is the world time minus the intersection's offset, so every
// intersection runs the same cycle and neighbouring ones follow each other with a fixed delay.
class MARKELNUNEZTOOL_API FCityIntersectionController
{
public:
	FCityIntersectionController() = default;
	FCityIntersectionController(const FCityTrafficTiming& InTiming, double InOffset);

	// Moves the intersection to WorldTime. Returns true when the phase changed.
	bool Update(double WorldTime);

	int32 GetPhase() const { return Phase; }
	ECityLightState GetLightState(const int32 Group) const { return CityTraffic::GetLightState(Phase, Group); }
	const FCityTrafficTiming& GetTiming() const { return Timing; }
	double GetOffset() const { return Offset; }

private:
	FCityTrafficTiming Timing;
	double Offset = 0.0;
	int32 Phase = 0;
	bool bStarted = false;
};
