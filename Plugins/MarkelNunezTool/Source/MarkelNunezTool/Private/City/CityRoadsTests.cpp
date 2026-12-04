// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityLayout.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags RoadsTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	int32 CountAvenues(const FCityNetwork& Network)
	{
		return Network.Edges.FilterByPredicate([](const FCityNetwork::FEdge& Edge) { return Edge.bMajor; }).Num();
	}

	double CurbArea(const FCityLayout& Layout)
	{
		double Area = 0.0;
		for (const FCityBlockShape& Shape : Layout.BlockShapes)
		{
			Area += CityGeometry::SignedArea(Shape.Curb);
		}
		return Area;
	}

	bool InsideAnyCurb(const FCityLayout& Layout, const FVector2D& Point)
	{
		return Layout.BlockShapes.ContainsByPredicate([&Point](const FCityBlockShape& Shape) { return CityGeometry::Contains(Shape.Curb, Point); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityRoadsTest, "MarkelNunezTool.City.Roads", RoadsTestFlags)
bool FCityRoadsTest::RunTest(const FString& Parameters)
{
	for (const ECityStreetLayout Algorithm : { ECityStreetLayout::Voronoi, ECityStreetLayout::Subdivision })
	{
		const FString Name = Algorithm == ECityStreetLayout::Voronoi ? TEXT("[Voronoi] ") : TEXT("[Subdivision] ");
		FCityParams Params;
		Params.StreetLayout = Algorithm;
		const FCityLayout Layout = CityLayout::Generate(Params, FVector::ZeroVector, 6);
		const FCityNetwork& Network = Layout.Network;

		// Two kinds of street, each with its own width, and the avenues are whole continuous streets.
		TestTrue(Name + TEXT("There are avenues and secondary streets"), CountAvenues(Network) > 0 && CountAvenues(Network) < Network.Edges.Num());
		bool bRightWidths = true;
		TMap<int32, bool> AvenueByStroke;
		bool bWholeStreets = true;
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			const FCityNetwork::FEdge& Data = Network.Edges[Edge];
			bRightWidths &= FMath::IsNearlyEqual(Data.Width, Data.bMajor ? Params.AvenueWidth : Params.StreetWidth, 0.5);
			if (const bool* Known = AvenueByStroke.Find(Data.Stroke))
			{
				bWholeStreets &= *Known == Data.bMajor;
			}
			AvenueByStroke.Add(Data.Stroke, Data.bMajor);
		}
		TestTrue(Name + TEXT("Avenues are AvenueWidth wide and secondary streets StreetWidth"), bRightWidths);
		TestTrue(Name + TEXT("A street is an avenue along its whole length"), bWholeStreets);
		bool bPiecesWide = true;
		for (int32 Edge = 0; Edge < Layout.Streets.Num(); ++Edge)
		{
			bPiecesWide &= FMath::IsNearlyEqual(Layout.Streets[Edge].Scale.Y * 100.0, Network.Edges[Edge].Width, 0.5);
		}
		TestTrue(Name + TEXT("Each street box is as wide as its street"), bPiecesWide);

		// The sidewalk starts right at the edge of each carriageway, wide or narrow: just outside the road there is
		// curb (when a block is on that side), just inside there is not.
		bool bCurbAtRoadEdge = true;
		bool bSidewalkWide = true;
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			const FVector2D Axis = Network.Direction(Edge, Network.Edges[Edge].A);
			const FVector2D Normal(-Axis.Y, Axis.X);
			const FVector2D Middle = Network.Midpoint(Edge);
			const double Half = Network.HalfWidth(Edge);
			for (const double Side : { -1.0, 1.0 })
			{
				if (!InsideAnyCurb(Layout, Middle + Normal * Side * (Half + Params.SidewalkWidth / 2.0)))
				{
					continue;
				}
				bCurbAtRoadEdge &= InsideAnyCurb(Layout, Middle + Normal * Side * (Half + 2.0)) && !InsideAnyCurb(Layout, Middle + Normal * Side * (Half - 2.0));

				// Lots start one sidewalk further in.
				const FVector2D InsideSidewalk = Middle + Normal * Side * (Half + Params.SidewalkWidth - 2.0);
				bSidewalkWide &= !Layout.BlockShapes.ContainsByPredicate([&InsideSidewalk](const FCityBlockShape& Shape) { return CityGeometry::Contains(Shape.Inner, InsideSidewalk); });
			}
		}
		TestTrue(Name + TEXT("Curbs follow the width of each street"), bCurbAtRoadEdge);
		TestTrue(Name + TEXT("Every sidewalk is SidewalkWidth wide"), bSidewalkWide);

		// Elements follow the width too: lamps stand in the middle of their sidewalk, whatever street it lines.
		bool bLampsCentered = true;
		for (const FCityPiece& Lamp : Layout.Lamps)
		{
			const FVector2D Position(Lamp.Location);
			bool bFound = false;
			for (int32 Edge = 0; Edge < Network.Edges.Num() && !bFound; ++Edge)
			{
				const FVector2D A = Network.Nodes[Network.Edges[Edge].A].Position;
				const FVector2D B = Network.Nodes[Network.Edges[Edge].B].Position;
				bFound = FMath::IsNearlyEqual(CityGeometry::DistanceToSegment(Position, A, B), Network.HalfWidth(Edge) + Params.SidewalkWidth / 2.0, 2.0);
			}
			bLampsCentered &= bFound;
		}
		TestTrue(Name + TEXT("Lamps stand in the middle of the sidewalk of their street"), bLampsCentered);

		// Avenues get more lane markings than secondary streets of the same length.
		TestTrue(Name + TEXT("Lane markings were painted"), Layout.LaneMarkings.Num() > 0);
		const TArray<CityGeometry::FPolygon> Road = CityLayout::GetRoadPolygons(Params, Network);
		TestFalse(Name + TEXT("Lane markings stay on the road"), Layout.LaneMarkings.ContainsByPredicate([&Road](const FCityPiece& Marking)
		{
			const FVector2D Center(Marking.Location);
			return !Road.ContainsByPredicate([&Center](const CityGeometry::FPolygon& Piece) { return CityGeometry::Contains(Piece, Center); });
		}));
		TestFalse(Name + TEXT("Lane markings do not cross the crosswalks"), Layout.LaneMarkings.ContainsByPredicate([&Layout](const FCityPiece& Marking)
		{
			const CityGeometry::FPolygon Outline = Marking.GetFootprintPolygon();
			return Layout.Crosswalks.ContainsByPredicate([&Outline](const FCityPiece& Crosswalk) { return CityGeometry::Overlap(Outline, Crosswalk.GetFootprintPolygon()); });
		}));
		TestFalse(Name + TEXT("Parked cars do not sit on lane markings"), Layout.Cars.ContainsByPredicate([&Layout](const FCityPiece& Car)
		{
			const CityGeometry::FPolygon Outline = Car.GetFootprintPolygon();
			return Layout.LaneMarkings.ContainsByPredicate([&Outline](const FCityPiece& Marking) { return CityGeometry::Overlap(Outline, Marking.GetFootprintPolygon()); });
		}));

		// Parameters.
		FCityParams NoAvenues = Params;
		NoAvenues.AvenueRatio = 0.0;
		const FCityLayout NoAvenuesLayout = CityLayout::Generate(NoAvenues, FVector::ZeroVector, 6);
		TestEqual(Name + TEXT("AvenueRatio 0 leaves only secondary streets"), CountAvenues(NoAvenuesLayout.Network), 0);
		TestTrue(Name + TEXT("Avenues take room from the blocks"), CurbArea(NoAvenuesLayout) > CurbArea(Layout));

		FCityParams AllAvenues = Params;
		AllAvenues.AvenueRatio = 1.0;
		TestEqual(Name + TEXT("AvenueRatio 1 makes every street an avenue"), CountAvenues(CityLayout::Generate(AllAvenues, FVector::ZeroVector, 6).Network), Network.Edges.Num());

		FCityParams WideAvenues = Params;
		WideAvenues.AvenueWidth = 2000.0;
		TestTrue(Name + TEXT("Wider avenues leave smaller blocks"), CurbArea(CityLayout::Generate(WideAvenues, FVector::ZeroVector, 6)) < CurbArea(Layout));

		const auto InnerArea = [](const FCityLayout& InLayout)
		{
			double Area = 0.0;
			for (const FCityBlockShape& Shape : InLayout.BlockShapes)
			{
				Area += Shape.Inner.IsEmpty() ? 0.0 : CityGeometry::SignedArea(Shape.Inner);
			}
			return Area;
		};
		FCityParams WideSidewalks = Params;
		WideSidewalks.SidewalkWidth = 500.0;
		const FCityLayout WideSidewalksLayout = CityLayout::Generate(WideSidewalks, FVector::ZeroVector, 6);
		TestTrue(Name + TEXT("Wider sidewalks leave less room inside the blocks"), InnerArea(WideSidewalksLayout) < InnerArea(Layout));
		TestTrue(Name + TEXT("Sidewalk width does not move the curbs"), FMath::IsNearlyEqual(CurbArea(WideSidewalksLayout), CurbArea(Layout), 1.0));
	}
	return true;
}

#endif
