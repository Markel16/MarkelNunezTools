// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityLayout.h"
#include "City/CityTraffic.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags TrafficTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	FCityTrafficTiming MakeTiming(const double Green, const double Amber, const double Red)
	{
		FCityTrafficTiming Timing;
		Timing.Green = Green;
		Timing.Amber = Amber;
		Timing.Red = Red;
		return Timing;
	}

	FVector2D GetFacing(const FCityPiece& Piece)
	{
		return FVector2D(FMath::Cos(FMath::DegreesToRadians(Piece.Yaw)), FMath::Sin(FMath::DegreesToRadians(Piece.Yaw)));
	}

	const FCityPiece* FindNearestCrossing(const FCityLayout& Layout, const FVector2D& Position)
	{
		const FCityPiece* Nearest = nullptr;
		for (const FCityPiece& Crossing : Layout.Crossings)
		{
			if (!Nearest || FVector2D::Distance(FVector2D(Crossing.Location), Position) < FVector2D::Distance(FVector2D(Nearest->Location), Position))
			{
				Nearest = &Crossing;
			}
		}
		return Nearest;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityTrafficCycleTest, "MarkelNunezTool.City.TrafficCycle", TrafficTestFlags)
bool FCityTrafficCycleTest::RunTest(const FString& Parameters)
{
	// The default timing, one without amber, one with a long red and one whose red is too short and must be raised.
	const FCityTrafficTiming Timings[] = { MakeTiming(10.0, 3.0, 15.0), MakeTiming(6.0, 0.0, 20.0), MakeTiming(20.0, 4.0, 60.0), MakeTiming(10.0, 3.0, 2.0) };
	constexpr double Step = 0.01;

	for (const FCityTrafficTiming& Timing : Timings)
	{
		const FCityTrafficTiming Safe = Timing.MakeSafe();
		const FString Name = FString::Printf(TEXT("[G %.0f, A %.0f, R %.0f]"), Timing.Green, Timing.Amber, Timing.Red);
		TestTrue(Name + TEXT(" red is never shorter than what was asked"), Safe.Red >= Timing.Red);
		TestTrue(Name + TEXT(" red covers the other flow's green and amber plus two all-red moments"), Safe.Red >= Safe.Green + Safe.Amber + 2.0 * FCityTrafficTiming::MinAllRed - KINDA_SMALL_NUMBER);
		if (Timing.Red >= Timing.Green + Timing.Amber + 2.0 * FCityTrafficTiming::MinAllRed)
		{
			TestTrue(Name + TEXT(" a red that is long enough is kept"), Safe.Red == Timing.Red);
		}

		// Two cycles, starting before zero to cover negative clocks too.
		const double Cycle = Safe.GetCycle();
		const int32 Steps = FMath::RoundToInt32(2.0 * Cycle / Step);
		bool bNeverBothMoving = true;
		bool bRightOrder = true;
		double SecondsIn[2][3] = {};
		double AllRedRun = 0.0;
		double ShortestAllRed = TNumericLimits<double>::Max();
		ECityLightState Previous[2] = { CityTraffic::GetLightState(CityTraffic::GetPhase(Timing, -Cycle), 0), CityTraffic::GetLightState(CityTraffic::GetPhase(Timing, -Cycle), 1) };
		for (int32 Index = 1; Index <= Steps; ++Index)
		{
			const double Time = -Cycle + Index * Step;
			const ECityTrafficPhase Phase = CityTraffic::GetPhase(Timing, Time);
			const ECityLightState States[2] = { CityTraffic::GetLightState(Phase, 0), CityTraffic::GetLightState(Phase, 1) };

			bNeverBothMoving &= States[0] == ECityLightState::Red || States[1] == ECityLightState::Red;

			// Measure each all-red moment between the two flows.
			if (States[0] == ECityLightState::Red && States[1] == ECityLightState::Red)
			{
				AllRedRun += Step;
			}
			else if (AllRedRun > 0.0)
			{
				ShortestAllRed = FMath::Min(ShortestAllRed, AllRedRun);
				AllRedRun = 0.0;
			}

			for (int32 Group = 0; Group < 2; ++Group)
			{
				if (Index > Steps / 2)
				{
					SecondsIn[Group][static_cast<int32>(States[Group])] += Step;
				}

				// Green -> amber -> red -> green (green -> red when there is no amber).
				const ECityLightState From = Previous[Group];
				const ECityLightState To = States[Group];
				if (From != To)
				{
					const bool bAllowed = (From == ECityLightState::Green && To == ECityLightState::Amber)
						|| (From == ECityLightState::Amber && To == ECityLightState::Red)
						|| (From == ECityLightState::Red && To == ECityLightState::Green)
						|| (From == ECityLightState::Green && To == ECityLightState::Red && Safe.Amber <= 0.0);
					bRightOrder &= bAllowed;
				}
				Previous[Group] = To;
			}
		}

		TestTrue(Name + TEXT(" crossing flows are never green or amber at the same time"), bNeverBothMoving);
		TestTrue(Name + TEXT(" every light goes green, amber, red, green"), bRightOrder);
		TestTrue(Name + TEXT(" both flows wait for an all-red moment of at least MinAllRed"), ShortestAllRed >= FCityTrafficTiming::MinAllRed - 2.0 * Step);
		for (int32 Group = 0; Group < 2; ++Group)
		{
			const FString GroupName = Name + FString::Printf(TEXT(" group %d"), Group);
			TestTrue(GroupName + TEXT(" stays green for GreenTime"), FMath::IsNearlyEqual(SecondsIn[Group][static_cast<int32>(ECityLightState::Green)], Safe.Green, 2.0 * Step));
			TestTrue(GroupName + TEXT(" stays amber for AmberTime"), FMath::IsNearlyEqual(SecondsIn[Group][static_cast<int32>(ECityLightState::Amber)], Safe.Amber, 2.0 * Step));
			TestTrue(GroupName + TEXT(" stays red for the safe RedTime"), FMath::IsNearlyEqual(SecondsIn[Group][static_cast<int32>(ECityLightState::Red)], Safe.Red, 2.0 * Step));
		}
	}

	// A crossing's clock is the world time minus its offset, so an offset crossing repeats its neighbour later.
	const FCityTrafficTiming Timing = MakeTiming(10.0, 3.0, 15.0);
	FCityIntersectionController First(Timing, 0.0);
	FCityIntersectionController Second(Timing, 4.0);
	bool bDelayed = true;
	for (double Time = 0.0; Time < 60.0; Time += 0.25)
	{
		First.Update(Time);
		Second.Update(Time + 4.0);
		bDelayed &= First.GetPhase() == Second.GetPhase();
	}
	TestTrue(TEXT("An offset crossing goes through the same phases OffsetSeconds later"), bDelayed);

	FCityIntersectionController Controller(Timing, 0.0);
	TestTrue(TEXT("The first update reports a phase"), Controller.Update(0.0));
	TestFalse(TEXT("No change inside the same phase"), Controller.Update(5.0));
	TestTrue(TEXT("Green turns to amber after GreenTime"), Controller.Update(10.5));
	TestTrue(TEXT("Group 0 shows amber"), Controller.GetLightState(0) == ECityLightState::Amber);
	TestTrue(TEXT("Group 1 still shows red"), Controller.GetLightState(1) == ECityLightState::Red);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityTrafficLightsLayoutTest, "MarkelNunezTool.City.TrafficLights", TrafficTestFlags)
