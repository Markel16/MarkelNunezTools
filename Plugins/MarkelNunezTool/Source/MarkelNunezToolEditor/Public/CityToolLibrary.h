// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "City/CityStreetLayout.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CityToolLibrary.generated.h"

// Step 11 of the PCG city guide: the tool the level designer uses to generate, clean up and test the city
// without opening the graph. Sizes and heights are in meters; the graph works in cm.
UCLASS()
class MARKELNUNEZTOOLEDITOR_API UCityToolLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Creates PCG_City, its SG_City* subgraphs and the city materials in /MarkelNunezTool/City.
	// Existing graphs are rebuilt in place so the level keeps its references to them.
	UFUNCTION(BlueprintCallable, Category = "Markel Nunez Tools|City")
	static bool BuildCityGraphs();

	// Places (or reuses) the City volume, sends the parameters to PCG_City and regenerates it.
	UFUNCTION(BlueprintCallable, Category = "Markel Nunez Tools|City")
	static bool GenerateCity(
		double CitySizeMeters = 400.0,
		ECityStreetLayout StreetLayout = ECityStreetLayout::Voronoi,
		double Irregularity = 0.7,
		double GeneratorDensity = 2.8,
		double MinAngleDegrees = 40.0,
		double AvenueWidthMeters = 14.0,
		double StreetWidthMeters = 8.0,
		double SidewalkWidthMeters = 3.0,
		double AvenueRatio = 0.3,
		double BuildingDensity = 0.6,
		double BuildingHeightMeters = 30.0,
		double BuildingVariation = 0.5,
		double CenterRadiusMeters = 100.0,
		double PeripheryDensity = 0.3,
		double PeripheryHeightMeters = 9.0,
		double ZoneTransition = 0.5,
		double ParkRatio = 0.15,
		double ParkTreeDensity = 0.6,
		double VegetationScaleVariation = 0.4,
		double ParkingOccupancy = 0.7,
		double ParkingClearanceMeters = 5.0,
		double CarVariation = 0.7,
		bool bStopSigns = true,
		bool bYieldSigns = true,
		bool bDirectionSigns = true,
		bool bSpeedLimitSigns = true,
		double SignDistanceMeters = 4.0,
		double SignSpacingMeters = 30.0,
		double TrafficLightRatio = 0.3,
		double GreenSeconds = 10.0,
		double AmberSeconds = 3.0,
		double RedSeconds = 15.0,
		double LightOffsetSeconds = 2.0,
		int32 Seed = 1234);

	// Removes everything PCG generated and every actor tagged CityGenerated, including the City volume.
	UFUNCTION(BlueprintCallable, Category = "Markel Nunez Tools|City")
	static void CleanupCity();

	// Runs the city algorithm with seed 7 twice and seed 8 once: the first two must match and the third must differ.
	UFUNCTION(BlueprintCallable, Category = "Markel Nunez Tools|City")
	static bool TestDeterminism(FString& Report,
		double CitySizeMeters = 400.0,
		ECityStreetLayout StreetLayout = ECityStreetLayout::Voronoi,
		double Irregularity = 0.7,
		double GeneratorDensity = 2.8,
		double MinAngleDegrees = 40.0,
		double AvenueWidthMeters = 14.0,
		double StreetWidthMeters = 8.0,
		double SidewalkWidthMeters = 3.0,
		double AvenueRatio = 0.3,
		double BuildingDensity = 0.6,
		double BuildingHeightMeters = 30.0,
		double BuildingVariation = 0.5,
		double CenterRadiusMeters = 100.0,
		double PeripheryDensity = 0.3,
		double PeripheryHeightMeters = 9.0,
		double ZoneTransition = 0.5,
		double ParkRatio = 0.15,
		double ParkTreeDensity = 0.6,
		double VegetationScaleVariation = 0.4,
		double ParkingOccupancy = 0.7,
		double ParkingClearanceMeters = 5.0,
		double CarVariation = 0.7,
		bool bStopSigns = true,
		bool bYieldSigns = true,
		bool bDirectionSigns = true,
		bool bSpeedLimitSigns = true,
		double SignDistanceMeters = 4.0,
		double SignSpacingMeters = 30.0,
		double TrafficLightRatio = 0.3,
		double GreenSeconds = 10.0,
		double AmberSeconds = 3.0,
		double RedSeconds = 15.0,
		double LightOffsetSeconds = 2.0);

	// Runs the traffic lights of the generated city for two full cycles without playing: groups the City Traffic
	// Light actors by crossing, steps the same network the game uses every 0.1 s and fails if any crossing ever lets
	// both flows move, or if a direction never gets its green. The lights are left as the game starts them.
	UFUNCTION(BlueprintCallable, Category = "Markel Nunez Tools|City")
	static bool TestTrafficLights(FString& Report);
};
