// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityLayout.h"
#include "City/CityTraffic.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags TrafficTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	FCityTrafficTiming MakeTiming(const double Green, const double Amber, const double Red, const int32 Groups)
	{
		FCityTrafficTiming Timing;
		Timing.Green = Green;
		Timing.Amber = Amber;
		Timing.Red = Red;
		Timing.Groups = Groups;
		return Timing;
	}

	FVector2D GetFacing(const FCityPiece& Piece)
	{
		return FVector2D(FMath::Cos(FMath::DegreesToRadians(Piece.Yaw)), FMath::Sin(FMath::DegreesToRadians(Piece.Yaw)));
	}

	int32 FindNode(const FCityNetwork& Network, const FVector& Position)
	{
		for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
		{
			if (FVector2D::Distance(Network.Nodes[Node].Position, FVector2D(Position)) < 1.0)
			{
				return Node;
			}
		}
		return INDEX_NONE;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityTrafficCycleTest, "MarkelNunezTool.City.TrafficCycle", TrafficTestFlags)
bool FCityTrafficCycleTest::RunTest(const FString& Parameters)
{
	// Two and three flows; the default timing, one without amber, one with a long red and one whose red is too short.
	const FCityTrafficTiming Timings[] = {
		MakeTiming(10.0, 3.0, 15.0, 2), MakeTiming(6.0, 0.0, 20.0, 2), MakeTiming(20.0, 4.0, 60.0, 2), MakeTiming(10.0, 3.0, 2.0, 2),
		MakeTiming(10.0, 3.0, 15.0, 3), MakeTiming(8.0, 2.0, 40.0, 3), MakeTiming(10.0, 3.0, 30.0, 4) };
	constexpr double Step = 0.01;

	for (const FCityTrafficTiming& Timing : Timings)
	{
		const FCityTrafficTiming Safe = Timing.MakeSafe();
		const int32 Groups = Safe.Groups;
		const FString Name = FString::Printf(TEXT("[%d flows, G %.0f, A %.0f, R %.0f]"), Groups, Timing.Green, Timing.Amber, Timing.Red);
		TestTrue(Name + TEXT(" red is never shorter than what was asked"), Safe.Red >= Timing.Red);
		TestTrue(Name + TEXT(" red covers every other flow's green and amber plus the all-red moments"),
			Safe.Red >= (Groups - 1) * (Safe.Green + Safe.Amber) + Groups * FCityTrafficTiming::MinAllRed - UE_KINDA_SMALL_NUMBER);
		if (Timing.Red >= (Groups - 1) * (Timing.Green + Timing.Amber) + Groups * FCityTrafficTiming::MinAllRed)
		{
			TestTrue(Name + TEXT(" a red that is long enough is kept"), Safe.Red == Timing.Red);
		}

		// Two cycles, starting before zero to cover negative clocks too.
		const double Cycle = Safe.GetCycle();
		const int32 Steps = FMath::RoundToInt32(2.0 * Cycle / Step);
		bool bNeverTwoMoving = true;
		bool bRightOrder = true;
		TArray<TArray<double>> SecondsIn;
		SecondsIn.SetNum(Groups);
		TArray<ECityLightState> Previous;
		for (int32 Group = 0; Group < Groups; ++Group)
		{
			SecondsIn[Group].Init(0.0, 3);
			Previous.Add(CityTraffic::GetLightState(CityTraffic::GetPhase(Timing, -Cycle), Group));
		}
		double AllRedRun = 0.0;
		double ShortestAllRed = TNumericLimits<double>::Max();

		for (int32 Index = 1; Index <= Steps; ++Index)
		{
			const int32 Phase = CityTraffic::GetPhase(Timing, -Cycle + Index * Step);
			int32 Moving = 0;
			for (int32 Group = 0; Group < Groups; ++Group)
			{
				const ECityLightState State = CityTraffic::GetLightState(Phase, Group);
				Moving += State != ECityLightState::Red ? 1 : 0;
				if (Index > Steps / 2)
				{
					SecondsIn[Group][static_cast<int32>(State)] += Step;
				}

				// Green -> amber -> red -> green (green -> red when there is no amber).
				const ECityLightState From = Previous[Group];
				if (From != State)
				{
					bRightOrder &= (From == ECityLightState::Green && State == ECityLightState::Amber)
						|| (From == ECityLightState::Amber && State == ECityLightState::Red)
						|| (From == ECityLightState::Red && State == ECityLightState::Green)
						|| (From == ECityLightState::Green && State == ECityLightState::Red && Safe.Amber <= 0.0);
				}
				Previous[Group] = State;
			}
			bNeverTwoMoving &= Moving <= 1;

			if (Moving == 0)
			{
				AllRedRun += Step;
			}
			else if (AllRedRun > 0.0)
			{
				ShortestAllRed = FMath::Min(ShortestAllRed, AllRedRun);
				AllRedRun = 0.0;
			}
		}

		TestTrue(Name + TEXT(" crossing flows are never green or amber at the same time"), bNeverTwoMoving);
		TestTrue(Name + TEXT(" every light goes green, amber, red, green"), bRightOrder);
		TestTrue(Name + TEXT(" flows wait for an all-red moment of at least MinAllRed"), ShortestAllRed >= FCityTrafficTiming::MinAllRed - 2.0 * Step);
		for (int32 Group = 0; Group < Groups; ++Group)
		{
			const FString GroupName = Name + FString::Printf(TEXT(" group %d"), Group);
			TestTrue(GroupName + TEXT(" stays green for GreenTime"), FMath::IsNearlyEqual(SecondsIn[Group][static_cast<int32>(ECityLightState::Green)], Safe.Green, 2.0 * Step));
			TestTrue(GroupName + TEXT(" stays amber for AmberTime"), FMath::IsNearlyEqual(SecondsIn[Group][static_cast<int32>(ECityLightState::Amber)], Safe.Amber, 2.0 * Step));
			TestTrue(GroupName + TEXT(" stays red for the safe RedTime"), FMath::IsNearlyEqual(SecondsIn[Group][static_cast<int32>(ECityLightState::Red)], Safe.Red, 2.0 * Step));
		}
	}

	// An intersection's clock is the world time minus its offset, so an offset intersection repeats its neighbour later.
	const FCityTrafficTiming Timing = MakeTiming(10.0, 3.0, 15.0, 2);
	FCityIntersectionController First(Timing, 0.0);
	FCityIntersectionController Second(Timing, 4.0);
	bool bDelayed = true;
	for (double Time = 0.0; Time < 60.0; Time += 0.25)
	{
		First.Update(Time);
		Second.Update(Time + 4.0);
		bDelayed &= First.GetPhase() == Second.GetPhase();
	}
	TestTrue(TEXT("An offset intersection goes through the same phases OffsetSeconds later"), bDelayed);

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
	for (const ECityStreetLayout Algorithm : { ECityStreetLayout::Voronoi, ECityStreetLayout::Subdivision })
	{
		const FString Name = Algorithm == ECityStreetLayout::Voronoi ? TEXT("[Voronoi] ") : TEXT("[Subdivision] ");
		FCityParams Params;
		Params.StreetLayout = Algorithm;
		const FCityLayout Layout = CityLayout::Generate(Params, FVector::ZeroVector, 9);
		const FCityNetwork& Network = Layout.Network;

		// Proportion of intersections (three or more streets) with lights, the busiest first.
		int32 Intersections = 0;
		int32 Controlled = 0;
		int32 LeastMainControlled = TNumericLimits<int32>::Max();
		int32 MostMainWithSigns = 0;
		bool bNoLightsAtBends = true;
		for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
		{
			if (Network.Nodes[Node].Edges.Num() < 3)
			{
				bNoLightsAtBends &= !Layout.Crossings[Node].bTrafficLight;
				continue;
			}
			++Intersections;
			int32 MainStreets = 0;
			for (const int32 Edge : Network.Nodes[Node].Edges)
			{
				MainStreets += Network.Edges[Edge].bMajor ? 1 : 0;
			}
			if (Layout.Crossings[Node].bTrafficLight)
			{
				++Controlled;
				LeastMainControlled = FMath::Min(LeastMainControlled, MainStreets);
			}
			else
			{
				MostMainWithSigns = FMath::Max(MostMainWithSigns, MainStreets);
			}
		}
		TestTrue(Name + TEXT("Bends and corners never get traffic lights"), bNoLightsAtBends);
		TestEqual(Name + TEXT("round(TrafficLightRatio * intersections) intersections get traffic lights"), Controlled, FMath::RoundToInt32(Params.TrafficLightRatio * Intersections));
		TestTrue(Name + TEXT("Intersections of main streets get lights before quieter ones"), LeastMainControlled >= MostMainWithSigns);

		// Placement: on the sidewalk, never on the road, clear of lamps and trees, facing the traffic on its right.
		TestTrue(Name + TEXT("Traffic lights were placed"), Layout.TrafficLights.Num() > 0);
		const TArray<CityGeometry::FPolygon> Road = CityLayout::GetRoadPolygons(Params, Network);
		bool bOnSidewalk = true;
		bool bOffRoad = true;
		bool bClearOfProps = true;
		bool bFacesTraffic = true;
		bool bOnTheRight = true;
		bool bRightGroup = true;
		bool bRightOffset = true;
		TMap<int32, TSet<int32>> GroupsByNode;
		TMap<int32, double> OffsetByNode;
		for (const FCityPiece& Light : Layout.TrafficLights)
		{
			const FVector2D Position(Light.Location);
			bOnSidewalk &= Layout.BlockShapes.ContainsByPredicate([&Position](const FCityBlockShape& Shape) { return CityGeometry::Contains(Shape.Curb, Position); });
			const CityGeometry::FPolygon Outline = Light.GetFootprintPolygon();
			bOffRoad &= !Road.ContainsByPredicate([&Outline](const CityGeometry::FPolygon& Piece) { return CityGeometry::Overlap(Piece, Outline); });
			const auto Near = [&Position, &Params](const FCityPiece& Prop)
			{
				const FVector2D Delta = FVector2D(Prop.Location) - Position;
				return FMath::Abs(Delta.X) < Params.SignPropClearance - 1.0 && FMath::Abs(Delta.Y) < Params.SignPropClearance - 1.0;
			};
			bClearOfProps &= !Layout.Lamps.ContainsByPredicate(Near) && !Layout.Trees.ContainsByPredicate(Near);

			// The intersection and the street the light belongs to.
			const int32 Node = FindNode(Network, Light.IntersectionCenter);
			if (Node == INDEX_NONE)
			{
				bRightGroup = false;
				continue;
			}
			const FVector2D Facing = GetFacing(Light);
			int32 Edge = INDEX_NONE;
			for (const int32 Candidate : Network.Nodes[Node].Edges)
			{
				if (FVector2D::DotProduct(Network.Direction(Candidate, Node), Facing) > 0.999)
				{
					Edge = Candidate;
				}
			}
			bFacesTraffic &= Edge != INDEX_NONE;
			if (Edge == INDEX_NONE)
			{
				continue;
			}

			// On the right; on the left only where the street has no sidewalk on the right (edge of the city).
			const FVector2D Drive = -Facing;
			const FVector2D Right(Drive.Y, -Drive.X);
			const double Side = FVector2D::DotProduct(Position - Network.Nodes[Node].Position, Right);
			const FVector2D Mirrored = Position - Right * 2.0 * Side;
			const bool bRightHasSidewalk = Layout.BlockShapes.ContainsByPredicate([&Mirrored](const FCityBlockShape& Shape) { return CityGeometry::Contains(Shape.Curb, Mirrored); });
			bOnTheRight &= Side > Network.HalfWidth(Edge) || (Side < -Network.HalfWidth(Edge) && !bRightHasSidewalk);

			TMap<int32, int32> FlowOfEdge;
			const TArray<int32> Flows = CityLayout::GetFlows(Network, Node, &FlowOfEdge);
			bRightGroup &= Layout.Crossings[Node].bTrafficLight && Light.LightGroup == FlowOfEdge.FindRef(Edge) && Light.GroupCount == Flows.Num();
			const double Hops = Light.CycleOffset / Params.LightOffset;
			bRightOffset &= Hops >= 0.0 && FMath::IsNearlyEqual(Hops, FMath::RoundToDouble(Hops), 1e-6);
			GroupsByNode.FindOrAdd(Node).Add(Light.LightGroup);
			OffsetByNode.Add(Node, Light.CycleOffset);
		}
		TestTrue(Name + TEXT("Every traffic light stands on a sidewalk"), bOnSidewalk);
		TestTrue(Name + TEXT("No traffic light stands on the road"), bOffRoad);
		TestTrue(Name + TEXT("Traffic lights keep clear of lamps and trees"), bClearOfProps);
		TestTrue(Name + TEXT("Traffic lights face the approaching traffic along their street"), bFacesTraffic);
		TestTrue(Name + TEXT("Traffic lights stand on the driver's right unless that side has no sidewalk"), bOnTheRight);
		TestTrue(Name + TEXT("Each light belongs to its intersection and to the flow of its street"), bRightGroup);
		TestTrue(Name + TEXT("Each intersection's cycle is delayed a whole number of LightOffset"), bRightOffset);

		// Neighbouring intersections are at most one LightOffset apart: the green wave.
		bool bWave = true;
		for (const FCityNetwork::FEdge& Edge : Network.Edges)
		{
			const double* A = OffsetByNode.Find(Edge.A);
			const double* B = OffsetByNode.Find(Edge.B);
			bWave &= !A || !B || FMath::Abs(*A - *B) <= Params.LightOffset + 1e-6;
		}
		TestTrue(Name + TEXT("Neighbouring intersections are at most LightOffset apart"), bWave);

		bool bEveryFlow = GroupsByNode.Num() == Controlled;
		for (const TPair<int32, TSet<int32>>& Pair : GroupsByNode)
		{
			bEveryFlow &= Pair.Value.Num() == CityLayout::GetFlows(Network, Pair.Key).Num();
		}
		TestTrue(Name + TEXT("Every intersection with lights has lights for all of its flows"), bEveryFlow);

		TestFalse(Name + TEXT("Traffic lights do not overlap signs"), Layout.TrafficLights.ContainsByPredicate([&Layout](const FCityPiece& Light)
		{
			const CityGeometry::FPolygon Outline = Light.GetFootprintPolygon();
			return Layout.Signs.ContainsByPredicate([&Outline](const FCityPiece& Sign) { return CityGeometry::Overlap(Outline, Sign.GetFootprintPolygon()); });
		}));

		// Parameters. Lights replace stop and yield signs: with every intersection controlled there are none left.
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
		TestEqual(Name + TEXT("TrafficLightRatio 0 places no traffic lights"), NoLightsLayout.TrafficLights.Num(), 0);
		TestTrue(Name + TEXT("Without lights every intersection goes back to signs"), CountPrioritySigns(NoLightsLayout) > CountPrioritySigns(Layout));

		FCityParams AllLights = Params;
		AllLights.TrafficLightRatio = 1.0;
		const FCityLayout AllLightsLayout = CityLayout::Generate(AllLights, FVector::ZeroVector, 9);
		TestEqual(Name + TEXT("TrafficLightRatio 1 leaves no stop or yield signs"), CountPrioritySigns(AllLightsLayout), 0);
		TestTrue(Name + TEXT("TrafficLightRatio 1 places more lights"), AllLightsLayout.TrafficLights.Num() > Layout.TrafficLights.Num());

		FCityParams NoOffset = Params;
		NoOffset.LightOffset = 0.0;
		TestFalse(Name + TEXT("LightOffset 0 makes every intersection run the same clock"), CityLayout::Generate(NoOffset, FVector::ZeroVector, 9).TrafficLights.ContainsByPredicate([](const FCityPiece& Light) { return Light.CycleOffset != 0.0; }));
	}
	return true;
}

#endif