bool FCityTrafficLightsLayoutTest::RunTest(const FString& Parameters)
{
	const FCityParams Params;
	const FCityLayout Layout = CityLayout::Generate(Params, FVector::ZeroVector, 9);

	// Proportion of crossings with lights, the busiest first.
	const TArray<FCityPiece> Controlled = Layout.Crossings.FilterByPredicate([](const FCityPiece& Crossing) { return Crossing.bTrafficLight; });
	TestEqual(TEXT("round(TrafficLightRatio * crossings) crossings get traffic lights"), Controlled.Num(), FMath::RoundToInt32(Params.TrafficLightRatio * Layout.Crossings.Num()));
	const auto MainStreets = [&Params](const FCityPiece& Crossing)
	{
		return int32(CityLayout::IsMajorStreet(Params, Crossing.Col)) + int32(CityLayout::IsMajorStreet(Params, Crossing.Row));
	};
	int32 LeastBusyControlled = 2;
	int32 BusiestWithSigns = 0;
	for (const FCityPiece& Crossing : Layout.Crossings)
	{
		if (Crossing.bTrafficLight)
		{
			LeastBusyControlled = FMath::Min(LeastBusyControlled, MainStreets(Crossing));
		}
		else
		{
			BusiestWithSigns = FMath::Max(BusiestWithSigns, MainStreets(Crossing));
		}
	}
	TestTrue(TEXT("Crossings of main streets get lights before quieter ones"), LeastBusyControlled >= BusiestWithSigns);

	// Placement: on the sidewalk, never on the road, clear of lamps and trees, facing the traffic on its right.
	TestTrue(TEXT("Traffic lights were placed"), Layout.TrafficLights.Num() > 0);
	bool bOnSidewalk = true;
	bool bOffRoad = true;
	bool bClearOfProps = true;
	bool bFacesTraffic = true;
	bool bOnTheRight = true;
	bool bRightGroup = true;
	bool bRightOffset = true;
	TMap<FIntPoint, uint8> GroupsByCrossing;
	for (const FCityPiece& Light : Layout.TrafficLights)
	{
		const FVector2D Position(Light.Location);
		bOnSidewalk &= Layout.Blocks.ContainsByPredicate([&Position](const FCityPiece& Block) { return Block.GetFootprint().IsInside(Position); });

		const FBox2D Footprint = Light.GetFootprint().ExpandBy(-1.0);
		const auto OnIt = [&Footprint](const FCityPiece& Road) { return Road.GetFootprint().Intersect(Footprint); };
		bOffRoad &= !Layout.Streets.ContainsByPredicate(OnIt) && !Layout.Crossings.ContainsByPredicate(OnIt);

		const auto Near = [&Position, &Params](const FCityPiece& Prop) { return FVector2D::Distance(FVector2D(Prop.Location), Position) < Params.SignPropClearance - 1.0; };
		bClearOfProps &= !Layout.Lamps.ContainsByPredicate(Near) && !Layout.Trees.ContainsByPredicate(Near);

		const FCityPiece* Crossing = FindNearestCrossing(Layout, Position);
		const FVector2D Facing = GetFacing(Light);
		const FVector2D ToLight = Position - FVector2D(Crossing->Location);
		bFacesTraffic &= FVector2D::DotProduct(Facing, ToLight) > 0.0;
		const FVector2D Drive = -Facing;
		// On the right; on the left only where the street has no sidewalk on the right (edge of the city).
		const FVector2D Right(Drive.Y, -Drive.X);
		const double Side = FVector2D::DotProduct(ToLight, Right);
		const FVector2D Mirrored = Position - Right * 2.0 * Side;
		const bool bRightHasSidewalk = Layout.Blocks.ContainsByPredicate([&Mirrored](const FCityPiece& Block) { return Block.GetFootprint().IsInside(Mirrored); });
		bOnTheRight &= Side > Params.StreetWidth / 2.0 || (Side < -Params.StreetWidth / 2.0 && !bRightHasSidewalk);

		const bool bControlsX = FMath::Abs(Facing.X) > 0.5;
		bRightGroup &= Crossing->bTrafficLight && Light.LightGroup == (bControlsX ? 0 : 1) && Light.IntersectionCenter.Equals(Crossing->Location);
		bRightOffset &= FMath::IsNearlyEqual(Light.CycleOffset, (Crossing->Col + Crossing->Row) * Params.LightOffset);
		GroupsByCrossing.FindOrAdd(FIntPoint(Crossing->Col, Crossing->Row)) |= 1 << Light.LightGroup;
	}
	TestTrue(TEXT("Every traffic light stands on a sidewalk"), bOnSidewalk);
	TestTrue(TEXT("No traffic light stands on the road"), bOffRoad);
	TestTrue(TEXT("Traffic lights keep clear of lamps and trees"), bClearOfProps);
	TestTrue(TEXT("Traffic lights face the approaching traffic"), bFacesTraffic);
	TestTrue(TEXT("Traffic lights stand on the driver's right unless that side has no sidewalk"), bOnTheRight);
	TestTrue(TEXT("Each light belongs to its crossing and to the group of its street's axis"), bRightGroup);
	TestTrue(TEXT("Each crossing's cycle is delayed (Col + Row) * LightOffset"), bRightOffset);

	bool bBothFlows = GroupsByCrossing.Num() == Controlled.Num();
	for (const TPair<FIntPoint, uint8>& Crossing : GroupsByCrossing)
	{
		bBothFlows &= Crossing.Value == 0b11;
	}
	TestTrue(TEXT("Every crossing with lights has lights for both crossing flows"), bBothFlows);

	// Lights replace stop and yield signs: no crossing has both.
	const bool bNoPrioritySignsAtLights = !Layout.Signs.ContainsByPredicate([&Layout](const FCityPiece& Sign)
	{
		const bool bPriority = Sign.SignType == static_cast<int32>(ECitySignType::Stop) || Sign.SignType == static_cast<int32>(ECitySignType::Yield);
		return bPriority && FindNearestCrossing(Layout, FVector2D(Sign.Location))->bTrafficLight;
	});
	TestTrue(TEXT("No stop or yield sign at a crossing with traffic lights"), bNoPrioritySignsAtLights);
	TestFalse(TEXT("Traffic lights do not overlap signs"), Layout.TrafficLights.ContainsByPredicate([&Layout](const FCityPiece& Light)
	{
		return Layout.Signs.ContainsByPredicate([&Light](const FCityPiece& Sign) { return Light.GetFootprint().ExpandBy(-1.0).Intersect(Sign.GetFootprint()); });
	}));

	// Parameters.
	const auto CountPrioritySigns = [](const FCityLayout& InLayout)
	{
		return InLayout.Signs.FilterByPredicate([](const FCityPiece& Sign)
		{
			return Sign.SignType == static_cast<int32>(ECitySignType::Stop) || Sign.SignType == static_cast<int32>(ECitySignType::Yield);
		}).Num();
	};

	FCityParams NoLights = Params;
	NoLights.TrafficLightRatio = 0.0;
	const FCityLayout NoLightsLayout = CityLayout::Generate(NoLights, FVector::ZeroVector, 9);
	TestEqual(TEXT("TrafficLightRatio 0 places no traffic lights"), NoLightsLayout.TrafficLights.Num(), 0);
	TestTrue(TEXT("Without lights every crossing goes back to signs"), CountPrioritySigns(NoLightsLayout) > CountPrioritySigns(Layout));

	FCityParams AllLights = Params;
	AllLights.TrafficLightRatio = 1.0;
	const FCityLayout AllLightsLayout = CityLayout::Generate(AllLights, FVector::ZeroVector, 9);
	TestEqual(TEXT("TrafficLightRatio 1 leaves no stop or yield signs"), CountPrioritySigns(AllLightsLayout), 0);
	TestTrue(TEXT("TrafficLightRatio 1 places more lights"), AllLightsLayout.TrafficLights.Num() > Layout.TrafficLights.Num());

	FCityParams NoOffset = Params;
	NoOffset.LightOffset = 0.0;
	TestFalse(TEXT("LightOffset 0 makes every crossing run the same clock"), CityLayout::Generate(NoOffset, FVector::ZeroVector, 9).TrafficLights.ContainsByPredicate([](const FCityPiece& Light) { return Light.CycleOffset != 0.0; }));

	FCityParams OtherSeed = Params;
	OtherSeed.MajorStreetEvery = 0;
	const FCityLayout SeedA = CityLayout::Generate(OtherSeed, FVector::ZeroVector, 9);
	const FCityLayout SeedB = CityLayout::Generate(OtherSeed, FVector::ZeroVector, 10);
	const auto ControlledCells = [](const FCityLayout& InLayout)
	{
		TArray<FIntPoint> Cells;
		for (const FCityPiece& Crossing : InLayout.Crossings)
		{
			if (Crossing.bTrafficLight)
			{
				Cells.Add(FIntPoint(Crossing.Col, Crossing.Row));
			}
		}
		return Cells;
	};
	TestTrue(TEXT("The same seed picks the same crossings"), ControlledCells(SeedA) == ControlledCells(CityLayout::Generate(OtherSeed, FVector::ZeroVector, 9)));
	TestTrue(TEXT("Among equal crossings, the seed decides which get lights"), ControlledCells(SeedA) != ControlledCells(SeedB));
	return true;
}

#endif
