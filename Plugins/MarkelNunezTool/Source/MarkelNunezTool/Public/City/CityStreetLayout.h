// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CityStreetLayout.generated.h"

// How the street network is drawn.
UENUM(BlueprintType)
enum class ECityStreetLayout : uint8
{
	// Voronoi diagram of generator points: each point gets the area closest to it and the streets run along the
	// borders between areas. Irregularity moves the points away from a regular lattice.
	Voronoi,

	// The city is cut again and again by straight streets until every piece is the size of a block. Irregularity
	// tilts the cuts and moves them off the middle.
	Subdivision,
};
