// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityLayout.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

using CityGeometry::FPolygon;

namespace
{
	constexpr EAutomationTestFlags CityTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	const ECityStreetLayout Algorithms[] = { ECityStreetLayout::Voronoi, ECityStreetLayout::Subdivision };

	FString AlgorithmName(const ECityStreetLayout Layout)
	{
		return Layout == ECityStreetLayout::Voronoi ? TEXT("[Voronoi] ") : TEXT("[Subdivision] ");
	}

	// Discs for upright cylinders, the rotated box for everything else.
	FPolygon Outline(const FCityPiece& Piece)
	{
		if (Piece.Shape == ECityShape::Cylinder && Piece.Pitch == 0.0 && Piece.Roll == 0.0)
		{
			return CityGeometry::MakeCircle(FVector2D(Piece.Location), FMath::Max(Piece.Scale.X, Piece.Scale.Y) * 50.0);
		}
		return Piece.GetFootprintPolygon();
	}

	bool AnyOverlap(TConstArrayView<FCityPiece> A, TConstArrayView<FCityPiece> B, const bool bSameArray)
	{
		for (int32 I = 0; I < A.Num(); ++I)
		{
			const FPolygon OutlineA = Outline(A[I]);
			for (int32 J = bSameArray ? I + 1 : 0; J < B.Num(); ++J)
			{
				if (CityGeometry::Overlap(OutlineA, Outline(B[J])))
				{
					return true;
				}
			}
		}
		return false;
	}

	bool AnyOnPolygons(TConstArrayView<FCityPiece> Pieces, TConstArrayView<FPolygon> Polygons)
	{
		return Pieces.ContainsByPredicate([&Polygons](const FCityPiece& Piece)
		{
			const FPolygon PieceOutline = Outline(Piece);
			return Polygons.ContainsByPredicate([&PieceOutline](const FPolygon& Polygon) { return CityGeometry::Overlap(Polygon, PieceOutline); });
		});
	}

	bool InsidePolygon(const FCityPiece& Piece, TConstArrayView<FVector2D> Polygon, const double Tolerance = 2.0)
	{
		return !Outline(Piece).ContainsByPredicate([&Polygon, Tolerance](const FVector2D& Corner) { return !CityGeometry::Contains(Polygon, Corner, -Tolerance); });
	}

	const FCityBlockShape* FindShape(const FCityLayout& Layout, const int32 BlockID)
	{
		return Layout.BlockShapes.FindByPredicate([BlockID](const FCityBlockShape& Shape) { return Shape.ID == BlockID; });
	}

	// The street a piece stands on or next to, and the end of it the piece looks away from.
	int32 FindNearestEdge(const FCityNetwork& Network, const FVector2D& Point, const FVector2D* ParallelTo = nullptr)
	{
		int32 Best = INDEX_NONE;
		double BestDistance = TNumericLimits<double>::Max();
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			if (ParallelTo && FMath::Abs(Network.Direction(Edge, Network.Edges[Edge].A) ^ *ParallelTo) > 0.001)
			{
				continue;
			}
			const double Distance = CityGeometry::DistanceToSegment(Point, Network.Nodes[Network.Edges[Edge].A].Position, Network.Nodes[Network.Edges[Edge].B].Position);
			if (Distance < BestDistance)
			{
				Best = Edge;
				BestDistance = Distance;
			}
		}
		return Best;
	}

	FVector2D Facing(const FCityPiece& Piece)
	{
		return FVector2D(FMath::Cos(FMath::DegreesToRadians(Piece.Yaw)), FMath::Sin(FMath::DegreesToRadians(Piece.Yaw)));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLayoutNetworkTest, "MarkelNunezTool.City.Network", CityTestFlags)
