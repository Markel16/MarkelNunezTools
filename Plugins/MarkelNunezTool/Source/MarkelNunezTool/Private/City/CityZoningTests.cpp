// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityLayout.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags ZoningTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	int32 CountLotsInZone(const FCityLayout& Layout, const int32 ZoneID)
	{
		return Layout.Lots.FilterByPredicate([ZoneID](const FCityPiece& Lot) { return CityLayout::GetZoneID(Lot.Zone) == ZoneID; }).Num();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityZoningTest, "MarkelNunezTool.City.Zoning", ZoningTestFlags)
bool FCityZoningTest::RunTest(const FString& Parameters)
{
	FCityParams Params;
	Params.BuildingDensity = 0.9;
	Params.BuildingHeight = 4000.0;
	Params.PeripheryDensity = 0.2;
	Params.PeripheryHeight = 900.0;
	Params.CenterRadius = 10000.0;
	Params.ZoneTransition = 0.5;
	const FCityLayout Layout = CityLayout::Generate(Params, FVector(500.0, -300.0, 0.0), 4);
	const FVector2D CityCenter = Layout.Network.GetCenter();

	TestTrue(TEXT("The city has lots in the center and in the periphery"), CountLotsInZone(Layout, 0) > 0 && CountLotsInZone(Layout, 2) > 0);

	// The zone is a gradient: 0 inside the center, 1 outside the transition band, never decreasing outwards.
	const double Width = Params.ZoneTransition * Params.CitySize / 2.0;
	TArray<const FCityPiece*> ByDistance;
	bool bCenterIsZero = true;
	bool bOutsideIsOne = true;
	for (const FCityPiece& Lot : Layout.Lots)
	{
		const double Distance = FVector2D::Distance(FVector2D(Lot.Location), CityCenter);
		bCenterIsZero &= Distance > Params.CenterRadius - Width / 2.0 || Lot.Zone == 0.0;
		bOutsideIsOne &= Distance < Params.CenterRadius + Width / 2.0 || Lot.Zone == 1.0;
		ByDistance.Add(&Lot);
	}
	ByDistance.Sort([&CityCenter](const FCityPiece& A, const FCityPiece& B)
	{
		return FVector2D::Distance(FVector2D(A.Location), CityCenter) < FVector2D::Distance(FVector2D(B.Location), CityCenter);
	});
	bool bMonotonic = true;
	for (int32 Index = 1; Index < ByDistance.Num(); ++Index)
	{
		bMonotonic &= ByDistance[Index]->Zone >= ByDistance[Index - 1]->Zone - 1e-9;
	}
	TestTrue(TEXT("Lots inside CenterRadius minus half the transition are center (Zone 0)"), bCenterIsZero);
	TestTrue(TEXT("Lots beyond the transition are periphery (Zone 1)"), bOutsideIsOne);
	TestTrue(TEXT("The zone grows with the distance to the city center"), bMonotonic);

	// Per-zone rules: the center is built denser and taller than the periphery.
	const auto BuiltShare = [](const FCityLayout& InLayout, const int32 ZoneID)
	{
		const int32 Lots = CountLotsInZone(InLayout, ZoneID);
		const int32 Built = InLayout.Built.FilterByPredicate([ZoneID](const FCityPiece& Lot) { return CityLayout::GetZoneID(Lot.Zone) == ZoneID; }).Num();
		return Lots > 0 ? double(Built) / Lots : 0.0;
	};
	TestTrue(TEXT("A larger share of lots is built in the center than in the periphery"), BuiltShare(Layout, 0) > BuiltShare(Layout, 2) + 0.3);

	const auto AverageHeight = [](const FCityLayout& InLayout, const int32 ZoneID)
	{
		double Sum = 0.0;
		int32 Count = 0;
		for (const FCityPiece& Building : InLayout.Buildings)
		{
			if (CityLayout::GetZoneID(Building.Zone) == ZoneID)
			{
				Sum += Building.Height;
				++Count;
			}
		}
		return Count > 0 ? Sum / Count : 0.0;
	};
	TestTrue(TEXT("Center buildings are taller than periphery buildings"), AverageHeight(Layout, 0) > 2.0 * AverageHeight(Layout, 2));

	bool bHeightsFollowZone = true;
	bool bLookFollowsZone = true;
	TSet<FName> Looks;
	for (const FCityPiece& Building : Layout.Buildings)
	{
		const double Base = CityLayout::GetZoneHeight(Params, Building.Zone);
		const double Spread = 0.75 * Params.BuildingVariation;
		bHeightsFollowZone &= Building.Height >= FMath::Max(Params.MinBuildingHeight, Base * (1.0 - Spread)) - 1.0
			&& Building.Height <= FMath::Max(Params.MinBuildingHeight, Base * (1.0 + Spread)) + 1.0;
		Looks.Add(Building.Look);
		bLookFollowsZone &= !Building.Look.IsNone();
	}
	TestTrue(TEXT("Every building's height is the height of its zone, give or take BuildingVariation"), bHeightsFollowZone);
	TestTrue(TEXT("Buildings take the color of their zone"), bLookFollowsZone && Looks.Num() >= 2);

	// Parameters.
	FCityParams BigCenter = Params;
	BigCenter.CenterRadius = 15000.0;
	TestTrue(TEXT("A larger CenterRadius puts more lots in the center"), CountLotsInZone(CityLayout::Generate(BigCenter, FVector(500.0, -300.0, 0.0), 4), 0) > CountLotsInZone(Layout, 0));

	const auto CountBlended = [](const FCityLayout& InLayout)
	{
		return InLayout.Lots.FilterByPredicate([](const FCityPiece& Lot) { return Lot.Zone > 0.0 && Lot.Zone < 1.0; }).Num();
	};
	FCityParams Sharp = Params;
	Sharp.ZoneTransition = 0.0;
	TestEqual(TEXT("ZoneTransition 0 makes a sharp edge: every lot is center or periphery"), CountBlended(CityLayout::Generate(Sharp, FVector(500.0, -300.0, 0.0), 4)), 0);
	FCityParams Smooth = Params;
	Smooth.ZoneTransition = 1.0;
	TestTrue(TEXT("A higher ZoneTransition blends more lots"), CountBlended(CityLayout::Generate(Smooth, FVector(500.0, -300.0, 0.0), 4)) > CountBlended(Layout));

	FCityParams TallPeriphery = Params;
	TallPeriphery.PeripheryHeight = 2000.0;
	TestTrue(TEXT("PeripheryHeight raises the periphery"), AverageHeight(CityLayout::Generate(TallPeriphery, FVector(500.0, -300.0, 0.0), 4), 2) > AverageHeight(Layout, 2));

	FCityParams DensePeriphery = Params;
	DensePeriphery.PeripheryDensity = 0.8;
	TestTrue(TEXT("PeripheryDensity builds more of the periphery"), BuiltShare(CityLayout::Generate(DensePeriphery, FVector(500.0, -300.0, 0.0), 4), 2) > BuiltShare(Layout, 2));
	return true;
}

#endif
