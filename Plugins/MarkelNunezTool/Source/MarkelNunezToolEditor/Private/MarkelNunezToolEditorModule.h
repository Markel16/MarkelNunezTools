// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "City/CityStreetLayout.h"

class SDockTab;
class FSpawnTabArgs;
class UTexture2D;

class FMarkelNunezToolEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TSharedRef<SDockTab> OnSpawnPerlinTab(const FSpawnTabArgs& Args);
	void RegeneratePerlin();
	int32 GenerateCubesActors();
	int32 GenerateCubesISM();
	void SpawnOscillator();
	class UInstancedStaticMeshComponent* GetOrCreateISM(FName ComponentName, class UStaticMesh* Mesh);

	int32 Width = 256;
	int32 Height = 256;
	float Scale = 0.05f;
	int32 Seed = 0;
	float Threshold = 0.6f;
	float SphereThreshold = 0.75f;
	float Spacing = 120.0f;
	int32 NumGeneratedCubes = 0;
	FSoftObjectPath CubeTreeMesh;
	FSoftObjectPath SphereTreeMesh;

	TStrongObjectPtr<UTexture2D> PerlinTexture;
	FSlateBrush PerlinBrush;

	static const FName PerlinTabName;

	// City Generator tab (CityToolTab.cpp). Sizes and heights in meters.
	TSharedRef<SDockTab> OnSpawnCityTab(const FSpawnTabArgs& Args);

	double CitySizeMeters = 400.0;
	ECityStreetLayout StreetLayout = ECityStreetLayout::Voronoi;
	double Irregularity = 0.7;
	double GeneratorDensity = 2.8;
	double MinAngleDegrees = 40.0;
	double AvenueWidthMeters = 14.0;
	double StreetWidthMeters = 8.0;
	double SidewalkWidthMeters = 3.0;
	double AvenueRatio = 0.3;
	double BuildingDensity = 0.6;
	double BuildingHeightMeters = 30.0;
	double BuildingVariation = 0.5;
	double CenterRadiusMeters = 100.0;
	double PeripheryDensity = 0.3;
	double PeripheryHeightMeters = 9.0;
	double ZoneTransition = 0.5;
	double ParkRatio = 0.15;
	double ParkTreeDensity = 0.6;
	double VegetationScaleVariation = 0.4;
	double ParkingOccupancy = 0.7;
	double ParkingClearanceMeters = 5.0;
	double CarVariation = 0.7;
	bool bStopSigns = true;
	bool bYieldSigns = true;
	bool bDirectionSigns = true;
	bool bSpeedLimitSigns = true;
	double SignDistanceMeters = 4.0;
	double SignSpacingMeters = 30.0;
	double TrafficLightRatio = 0.3;
	double GreenSeconds = 10.0;
	double AmberSeconds = 3.0;
	double RedSeconds = 15.0;
	double LightOffsetSeconds = 2.0;
	int32 CitySeed = 1234;
	FText CityStatus;

	static const FName CityTabName;
};