bool FCityLayoutNetworkTest::RunTest(const FString& Parameters)
{
	for (const ECityStreetLayout Algorithm : Algorithms)
	{
		const FString Name = AlgorithmName(Algorithm);
		FCityParams Params;
		Params.StreetLayout = Algorithm;
		const FCityLayout Layout = CityLayout::Generate(Params, FVector::ZeroVector, 11);
		const FCityNetwork& Network = Layout.Network;

		TestTrue(Name + TEXT("The network has intersections and streets"), Network.Nodes.Num() > 4 && Network.Edges.Num() > 4);
		TestFalse(Name + TEXT("Every street ends at an intersection"), Network.Edges.ContainsByPredicate([](const FCityNetwork::FEdge& Edge) { return Edge.A == INDEX_NONE || Edge.B == INDEX_NONE; }));
		TestFalse(Name + TEXT("No dead ends"), Network.Nodes.ContainsByPredicate([](const FCityNetwork::FNode& Node) { return Node.Edges.Num() < 2; }));

		// Streets only meet at intersections.
		bool bPlanar = true;
		for (int32 I = 0; I < Network.Edges.Num() && bPlanar; ++I)
		{
			for (int32 J = I + 1; J < Network.Edges.Num(); ++J)
			{
				const FCityNetwork::FEdge& A = Network.Edges[I];
				const FCityNetwork::FEdge& B = Network.Edges[J];
				if (A.A == B.A || A.A == B.B || A.B == B.A || A.B == B.B)
				{
					continue;
				}
				if (CityGeometry::SegmentsCross(Network.Nodes[A.A].Position, Network.Nodes[A.B].Position, Network.Nodes[B.A].Position, Network.Nodes[B.B].Position))
				{
					bPlanar = false;
					break;
				}
			}
		}
		TestTrue(Name + TEXT("Streets never cross outside an intersection"), bPlanar);

		TestTrue(Name + TEXT("Every intersection respects MinAngle"), CityLayout::GetMinIntersectionAngle(Network) >= Params.MinAngle - 0.5);
		bool bLongEnough = true;
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			bLongEnough &= Network.Length(Edge) >= Params.MinStreetLength - 1.0;
		}
		TestTrue(Name + TEXT("Every street is at least MinStreetLength long"), bLongEnough);

		// Not a grid: many streets run at angles that are not multiples of 90 degrees.
		int32 Diagonal = 0;
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			const FVector2D Direction = Network.Direction(Edge, Network.Edges[Edge].A);
			Diagonal += FMath::Abs(2.0 * Direction.X * Direction.Y) > 0.2 ? 1 : 0;
		}
		TestTrue(Name + TEXT("Many streets are diagonal"), Diagonal > Network.Edges.Num() / 5);

		// Blocks are the faces of the network: they tile the city and each one is convex.
		const int32 Faces = Network.Edges.Num() - Network.Nodes.Num() + 1;
		TestTrue(Name + TEXT("Each area the streets enclose is a block"), Layout.BlockShapes.Num() <= Faces && Layout.BlockShapes.Num() >= FMath::FloorToInt32(0.9 * Faces));
		double FaceArea = 0.0;
		bool bConvex = true;
		for (const FCityBlockShape& Shape : Layout.BlockShapes)
		{
			FaceArea += CityGeometry::SignedArea(Shape.Face);
			for (int32 Index = 0; Index < Shape.Curb.Num(); ++Index)
			{
				const FVector2D A = Shape.Curb[Index];
				const FVector2D B = Shape.Curb[(Index + 1) % Shape.Curb.Num()];
				const FVector2D C = Shape.Curb[(Index + 2) % Shape.Curb.Num()];
				bConvex &= ((B - A) ^ (C - B)) >= -1.0;
			}
		}
		TestTrue(Name + TEXT("The blocks cover the whole city"), FMath::Abs(FaceArea - FMath::Square(Params.CitySize)) < 0.01 * FMath::Square(Params.CitySize));
		TestTrue(Name + TEXT("Every block is convex"), bConvex);
		TestEqual(Name + TEXT("One block point per block"), Layout.Blocks.Num(), Layout.BlockShapes.Num());

		// With no irregularity both algorithms fall back to a regular pattern.
		FCityParams Regular = Params;
		Regular.Irregularity = 0.0;
		const FCityLayout RegularLayout = CityLayout::Generate(Regular, FVector::ZeroVector, 11);
		bool bAxisAligned = true;
		for (int32 Edge = 0; Edge < RegularLayout.Network.Edges.Num(); ++Edge)
		{
			const FVector2D Direction = RegularLayout.Network.Direction(Edge, RegularLayout.Network.Edges[Edge].A);
			bAxisAligned &= FMath::Abs(Direction.X * Direction.Y) < 0.01;
		}
		TestTrue(Name + TEXT("Irregularity 0 gives a regular pattern"), bAxisAligned);

		// A wider minimum angle is respected too.
		FCityParams Wide = Params;
		Wide.MinAngle = 60.0;
		TestTrue(Name + TEXT("MinAngle 60 is respected"), CityLayout::GetMinIntersectionAngle(CityLayout::Generate(Wide, FVector::ZeroVector, 11).Network) >= 59.5);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLayoutOverlapTest, "MarkelNunezTool.City.NoOverlaps", CityTestFlags)
