// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "City/CityTraffic.h"
#include "Subsystems/WorldSubsystem.h"
#include "CityTrafficSubsystem.generated.h"

class ACityTrafficLight;

// Every crossing with traffic lights and the lights it controls. The subsystem runs it during the game and the
// editor tool runs it to test the lights of a generated city without playing.
class MARKELNUNEZTOOL_API FCityTrafficNetwork
{
public:
	// Adds the light to the crossing at its IntersectionCenter; the first light of a crossing sets its timing and offset.
	void AddLight(ACityTrafficLight* Light);
	void RemoveLight(ACityTrafficLight* Light);

	// Moves every crossing to WorldTime and gives each light the state of its group.
	// Returns how many crossings have lights of two or more groups showing green or amber at once. It must always be 0.
	int32 Update(double WorldTime);

	int32 GetNumIntersections() const { return Intersections.Num(); }
	int32 GetNumLights() const;

private:
	struct FIntersection
	{
		FCityIntersectionController Controller;
		TArray<TWeakObjectPtr<ACityTrafficLight>> Lights;
	};

	TMap<FIntPoint, FIntersection> Intersections;
};

// Runs the traffic lights while the game plays: lights register in BeginPlay and every frame each crossing moves
// to the current world time and updates its lights.
UCLASS()
class MARKELNUNEZTOOL_API UCityTrafficSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	void RegisterLight(ACityTrafficLight* Light);
	void UnregisterLight(ACityTrafficLight* Light);

	UFUNCTION(BlueprintPure, Category = "City|Traffic")
	int32 GetNumIntersections() const { return Network.GetNumIntersections(); }

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	FCityTrafficNetwork Network;
	bool bReportedConflict = false;
};
