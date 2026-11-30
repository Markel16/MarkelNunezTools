// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityTrafficSubsystem.h"

#include "City/CityTrafficLight.h"
#include "Engine/World.h"

void FCityTrafficNetwork::AddLight(ACityTrafficLight* Light)
{
	if (!Light)
	{
		return;
	}

	const FIntPoint Key = Light->GetIntersectionKey();
	FIntersection* Intersection = Intersections.Find(Key);
	if (!Intersection)
	{
		Intersection = &Intersections.Add(Key, FIntersection{ FCityIntersectionController(Light->GetTiming(), Light->CycleOffset), {} });
	}
	Intersection->Lights.AddUnique(Light);
}

void FCityTrafficNetwork::RemoveLight(ACityTrafficLight* Light)
{
	if (!Light)
	{
		return;
	}

	const FIntPoint Key = Light->GetIntersectionKey();
	if (FIntersection* Intersection = Intersections.Find(Key))
	{
		Intersection->Lights.Remove(Light);
		if (Intersection->Lights.IsEmpty())
		{
			Intersections.Remove(Key);
		}
	}
}

int32 FCityTrafficNetwork::Update(const double WorldTime)
{
	int32 Conflicts = 0;
	for (TPair<FIntPoint, FIntersection>& Pair : Intersections)
	{
		FIntersection& Intersection = Pair.Value;
		Intersection.Controller.Update(WorldTime);

		// Check what the lights actually show, not only what the controller decided.
		bool bGroupMoving[2] = { false, false };
		for (const TWeakObjectPtr<ACityTrafficLight>& WeakLight : Intersection.Lights)
		{
			ACityTrafficLight* Light = WeakLight.Get();
			if (!Light)
			{
				continue;
			}

			Light->SetLightState(Intersection.Controller.GetLightState(Light->Group));
			if (Light->GetLightState() != ECityLightState::Red && (Light->Group == 0 || Light->Group == 1))
			{
				bGroupMoving[Light->Group] = true;
			}
		}
		Conflicts += (bGroupMoving[0] && bGroupMoving[1]) ? 1 : 0;
	}
	return Conflicts;
}

int32 FCityTrafficNetwork::GetNumLights() const
{
	int32 Count = 0;
	for (const TPair<FIntPoint, FIntersection>& Pair : Intersections)
	{
		Count += Pair.Value.Lights.Num();
	}
	return Count;
}

void UCityTrafficSubsystem::RegisterLight(ACityTrafficLight* Light)
{
	Network.AddLight(Light);
}

void UCityTrafficSubsystem::UnregisterLight(ACityTrafficLight* Light)
{
	Network.RemoveLight(Light);
}

void UCityTrafficSubsystem::Tick(const float DeltaTime)
{
	Super::Tick(DeltaTime);

	const int32 Conflicts = Network.Update(GetWorld()->GetTimeSeconds());
	if (Conflicts > 0 && !bReportedConflict)
	{
		UE_LOG(LogTemp, Error, TEXT("Traffic lights: %d crossings show green to crossing flows at the same time."), Conflicts);
		bReportedConflict = true;
	}
}

TStatId UCityTrafficSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCityTrafficSubsystem, STATGROUP_Tickables);
}

bool UCityTrafficSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}