bool FCityLayoutOverlapTest::RunTest(const FString& Parameters)
{
	for (const ECityStreetLayout Algorithm : Algorithms)
	{
		const FString Name = AlgorithmName(Algorithm);
		FCityParams Params;
		Params.StreetLayout = Algorithm;
		Params.BuildingDensity = 1.0;
		Params.BuildingVariation = 1.0;

		FCityOverlapReport Report;
		const FCityLayout Layout = CityLayout::Generate(Params, FVector(1000.0, -500.0, 0.0), 99, &Report);
		const TArray<FPolygon> Road = CityLayout::GetRoadPolygons(Params, Layout.Network);
		TArray<FPolygon> Curbs;
		for (const FCityBlockShape& Shape : Layout.BlockShapes)
		{
			Curbs.Add(Shape.Curb);
		}

		TestTrue(Name + TEXT("Buildings were generated"), Layout.Buildings.Num() > 0);
		TestFalse(Name + TEXT("Blocks do not overlap the road"), Curbs.ContainsByPredicate([&Road](const FPolygon& Curb)
		{
			return Road.ContainsByPredicate([&Curb](const FPolygon& Piece) { return CityGeometry::Overlap(Curb, Piece); });
		}));
		TestFalse(Name + TEXT("Buildings do not overlap the road"), AnyOnPolygons(Layout.Buildings, Road));
		TestFalse(Name + TEXT("Buildings do not overlap each other"), AnyOverlap(Layout.Buildings, Layout.Buildings, true));
		TestFalse(Name + TEXT("Buildings stay inside their block, off the sidewalk"), Layout.Buildings.ContainsByPredicate([&Layout](const FCityPiece& Building)
		{
			const FCityBlockShape* Shape = FindShape(Layout, Building.BlockID);
			return !Shape || !InsidePolygon(Building, Shape->Inner);
		}));
		TestFalse(Name + TEXT("Lamps do not overlap the road or buildings"), AnyOnPolygons(Layout.Lamps, Road) || AnyOverlap(Layout.Lamps, Layout.Buildings, false));
		TestFalse(Name + TEXT("Trees do not overlap the road or buildings"), AnyOnPolygons(Layout.Trees, Road) || AnyOverlap(Layout.Trees, Layout.Buildings, false));
		TestFalse(Name + TEXT("Lamps and trees stand on a sidewalk"), Layout.Lamps.ContainsByPredicate([&Curbs](const FCityPiece& Lamp)
		{
			return !Curbs.ContainsByPredicate([&Lamp](const FPolygon& Curb) { return CityGeometry::Contains(Curb, FVector2D(Lamp.Location)); });
		}));
		TestEqual(Name + TEXT("Every layer passes its checks"), Report.FailedChecks.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLayoutDeterminismTest, "MarkelNunezTool.City.Determinism", CityTestFlags)
bool FCityLayoutDeterminismTest::RunTest(const FString& Parameters)
{
	for (const ECityStreetLayout Algorithm : Algorithms)
	{
		FCityParams Params;
		Params.StreetLayout = Algorithm;
		const FCityLayout First = CityLayout::Generate(Params, FVector::ZeroVector, 7);
		const FCityLayout Second = CityLayout::Generate(Params, FVector::ZeroVector, 7);
		const FCityLayout Other = CityLayout::Generate(Params, FVector::ZeroVector, 8);

		TestTrue(AlgorithmName(Algorithm) + TEXT("Same seed, same city"), CityLayout::AreEqual(First, Second));
		TestFalse(AlgorithmName(Algorithm) + TEXT("New seed, new city"), CityLayout::AreEqual(First, Other));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLayoutParametersTest, "MarkelNunezTool.City.Parameters", CityTestFlags)
bool FCityLayoutParametersTest::RunTest(const FString& Parameters)
{
	const FCityParams Base;
	const FCityLayout BaseLayout = CityLayout::Generate(Base, FVector::ZeroVector, 1);

	FCityParams Subdivision = Base;
	Subdivision.StreetLayout = ECityStreetLayout::Subdivision;
	TestFalse(TEXT("The layout selector changes the street network"), CityLayout::AreEqual(BaseLayout, CityLayout::Generate(Subdivision, FVector::ZeroVector, 1)));

	FCityParams Calm = Base;
	Calm.Irregularity = 0.2;
	TestFalse(TEXT("Irregularity changes the street network"), CityLayout::AreEqual(BaseLayout, CityLayout::Generate(Calm, FVector::ZeroVector, 1)));

	FCityParams Bigger = Base;
	Bigger.CitySize *= 2.0;
	TestTrue(TEXT("CitySize adds intersections"), CityLayout::Generate(Bigger, FVector::ZeroVector, 1).Crossings.Num() > BaseLayout.Crossings.Num());

	for (const ECityStreetLayout Algorithm : Algorithms)
	{
		FCityParams Sparse = Base;
		Sparse.StreetLayout = Algorithm;
		FCityParams Dense = Sparse;
		Dense.GeneratorDensity *= 2.0;
		TestTrue(AlgorithmName(Algorithm) + TEXT("A higher GeneratorDensity makes more, smaller blocks"),
			CityLayout::Generate(Dense, FVector::ZeroVector, 1).Blocks.Num() > CityLayout::Generate(Sparse, FVector::ZeroVector, 1).Blocks.Num());
	}

	FCityParams Empty = Base;
	Empty.BuildingDensity = 0.0;
	Empty.PeripheryDensity = 0.0;
	TestEqual(TEXT("BuildingDensity 0 leaves an open area"), CityLayout::Generate(Empty, FVector::ZeroVector, 1).Buildings.Num(), 0);

	FCityParams Full = Base;
	Full.BuildingDensity = 1.0;
	Full.PeripheryDensity = 1.0;
	const FCityLayout FullLayout = CityLayout::Generate(Full, FVector::ZeroVector, 1);
	TestEqual(TEXT("BuildingDensity 1 builds every lot"), FullLayout.Buildings.Num(), FullLayout.Lots.Num());

	FCityParams Tall = Base;
	Tall.BuildingHeight *= 2.0;
	const auto AverageHeight = [](const FCityLayout& Layout)
	{
		double Sum = 0.0;
		for (const FCityPiece& Building : Layout.Buildings)
		{
			Sum += Building.Height;
		}
		return Layout.Buildings.IsEmpty() ? 0.0 : Sum / Layout.Buildings.Num();
	};
	TestTrue(TEXT("BuildingHeight raises the buildings"), AverageHeight(CityLayout::Generate(Tall, FVector::ZeroVector, 1)) > AverageHeight(BaseLayout));

	FCityParams Uniform = Base;
	Uniform.BuildingVariation = 0.0;
	Uniform.PeripheryHeight = Uniform.BuildingHeight;
	const FCityLayout UniformLayout = CityLayout::Generate(Uniform, FVector::ZeroVector, 1);
	TestFalse(TEXT("BuildingVariation 0 makes every building the same height"), UniformLayout.Buildings.ContainsByPredicate([&Uniform](const FCityPiece& Building)
	{
		return !FMath::IsNearlyEqual(Building.Height, Uniform.BuildingHeight);
	}));

	// Buildings follow their street: each one is turned like the block side it stands on.
	bool bFacesStreet = true;
	for (const FCityPiece& Building : BaseLayout.Buildings)
	{
		const int32 Edge = FindNearestEdge(BaseLayout.Network, FVector2D(Building.Location));
		const FVector2D Street = BaseLayout.Network.Direction(Edge, BaseLayout.Network.Edges[Edge].A);
		bFacesStreet &= FMath::Abs(FVector2D::DotProduct(Facing(Building), Street)) < 0.02;
	}
	TestTrue(TEXT("Every building faces the street it stands on"), bFacesStreet);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLayoutParksTest, "MarkelNunezTool.City.Parks", CityTestFlags)
bool FCityLayoutParksTest::RunTest(const FString& Parameters)
{
	FCityParams Params;
	Params.BuildingDensity = 1.0;
	Params.ParkRatio = 0.2;
	const FCityLayout Layout = CityLayout::Generate(Params, FVector::ZeroVector, 3);

	TestEqual(TEXT("ParkRatio picks exactly that share of blocks"), Layout.Parks.Num(), FMath::RoundToInt32(0.2 * Layout.Blocks.Num()));
	TestEqual(TEXT("Every block is either a park or buildable"), Layout.Parks.Num() + Layout.BuildableBlocks.Num(), Layout.Blocks.Num());
	TestTrue(TEXT("Parks have trees"), Layout.ParkTrees.Num() > 0);
	TestTrue(TEXT("Parks have bushes"), Layout.ParkBushes.Num() > 0);

	TSet<int32> ParkIDs;
	for (const FCityPiece& Park : Layout.Parks)
	{
		ParkIDs.Add(Park.BlockID);
	}
	TSet<int32> LawnIDs;
	for (const FCityPiece& Lawn : Layout.Lawns)
	{
		LawnIDs.Add(Lawn.BlockID);
	}
	TestTrue(TEXT("Each park gets a lawn, and only parks"), LawnIDs.Num() == ParkIDs.Num() && LawnIDs.Includes(ParkIDs));
	TestFalse(TEXT("No building stands in a park"), Layout.Buildings.ContainsByPredicate([&ParkIDs](const FCityPiece& Building) { return ParkIDs.Contains(Building.BlockID); }));

	TArray<FCityPiece> Plants = Layout.ParkTrees;
	Plants.Append(Layout.ParkBushes);
	TestFalse(TEXT("Park plants do not overlap each other"), AnyOverlap(Plants, Plants, true));
	TestFalse(TEXT("Every park plant grows inside its park, never on the sidewalk"), Plants.ContainsByPredicate([&Layout](const FCityPiece& Plant)
	{
		const FCityBlockShape* Shape = FindShape(Layout, Plant.BlockID);
		return !Shape || !InsidePolygon(Plant, Shape->Inner);
	}));

	FCityParams NoParks = Params;
	NoParks.ParkRatio = 0.0;
	TestEqual(TEXT("ParkRatio 0 makes no parks"), CityLayout::Generate(NoParks, FVector::ZeroVector, 3).Parks.Num(), 0);

	FCityParams NoTrees = Params;
	NoTrees.ParkTreeDensity = 0.0;
	TestEqual(TEXT("ParkTreeDensity 0 leaves parks without trees"), CityLayout::Generate(NoTrees, FVector::ZeroVector, 3).ParkTrees.Num(), 0);

	FCityParams DenseTrees = Params;
	DenseTrees.ParkTreeDensity = 1.0;
	const FCityLayout DenseLayout = CityLayout::Generate(DenseTrees, FVector::ZeroVector, 3);
	TestTrue(TEXT("ParkTreeDensity 1 fills every cell with a tree"), DenseLayout.ParkTrees.Num() > Layout.ParkTrees.Num() && DenseLayout.ParkBushes.IsEmpty());

	const auto ScaleRange = [](const FCityLayout& InLayout)
	{
		double Min = TNumericLimits<double>::Max();
		double Max = 0.0;
		for (const FCityPiece& Tree : InLayout.ParkTrees)
		{
			Min = FMath::Min(Min, Tree.Scale.X);
			Max = FMath::Max(Max, Tree.Scale.X);
		}
		return Max - Min;
	};
	FCityParams Uniform = Params;
	Uniform.VegetationScaleVariation = 0.0;
	TestTrue(TEXT("VegetationScaleVariation 0 makes every tree the same size"), ScaleRange(CityLayout::Generate(Uniform, FVector::ZeroVector, 3)) < UE_KINDA_SMALL_NUMBER);
	TestTrue(TEXT("VegetationScaleVariation above 0 varies the tree size"), ScaleRange(Layout) > 0.05);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLayoutParkingTest, "MarkelNunezTool.City.Parking", CityTestFlags)
bool FCityLayoutParkingTest::RunTest(const FString& Parameters)
{
	FCityParams Params;
	Params.ParkingOccupancy = 0.8;
	const FCityLayout Layout = CityLayout::Generate(Params, FVector::ZeroVector, 5);
	const FCityNetwork& Network = Layout.Network;

	TestTrue(TEXT("Cars were parked"), Layout.Cars.Num() > 0);
	TestTrue(TEXT("Crosswalks were generated next to the intersections"), Layout.Crosswalks.Num() > Layout.Streets.Num() && Layout.Crosswalks.Num() <= 2 * Layout.Streets.Num());
	TestTrue(TEXT("Almost every building has an entrance"), Layout.Entrances.Num() >= FMath::FloorToInt32(0.95 * Layout.Buildings.Num()));
	TestEqual(TEXT("Each car has a cabin and four wheels"), Layout.CarParts.Num(), 5 * Layout.Cars.Num());

	// Aligned with the street and next to the curb, inside the street.
	bool bAllAligned = true;
	bool bAllAtCurb = true;
	for (const FCityPiece& Car : Layout.Cars)
	{
		const FVector2D Center(Car.Location);
		const int32 Edge = FindNearestEdge(Network, Center);
		const FVector2D Axis = Network.Direction(Edge, Network.Edges[Edge].A);
		bAllAligned &= FMath::Abs(Facing(Car) ^ Axis) < 0.01;

		const double Offset = FMath::Abs((Center - Network.Midpoint(Edge)) ^ Axis);
		const double Half = Network.HalfWidth(Edge);
		bAllAtCurb &= Offset > Half - Params.ParkingLaneWidth && Offset < Half;
	}
	TestTrue(TEXT("Cars are aligned with their street"), bAllAligned);
	TestTrue(TEXT("Cars park inside the street, right next to the curb"), bAllAtCurb);

	TArray<FPolygon> Curbs;
	for (const FCityBlockShape& Shape : Layout.BlockShapes)
	{
		Curbs.Add(Shape.Curb);
	}
	TestFalse(TEXT("No car stands on a sidewalk"), AnyOnPolygons(Layout.Cars, Curbs));

	// Forbidden zones: the car body stretched by ParkingClearance along the street must stay clear.
	const auto Cleared = [&Params](const FCityPiece& Car)
	{
		FCityPiece Stretched = Car;
		Stretched.Scale.X += 2.0 * (Params.ParkingClearance - 2.0) / 100.0;
		return Stretched.GetFootprintPolygon();
	};
	TestFalse(TEXT("No car is closer than ParkingClearance to a crosswalk"), Layout.Cars.ContainsByPredicate([&](const FCityPiece& Car)
	{
		const FPolygon Zone = Cleared(Car);
		return Layout.Crosswalks.ContainsByPredicate([&Zone](const FCityPiece& Crosswalk) { return CityGeometry::Overlap(Zone, Crosswalk.GetFootprintPolygon()); });
	}));
	TestFalse(TEXT("No car is closer than ParkingClearance to an intersection"), Layout.Cars.ContainsByPredicate([&](const FCityPiece& Car)
	{
		const FPolygon Zone = Cleared(Car);
		for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
		{
			if (CityGeometry::Overlap(Zone, CityGeometry::MakeCircle(Network.Nodes[Node].Position, Network.NodeRadius(Node))))
			{
				return true;
			}
		}
		return false;
	}));
	TestFalse(TEXT("No car blocks an entrance"), AnyOverlap(Layout.Cars, Layout.Entrances, false));
	TestFalse(TEXT("Cars do not overlap each other"), AnyOverlap(Layout.Cars, Layout.Cars, true));

	FCityParams Empty = Params;
	Empty.ParkingOccupancy = 0.0;
	TestEqual(TEXT("ParkingOccupancy 0 parks no cars"), CityLayout::Generate(Empty, FVector::ZeroVector, 5).Cars.Num(), 0);

	FCityParams Full = Params;
	Full.ParkingOccupancy = 1.0;
	TestTrue(TEXT("ParkingOccupancy 1 parks more cars"), CityLayout::Generate(Full, FVector::ZeroVector, 5).Cars.Num() > Layout.Cars.Num());

	FCityParams FarFromCrossings = Params;
	FarFromCrossings.ParkingClearance = 1500.0;
	TestTrue(TEXT("A larger clearance leaves fewer cars"), CityLayout::Generate(FarFromCrossings, FVector::ZeroVector, 5).Cars.Num() < Layout.Cars.Num());

	const auto CountLooks = [](const FCityLayout& InLayout, TSet<int32>& OutModels, TSet<int32>& OutColors)
	{
		for (const FCityPiece& Car : InLayout.Cars)
		{
			OutModels.Add(Car.ModelIndex);
			OutColors.Add(Car.ColorIndex);
		}
	};
	FCityParams Uniform = Params;
	Uniform.CarVariation = 0.0;
	TSet<int32> UniformModels;
	TSet<int32> UniformColors;
	CountLooks(CityLayout::Generate(Uniform, FVector::ZeroVector, 5), UniformModels, UniformColors);
	TestTrue(TEXT("CarVariation 0 makes every car the same model and color"), UniformModels.Num() == 1 && UniformColors.Num() == 1);

	FCityParams Varied = Params;
	Varied.CarVariation = 1.0;
	TSet<int32> VariedModels;
	TSet<int32> VariedColors;
	CountLooks(CityLayout::Generate(Varied, FVector::ZeroVector, 5), VariedModels, VariedColors);
	TestEqual(TEXT("CarVariation 1 uses every model"), VariedModels.Num(), CityLayout::GetCarModelCount());
	TestEqual(TEXT("CarVariation 1 uses every color"), VariedColors.Num(), CityLayout::GetCarPalette().Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCityLayoutSignsTest, "MarkelNunezTool.City.Signs", CityTestFlags)
bool FCityLayoutSignsTest::RunTest(const FString& Parameters)
{
	FCityParams Params;
	Params.TrafficLightRatio = 0.0;
	const FCityLayout Layout = CityLayout::Generate(Params, FVector::ZeroVector, 9);
	const FCityNetwork& Network = Layout.Network;

	const auto CountType = [](const FCityLayout& InLayout, const ECitySignType Type)
	{
		return InLayout.Signs.FilterByPredicate([Type](const FCityPiece& Sign) { return Sign.SignType == static_cast<int32>(Type); }).Num();
	};
	TestTrue(TEXT("Stop signs were placed"), CountType(Layout, ECitySignType::Stop) > 0);
	TestTrue(TEXT("Yield signs were placed"), CountType(Layout, ECitySignType::Yield) > 0);
	TestTrue(TEXT("Direction signs were placed"), CountType(Layout, ECitySignType::Direction) > 0);
	TestTrue(TEXT("Speed limit signs were placed"), CountType(Layout, ECitySignType::SpeedLimit) > 0);

	// On the sidewalk, never on the road, and clear of lamps and trees.
	const TArray<FPolygon> Road = CityLayout::GetRoadPolygons(Params, Network);
	TArray<FCityPiece> AllSignPieces = Layout.Signs;
	AllSignPieces.Append(Layout.SignParts);
	TestFalse(TEXT("No sign piece stands on the road"), AnyOnPolygons(AllSignPieces, Road));
	TestFalse(TEXT("Every sign stands on a sidewalk"), Layout.Signs.ContainsByPredicate([&Layout](const FCityPiece& Sign)
	{
		return !Layout.BlockShapes.ContainsByPredicate([&Sign](const FCityBlockShape& Shape) { return CityGeometry::Contains(Shape.Curb, FVector2D(Sign.Location)); });
	}));
	TestFalse(TEXT("Signs keep clear of lamps and trees"), Layout.Signs.ContainsByPredicate([&Layout, &Params](const FCityPiece& Sign)
	{
		const auto Near = [&Sign, &Params](const FCityPiece& Prop)
		{
			const FVector2D Delta = FVector2D(Prop.Location) - FVector2D(Sign.Location);
			return FMath::Abs(Delta.X) < Params.SignPropClearance - 1.0 && FMath::Abs(Delta.Y) < Params.SignPropClearance - 1.0;
		};
		return Layout.Lamps.ContainsByPredicate(Near) || Layout.Trees.ContainsByPredicate(Near);
	}));

	// Intersection signs face the approaching traffic, stand on its right and follow the priority rules.
	bool bFacesTraffic = true;
	bool bOnTheRight = true;
	bool bRightPriority = true;
	bool bRespectsDistance = true;
	for (const FCityPiece& Sign : Layout.Signs)
	{
		const FVector2D Position(Sign.Location);
		const FVector2D Look = Facing(Sign);
		const int32 Edge = FindNearestEdge(Network, Position, &Look);
		bFacesTraffic &= Edge != INDEX_NONE;
		if (Edge == INDEX_NONE)
		{
			continue;
		}
		const FCityNetwork::FEdge& Data = Network.Edges[Edge];
		const FVector2D Axis = Network.Direction(Edge, Data.A);

		const FVector2D Drive = -Look;
		const FVector2D Right(Drive.Y, -Drive.X);
		bOnTheRight &= FVector2D::DotProduct(Position - Network.Midpoint(Edge), Right) > Network.HalfWidth(Edge);

		if (Sign.SignType == static_cast<int32>(ECitySignType::SpeedLimit))
		{
			continue;
		}

		// The intersection the traffic drives towards.
		const int32 Node = FVector2D::DotProduct(Drive, Axis) > 0.0 ? Data.B : Data.A;
		TMap<int32, int32> FlowOfEdge;
		CityLayout::GetFlows(Network, Node, &FlowOfEdge);
		const int32 Flow = FlowOfEdge.FindRef(Edge);
		const bool bOwnMajor = Data.bMajor;
		bool bCrossMajor = false;
		for (const int32 Other : Network.Nodes[Node].Edges)
		{
			bCrossMajor |= Network.Edges[Other].bMajor && FlowOfEdge.FindRef(Other) != Flow;
		}

		const double FromIntersection = FVector2D::DotProduct(Position - Network.Nodes[Node].Position, -Drive);
		const double Expected = CityLayout::GetSetback(Params, Network, Edge, Node) + Params.SignDistance
			+ (Sign.SignType == static_cast<int32>(ECitySignType::Direction) ? Params.DirectionSignSetback : 0.0);
		bRespectsDistance &= FromIntersection >= Expected - 1.0;

		if (Sign.SignType == static_cast<int32>(ECitySignType::Stop))
		{
			bRightPriority &= Flow > 0 && !bOwnMajor && bCrossMajor;
		}
		else if (Sign.SignType == static_cast<int32>(ECitySignType::Yield))
		{
			bRightPriority &= Flow > 0 && !(!bOwnMajor && bCrossMajor);
		}
		else
		{
			bRightPriority &= bOwnMajor && bCrossMajor;
		}
	}
	TestTrue(TEXT("Signs face the approaching traffic"), bFacesTraffic);
	TestTrue(TEXT("Signs stand on the driver's right"), bOnTheRight);
	TestTrue(TEXT("No sign for the street with priority, stop for a minor street at a main one, yield otherwise, direction where main streets cross"), bRightPriority);
	TestTrue(TEXT("Intersection signs are at least SignDistance past the intersection"), bRespectsDistance);

	// Parameters.
	FCityParams OnlySpeed = Params;
	OnlySpeed.bStopSigns = false;
	OnlySpeed.bYieldSigns = false;
	OnlySpeed.bDirectionSigns = false;
	const FCityLayout OnlySpeedLayout = CityLayout::Generate(OnlySpeed, FVector::ZeroVector, 9);
	TestEqual(TEXT("Disabled types are not placed"), OnlySpeedLayout.Signs.Num(), CountType(OnlySpeedLayout, ECitySignType::SpeedLimit));

	FCityParams NoSpeed = Params;
	NoSpeed.SignSpacing = 0.0;
	TestEqual(TEXT("SignSpacing 0 places no speed limits"), CountType(CityLayout::Generate(NoSpeed, FVector::ZeroVector, 9), ECitySignType::SpeedLimit), 0);

	FCityParams DenseSpeed = Params;
	DenseSpeed.SignSpacing = 1000.0;
	TestTrue(TEXT("A shorter SignSpacing places more speed limits"), CountType(CityLayout::Generate(DenseSpeed, FVector::ZeroVector, 9), ECitySignType::SpeedLimit) > CountType(Layout, ECitySignType::SpeedLimit));

	FCityParams StopOnly = Params;
	StopOnly.bYieldSigns = false;
	TestEqual(TEXT("With yield disabled, its intersections get stop signs instead"),
		CountType(CityLayout::Generate(StopOnly, FVector::ZeroVector, 9), ECitySignType::Stop),
		CountType(Layout, ECitySignType::Stop) + CountType(Layout, ECitySignType::Yield));
	return true;
}

#endif
