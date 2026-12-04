// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityLayout.h"

#include "Math/RandomStream.h"

using CityGeometry::FPolygon;

namespace
{
	// Shapes that only touch along an edge (a lot ending where the next one starts) do not count as overlapping.
	constexpr double OverlapTolerance = 1.0;

	// Corners closer than this are the same intersection.
	constexpr double NodeTolerance = 2.0;

	constexpr int32 MaxGeneratorsPerSide = 50;
	constexpr int32 MaxNetworkIterations = 400;
	constexpr int32 RelaxIterations = 40;
	constexpr int32 CutAttempts = 24;

	// How far a sign panel (the widest is the yield triangle) and a traffic light head reach from the pole.
	constexpr double SignHalfWidth = 45.0;
	constexpr double LightHalfWidth = 25.0;

	// Separate salts so the draws of different layers for the same point are independent.
	constexpr uint32 NetworkSalt = 0x2C3D4E5F;
	constexpr uint32 StrokeSalt = 0x6A7B8C9D;
	constexpr uint32 DensitySalt = 0x1A2B3C4D;
	constexpr uint32 BuildingSalt = 0x5E6F7081;
	constexpr uint32 PropSalt = 0x92A3B4C5;
	constexpr uint32 ParkSalt = 0xD6E7F809;
	constexpr uint32 VegetationSalt = 0x1B2C3D4E;
	constexpr uint32 CarSalt = 0x5F607182;
	constexpr uint32 TrafficSalt = 0x93A4B5C6;

	// Car models built from basic shapes: body and cabin sizes (length along the car, width, height) and
	// how far the cabin sits behind the body center. The first one is used when CarVariation is 0.
	struct FCarModel
	{
		FVector Body;
		FVector Cabin;
		double CabinOffset;
	};
	const FCarModel CarModels[] = {
		{ FVector(460.0, 180.0, 65.0), FVector(230.0, 165.0, 55.0), -30.0 },  // Sedan
		{ FVector(380.0, 170.0, 65.0), FVector(200.0, 155.0, 55.0), -20.0 },  // Compact
		{ FVector(470.0, 190.0, 90.0), FVector(290.0, 180.0, 65.0), -40.0 },  // SUV
		{ FVector(520.0, 200.0, 115.0), FVector(400.0, 195.0, 85.0), -40.0 }, // Van
	};

	const FLinearColor CarPalette[] = {
		FLinearColor(0.55f, 0.56f, 0.58f), // Silver
		FLinearColor(0.85f, 0.85f, 0.85f), // White
		FLinearColor(0.02f, 0.02f, 0.02f), // Black
		FLinearColor(0.50f, 0.03f, 0.03f), // Red
		FLinearColor(0.04f, 0.10f, 0.45f), // Blue
		FLinearColor(0.80f, 0.60f, 0.05f), // Yellow
		FLinearColor(0.05f, 0.30f, 0.10f), // Green
		FLinearColor(0.70f, 0.25f, 0.05f), // Orange
	};

	const FName TireLook(TEXT("Tire"));
	const FName SignPoleLook(TEXT("SignPole"));
	const FName SignRedLook(TEXT("SignRed"));
	const FName SignWhiteLook(TEXT("SignWhite"));
	const FName SignBlueLook(TEXT("SignBlue"));

	// Buildings by zone: glass and concrete towers in the center, plaster in between, warm houses in the periphery.
	const FName BuildingLooks[] = { TEXT("BuildingCenter"), TEXT("BuildingTransition"), TEXT("BuildingPeriphery") };
	const FLinearColor BuildingColors[] = { FLinearColor(0.32f, 0.38f, 0.46f), FLinearColor(0.6f, 0.52f, 0.4f), FLinearColor(0.75f, 0.45f, 0.3f) };

	FName GetCarLook(const int32 ColorIndex)
	{
		return FName(*FString::Printf(TEXT("Car%d"), ColorIndex));
	}

	double Cross(const FVector2D& A, const FVector2D& B)
	{
		return A.X * B.Y - A.Y * B.X;
	}

	double YawOf(const FVector2D& Direction)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
	}

	FVector2D Rotate(const FVector2D& Vector, const double Degrees)
	{
		const double Radians = FMath::DegreesToRadians(Degrees);
		const double Cosine = FMath::Cos(Radians);
		const double Sine = FMath::Sin(Radians);
		return FVector2D(Vector.X * Cosine - Vector.Y * Sine, Vector.X * Sine + Vector.Y * Cosine);
	}

	FRandomStream MakeStream(const int32 PieceSeed, const int32 GraphSeed, const uint32 Salt)
	{
		return FRandomStream(static_cast<int32>(HashCombine(HashCombine(static_cast<uint32>(PieceSeed), static_cast<uint32>(GraphSeed)), Salt)));
	}

	// A plant with its pivot at the base of the trunk and a box of the given mesh-unit width and height.
	FCityPiece MakePlant(const FVector& Base, const double Scale, const double Yaw, const double WidthLocal, const double HeightLocal)
	{
		FCityPiece Plant;
		Plant.Location = Base;
		Plant.Yaw = Yaw;
		Plant.Scale = FVector(Scale);
		Plant.LocalBounds = FBox(FVector(-WidthLocal / 2.0, -WidthLocal / 2.0, 0.0), FVector(WidthLocal / 2.0, WidthLocal / 2.0, HeightLocal));
		return Plant;
	}

	// The outline used in overlap tests: discs for upright cylinders, the rotated box for everything else.
	FPolygon GetOutline(const FCityPiece& Piece)
	{
		if (Piece.Shape == ECityShape::Cylinder && Piece.Pitch == 0.0 && Piece.Roll == 0.0)
		{
			return CityGeometry::MakeCircle(FVector2D(Piece.Location), FMath::Max(Piece.Scale.X, Piece.Scale.Y) * 50.0);
		}
		return Piece.GetFootprintPolygon();
	}

	// Buckets polygons in a coarse grid so overlap and containment tests only look at nearby shapes.
	class FPolygonGrid
	{
	public:
		explicit FPolygonGrid(const double InCellSize = 2000.0) : CellSize(InCellSize) {}

		void Add(FPolygon Polygon)
		{
			if (Polygon.Num() < 2)
			{
				return;
			}
			const FBox2D Box = CityGeometry::Bounds(Polygon);
			const int32 Index = Polygons.Add(MoveTemp(Polygon));
			Boxes.Add(Box);
			ForEachCell(Box, [this, Index](const FIntPoint& Cell) { Cells.FindOrAdd(Cell).Add(Index); });
		}

		bool OverlapsAny(TConstArrayView<FVector2D> Polygon, const double Tolerance = OverlapTolerance) const
		{
			const FBox2D Box = CityGeometry::Bounds(Polygon);
			bool bOverlaps = false;
			ForEachCell(Box, [&](const FIntPoint& Cell)
			{
				if (const TArray<int32>* Indices = Cells.Find(Cell))
				{
					for (const int32 Index : *Indices)
					{
						if (!bOverlaps && Boxes[Index].Intersect(Box) && CityGeometry::Overlap(Polygons[Index], Polygon, Tolerance))
						{
							bOverlaps = true;
						}
					}
				}
			});
			return bOverlaps;
		}

		const FPolygon* FindContaining(const FVector2D& Point, const double Margin = 0.0) const
		{
			const FIntPoint Cell(FMath::FloorToInt32(Point.X / CellSize), FMath::FloorToInt32(Point.Y / CellSize));
			if (const TArray<int32>* Indices = Cells.Find(Cell))
			{
				for (const int32 Index : *Indices)
				{
					if (CityGeometry::Contains(Polygons[Index], Point, Margin))
					{
						return &Polygons[Index];
					}
				}
			}
			return nullptr;
		}

	private:
		template <typename FunctionType>
		void ForEachCell(const FBox2D& Box, FunctionType&& Function) const
		{
			const FIntPoint Min(FMath::FloorToInt32(Box.Min.X / CellSize), FMath::FloorToInt32(Box.Min.Y / CellSize));
			const FIntPoint Max(FMath::FloorToInt32(Box.Max.X / CellSize), FMath::FloorToInt32(Box.Max.Y / CellSize));
			for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
			{
				for (int32 X = Min.X; X <= Max.X; ++X)
				{
					Function(FIntPoint(X, Y));
				}
			}
		}

		double CellSize;
		TArray<FPolygon> Polygons;
		TArray<FBox2D> Boxes;
		TMap<FIntPoint, TArray<int32>> Cells;
	};

	bool ArePiecesEqual(TConstArrayView<FCityPiece> A, TConstArrayView<FCityPiece> B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}

		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (!A[Index].Location.Equals(B[Index].Location) || !A[Index].Scale.Equals(B[Index].Scale)
				|| !FMath::IsNearlyEqual(A[Index].Yaw, B[Index].Yaw))
			{
				return false;
			}
		}
		return true;
	}

	// ---------------------------------------------------------------------------------------------------------
	// Street network
	// ---------------------------------------------------------------------------------------------------------

	FPolygon MakeSquare(const double Half)
	{
		return { FVector2D(-Half, -Half), FVector2D(Half, -Half), FVector2D(Half, Half), FVector2D(-Half, Half) };
	}

	// Turns a set of convex cells that tile the city into a graph: shared corners become one node, and an edge
	// with another cell's corner in the middle (a T-junction) is split there.
	FCityNetwork GraphFromCells(TConstArrayView<FPolygon> Cells)
	{
		FCityNetwork Network;
		constexpr double BucketSize = 100.0;
		TMap<FIntPoint, TArray<int32>> Buckets;
		const auto FindOrAddNode = [&](const FVector2D& Point) -> int32
		{
			const FIntPoint Key(FMath::FloorToInt32(Point.X / BucketSize), FMath::FloorToInt32(Point.Y / BucketSize));
			for (int32 DY = -1; DY <= 1; ++DY)
			{
				for (int32 DX = -1; DX <= 1; ++DX)
				{
					if (const TArray<int32>* Bucket = Buckets.Find(Key + FIntPoint(DX, DY)))
					{
						for (const int32 Index : *Bucket)
						{
							if (FVector2D::DistSquared(Network.Nodes[Index].Position, Point) < NodeTolerance * NodeTolerance)
							{
								return Index;
							}
						}
					}
				}
			}
			const int32 Index = Network.Nodes.AddDefaulted();
			Network.Nodes[Index].Position = Point;
			Buckets.FindOrAdd(Key).Add(Index);
			return Index;
		};

		TArray<TArray<int32>> CellNodes;
		for (const FPolygon& Cell : Cells)
		{
			if (Cell.Num() < 3)
			{
				continue;
			}
			TArray<int32>& Ids = CellNodes.AddDefaulted_GetRef();
			for (const FVector2D& Corner : Cell)
			{
				Ids.Add(FindOrAddNode(Corner));
			}
		}

		TSet<FIntPoint> Seen;
		const auto AddEdge = [&](const int32 U, const int32 V)
		{
			const FIntPoint Key(FMath::Min(U, V), FMath::Max(U, V));
			if (U != V && !Seen.Contains(Key))
			{
				Seen.Add(Key);
				FCityNetwork::FEdge& Edge = Network.Edges.AddDefaulted_GetRef();
				Edge.A = Key.X;
				Edge.B = Key.Y;
			}
		};

		for (const TArray<int32>& Ids : CellNodes)
		{
			for (int32 Index = 0; Index < Ids.Num(); ++Index)
			{
				const int32 A = Ids[Index];
				const int32 B = Ids[(Index + 1) % Ids.Num()];
				if (A == B)
				{
					continue;
				}

				const FVector2D PA = Network.Nodes[A].Position;
				const FVector2D PB = Network.Nodes[B].Position;
				FBox2D Box(ForceInit);
				Box += PA;
				Box += PB;
				Box = Box.ExpandBy(NodeTolerance);
				const double LengthSquared = FVector2D::DistSquared(PA, PB);

				TArray<TPair<double, int32>> Inside;
				for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
				{
					const FVector2D& P = Network.Nodes[Node].Position;
					if (Node != A && Node != B && Box.IsInside(P) && CityGeometry::DistanceToSegment(P, PA, PB) < NodeTolerance)
					{
						Inside.Emplace(FVector2D::DotProduct(P - PA, PB - PA) / LengthSquared, Node);
					}
				}
				Inside.Sort([](const TPair<double, int32>& L, const TPair<double, int32>& R) { return L.Key < R.Key; });

				int32 Previous = A;
				for (const TPair<double, int32>& Split : Inside)
				{
					AddEdge(Previous, Split.Value);
					Previous = Split.Value;
				}
				AddEdge(Previous, B);
			}
		}

		for (int32 EdgeIndex = 0; EdgeIndex < Network.Edges.Num(); ++EdgeIndex)
		{
			Network.Nodes[Network.Edges[EdgeIndex].A].Edges.Add(EdgeIndex);
			Network.Nodes[Network.Edges[EdgeIndex].B].Edges.Add(EdgeIndex);
		}
		Network.SortEdges();
		return Network;
	}

	// Smallest angle between consecutive streets at a node (360 for a dead end).
	double GetSmallestAngle(const FCityNetwork& Network, const int32 Node)
	{
		const TArray<int32>& Edges = Network.Nodes[Node].Edges;
		if (Edges.Num() < 2)
		{
			return 360.0;
		}

		double Smallest = 360.0;
		for (int32 Index = 0; Index < Edges.Num(); ++Index)
		{
			const double From = YawOf(Network.Direction(Edges[Index], Node));
			const double To = YawOf(Network.Direction(Edges[(Index + 1) % Edges.Num()], Node));
			double Gap = To - From;
			while (Gap < 0.0)
			{
				Gap += 360.0;
			}
			Smallest = FMath::Min(Smallest, Gap);
		}
		return Smallest;
	}

	// Nodes with a too sharp angle or a too short street.
	TArray<int32> FindViolations(const FCityParams& Params, const FCityNetwork& Network)
	{
		TSet<int32> Bad;
		const double MinAngle = FMath::Clamp(Params.MinAngle, 0.0, 85.0);
		for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
		{
			if (GetSmallestAngle(Network, Node) < MinAngle - 0.01)
			{
				Bad.Add(Node);
			}
		}
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			if (Network.Length(Edge) < Params.MinStreetLength)
			{
				Bad.Add(Network.Edges[Edge].A);
				Bad.Add(Network.Edges[Edge].B);
			}
		}
		TArray<int32> Result = Bad.Array();
		Result.Sort();
		return Result;
	}

	// Merges intersections joined by a street shorter than MinStreetLength into one. Voronoi diagrams make many of
	// these where four generator points are almost on a circle: two three-way intersections a few meters apart,
	// which a city would build as one four-way crossing. Intersections on the city edge stay on it.
	TArray<FPolygon> CollapseShortStreets(const FCityParams& Params, TConstArrayView<FPolygon> Cells, const double Half)
	{
		TArray<FPolygon> Result(Cells);
		for (int32 Pass = 0; Pass < 4; ++Pass)
		{
			const FCityNetwork Network = GraphFromCells(Result);
			TArray<int32> Parent;
			for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
			{
				Parent.Add(Node);
			}
			const auto Find = [&Parent](int32 Node)
			{
				while (Parent[Node] != Node)
				{
					Parent[Node] = Parent[Parent[Node]];
					Node = Parent[Node];
				}
				return Node;
			};

			bool bAnyShort = false;
			for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
			{
				if (Network.Length(Edge) < Params.MinStreetLength)
				{
					Parent[Find(Network.Edges[Edge].A)] = Find(Network.Edges[Edge].B);
					bAnyShort = true;
				}
			}
			if (!bAnyShort)
			{
				break;
			}

			// Where each group of merged intersections goes: a city corner wins, then the city edge, then the middle.
			const auto IsOnEdge = [Half](const FVector2D& P) { return FMath::Abs(FMath::Abs(P.X) - Half) < 1.0 || FMath::Abs(FMath::Abs(P.Y) - Half) < 1.0; };
			const auto IsCorner = [Half](const FVector2D& P) { return FMath::Abs(FMath::Abs(P.X) - Half) < 1.0 && FMath::Abs(FMath::Abs(P.Y) - Half) < 1.0; };
			TMap<int32, TArray<FVector2D>> Members;
			for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
			{
				Members.FindOrAdd(Find(Node)).Add(Network.Nodes[Node].Position);
			}
			TMap<int32, FVector2D> Target;
			for (const TPair<int32, TArray<FVector2D>>& Group : Members)
			{
				TArray<FVector2D> Chosen = Group.Value.FilterByPredicate(IsCorner);
				if (Chosen.IsEmpty())
				{
					Chosen = Group.Value.FilterByPredicate(IsOnEdge);
				}
				if (Chosen.IsEmpty())
				{
					Chosen = Group.Value;
				}
				FVector2D Sum = FVector2D::ZeroVector;
				for (const FVector2D& Point : Chosen)
				{
					Sum += Point;
				}
				Target.Add(Group.Key, Sum / Chosen.Num());
			}

			const auto Move = [&](const FVector2D& Point) -> FVector2D
			{
				for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
				{
					if (FVector2D::DistSquared(Network.Nodes[Node].Position, Point) < NodeTolerance * NodeTolerance)
					{
						return Target[Find(Node)];
					}
				}
				return Point;
			};

			TArray<FPolygon> Moved;
			for (const FPolygon& Cell : Result)
			{
				FPolygon NewCell;
				for (const FVector2D& Corner : Cell)
				{
					const FVector2D Point = Move(Corner);
					if (NewCell.IsEmpty() || FVector2D::DistSquared(NewCell.Last(), Point) > 1.0)
					{
						NewCell.Add(Point);
					}
				}
				while (NewCell.Num() > 1 && FVector2D::DistSquared(NewCell.Last(), NewCell[0]) <= 1.0)
				{
					NewCell.Pop();
				}
				// A cell that shrinks to nothing stays as an empty polygon, so cell i is still generator point i.
				if (NewCell.Num() < 3 || CityGeometry::SignedArea(NewCell) <= 1.0)
				{
					NewCell.Reset();
				}
				Moved.Add(MoveTemp(NewCell));
			}
			Result = MoveTemp(Moved);
		}
		return Result;
	}

	TArray<FPolygon> ComputeVoronoi(TConstArrayView<FVector2D> Sites, const FPolygon& Bounds)
	{
		TArray<FPolygon> Cells;
		Cells.Reserve(Sites.Num());
		for (int32 Index = 0; Index < Sites.Num(); ++Index)
		{
			const FVector2D Site = Sites[Index];
			TArray<TPair<double, int32>> Others;
			for (int32 Other = 0; Other < Sites.Num(); ++Other)
			{
				if (Other != Index)
				{
					Others.Emplace(FVector2D::DistSquared(Site, Sites[Other]), Other);
				}
			}
			Others.Sort([](const TPair<double, int32>& L, const TPair<double, int32>& R) { return L.Key != R.Key ? L.Key < R.Key : L.Value < R.Value; });

			// Each neighbour cuts away the half closer to it; once neighbours are too far to reach the cell, stop.
			FPolygon Cell = Bounds;
			for (const TPair<double, int32>& Other : Others)
			{
				double Reach = 0.0;
				for (const FVector2D& Corner : Cell)
				{
					Reach = FMath::Max(Reach, FVector2D::Distance(Site, Corner));
				}
				if (FMath::Sqrt(Other.Key) / 2.0 > Reach || Other.Key < 1.0)
				{
					if (Other.Key >= 1.0)
					{
						break;
					}
					continue;
				}
				const FVector2D OtherSite = Sites[Other.Value];
				Cell = CityGeometry::ClipHalfPlane(Cell, (Site + OtherSite) / 2.0, OtherSite - Site);
				if (Cell.IsEmpty())
				{
					break;
				}
			}
			Cells.Add(MoveTemp(Cell));
		}
		return Cells;
	}

	// Voronoi: generator points on a lattice, each moved up to Irregularity times half a cell. Then, while an
	// intersection is too sharp or a street too short, the points around it move to the center of their areas
	// (which evens the angles out), and if that is not enough the smallest of those areas is merged away.
	TArray<FPolygon> BuildVoronoiCells(const FCityParams& Params, const double Half, FRandomStream& Random)
	{
		const int32 PerSide = FMath::Clamp(FMath::RoundToInt32(2.0 * Half / Params.Spacing()), 1, MaxGeneratorsPerSide);
		const double Step = 2.0 * Half / PerSide;
		const double Irregularity = FMath::Clamp(Params.Irregularity, 0.0, 1.0);

		TArray<FVector2D> Sites;
		for (int32 Y = 0; Y < PerSide; ++Y)
		{
			for (int32 X = 0; X < PerSide; ++X)
			{
				const FVector2D Center(-Half + (X + 0.5) * Step, -Half + (Y + 0.5) * Step);
				const double JitterX = Random.FRandRange(-1.0, 1.0);
				const double JitterY = Random.FRandRange(-1.0, 1.0);
				Sites.Add(Center + FVector2D(JitterX, JitterY) * (Irregularity * Step * 0.5));
			}
		}

		const FPolygon Bounds = MakeSquare(Half);
		TArray<FPolygon> Cells;
		for (int32 Iteration = 0; Iteration < MaxNetworkIterations; ++Iteration)
		{
			Cells = CollapseShortStreets(Params, ComputeVoronoi(Sites, Bounds), Half);
			const FCityNetwork Network = GraphFromCells(Cells);
			const TArray<int32> Bad = FindViolations(Params, Network);
			if (Bad.IsEmpty() || Sites.Num() <= 1)
			{
				break;
			}

			TArray<int32> Affected;
			for (int32 Site = 0; Site < Cells.Num(); ++Site)
			{
				const bool bTouches = Cells[Site].ContainsByPredicate([&](const FVector2D& Corner)
				{
					return Bad.ContainsByPredicate([&](const int32 Node) { return FVector2D::DistSquared(Network.Nodes[Node].Position, Corner) < 25.0; });
				});
				if (bTouches)
				{
					Affected.Add(Site);
				}
			}
			if (Affected.IsEmpty())
			{
				break;
			}

			if (Iteration < RelaxIterations)
			{
				for (const int32 Site : Affected)
				{
					if (!Cells[Site].IsEmpty())
					{
						Sites[Site] = CityGeometry::Centroid(Cells[Site]);
					}
				}
			}
			else
			{
				int32 Smallest = Affected[0];
				for (const int32 Site : Affected)
				{
					if (FMath::Abs(CityGeometry::SignedArea(Cells[Site])) < FMath::Abs(CityGeometry::SignedArea(Cells[Smallest])))
					{
						Smallest = Site;
					}
				}
				Sites.RemoveAt(Smallest);
			}
		}

		Cells.RemoveAll([](const FPolygon& Cell) { return Cell.Num() < 3; });
		return Cells;
	}

	// Subdivision: cuts the biggest pieces with straight streets until every piece is about one block. A cut
	// crosses the longest side of the piece, near its middle and square to it; Irregularity moves it off the middle
	// and tilts it. A cut is only accepted if it meets both sides at MinAngle or more and keeps MinStreetLength from
	// every existing corner on those sides (or lands exactly on one, which makes a four-way crossing).
	TArray<FPolygon> BuildSubdivisionCells(const FCityParams& Params, const double Half, FRandomStream& Random)
	{
		const double Irregularity = FMath::Clamp(Params.Irregularity, 0.0, 1.0);
		const double MinAngle = FMath::Clamp(Params.MinAngle, 0.0, 85.0);
		const double MinLength = Params.MinStreetLength;
		const double TargetArea = FMath::Square(Params.Spacing());

		TArray<FVector2D> Corners;
		TArray<FPolygon> Pending = { MakeSquare(Half) };
		Corners.Append(Pending[0]);
		TArray<FPolygon> Cells;

		// A corner already on the segment and close to Point, to snap to.
		const auto FindSnap = [&](const FVector2D& Point, const FVector2D& A, const FVector2D& B) -> TOptional<FVector2D>
		{
			TOptional<FVector2D> Best;
			double BestDistance = MinLength;
			for (const FVector2D& Corner : Corners)
			{
				const double Distance = FVector2D::Distance(Corner, Point);
				if (Distance < BestDistance && FVector2D::Distance(Corner, A) > 1.0 && FVector2D::Distance(Corner, B) > 1.0
					&& CityGeometry::DistanceToSegment(Corner, A, B) < 1.0)
				{
					Best = Corner;
					BestDistance = Distance;
				}
			}
			return Best;
		};

		for (int32 Next = 0; Next < Pending.Num(); ++Next)
		{
			const FPolygon Piece = Pending[Next];
			const double Area = CityGeometry::SignedArea(Piece);
			const double Threshold = 1.4 * TargetArea * (1.0 + Irregularity * Random.FRandRange(-0.4, 0.4));
			if (Area <= Threshold)
			{
				Cells.Add(Piece);
				continue;
			}

			// Sides from longest to shortest; the first attempts use the longest one.
			TArray<int32> Sides;
			for (int32 Index = 0; Index < Piece.Num(); ++Index)
			{
				Sides.Add(Index);
			}
			Sides.StableSort([&Piece](const int32 L, const int32 R)
			{
				return FVector2D::DistSquared(Piece[L], Piece[(L + 1) % Piece.Num()]) > FVector2D::DistSquared(Piece[R], Piece[(R + 1) % Piece.Num()]);
			});

			bool bSplit = false;
			for (int32 Attempt = 0; Attempt < CutAttempts && !bSplit; ++Attempt)
			{
				const bool bStraight = Attempt >= CutAttempts - 4;
				const int32 Side = Sides[FMath::Min(Attempt / 8, Sides.Num() - 1)];
				const FVector2D A = Piece[Side];
				const FVector2D B = Piece[(Side + 1) % Piece.Num()];
				const FVector2D Along = (B - A).GetSafeNormal();
				const double SideLength = FVector2D::Distance(A, B);

				const double Fraction = 0.5 + (bStraight ? 0.0 : Irregularity * Random.FRandRange(-0.3, 0.3));
				FVector2D Start = A + Along * (SideLength * Fraction);
				if (const TOptional<FVector2D> Snap = FindSnap(Start, A, B))
				{
					Start = *Snap;
				}

				// Into the piece (counter-clockwise polygons have their inside on the left), tilted by the irregularity.
				const double Tilt = bStraight ? 0.0 : Irregularity * Random.FRandRange(-35.0, 35.0);
				FVector2D Direction = Rotate(FVector2D(-Along.Y, Along.X), Tilt);

				// Where the cut leaves the piece.
				int32 ExitSide = INDEX_NONE;
				double ExitT = TNumericLimits<double>::Max();
				for (int32 Index = 0; Index < Piece.Num(); ++Index)
				{
					if (Index == Side)
					{
						continue;
					}
					const FVector2D C = Piece[Index];
					const FVector2D D = Piece[(Index + 1) % Piece.Num()];
					const double Denominator = Cross(Direction, D - C);
					if (FMath::Abs(Denominator) < UE_KINDA_SMALL_NUMBER)
					{
						continue;
					}
					const double T = Cross(C - Start, D - C) / Denominator;
					const double U = Cross(C - Start, Direction) / Denominator;
					if (T > 1.0 && U >= -1e-6 && U <= 1.0 + 1e-6 && T < ExitT)
					{
						ExitT = T;
						ExitSide = Index;
					}
				}
				if (ExitSide == INDEX_NONE)
				{
					continue;
				}

				const FVector2D C = Piece[ExitSide];
				const FVector2D D = Piece[(ExitSide + 1) % Piece.Num()];
				FVector2D End = Start + Direction * ExitT;
				if (const TOptional<FVector2D> Snap = FindSnap(End, C, D))
				{
					End = *Snap;
				}
				Direction = (End - Start).GetSafeNormal();

				// Angles with both sides, length of the cut and distance to the corners it does not land on.
				const auto AcuteAngle = [](const FVector2D& L, const FVector2D& R)
				{
					const double Angle = CityGeometry::AngleBetween(L, R);
					return FMath::Min(Angle, 180.0 - Angle);
				};
				const auto FarFromCorners = [&](const FVector2D& Point, const FVector2D& P, const FVector2D& Q)
				{
					if (Corners.ContainsByPredicate([&Point](const FVector2D& Corner) { return FVector2D::DistSquared(Corner, Point) < 1.0; }))
					{
						return true;
					}
					return !Corners.ContainsByPredicate([&](const FVector2D& Corner)
					{
						return FVector2D::Distance(Corner, Point) < MinLength && CityGeometry::DistanceToSegment(Corner, P, Q) < 1.0;
					});
				};
				if (FVector2D::Distance(Start, End) < MinLength
					|| AcuteAngle(Direction, B - A) < MinAngle || AcuteAngle(Direction, D - C) < MinAngle
					|| !FarFromCorners(Start, A, B) || !FarFromCorners(End, C, D))
				{
					continue;
				}

				const FVector2D Normal(Direction.Y, -Direction.X);
				FPolygon Left = CityGeometry::ClipHalfPlane(Piece, Start, Normal);
				FPolygon Right = CityGeometry::ClipHalfPlane(Piece, Start, -Normal);
				const double MinArea = FMath::Square(MinLength);
				if (Left.IsEmpty() || Right.IsEmpty() || CityGeometry::SignedArea(Left) < MinArea || CityGeometry::SignedArea(Right) < MinArea)
				{
					continue;
				}

				Corners.AddUnique(Start);
				Corners.AddUnique(End);
				Pending.Add(MoveTemp(Left));
				Pending.Add(MoveTemp(Right));
				bSplit = true;
			}

			if (!bSplit)
			{
				Cells.Add(Piece);
			}
		}
		return Cells;
	}

	// At a node, pairs the streets that continue each other (bending at most StrokeMaxBend), straightest first.
	TArray<TPair<int32, int32>> PairEdgesAtNode(const FCityNetwork& Network, const int32 Node, const double MaxBend)
	{
		const TArray<int32>& Edges = Network.Nodes[Node].Edges;
		struct FCandidate
		{
			double Bend;
			int32 First;
			int32 Second;
		};
		TArray<FCandidate> Candidates;
		for (int32 I = 0; I < Edges.Num(); ++I)
		{
			for (int32 J = I + 1; J < Edges.Num(); ++J)
			{
				const double Bend = 180.0 - CityGeometry::AngleBetween(Network.Direction(Edges[I], Node), Network.Direction(Edges[J], Node));
				if (Bend <= MaxBend)
				{
					Candidates.Add({ Bend, FMath::Min(Edges[I], Edges[J]), FMath::Max(Edges[I], Edges[J]) });
				}
			}
		}
		Candidates.Sort([](const FCandidate& L, const FCandidate& R)
		{
			return L.Bend != R.Bend ? L.Bend < R.Bend : (L.First != R.First ? L.First < R.First : L.Second < R.Second);
		});

		TArray<TPair<int32, int32>> Pairs;
		TSet<int32> Used;
		for (const FCandidate& Candidate : Candidates)
		{
			if (!Used.Contains(Candidate.First) && !Used.Contains(Candidate.Second))
			{
				Used.Add(Candidate.First);
				Used.Add(Candidate.Second);
				Pairs.Emplace(Candidate.First, Candidate.Second);
			}
		}
		return Pairs;
	}

	// Joins segments that continue each other into streets (strokes), numbers them from the longest, and makes
	// the longest AvenueRatio of them avenues (main streets), which also get the avenue width.
	void AssignStrokes(const FCityParams& Params, FCityNetwork& Network, const int32 Seed)
	{
		TArray<int32> Parent;
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			Parent.Add(Edge);
		}
		const auto Find = [&Parent](int32 Edge)
		{
			while (Parent[Edge] != Edge)
			{
				Parent[Edge] = Parent[Parent[Edge]];
				Edge = Parent[Edge];
			}
			return Edge;
		};
		for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
		{
			for (const TPair<int32, int32>& Pair : PairEdgesAtNode(Network, Node, Params.StrokeMaxBend))
			{
				Parent[Find(Pair.Key)] = Find(Pair.Value);
			}
		}

		struct FStroke
		{
			TArray<int32> Edges;
			double Length = 0.0;
			float TieBreak = 0.0f;
		};
		TMap<int32, int32> StrokeOfRoot;
		TArray<FStroke> Strokes;
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			const int32 Root = Find(Edge);
			int32* StrokeIndex = StrokeOfRoot.Find(Root);
			if (!StrokeIndex)
			{
				StrokeIndex = &StrokeOfRoot.Add(Root, Strokes.AddDefaulted());
				Strokes[*StrokeIndex].TieBreak = MakeStream(CityLayout::SeedFromPosition(FVector(Network.Midpoint(Edge), 0.0)), Seed, StrokeSalt).FRand();
			}
			Strokes[*StrokeIndex].Edges.Add(Edge);
			Strokes[*StrokeIndex].Length += Network.Length(Edge);
		}

		Strokes.StableSort([](const FStroke& L, const FStroke& R)
		{
			const double LengthL = FMath::RoundToDouble(L.Length);
			const double LengthR = FMath::RoundToDouble(R.Length);
			return LengthL != LengthR ? LengthL > LengthR : L.TieBreak < R.TieBreak;
		});

		const int32 MajorCount = FMath::Clamp(FMath::RoundToInt32(FMath::Clamp(Params.AvenueRatio, 0.0, 1.0) * Strokes.Num()), 0, Strokes.Num());
		for (int32 Rank = 0; Rank < Strokes.Num(); ++Rank)
		{
			for (const int32 Edge : Strokes[Rank].Edges)
			{
				Network.Edges[Edge].Stroke = Rank;
				Network.Edges[Edge].bMajor = Rank < MajorCount;
				Network.Edges[Edge].Width = CityLayout::GetStreetWidth(Params, Rank < MajorCount);
			}
		}
	}

	// Breadth-first number of streets from the node nearest the south-west corner (the start of the green wave).
	TArray<int32> GetHops(const FCityNetwork& Network)
	{
		TArray<int32> Hops;
		Hops.Init(INDEX_NONE, Network.Nodes.Num());
		if (Network.Nodes.IsEmpty())
		{
			return Hops;
		}

		int32 Start = 0;
		for (int32 Node = 1; Node < Network.Nodes.Num(); ++Node)
		{
			const FVector2D& P = Network.Nodes[Node].Position;
			const FVector2D& S = Network.Nodes[Start].Position;
			if (P.X + P.Y < S.X + S.Y - 1.0)
			{
				Start = Node;
			}
		}

		TArray<int32> Queue = { Start };
		Hops[Start] = 0;
		for (int32 Next = 0; Next < Queue.Num(); ++Next)
		{
			const int32 Node = Queue[Next];
			for (const int32 Edge : Network.Nodes[Node].Edges)
			{
				const int32 Other = Network.Other(Edge, Node);
				if (Hops[Other] == INDEX_NONE)
				{
					Hops[Other] = Hops[Node] + 1;
					Queue.Add(Other);
				}
			}
		}
		return Hops;
	}

	// One right-triangle prism (the wedge mesh: legs along local +X and +Y, 100 units long, Z from -50 to 50)
	// with its right angle at Corner and its legs reaching LegA and LegB.
	void AddWedge(const FVector2D& Corner, FVector2D LegA, FVector2D LegB, const double CenterZ, const double Thickness, TArray<FCityPiece>& OutPieces)
	{
		if (LegA.Size() < 0.5 || LegB.Size() < 0.5)
		{
			return;
		}
		if (Cross(LegA, LegB) < 0.0)
		{
			Swap(LegA, LegB);
		}

		FCityPiece& Wedge = OutPieces.AddDefaulted_GetRef();
		Wedge.Location = FVector(Corner, CenterZ);
		Wedge.Yaw = YawOf(LegA);
		Wedge.Scale = FVector(LegA.Size() / 100.0, LegB.Size() / 100.0, Thickness / 100.0);
		Wedge.LocalBounds = FBox(FVector(0.0, 0.0, -50.0), FVector(100.0, 100.0, 50.0));
		Wedge.Shape = ECityShape::Wedge;
		Wedge.Seed = CityLayout::SeedFromPosition(Wedge.Location);
	}

	const FCityBlockShape* FindShape(TConstArrayView<FCityBlockShape> Shapes, const int32 BlockID)
	{
		return Shapes.FindByPredicate([BlockID](const FCityBlockShape& Shape) { return Shape.ID == BlockID; });
	}

	double SidewalkTopZ(const FCityParams& Params, const FCityNetwork& Network)
	{
		return Network.GroundZ + Params.SidewalkHeight;
	}

	double RoadTopZ(const FCityParams& Params, const FCityNetwork& Network)
	{
		return Network.GroundZ + Params.RoadThickness;
	}
}

// -------------------------------------------------------------------------------------------------------------
// Basic types
// -------------------------------------------------------------------------------------------------------------

double FCityParams::Spacing() const
{
	return GeneratorDensity > 0.0 ? FMath::Sqrt(1.0e8 / GeneratorDensity) : 0.0;
}

int32 FCityParams::GeneratorCount() const
{
	const double Step = Spacing();
	return Step > 0.0 ? FMath::Square(FMath::Clamp(FMath::RoundToInt32(CitySize / Step), 1, MaxGeneratorsPerSide)) : 0;
}

bool FCityParams::IsValid(FString* OutError) const
{
	FString Error;
	if (CitySize <= 0.0 || GeneratorDensity <= 0.0 || StreetWidth <= 0.0 || AvenueWidth <= 0.0 || SidewalkWidth < 0.0 || LotSize <= 0.0 || PropSpacing <= 0.0)
	{
		Error = TEXT("CitySize, GeneratorDensity, StreetWidth, AvenueWidth, LotSize and PropSpacing must be positive, and SidewalkWidth not negative.");
	}
	else if (Spacing() < 2.0 * MinStreetLength)
	{
		Error = FString::Printf(TEXT("GeneratorDensity is too high: blocks would be smaller than %.0f m. Use at most %.1f points per hectare."),
			2.0 * MinStreetLength / 100.0, 1.0e8 / FMath::Square(2.0 * MinStreetLength));
	}
	else if (CitySize / Spacing() > MaxGeneratorsPerSide)
	{
		Error = FString::Printf(TEXT("The city would have more than %d generator points per side. Lower GeneratorDensity or CitySize."), MaxGeneratorsPerSide);
	}
	else if (MinAngle < 0.0 || MinAngle > 85.0)
	{
		Error = TEXT("MinAngle must be between 0 and 85 degrees.");
	}

	if (OutError)
	{
		*OutError = Error;
	}
	return Error.IsEmpty();
}

FCityPiece FCityPiece::MakeBox(const FVector& Center, const FVector& Size, const double Yaw)
{
	FCityPiece Piece;
	Piece.Location = Center;
	Piece.Yaw = Yaw;
	Piece.Scale = Size.ComponentMax(FVector(0.01)) / 100.0;
	Piece.Seed = CityLayout::SeedFromPosition(Center);
	return Piece;
}

FTransform FCityPiece::GetTransform() const
{
	return FTransform(FRotator(Pitch, Yaw, Roll), Location, Scale);
}

FBox FCityPiece::GetWorldBox() const
{
	return LocalBounds.TransformBy(GetTransform());
}

FBox2D FCityPiece::GetFootprint() const
{
	const FBox WorldBox = GetWorldBox();
	return FBox2D(FVector2D(WorldBox.Min), FVector2D(WorldBox.Max));
}

CityGeometry::FPolygon FCityPiece::GetFootprintPolygon() const
{
	const FTransform Transform = GetTransform();
	TArray<FVector2D> Corners;
	for (int32 Corner = 0; Corner < 8; ++Corner)
	{
		const FVector Local(
			(Corner & 1) ? LocalBounds.Max.X : LocalBounds.Min.X,
			(Corner & 2) ? LocalBounds.Max.Y : LocalBounds.Min.Y,
			(Corner & 4) ? LocalBounds.Max.Z : LocalBounds.Min.Z);
		Corners.Add(FVector2D(Transform.TransformPosition(Local)));
	}
	return CityGeometry::ConvexHull(MoveTemp(Corners));
}

int32 FCityNetwork::Other(const int32 Edge, const int32 Node) const
{
	return Edges[Edge].A == Node ? Edges[Edge].B : Edges[Edge].A;
}

FVector2D FCityNetwork::Direction(const int32 Edge, const int32 FromNode) const
{
	return (Nodes[Other(Edge, FromNode)].Position - Nodes[FromNode].Position).GetSafeNormal();
}

double FCityNetwork::Length(const int32 Edge) const
{
	return FVector2D::Distance(Nodes[Edges[Edge].A].Position, Nodes[Edges[Edge].B].Position);
}

FVector2D FCityNetwork::Midpoint(const int32 Edge) const
{
	return (Nodes[Edges[Edge].A].Position + Nodes[Edges[Edge].B].Position) / 2.0;
}

double FCityNetwork::HalfWidth(const int32 Edge) const
{
	return Edges[Edge].Width / 2.0;
}

double FCityNetwork::NodeRadius(const int32 Node) const
{
	double Radius = 0.0;
	for (const int32 Edge : Nodes[Node].Edges)
	{
		Radius = FMath::Max(Radius, HalfWidth(Edge));
	}
	return Radius > 0.0 ? Radius : 400.0;
}

FVector2D FCityNetwork::GetCenter() const
{
	FBox2D Box(ForceInit);
	for (const FNode& Node : Nodes)
	{
		Box += Node.Position;
	}
	return Box.bIsValid ? Box.GetCenter() : FVector2D::ZeroVector;
}

void FCityNetwork::SortEdges()
{
	for (int32 Node = 0; Node < Nodes.Num(); ++Node)
	{
		Nodes[Node].Edges.StableSort([this, Node](const int32 L, const int32 R)
		{
			return YawOf(Direction(L, Node)) < YawOf(Direction(R, Node));
		});
	}
}

int32 CityLayout::SeedFromPosition(const FVector& Position)
{
	uint32 Hash = GetTypeHash(FMath::RoundToInt64(Position.X));
	Hash = HashCombine(Hash, GetTypeHash(FMath::RoundToInt64(Position.Y)));
	Hash = HashCombine(Hash, GetTypeHash(FMath::RoundToInt64(Position.Z)));
	return static_cast<int32>(Hash);
}

// -------------------------------------------------------------------------------------------------------------
// Network and blocks
// -------------------------------------------------------------------------------------------------------------

void CityLayout::BuildNetwork(const FCityParams& Params, const FVector& Origin, const int32 Seed, TArray<FCityPiece>& OutCrossings, TArray<FCityPiece>& OutStreets)
{
	OutCrossings.Reset();
	OutStreets.Reset();
	if (!Params.IsValid())
	{
		return;
	}

	FRandomStream Random(static_cast<int32>(HashCombine(static_cast<uint32>(Seed), NetworkSalt)));
	const double Half = Params.CitySize / 2.0;
	const TArray<FPolygon> Cells = Params.StreetLayout == ECityStreetLayout::Subdivision
		? BuildSubdivisionCells(Params, Half, Random)
		: BuildVoronoiCells(Params, Half, Random);

	FCityNetwork Network = GraphFromCells(Cells);
	AssignStrokes(Params, Network, Seed);

	const FVector2D Offset(Origin);
	const double RoadZ = Origin.Z + Params.RoadThickness / 2.0;
	for (int32 NodeIndex = 0; NodeIndex < Network.Nodes.Num(); ++NodeIndex)
	{
		const double Diameter = 2.0 * Network.NodeRadius(NodeIndex);
		FCityPiece& Crossing = OutCrossings.Add_GetRef(FCityPiece::MakeBox(FVector(Network.Nodes[NodeIndex].Position + Offset, RoadZ), FVector(Diameter, Diameter, Params.RoadThickness)));
		Crossing.Shape = ECityShape::Cylinder;
	}
	for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
	{
		const FVector2D Direction = Network.Direction(Edge, Network.Edges[Edge].A);
		FCityPiece& Street = OutStreets.Add_GetRef(FCityPiece::MakeBox(FVector(Network.Midpoint(Edge) + Offset, RoadZ),
			FVector(Network.Length(Edge), Network.Edges[Edge].Width, Params.RoadThickness), YawOf(Direction)));
		Street.bMajor = Network.Edges[Edge].bMajor;
		Street.Stroke = Network.Edges[Edge].Stroke;
	}
}

FCityNetwork CityLayout::MakeNetwork(TConstArrayView<FCityPiece> Crossings, TConstArrayView<FCityPiece> Streets)
{
	FCityNetwork Network;
	constexpr double BucketSize = 100.0;
	constexpr double MatchTolerance = 20.0;
	TMap<FIntPoint, TArray<int32>> Buckets;
	for (int32 Index = 0; Index < Crossings.Num(); ++Index)
	{
		const FVector2D Position(Crossings[Index].Location);
		Network.Nodes.AddDefaulted_GetRef().Position = Position;
		Buckets.FindOrAdd(FIntPoint(FMath::FloorToInt32(Position.X / BucketSize), FMath::FloorToInt32(Position.Y / BucketSize))).Add(Index);
	}
	if (!Crossings.IsEmpty())
	{
		Network.GroundZ = Crossings[0].GetWorldBox().Min.Z;
	}

	const auto FindNode = [&](const FVector2D& Point) -> int32
	{
		const FIntPoint Key(FMath::FloorToInt32(Point.X / BucketSize), FMath::FloorToInt32(Point.Y / BucketSize));
		int32 Best = INDEX_NONE;
		double BestDistance = MatchTolerance;
		for (int32 DY = -1; DY <= 1; ++DY)
		{
			for (int32 DX = -1; DX <= 1; ++DX)
			{
				if (const TArray<int32>* Bucket = Buckets.Find(Key + FIntPoint(DX, DY)))
				{
					for (const int32 Index : *Bucket)
					{
						const double Distance = FVector2D::Distance(Network.Nodes[Index].Position, Point);
						if (Distance < BestDistance)
						{
							Best = Index;
							BestDistance = Distance;
						}
					}
				}
			}
		}
		return Best;
	};

	for (const FCityPiece& Street : Streets)
	{
		const double Radians = FMath::DegreesToRadians(Street.Yaw);
		const FVector2D Axis(FMath::Cos(Radians), FMath::Sin(Radians));
		const double HalfLength = Street.Scale.X * Street.LocalBounds.Max.X;
		const int32 A = FindNode(FVector2D(Street.Location) - Axis * HalfLength);
		const int32 B = FindNode(FVector2D(Street.Location) + Axis * HalfLength);

		// Keep the indices of the streets: edge i is street i even if one could not be matched.
		FCityNetwork::FEdge& Edge = Network.Edges.AddDefaulted_GetRef();
		Edge.A = A;
		Edge.B = B;
		Edge.bMajor = Street.bMajor;
		Edge.Stroke = Street.Stroke;
		Edge.Width = Street.Scale.Y * (Street.LocalBounds.Max.Y - Street.LocalBounds.Min.Y);
	}

	for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
	{
		const FCityNetwork::FEdge& Data = Network.Edges[Edge];
		if (Data.A != INDEX_NONE && Data.B != INDEX_NONE && Data.A != Data.B)
		{
			Network.Nodes[Data.A].Edges.Add(Edge);
			Network.Nodes[Data.B].Edges.Add(Edge);
		}
	}
	Network.SortEdges();
	return Network;
}

TArray<FCityBlockShape> CityLayout::BuildBlockShapes(const FCityParams& Params, const FCityNetwork& Network)
{
	// Walk every street in both directions, always turning to the next street clockwise at each node: that
	// goes around one face with the face on the left. Faces going counter-clockwise are the blocks; the one
	// going clockwise is the outside of the city.
	TArray<FCityBlockShape> Shapes;
	TSet<FIntPoint> Visited;
	for (int32 StartEdge = 0; StartEdge < Network.Edges.Num(); ++StartEdge)
	{
		const FCityNetwork::FEdge& Start = Network.Edges[StartEdge];
		if (Start.A == INDEX_NONE || Start.B == INDEX_NONE)
		{
			continue;
		}

		for (const int32 From : { Start.A, Start.B })
		{
			if (Visited.Contains(FIntPoint(StartEdge, From)))
			{
				continue;
			}

			FPolygon Face;
			TArray<int32> FaceEdges;
			int32 Edge = StartEdge;
			int32 Node = From;
			for (int32 Guard = 0; Guard < Network.Edges.Num() * 2 + 2 && !Visited.Contains(FIntPoint(Edge, Node)); ++Guard)
			{
				Visited.Add(FIntPoint(Edge, Node));
				Face.Add(Network.Nodes[Node].Position);
				FaceEdges.Add(Edge);
				const int32 To = Network.Other(Edge, Node);
				const TArray<int32>& Around = Network.Nodes[To].Edges;
				const int32 Position = Around.IndexOfByKey(Edge);
				Edge = Around[(Position - 1 + Around.Num()) % Around.Num()];
				Node = To;
			}

			if (Face.Num() < 3 || CityGeometry::SignedArea(Face) <= 0.0)
			{
				continue;
			}

			FCityBlockShape Shape;
			Shape.Face = MoveTemp(Face);
			Shape.Edges = MoveTemp(FaceEdges);

			// Each side follows its own street: the curb is half that street's width in, the inside a sidewalk more.
			TArray<double> CurbDistances;
			TArray<double> InnerDistances;
			for (const int32 SideEdge : Shape.Edges)
			{
				CurbDistances.Add(Network.HalfWidth(SideEdge));
				InnerDistances.Add(Network.HalfWidth(SideEdge) + Params.SidewalkWidth);
			}
			Shape.Curb = CityGeometry::Inset(Shape.Face, CurbDistances);
			if (Shape.Curb.IsEmpty())
			{
				continue;
			}
			Shape.Inner = CityGeometry::Inset(Shape.Face, InnerDistances);
			Shape.Center = CityGeometry::Centroid(Shape.Curb);
			Shape.ID = Shapes.Num();
			Shapes.Add(MoveTemp(Shape));
		}
	}
	return Shapes;
}

TArray<FCityPiece> CityLayout::BuildBlocks(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes)
{
	TArray<FCityPiece> Blocks;
	const double TopZ = SidewalkTopZ(Params, Network);
	for (const FCityBlockShape& Shape : Shapes)
	{
		// The point's box covers the block, so it reads right in the PCG debug view.
		const FBox2D Bounds = CityGeometry::Bounds(Shape.Curb);
		FCityPiece& Block = Blocks.AddDefaulted_GetRef();
		Block.Location = FVector(Shape.Center, TopZ - Params.SidewalkHeight / 2.0);
		Block.LocalBounds = FBox(FVector(Bounds.Min - Shape.Center, -Params.SidewalkHeight / 2.0), FVector(Bounds.Max - Shape.Center, Params.SidewalkHeight / 2.0));
		Block.Seed = SeedFromPosition(Block.Location);
		Block.BlockID = Shape.ID;
		Block.BlockCenter = FVector(Shape.Center, TopZ);
	}
	return Blocks;
}

TArray<FCityPiece> CityLayout::FillPolygon(TConstArrayView<FVector2D> Polygon, const double CenterZ, const double Thickness)
{
	// Fan of triangles from the first corner; each triangle is two right triangles split by its height over
	// the longest side, and a right triangle is the wedge mesh scaled and turned.
	TArray<FCityPiece> Pieces;
	for (int32 Index = 1; Index + 1 < Polygon.Num(); ++Index)
	{
		const FVector2D Corners[3] = { Polygon[0], Polygon[Index], Polygon[Index + 1] };
		if (FMath::Abs(Cross(Corners[1] - Corners[0], Corners[2] - Corners[0])) < 2.0)
		{
			continue;
		}

		int32 Longest = 0;
		for (int32 Side = 1; Side < 3; ++Side)
		{
			if (FVector2D::DistSquared(Corners[Side], Corners[(Side + 1) % 3]) > FVector2D::DistSquared(Corners[Longest], Corners[(Longest + 1) % 3]))
			{
				Longest = Side;
			}
		}
		const FVector2D X = Corners[Longest];
		const FVector2D Y = Corners[(Longest + 1) % 3];
		const FVector2D Apex = Corners[(Longest + 2) % 3];
		const FVector2D Along = (Y - X).GetSafeNormal();
		const FVector2D Foot = X + Along * FVector2D::DotProduct(Apex - X, Along);

		AddWedge(Foot, X - Foot, Apex - Foot, CenterZ, Thickness, Pieces);
		AddWedge(Foot, Y - Foot, Apex - Foot, CenterZ, Thickness, Pieces);
	}
	return Pieces;
}

TArray<FCityPiece> CityLayout::BuildBlockTiles(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes)
{
	TArray<FCityPiece> Tiles;
	const double CenterZ = SidewalkTopZ(Params, Network) - Params.SidewalkHeight / 2.0;
	for (const FCityBlockShape& Shape : Shapes)
	{
		for (FCityPiece& Tile : FillPolygon(Shape.Curb, CenterZ, Params.SidewalkHeight))
		{
			Tile.BlockID = Shape.ID;
			Tiles.Add(Tile);
		}
	}
	return Tiles;
}

void CityLayout::SplitParks(const FCityParams& Params, TConstArrayView<FCityPiece> Blocks, const int32 Seed, TArray<FCityPiece>& OutBuildable, TArray<FCityPiece>& OutParks)
{
	OutBuildable.Reset();
	OutParks.Reset();

	// Sorting by a seeded value per block and taking the first ones gives exactly the requested share,
	// always the same blocks for the same seed.
	TArray<TPair<float, int32>> Order;
	for (int32 Index = 0; Index < Blocks.Num(); ++Index)
	{
		Order.Emplace(MakeStream(Blocks[Index].Seed, Seed, ParkSalt).FRand(), Index);
	}
	Order.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B)
	{
		return A.Key != B.Key ? A.Key < B.Key : A.Value < B.Value;
	});

	const int32 ParkCount = FMath::Clamp(FMath::RoundToInt(FMath::Clamp(Params.ParkRatio, 0.0, 1.0) * Blocks.Num()), 0, Blocks.Num());
	TBitArray<> IsPark(false, Blocks.Num());
	for (int32 Rank = 0; Rank < ParkCount; ++Rank)
	{
		IsPark[Order[Rank].Value] = true;
	}

	for (int32 Index = 0; Index < Blocks.Num(); ++Index)
	{
		(IsPark[Index] ? OutParks : OutBuildable).Add(Blocks[Index]);
	}
}

void CityLayout::BuildParkVegetation(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Parks, const int32 Seed, TArray<FCityPiece>& OutLawns, TArray<FCityPiece>& OutTrees, TArray<FCityPiece>& OutBushes)
{
	OutLawns.Reset();
	OutTrees.Reset();
	OutBushes.Reset();

	const double Variation = FMath::Clamp(Params.VegetationScaleVariation, 0.0, 1.0);
	const double TreeDensity = FMath::Clamp(Params.ParkTreeDensity, 0.0, 1.0);
	const double TopZ = SidewalkTopZ(Params, Network);

	for (const FCityPiece& Park : Parks)
	{
		// The park fills the inside of the block; the sidewalk ring stays for the street props.
		const FCityBlockShape* Shape = FindShape(Shapes, Park.BlockID);
		if (!Shape || Shape->Inner.IsEmpty())
		{
			continue;
		}

		for (FCityPiece& Lawn : FillPolygon(Shape->Inner, TopZ + Params.LawnThickness / 2.0, Params.LawnThickness))
		{
			Lawn.BlockID = Park.BlockID;
			OutLawns.Add(Lawn);
		}

		// A grid of cells over the park; each plant stays inside its cell and inside the park.
		const double GroundZ = TopZ + Params.LawnThickness;
		const FBox2D Bounds = CityGeometry::Bounds(Shape->Inner);
		const FVector2D Size = Bounds.GetSize();
		const FIntPoint Cells(FMath::Max(1, FMath::FloorToInt(Size.X / Params.ParkCellSize)), FMath::Max(1, FMath::FloorToInt(Size.Y / Params.ParkCellSize)));
		const FVector2D CellSize(Size.X / Cells.X, Size.Y / Cells.Y);

		for (int32 J = 0; J < Cells.Y; ++J)
		{
			for (int32 I = 0; I < Cells.X; ++I)
			{
				const FVector CellCenter(Bounds.Min + FVector2D(I + 0.5, J + 0.5) * CellSize, GroundZ);
				FRandomStream Random = MakeStream(SeedFromPosition(CellCenter), Seed, VegetationSalt);

				const bool bTree = Random.FRand() < TreeDensity;
				const bool bBush = !bTree && Random.FRand() < Params.ParkBushChance;
				if (!bTree && !bBush)
				{
					continue;
				}

				const double ScaleFactor = 1.0 + Variation * Random.FRandRange(-0.5, 0.5);
				const double Yaw = Random.FRandRange(0.0, 360.0);
				FCityPiece Plant = bTree
					? MakePlant(CellCenter, Params.ParkTreeScale * ScaleFactor, Yaw, Params.ParkTreeCrownLocal, Params.ParkTreeHeightLocal)
					: MakePlant(CellCenter, Params.ParkBushScale * ScaleFactor, Yaw, Params.ParkBushSizeLocal, Params.ParkBushSizeLocal);

				const FVector2D Margin = ((CellSize - Plant.GetFootprint().GetSize()) / 2.0).ComponentMax(FVector2D::ZeroVector);
				Plant.Location += FVector(Random.FRandRange(-1.0, 1.0) * Margin.X, Random.FRandRange(-1.0, 1.0) * Margin.Y, 0.0);

				const FPolygon Outline = Plant.GetFootprintPolygon();
				if (!Outline.ContainsByPredicate([Shape](const FVector2D& Corner) { return !CityGeometry::Contains(Shape->Inner, Corner, -1.0); }))
				{
					Plant.Seed = SeedFromPosition(Plant.Location);
					Plant.BlockID = Park.BlockID;
					(bTree ? OutTrees : OutBushes).Add(Plant);
				}
			}
		}
	}
}

TArray<FCityPiece> CityLayout::BuildLots(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Blocks)
{
	TArray<FCityPiece> Lots;
	const double TopZ = SidewalkTopZ(Params, Network);
	const double Depth = Params.LotSize;
	const FVector2D CityCenter = Network.GetCenter();

	for (const FCityPiece& Block : Blocks)
	{
		const FCityBlockShape* Shape = FindShape(Shapes, Block.BlockID);
		if (!Shape || Shape->Inner.Num() < 3)
		{
			continue;
		}

		const FPolygon& Inner = Shape->Inner;
		TArray<FPolygon> Kept;
		for (int32 Index = 0; Index < Inner.Num(); ++Index)
		{
			const FVector2D A = Inner[Index];
			const FVector2D B = Inner[(Index + 1) % Inner.Num()];
			const FVector2D Along = (B - A).GetSafeNormal();
			const FVector2D Out(Along.Y, -Along.X);
			const double Length = FVector2D::Distance(A, B);

			// Leave each corner to the lots of the side that meets it at less than 180 degrees: the row starts where
			// a lot of full depth on the neighbouring side would end.
			const auto CornerSkip = [&](const FVector2D& Corner, const FVector2D& Neighbour, const FVector2D& Opposite)
			{
				const double Angle = CityGeometry::AngleBetween(Neighbour - Corner, Opposite - Corner);
				return Angle < 179.0 ? Depth / FMath::Tan(FMath::DegreesToRadians(Angle) / 2.0) : 0.0;
			};
			const double SkipA = FMath::Min(CornerSkip(A, Inner[(Index - 1 + Inner.Num()) % Inner.Num()], B), Length);
			const double SkipB = FMath::Min(CornerSkip(B, Inner[(Index + 2) % Inner.Num()], A), Length);
			const double Usable = Length - SkipA - SkipB;
			const int32 Count = FMath::FloorToInt32(Usable / Params.LotSize);
			if (Count <= 0)
			{
				continue;
			}

			const double Width = Usable / Count;
			for (int32 Lot = 0; Lot < Count; ++Lot)
			{
				const FVector2D Center = A + Along * (SkipA + (Lot + 0.5) * Width) - Out * (Depth / 2.0);
				const FPolygon Outline = CityGeometry::MakeRectangle(Center, Out, Depth / 2.0, Width / 2.0);
				const bool bInside = !Outline.ContainsByPredicate([&Inner](const FVector2D& Corner) { return !CityGeometry::Contains(Inner, Corner, -1.0); });
				if (!bInside || Kept.ContainsByPredicate([&Outline](const FPolygon& Other) { return CityGeometry::Overlap(Other, Outline); }))
				{
					continue;
				}

				Kept.Add(Outline);
				FCityPiece& Piece = Lots.Add_GetRef(FCityPiece::MakeBox(FVector(Center, TopZ), FVector(Depth, Width, 1.0), YawOf(Out)));
				Piece.BlockID = Block.BlockID;
				Piece.BlockCenter = FVector(Shape->Center, TopZ);
				Piece.bFrontage = true;
				Piece.Zone = GetZone(Params, Center, CityCenter);
			}
		}
	}
	return Lots;
}

double CityLayout::GetZone(const FCityParams& Params, const FVector2D& Point, const FVector2D& CityCenter)
{
	// The transition band is centered on CenterRadius and ZoneTransition times half the city wide; a smoothstep
	// across it makes the change soft at both ends. With no band, the zone jumps from center to periphery.
	const double Distance = FVector2D::Distance(Point, CityCenter);
	const double Radius = FMath::Max(Params.CenterRadius, 0.0);
	const double Width = FMath::Clamp(Params.ZoneTransition, 0.0, 1.0) * FMath::Max(Params.CitySize / 2.0, 1.0);
	if (Width < 1.0)
	{
		return Distance <= Radius ? 0.0 : 1.0;
	}
	const double T = FMath::Clamp((Distance - (Radius - Width / 2.0)) / Width, 0.0, 1.0);
	return T * T * (3.0 - 2.0 * T);
}

int32 CityLayout::GetZoneID(const double Zone)
{
	return Zone < 1.0 / 3.0 ? 0 : (Zone > 2.0 / 3.0 ? 2 : 1);
}

double CityLayout::GetZoneDensity(const FCityParams& Params, const double Zone)
{
	return FMath::Lerp(Params.BuildingDensity, Params.PeripheryDensity, FMath::Clamp(Zone, 0.0, 1.0));
}

double CityLayout::GetZoneHeight(const FCityParams& Params, const double Zone)
{
	return FMath::Lerp(Params.BuildingHeight, Params.PeripheryHeight, FMath::Clamp(Zone, 0.0, 1.0));
}

void CityLayout::AssignBuildingLooks(TArray<FCityPiece>& InOutBuildings)
{
	for (FCityPiece& Building : InOutBuildings)
	{
		Building.Look = BuildingLooks[GetZoneID(Building.Zone)];
	}
}

TArray<FCityPiece> CityLayout::PickBuiltLots(const FCityParams& Params, TConstArrayView<FCityPiece> Lots, const int32 Seed)
{
	TArray<FCityPiece> Built;
	for (const FCityPiece& Lot : Lots)
	{
		if (!Lot.bFrontage)
		{
			continue;
		}

		// Each lot draws its own value, so changing one lot never changes the others.
		FCityPiece Candidate = Lot;
		Candidate.Density = MakeStream(Lot.Seed, Seed, DensitySalt).FRand();
		if (Candidate.Density < GetZoneDensity(Params, Lot.Zone))
		{
			Built.Add(Candidate);
		}
	}
	return Built;
}

TArray<FCityPiece> CityLayout::BuildBuildings(const FCityParams& Params, TConstArrayView<FCityPiece> BuiltLots, const int32 Seed)
{
	const double Variation = FMath::Clamp(Params.BuildingVariation, 0.0, 1.0);

	TArray<FCityPiece> Buildings;
	Buildings.Reserve(BuiltLots.Num());
	for (const FCityPiece& Lot : BuiltLots)
	{
		FRandomStream Random = MakeStream(Lot.Seed, Seed, BuildingSalt);

		const double Spread = Variation * Random.FRandRange(-0.75, 0.75);
		const double Height = FMath::Max(Params.MinBuildingHeight, GetZoneHeight(Params, Lot.Zone) * (1.0 + Spread));

		// Smaller than the lot and turned like it, so it faces its street and never reaches the sidewalk.
		const FVector LotSize = Lot.Scale * 100.0;
		const double Depth = LotSize.X * (0.9 - 0.3 * Variation * Random.FRand());
		const double Width = LotSize.Y * (0.9 - 0.3 * Variation * Random.FRand());
		const FVector2D Margin((LotSize.X - Depth) / 2.0, (LotSize.Y - Width) / 2.0);
		const FVector2D LocalOffset(Random.FRandRange(-1.0, 1.0) * Margin.X * Variation, Random.FRandRange(-1.0, 1.0) * Margin.Y * Variation);
		const FVector2D Offset = Rotate(LocalOffset, Lot.Yaw);

		const FVector Center(FVector2D(Lot.Location) + Offset, Lot.Location.Z + Height / 2.0);
		FCityPiece& Building = Buildings.Add_GetRef(FCityPiece::MakeBox(Center, FVector(Depth, Width, Height), Lot.Yaw));
		Building.BlockID = Lot.BlockID;
		Building.BlockCenter = Lot.BlockCenter;
		Building.Height = Height;
		Building.Density = Lot.Density;
		Building.Zone = Lot.Zone;
	}
	AssignBuildingLooks(Buildings);
	return Buildings;
}

void CityLayout::BuildProps(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, const int32 Seed, TArray<FCityPiece>& OutLamps, TArray<FCityPiece>& OutTrees)
{
	OutLamps.Reset();
	OutTrees.Reset();

	const double TreeScale = FMath::Max(Params.TreeScale, 0.01);
	const double TopZ = SidewalkTopZ(Params, Network);
	const double CornerMargin = FMath::Max(Params.PropSpacing / 2.0, FMath::Max(Params.StreetWidth, Params.AvenueWidth));

	for (const FCityBlockShape& Shape : Shapes)
	{
		// The middle of the sidewalk, all around the block, following the width of each street.
		TArray<double> MiddleDistances;
		for (const int32 SideEdge : Shape.Edges)
		{
			MiddleDistances.Add(Network.HalfWidth(SideEdge) + Params.SidewalkWidth / 2.0);
		}
		const FPolygon Middle = CityGeometry::Inset(Shape.Face, MiddleDistances);
		for (int32 Index = 0; Index < Middle.Num(); ++Index)
		{
			const FVector2D A = Middle[Index];
			const FVector2D B = Middle[(Index + 1) % Middle.Num()];
			const FVector2D Along = (B - A).GetSafeNormal();
			const FVector2D Out(Along.Y, -Along.X);
			const double Usable = FVector2D::Distance(A, B) - 2.0 * CornerMargin;
			if (Usable < 0.0)
			{
				continue;
			}

			// Keep the corners free around the intersections.
			const int32 Count = FMath::FloorToInt32(Usable / Params.PropSpacing) + 1;
			const double Start = (FVector2D::Distance(A, B) - (Count - 1) * Params.PropSpacing) / 2.0;
			for (int32 Prop = 0; Prop < Count; ++Prop)
			{
				const FVector2D Point = A + Along * (Start + Prop * Params.PropSpacing);
				if (Prop % 2 == 0)
				{
					FCityPiece& Lamp = OutLamps.Add_GetRef(FCityPiece::MakeBox(
						FVector(Point, TopZ + Params.LampHeight / 2.0),
						FVector(2.0 * Params.LampRadius, 2.0 * Params.LampRadius, Params.LampHeight),
						YawOf(Out)));
					Lamp.Shape = ECityShape::Cylinder;
					Lamp.BlockID = Shape.ID;
				}
				else
				{
					FCityPiece Tree;
					Tree.Location = FVector(Point, TopZ);
					Tree.Seed = SeedFromPosition(Tree.Location);
					FRandomStream Random = MakeStream(Tree.Seed, Seed, PropSalt);
					Tree.Yaw = Random.FRandRange(0.0, 360.0);
					const double Scale = TreeScale * Random.FRandRange(0.8, 1.2);
					Tree.Scale = FVector(Scale);

					// Pivot at the base of the trunk; the box stands for the crown, in mesh units.
					const double HalfCrown = Params.TreeCrown / 2.0 / UE_SQRT_2 / Scale;
					Tree.LocalBounds = FBox(FVector(-HalfCrown, -HalfCrown, 0.0), FVector(HalfCrown, HalfCrown, 2.0 * HalfCrown));
					Tree.BlockID = Shape.ID;
					OutTrees.Add(Tree);
				}
			}
		}
	}
}

TArray<CityGeometry::FPolygon> CityLayout::GetRoadPolygons(const FCityParams& Params, const FCityNetwork& Network)
{
	TArray<FPolygon> Road;
	for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
	{
		const FCityNetwork::FEdge& Data = Network.Edges[Edge];
		if (Data.A != INDEX_NONE && Data.B != INDEX_NONE)
		{
			Road.Add(CityGeometry::MakeRectangle(Network.Midpoint(Edge), Network.Direction(Edge, Data.A), Network.Length(Edge) / 2.0, Network.HalfWidth(Edge)));
		}
	}
	for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
	{
		Road.Add(CityGeometry::MakeCircle(Network.Nodes[Node].Position, Network.NodeRadius(Node)));
	}
	return Road;
}

FCityOverlapReport CityLayout::CleanOverlaps(const FCityParams& Params, TConstArrayView<FCityPiece> Streets, TConstArrayView<FCityPiece> Crossings, TArray<FCityPiece>& InOutBuildings, TArray<FCityPiece>& InOutLamps, TArray<FCityPiece>& InOutTrees)
{
	FCityOverlapReport Report;
	const FCityNetwork Network = MakeNetwork(Crossings, Streets);

	// Nothing may stand on the road.
	FPolygonGrid RoadArea;
	for (FPolygon& Polygon : GetRoadPolygons(Params, Network))
	{
		RoadArea.Add(MoveTemp(Polygon));
	}

	// Larger buildings win when two overlap.
	TArray<int32> Order;
	for (int32 Index = 0; Index < InOutBuildings.Num(); ++Index)
	{
		Order.Add(Index);
	}
	Order.StableSort([&InOutBuildings](const int32 A, const int32 B)
	{
		return CityGeometry::SignedArea(InOutBuildings[A].GetFootprintPolygon()) > CityGeometry::SignedArea(InOutBuildings[B].GetFootprintPolygon());
	});

	FPolygonGrid KeptBuildings;
	TBitArray<> Keep(false, InOutBuildings.Num());
	for (const int32 Index : Order)
	{
		const FPolygon Outline = InOutBuildings[Index].GetFootprintPolygon();
		if (!RoadArea.OverlapsAny(Outline) && !KeptBuildings.OverlapsAny(Outline))
		{
			KeptBuildings.Add(Outline);
			Keep[Index] = true;
		}
	}

	TArray<FCityPiece> Buildings;
	for (int32 Index = 0; Index < InOutBuildings.Num(); ++Index)
	{
		if (Keep[Index])
		{
			Buildings.Add(InOutBuildings[Index]);
		}
	}
	Report.RemovedBuildings = InOutBuildings.Num() - Buildings.Num();
	InOutBuildings = MoveTemp(Buildings);

	// Props may not stand on the road or inside a building.
	const auto RemoveBlockedProps = [&RoadArea, &KeptBuildings](TArray<FCityPiece>& Props)
	{
		return Props.RemoveAll([&RoadArea, &KeptBuildings](const FCityPiece& Prop)
		{
			const FPolygon Outline = GetOutline(Prop);
			return RoadArea.OverlapsAny(Outline) || KeptBuildings.OverlapsAny(Outline);
		});
	};
	Report.RemovedLamps = RemoveBlockedProps(InOutLamps);
	Report.RemovedTrees = RemoveBlockedProps(InOutTrees);

	// Check every layer before spawning meshes.
	if (Network.Edges.ContainsByPredicate([](const FCityNetwork::FEdge& Edge) { return Edge.A == INDEX_NONE || Edge.B == INDEX_NONE; }))
	{
		Report.FailedChecks.Add(TEXT("Some streets do not end at an intersection."));
	}
	if ((Params.BuildingDensity > 0.0 || Params.PeripheryDensity > 0.0) && Params.ParkRatio < 1.0 && InOutBuildings.IsEmpty())
	{
		Report.FailedChecks.Add(TEXT("BuildingDensity is above 0 but no buildings were generated."));
	}
	if (InOutLamps.IsEmpty() && InOutTrees.IsEmpty())
	{
		Report.FailedChecks.Add(TEXT("No street props were generated."));
	}
	return Report;
}

// -------------------------------------------------------------------------------------------------------------
// Street markings and parking
// -------------------------------------------------------------------------------------------------------------

double CityLayout::GetSetback(const FCityParams& Params, const FCityNetwork& Network, const int32 Edge, const int32 Node)
{
	// Two streets meeting at an angle overlap near the node, the more the sharper the angle and the wider the other
	// street: up to (h2 + h1 |cos|) / sin along this street (h1 its half width, h2 the other one's). It never ends
	// inside the intersection disc.
	const double Half = Network.HalfWidth(Edge);
	const FVector2D Direction = Network.Direction(Edge, Node);
	double Setback = Network.NodeRadius(Node);
	for (const int32 Other : Network.Nodes[Node].Edges)
	{
		if (Other == Edge)
		{
			continue;
		}
		const double Angle = CityGeometry::AngleBetween(Direction, Network.Direction(Other, Node));
		if (Angle > 179.0)
		{
			continue;
		}
		const double Radians = FMath::DegreesToRadians(Angle);
		const double Sine = FMath::Sin(Radians);
		const double Cosine = FMath::Cos(Radians);
		const double OtherHalf = Network.HalfWidth(Other);
		double Overlap = (OtherHalf + Half * FMath::Abs(Cosine)) / FMath::Max(Sine, UE_KINDA_SMALL_NUMBER);
		if (Angle > 90.0)
		{
			Overlap = FMath::Min(Overlap, Half * Sine / FMath::Max(FMath::Abs(Cosine), UE_KINDA_SMALL_NUMBER));
		}
		Setback = FMath::Max(Setback, Overlap);
	}
	return Setback;
}

void CityLayout::BuildCrosswalks(const FCityParams& Params, const FCityNetwork& Network, TArray<FCityPiece>& OutZones, TArray<FCityPiece>& OutStripes)
{
	OutZones.Reset();
	OutStripes.Reset();

	const double MarkingZ = RoadTopZ(Params, Network) + Params.MarkingThickness / 2.0;

	for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
	{
		const FCityNetwork::FEdge& Data = Network.Edges[Edge];
		if (Data.A == INDEX_NONE || Data.B == INDEX_NONE)
		{
			continue;
		}

		// The crosswalk spans the whole carriageway, so avenues get longer ones with more stripes.
		const double Width = Data.Width;
		const int32 StripeCount = FMath::Max(1, FMath::FloorToInt(Width / Params.CrosswalkStripePitch));
		const double FirstStripe = -(StripeCount - 1) * Params.CrosswalkStripePitch / 2.0;
		const double Length = Network.Length(Edge);
		for (const int32 Node : { Data.A, Data.B })
		{
			// Right after the intersection, where the street stops overlapping the others.
			const double Setback = GetSetback(Params, Network, Edge, Node);
			if (Setback + Params.CrosswalkLength > Length / 2.0)
			{
				continue;
			}

			const FVector2D Away = Network.Direction(Edge, Node);
			const FVector2D Side(-Away.Y, Away.X);
			const FVector2D Center = Network.Nodes[Node].Position + Away * (Setback + Params.CrosswalkLength / 2.0);
			const double Yaw = YawOf(Away);
			OutZones.Add(FCityPiece::MakeBox(FVector(Center, MarkingZ), FVector(Params.CrosswalkLength, Width, Params.MarkingThickness), Yaw));

			// Zebra stripes run with the traffic and repeat across the street.
			for (int32 Stripe = 0; Stripe < StripeCount; ++Stripe)
			{
				const FVector2D StripeCenter = Center + Side * (FirstStripe + Stripe * Params.CrosswalkStripePitch);
				OutStripes.Add(FCityPiece::MakeBox(FVector(StripeCenter, MarkingZ), FVector(0.9 * Params.CrosswalkLength, Params.CrosswalkStripeWidth, Params.MarkingThickness), Yaw));
			}
		}
	}
}

TArray<FCityPiece> CityLayout::BuildLaneMarkings(const FCityParams& Params, const FCityNetwork& Network)
{
	TArray<FCityPiece> Markings;
	const double MarkingZ = RoadTopZ(Params, Network) + Params.MarkingThickness / 2.0;
	const double Pitch = Params.LaneDashLength + Params.LaneDashGap;

	for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
	{
		const FCityNetwork::FEdge& Data = Network.Edges[Edge];
		if (Data.A == INDEX_NONE || Data.B == INDEX_NONE)
		{
			continue;
		}

		// Between the crosswalks of both ends, with a little margin.
		const FVector2D Axis = Network.Direction(Edge, Data.A);
		const FVector2D Normal(-Axis.Y, Axis.X);
		const FVector2D Middle = Network.Midpoint(Edge);
		const double Half = Network.Length(Edge) / 2.0;
		const double Start = -Half + GetSetback(Params, Network, Edge, Data.A) + Params.CrosswalkLength + 100.0;
		const double End = Half - GetSetback(Params, Network, Edge, Data.B) - Params.CrosswalkLength - 100.0;
		if (End - Start < Params.LaneDashLength)
		{
			continue;
		}

		const double Yaw = YawOf(Axis);
		const auto AddLine = [&](const double From, const double To, const double Side)
		{
			const FVector2D Center = Middle + Axis * ((From + To) / 2.0) + Normal * Side;
			Markings.Add(FCityPiece::MakeBox(FVector(Center, MarkingZ), FVector(To - From, Params.LaneLineWidth, Params.MarkingThickness), Yaw));
		};
		const auto AddDashes = [&](const double Side)
		{
			const int32 Count = FMath::FloorToInt32((End - Start + Params.LaneDashGap) / Pitch);
			const double First = (Start + End) / 2.0 - (Count * Pitch - Params.LaneDashGap) / 2.0;
			for (int32 Dash = 0; Dash < Count; ++Dash)
			{
				const double From = First + Dash * Pitch;
				AddLine(From, From + Params.LaneDashLength, Side);
			}
		};

		if (Data.bMajor)
		{
			// Avenue: a double line splits the directions and dashed lines split the two lanes of each direction.
			AddLine(Start, End, Params.LaneLineWidth);
			AddLine(Start, End, -Params.LaneLineWidth);
			AddDashes(Data.Width / 4.0);
			AddDashes(-Data.Width / 4.0);
		}
		else
		{
			AddDashes(0.0);
		}
	}
	return Markings;
}

double CityLayout::GetStreetWidth(const FCityParams& Params, const bool bAvenue)
{
	return FMath::Max(bAvenue ? Params.AvenueWidth : Params.StreetWidth, 100.0);
}

TArray<FCityPiece> CityLayout::BuildEntrances(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityPiece> Buildings)
{
	const double MaxReach = Params.LotSize + Params.SidewalkWidth + FMath::Max(Params.StreetWidth, Params.AvenueWidth);

	TArray<FCityPiece> Entrances;
	for (const FCityPiece& Building : Buildings)
	{
		// Follow the building's front until it meets a curb: that is the street it faces.
		const FVector2D Start(Building.Location);
		const double Radians = FMath::DegreesToRadians(Building.Yaw);
		const FVector2D Front(FMath::Cos(Radians), FMath::Sin(Radians));

		int32 BestEdge = INDEX_NONE;
		double BestT = MaxReach;
		FVector2D BestHit = FVector2D::ZeroVector;
		double BestSide = 1.0;
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			const FCityNetwork::FEdge& Data = Network.Edges[Edge];
			if (Data.A == INDEX_NONE || Data.B == INDEX_NONE)
			{
				continue;
			}

			const FVector2D Axis = Network.Direction(Edge, Data.A);
			const FVector2D Normal(-Axis.Y, Axis.X);
			const FVector2D Center = Network.Midpoint(Edge);
			const double Offset = FVector2D::DotProduct(Start - Center, Normal);
			const double Half = Network.HalfWidth(Edge);
			const double Side = Offset >= 0.0 ? 1.0 : -1.0;
			const double Facing = FVector2D::DotProduct(Front, Normal);
			if (Facing * Side > -0.3)
			{
				continue;
			}

			const double T = (Side * Half - Offset) / Facing;
			const FVector2D Hit = Start + Front * T;
			if (T > 0.0 && T < BestT && FMath::Abs(FVector2D::DotProduct(Hit - Center, Axis)) <= Network.Length(Edge) / 2.0)
			{
				BestEdge = Edge;
				BestT = T;
				BestHit = Hit;
				BestSide = Side;
			}
		}
		if (BestEdge == INDEX_NONE)
		{
			continue;
		}

		// The entrance sits in the curb lane, in front of the building, along the street.
		const FVector2D Axis = Network.Direction(BestEdge, Network.Edges[BestEdge].A);
		const FVector2D Normal(-Axis.Y, Axis.X);
		const FVector2D Center = BestHit - Normal * (BestSide * Params.ParkingLaneWidth / 2.0);
		FCityPiece& Entrance = Entrances.Add_GetRef(FCityPiece::MakeBox(FVector(Center, RoadTopZ(Params, Network) + Params.MarkingThickness / 2.0),
			FVector(Params.EntranceWidth, Params.ParkingLaneWidth, Params.MarkingThickness), YawOf(Axis)));
		Entrance.BlockID = Building.BlockID;
	}
	return Entrances;
}

void CityLayout::BuildParkedCars(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Crosswalks, TConstArrayView<FCityPiece> Entrances, const int32 Seed, TArray<FCityPiece>& OutCars, TArray<FCityPiece>& OutParts)
{
	OutCars.Reset();
	OutParts.Reset();

	const double Variation = FMath::Clamp(Params.CarVariation, 0.0, 1.0);
	const double Occupancy = FMath::Clamp(Params.ParkingOccupancy, 0.0, 1.0);
	const double Clearance = FMath::Max(Params.ParkingClearance, 0.0);
	const int32 ModelCount = 1 + FMath::RoundToInt32(Variation * (UE_ARRAY_COUNT(CarModels) - 1));
	const int32 ColorCount = 1 + FMath::RoundToInt32(Variation * (UE_ARRAY_COUNT(CarPalette) - 1));
	const double TopZ = RoadTopZ(Params, Network);

	// Forbidden zones: cars must stay Clearance away from intersections and crosswalks...
	FPolygonGrid KeepClear;
	for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
	{
		const FCityNetwork::FEdge& Data = Network.Edges[Edge];
		if (Data.A == INDEX_NONE || Data.B == INDEX_NONE)
		{
			continue;
		}
		for (const int32 Node : { Data.A, Data.B })
		{
			const double Setback = GetSetback(Params, Network, Edge, Node);
			const FVector2D Away = Network.Direction(Edge, Node);
			KeepClear.Add(CityGeometry::MakeRectangle(Network.Nodes[Node].Position + Away * (Setback / 2.0), Away, Setback / 2.0, Network.HalfWidth(Edge)));
		}
	}
	for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
	{
		KeepClear.Add(CityGeometry::MakeCircle(Network.Nodes[Node].Position, Network.NodeRadius(Node)));
	}
	for (const FCityPiece& Piece : Crosswalks)
	{
		KeepClear.Add(Piece.GetFootprintPolygon());
	}

	// ...and may not block an entrance.
	FPolygonGrid EntranceArea;
	for (const FCityPiece& Piece : Entrances)
	{
		EntranceArea.Add(Piece.GetFootprintPolygon());
	}

	FPolygonGrid Curbs;
	for (const FCityBlockShape& Shape : Shapes)
	{
		Curbs.Add(Shape.Curb);
	}

	for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
	{
		const FCityNetwork::FEdge& Data = Network.Edges[Edge];
		if (Data.A == INDEX_NONE || Data.B == INDEX_NONE)
		{
			continue;
		}

		const FVector2D Axis = Network.Direction(Edge, Data.A);
		const FVector2D Normal(-Axis.Y, Axis.X);
		const FVector2D Middle = Network.Midpoint(Edge);
		const double AxisYaw = YawOf(Axis);
		const double Half = Network.HalfWidth(Edge);
		const double Length = Network.Length(Edge);
		const int32 SlotCount = FMath::FloorToInt(Length / Params.CarSlotLength);
		const double FirstSlot = -(SlotCount - 1) * Params.CarSlotLength / 2.0;

		for (const double Side : { -1.0, 1.0 })
		{
			// Only park along a curb: streets at the edge of the city have no block on the outer side.
			if (!Curbs.FindContaining(Middle + Normal * (Side * (Half + Params.SidewalkWidth / 2.0))))
			{
				continue;
			}

			// Right-hand traffic: cars on the right of the axis face along it, cars on the left face back.
			const double LaneOffset = Side * (Half - Params.ParkingLaneWidth / 2.0);
			const double Yaw = AxisYaw + (Side > 0.0 ? 180.0 : 0.0);
			const FVector2D Forward = Axis * (Side > 0.0 ? -1.0 : 1.0);
			const FVector2D Across(-Forward.Y, Forward.X);

			for (int32 Slot = 0; Slot < SlotCount; ++Slot)
			{
				const double Along = FirstSlot + Slot * Params.CarSlotLength;
				const FVector2D SlotCenter = Middle + Axis * Along + Normal * LaneOffset;
				const FPolygon SlotOutline = CityGeometry::MakeRectangle(SlotCenter, Axis, Params.CarSlotLength / 2.0, Params.ParkingLaneWidth / 2.0);
				const FPolygon ClearedOutline = CityGeometry::MakeRectangle(SlotCenter, Axis, Params.CarSlotLength / 2.0 + Clearance, Params.ParkingLaneWidth / 2.0);
				if (KeepClear.OverlapsAny(ClearedOutline) || EntranceArea.OverlapsAny(SlotOutline))
				{
					continue;
				}

				FRandomStream Random = MakeStream(SeedFromPosition(FVector(SlotCenter, TopZ)), Seed, CarSalt);
				if (Random.FRand() >= Occupancy)
				{
					continue;
				}

				const int32 ModelIndex = Random.RandRange(0, ModelCount - 1);
				const int32 ColorIndex = Random.RandRange(0, ColorCount - 1);
				const FCarModel& Model = CarModels[ModelIndex];

				// A little play inside the slot so the row of cars is not perfectly regular.
				const double Jitter = Random.FRandRange(-1.0, 1.0) * (Params.CarSlotLength - Model.Body.X) / 4.0;
				const FVector2D Center = SlotCenter + Axis * Jitter;
				const double BodyBottom = TopZ + Params.CarLift;

				const auto AddPart = [&](TArray<FCityPiece>& Target, const FVector2D& PartCenter, const double CenterZ, const FVector& Size, const int32 PartColor)
				{
					FCityPiece& Part = Target.Add_GetRef(FCityPiece::MakeBox(FVector(PartCenter, CenterZ), Size, Yaw));
					Part.ModelIndex = ModelIndex;
					Part.ColorIndex = PartColor;
					Part.Look = PartColor == INDEX_NONE ? TireLook : GetCarLook(PartColor);
				};
				AddPart(OutCars, Center, BodyBottom + Model.Body.Z / 2.0, Model.Body, ColorIndex);
				AddPart(OutParts, Center + Forward * Model.CabinOffset, BodyBottom + Model.Body.Z + Model.Cabin.Z / 2.0, Model.Cabin, ColorIndex);

				const FVector WheelBox(Params.WheelSize, Params.WheelWidth, Params.WheelSize);
				for (const double Front : { -1.0, 1.0 })
				{
					for (const double Lateral : { -1.0, 1.0 })
					{
						const FVector2D WheelCenter = Center
							+ Forward * (Front * (Model.Body.X / 2.0 - Params.WheelSize))
							+ Across * (Lateral * (Model.Body.Y - Params.WheelWidth) / 2.0);
						AddPart(OutParts, WheelCenter, TopZ + Params.WheelSize / 2.0, WheelBox, INDEX_NONE);
					}
				}
			}
		}
	}
}

TConstArrayView<FLinearColor> CityLayout::GetCarPalette()
{
	return CarPalette;
}

int32 CityLayout::GetCarModelCount()
{
	return UE_ARRAY_COUNT(CarModels);
}

TConstArrayView<TPair<FName, FLinearColor>> CityLayout::GetLooks()
{
	static const TArray<TPair<FName, FLinearColor>> Looks = []()
	{
		TArray<TPair<FName, FLinearColor>> Result;
		for (int32 ColorIndex = 0; ColorIndex < UE_ARRAY_COUNT(CarPalette); ++ColorIndex)
		{
			Result.Emplace(GetCarLook(ColorIndex), CarPalette[ColorIndex]);
		}
		Result.Emplace(TireLook, FLinearColor(0.01f, 0.01f, 0.01f));
		Result.Emplace(SignPoleLook, FLinearColor(0.3f, 0.3f, 0.32f));
		Result.Emplace(SignRedLook, FLinearColor(0.6f, 0.02f, 0.02f));
		Result.Emplace(SignWhiteLook, FLinearColor(0.9f, 0.9f, 0.9f));
		Result.Emplace(SignBlueLook, FLinearColor(0.02f, 0.12f, 0.6f));
		for (int32 Zone = 0; Zone < UE_ARRAY_COUNT(BuildingLooks); ++Zone)
		{
			Result.Emplace(BuildingLooks[Zone], BuildingColors[Zone]);
		}
		return Result;
	}();
	return Looks;
}

// -------------------------------------------------------------------------------------------------------------
// Signs and traffic lights
// -------------------------------------------------------------------------------------------------------------

TArray<int32> CityLayout::GetFlows(const FCityNetwork& Network, const int32 Node, TMap<int32, int32>* OutFlowOfEdge)
{
	// A flow is a street through the intersection: two segments that continue each other, or a single one.
	const FCityParams Defaults;
	TArray<TArray<int32>> Flows;
	TSet<int32> Paired;
	for (const TPair<int32, int32>& Pair : PairEdgesAtNode(Network, Node, Defaults.StrokeMaxBend))
	{
		Flows.Add({ Pair.Key, Pair.Value });
		Paired.Add(Pair.Key);
		Paired.Add(Pair.Value);
	}
	for (const int32 Edge : Network.Nodes[Node].Edges)
	{
		if (!Paired.Contains(Edge))
		{
			Flows.Add({ Edge });
		}
	}

	// Priority order: main streets first, then the longest street (lowest stroke number).
	const auto Rank = [&Network](const TArray<int32>& Flow)
	{
		int64 Best = TNumericLimits<int64>::Max();
		for (const int32 Edge : Flow)
		{
			const FCityNetwork::FEdge& Data = Network.Edges[Edge];
			const int64 Stroke = Data.Stroke == INDEX_NONE ? TNumericLimits<int32>::Max() : Data.Stroke;
			Best = FMath::Min(Best, Data.bMajor ? Stroke : Stroke + (int64(1) << 40));
		}
		return Best;
	};
	Flows.StableSort([&Rank](const TArray<int32>& L, const TArray<int32>& R) { return Rank(L) != Rank(R) ? Rank(L) < Rank(R) : L[0] < R[0]; });

	TArray<int32> Strokes;
	for (int32 Flow = 0; Flow < Flows.Num(); ++Flow)
	{
		Strokes.Add(Network.Edges[Flows[Flow][0]].Stroke);
		if (OutFlowOfEdge)
		{
			for (const int32 Edge : Flows[Flow])
			{
				OutFlowOfEdge->Add(Edge, Flow);
			}
		}
	}
	return Strokes;
}

void CityLayout::PickTrafficLightCrossings(const FCityParams& Params, const FCityNetwork& Network, TArray<FCityPiece>& InOutCrossings, const int32 Seed)
{
	// Only real intersections (three or more streets), the busiest first: main streets weigh most, then how many
	// streets arrive. The seeded value is below 1, so it only breaks ties.
	TArray<TPair<double, int32>> Order;
	for (int32 Index = 0; Index < InOutCrossings.Num(); ++Index)
	{
		InOutCrossings[Index].bTrafficLight = false;
		if (!Network.Nodes.IsValidIndex(Index) || Network.Nodes[Index].Edges.Num() < 3)
		{
			continue;
		}

		int32 MainStreets = 0;
		for (const int32 Edge : Network.Nodes[Index].Edges)
		{
			MainStreets += Network.Edges[Edge].bMajor ? 1 : 0;
		}
		const double Score = MainStreets * 10.0 + Network.Nodes[Index].Edges.Num() + MakeStream(InOutCrossings[Index].Seed, Seed, TrafficSalt).FRand() * 0.5;
		Order.Emplace(Score, Index);
	}
	Order.StableSort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key > B.Key; });

	const int32 Count = FMath::RoundToInt32(FMath::Clamp(Params.TrafficLightRatio, 0.0, 1.0) * Order.Num());
	for (int32 Rank = 0; Rank < Count; ++Rank)
	{
		InOutCrossings[Order[Rank].Value].bTrafficLight = true;
	}
}

namespace
{
	// A sign is a pole plus the panels that give it its shape, all facing the traffic.
	void AddSignPieces(const FCityParams& Params, const ECitySignType Type, const FVector2D& Position, const FVector2D& Facing, const double GroundZ, TArray<FCityPiece>& OutSigns, TArray<FCityPiece>& OutParts)
	{
		const double Yaw = YawOf(Facing);
		FCityPiece& Pole = OutSigns.Add_GetRef(FCityPiece::MakeBox(
			FVector(Position, GroundZ + Params.SignPoleHeight / 2.0),
			FVector(2.0 * Params.SignPoleRadius, 2.0 * Params.SignPoleRadius, Params.SignPoleHeight), Yaw));
		Pole.Shape = ECityShape::Cylinder;
		Pole.Look = SignPoleLook;
		Pole.SignType = static_cast<int32>(Type);

		// Panels are thin along the facing direction; Forward stacks the inner panel in front of the outer one.
		const double PanelZ = GroundZ + Params.SignPoleHeight - 35.0;
		const auto AddPanel = [&](const ECityShape Shape, const FName Look, const FVector& Size, const double Forward, const double Pitch, const double Roll, const double ZOffset)
		{
			FCityPiece& Panel = OutParts.Add_GetRef(FCityPiece::MakeBox(
				FVector(Position + Facing * (Params.SignPoleRadius + Forward), PanelZ + ZOffset), Size, Yaw));
			Panel.Pitch = Pitch;
			Panel.Roll = Roll;
			Panel.Shape = Shape;
			Panel.Look = Look;
			Panel.SignType = static_cast<int32>(Type);
		};

		// Discs are cylinders pitched 90 degrees; triangles are flattened cones rolled upside down.
		switch (Type)
		{
		case ECitySignType::Stop:
			AddPanel(ECityShape::Cylinder, SignRedLook, FVector(70.0, 70.0, 2.0), 2.0, 90.0, 0.0, 0.0);
			break;
		case ECitySignType::Yield:
			AddPanel(ECityShape::Cone, SignRedLook, FVector(2.0, 80.0, 70.0), 2.0, 0.0, 180.0, 0.0);
			AddPanel(ECityShape::Cone, SignWhiteLook, FVector(2.0, 50.0, 44.0), 3.5, 0.0, 180.0, 4.4);
			break;
		case ECitySignType::Direction:
			AddPanel(ECityShape::Cube, SignBlueLook, FVector(2.0, 60.0, 60.0), 2.0, 0.0, 0.0, 0.0);
			AddPanel(ECityShape::Cube, SignWhiteLook, FVector(2.0, 8.0, 30.0), 3.5, 0.0, 0.0, -6.0);
			AddPanel(ECityShape::Cube, SignWhiteLook, FVector(2.0, 18.0, 18.0), 3.5, 0.0, 45.0, 10.0);
			break;
		case ECitySignType::SpeedLimit:
			AddPanel(ECityShape::Cylinder, SignRedLook, FVector(60.0, 60.0, 2.0), 2.0, 90.0, 0.0, 0.0);
			AddPanel(ECityShape::Cylinder, SignWhiteLook, FVector(46.0, 46.0, 2.0), 3.5, 90.0, 0.0, 0.0);
			break;
		}
	}

	// Finds where a pole (sign or traffic light) can stand: on a sidewalk, off the road and clear of lamp posts and tree trunks.
	class FSidewalkPlacer
	{
	public:
		FSidewalkPlacer(const FCityParams& InParams, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Lamps, TConstArrayView<FCityPiece> Trees)
			: Params(InParams)
		{
			for (const FCityBlockShape& Shape : Shapes)
			{
				Sidewalks.Add(Shape.Curb);
			}
			for (FPolygon& Polygon : CityLayout::GetRoadPolygons(Params, Network))
			{
				Road.Add(MoveTemp(Polygon));
			}
			for (TConstArrayView<FCityPiece> Props : { Lamps, Trees })
			{
				for (const FCityPiece& Prop : Props)
				{
					Obstacles.Add(CityGeometry::MakeRectangle(FVector2D(Prop.Location), FVector2D(1.0, 0.0), Params.SignPropClearance, Params.SignPropClearance));
				}
			}
		}

		// Slides the pole back along Facing (away from the intersection) until it is clear of lamps and trees.
		// Returns nothing if it would leave the sidewalk first. HalfWidth is how far the panel or head reaches from the
		// pole: none of it may hang over a street, which matters at sharp corners where two streets come close.
		TOptional<FVector2D> Place(const FVector2D& Base, const FVector2D& Facing, const double HalfWidth) const
		{
			for (int32 Step = 0; Step <= 8; ++Step)
			{
				const FVector2D Position = Base + Facing * (Step * 50.0);
				const FPolygon Pole = CityGeometry::MakeRectangle(Position, FVector2D(1.0, 0.0), Params.SignPoleRadius, Params.SignPoleRadius);
				const FPolygon Reach = CityGeometry::MakeRectangle(Position, FVector2D(1.0, 0.0), HalfWidth, HalfWidth);
				if (!Sidewalks.FindContaining(Position, Params.SignPoleRadius) || Road.OverlapsAny(Reach))
				{
					return {};
				}
				if (!Obstacles.OverlapsAny(Pole))
				{
					return Position;
				}
			}
			return {};
		}

	private:
		const FCityParams& Params;
		FPolygonGrid Sidewalks;
		FPolygonGrid Road;
		FPolygonGrid Obstacles;
	};

	// One street end seen by the traffic driving towards the intersection: Drive points to it and Base is where
	// the pole goes before any sliding, SignDistance past the intersection, on the sidewalk to the driver's right.
	struct FApproach
	{
		int32 Edge = INDEX_NONE;
		int32 Node = INDEX_NONE;
		FVector2D Drive;
		FVector2D Right;
		FVector2D Base;
		double CurbOffset = 0.0;
	};

	template <typename FunctionType>
	void ForEachApproach(const FCityParams& Params, const FCityNetwork& Network, FunctionType&& Function)
	{
		const double Distance = FMath::Max(Params.SignDistance, 4.0 * Params.SignPoleRadius);
		for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
		{
			const FCityNetwork::FEdge& Data = Network.Edges[Edge];
			if (Data.A == INDEX_NONE || Data.B == INDEX_NONE)
			{
				continue;
			}
			for (const int32 Node : { Data.A, Data.B })
			{
				// Only real intersections: where the street just bends (two streets) nobody has to give way.
				if (Network.Nodes[Node].Edges.Num() < 3)
				{
					continue;
				}
				FApproach Approach;
				Approach.Edge = Edge;
				Approach.Node = Node;
				const FVector2D Away = Network.Direction(Edge, Node);
				Approach.Drive = -Away;
				Approach.Right = FVector2D(Approach.Drive.Y, -Approach.Drive.X);
				Approach.CurbOffset = Network.HalfWidth(Edge) + Params.SignCurbOffset;
				Approach.Base = Network.Nodes[Node].Position + Away * (CityLayout::GetSetback(Params, Network, Edge, Node) + Distance) + Approach.Right * Approach.CurbOffset;
				Function(Approach);
			}
		}
	}

	// True when another flow of the intersection is a main street.
	bool CrossesMajor(const FCityNetwork& Network, const int32 Node, const int32 OwnEdge, const TMap<int32, int32>& FlowOfEdge)
	{
		const int32 OwnFlow = FlowOfEdge.FindRef(OwnEdge);
		for (const int32 Edge : Network.Nodes[Node].Edges)
		{
			if (Network.Edges[Edge].bMajor && FlowOfEdge.FindRef(Edge) != OwnFlow)
			{
				return true;
			}
		}
		return false;
	}
}

void CityLayout::BuildSigns(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityPiece> Crossings, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Lamps, TConstArrayView<FCityPiece> Trees, TArray<FCityPiece>& OutSigns, TArray<FCityPiece>& OutParts)
{
	OutSigns.Reset();
	OutParts.Reset();

	const FSidewalkPlacer Placer(Params, Network, Shapes, Lamps, Trees);
	const double GroundZ = SidewalkTopZ(Params, Network);
	const auto PlaceSign = [&](const ECitySignType Type, const FVector2D& Base, const FVector2D& Facing)
	{
		if (const TOptional<FVector2D> Position = Placer.Place(Base, Facing, SignHalfWidth))
		{
			AddSignPieces(Params, Type, *Position, Facing, GroundZ, OutSigns, OutParts);
		}
	};

	ForEachApproach(Params, Network, [&](const FApproach& Approach)
	{
		TMap<int32, int32> FlowOfEdge;
		GetFlows(Network, Approach.Node, &FlowOfEdge);
		const int32 Flow = FlowOfEdge.FindRef(Approach.Edge);
		const bool bOwnMajor = Network.Edges[Approach.Edge].bMajor;
		const bool bCrossMajor = CrossesMajor(Network, Approach.Node, Approach.Edge, FlowOfEdge);
		const bool bTrafficLight = Crossings.IsValidIndex(Approach.Node) && Crossings[Approach.Node].bTrafficLight;

		// Priority: the first flow (main street, then the longest) goes on; a minor street stops at a main one and
		// everyone else yields. If the preferred type is disabled, the other one is used. Traffic lights replace both.
		TOptional<ECitySignType> Type;
		if (!bTrafficLight && Flow > 0)
		{
			if (!bOwnMajor && bCrossMajor)
			{
				Type = Params.bStopSigns ? ECitySignType::Stop : ECitySignType::Yield;
			}
			else
			{
				Type = Params.bYieldSigns ? ECitySignType::Yield : ECitySignType::Stop;
			}
			if ((*Type == ECitySignType::Stop && !Params.bStopSigns) || (*Type == ECitySignType::Yield && !Params.bYieldSigns))
			{
				Type.Reset();
			}
		}

		if (Type)
		{
			PlaceSign(*Type, Approach.Base, -Approach.Drive);
		}
		if (Params.bDirectionSigns && bOwnMajor && bCrossMajor)
		{
			PlaceSign(ECitySignType::Direction, Approach.Base - Approach.Drive * Params.DirectionSignSetback, -Approach.Drive);
		}
	});

	// Speed limits along each segment for both directions, away from the intersection approaches.
	if (!Params.bSpeedLimitSigns || Params.SignSpacing <= 0.0)
	{
		return;
	}

	const double Distance = FMath::Max(Params.SignDistance, 4.0 * Params.SignPoleRadius);
	for (int32 Edge = 0; Edge < Network.Edges.Num(); ++Edge)
	{
		const FCityNetwork::FEdge& Data = Network.Edges[Edge];
		if (Data.A == INDEX_NONE || Data.B == INDEX_NONE)
		{
			continue;
		}
		const double CurbOffset = Network.HalfWidth(Edge) + Params.SignCurbOffset;

		const double Setback = FMath::Max(GetSetback(Params, Network, Edge, Data.A), GetSetback(Params, Network, Edge, Data.B));
		const double Reach = Network.Length(Edge) / 2.0 - Setback - Distance - Params.DirectionSignSetback - 200.0;
		if (Reach < 0.0)
		{
			continue;
		}

		// Spread every SignSpacing over the middle of the segment, centered.
		const FVector2D Axis = Network.Direction(Edge, Data.A);
		const FVector2D Middle = Network.Midpoint(Edge);
		const int32 Count = FMath::FloorToInt(2.0 * Reach / Params.SignSpacing) + 1;
		const double First = -(Count - 1) * Params.SignSpacing / 2.0;
		for (const double Direction : { -1.0, 1.0 })
		{
			const FVector2D Drive = Axis * Direction;
			const FVector2D Right(Drive.Y, -Drive.X);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				PlaceSign(ECitySignType::SpeedLimit, Middle + Axis * (First + Index * Params.SignSpacing) + Right * CurbOffset, -Drive);
			}
		}
	}
}

TArray<FCityPiece> CityLayout::BuildTrafficLights(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityPiece> Crossings, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Lamps, TConstArrayView<FCityPiece> Trees)
{
	TArray<FCityPiece> Lights;
	const FSidewalkPlacer Placer(Params, Network, Shapes, Lamps, Trees);
	const TArray<int32> Hops = GetHops(Network);
	const double GroundZ = SidewalkTopZ(Params, Network);
	ForEachApproach(Params, Network, [&](const FApproach& Approach)
	{
		if (!Crossings.IsValidIndex(Approach.Node) || !Crossings[Approach.Node].bTrafficLight)
		{
			return;
		}

		// Same spot as the stop or yield sign it replaces, facing the traffic it controls. Streets on the edge
		// of the city only have a sidewalk on the inner side: if there is none on the right, the light goes on
		// the opposite sidewalk so every flow still sees its light.
		const FVector2D Facing = -Approach.Drive;
		TOptional<FVector2D> Position = Placer.Place(Approach.Base, Facing, LightHalfWidth);
		if (!Position)
		{
			Position = Placer.Place(Approach.Base - Approach.Right * 2.0 * Approach.CurbOffset, Facing, LightHalfWidth);
		}
		if (!Position)
		{
			return;
		}

		TMap<int32, int32> FlowOfEdge;
		const TArray<int32> Flows = GetFlows(Network, Approach.Node, &FlowOfEdge);

		FCityPiece& Light = Lights.AddDefaulted_GetRef();
		Light.Location = FVector(*Position, GroundZ);
		Light.Yaw = YawOf(Facing);
		Light.LocalBounds = FBox(Params.TrafficLightBoundsMin, Params.TrafficLightBoundsMax);
		Light.Seed = SeedFromPosition(Light.Location);
		Light.IntersectionCenter = Crossings[Approach.Node].Location;
		Light.LightGroup = FlowOfEdge.FindRef(Approach.Edge);
		Light.GroupCount = Flows.Num();
		Light.CycleOffset = FMath::Max(Hops[Approach.Node], 0) * Params.LightOffset;
	});
	return Lights;
}

double CityLayout::GetMinIntersectionAngle(const FCityNetwork& Network)
{
	double Smallest = 360.0;
	for (int32 Node = 0; Node < Network.Nodes.Num(); ++Node)
	{
		Smallest = FMath::Min(Smallest, GetSmallestAngle(Network, Node));
	}
	return Smallest;
}

// -------------------------------------------------------------------------------------------------------------
// Whole city
// -------------------------------------------------------------------------------------------------------------

FCityLayout CityLayout::Generate(const FCityParams& Params, const FVector& Origin, const int32 Seed, FCityOverlapReport* OutReport)
{
	FCityLayout Layout;
	BuildNetwork(Params, Origin, Seed, Layout.Crossings, Layout.Streets);
	Layout.Network = MakeNetwork(Layout.Crossings, Layout.Streets);
	Layout.BlockShapes = BuildBlockShapes(Params, Layout.Network);
	Layout.Blocks = BuildBlocks(Params, Layout.Network, Layout.BlockShapes);
	Layout.BlockTiles = BuildBlockTiles(Params, Layout.Network, Layout.BlockShapes);
	SplitParks(Params, Layout.Blocks, Seed, Layout.BuildableBlocks, Layout.Parks);
	BuildParkVegetation(Params, Layout.Network, Layout.BlockShapes, Layout.Parks, Seed, Layout.Lawns, Layout.ParkTrees, Layout.ParkBushes);
	Layout.Lots = BuildLots(Params, Layout.Network, Layout.BlockShapes, Layout.BuildableBlocks);
	Layout.Built = PickBuiltLots(Params, Layout.Lots, Seed);
	Layout.Buildings = BuildBuildings(Params, Layout.Built, Seed);
	BuildProps(Params, Layout.Network, Layout.BlockShapes, Seed, Layout.Lamps, Layout.Trees);

	const FCityOverlapReport Report = CleanOverlaps(Params, Layout.Streets, Layout.Crossings, Layout.Buildings, Layout.Lamps, Layout.Trees);

	BuildCrosswalks(Params, Layout.Network, Layout.Crosswalks, Layout.CrosswalkStripes);
	Layout.LaneMarkings = BuildLaneMarkings(Params, Layout.Network);
	Layout.Entrances = BuildEntrances(Params, Layout.Network, Layout.Buildings);
	BuildParkedCars(Params, Layout.Network, Layout.BlockShapes, Layout.Crosswalks, Layout.Entrances, Seed, Layout.Cars, Layout.CarParts);
	PickTrafficLightCrossings(Params, Layout.Network, Layout.Crossings, Seed);
	BuildSigns(Params, Layout.Network, Layout.Crossings, Layout.BlockShapes, Layout.Lamps, Layout.Trees, Layout.Signs, Layout.SignParts);
	Layout.TrafficLights = BuildTrafficLights(Params, Layout.Network, Layout.Crossings, Layout.BlockShapes, Layout.Lamps, Layout.Trees);
	if (OutReport)
	{
		*OutReport = Report;
	}
	return Layout;
}

bool CityLayout::AreEqual(const FCityLayout& A, const FCityLayout& B)
{
	return ArePiecesEqual(A.Crossings, B.Crossings) && ArePiecesEqual(A.Streets, B.Streets)
		&& ArePiecesEqual(A.Blocks, B.Blocks) && ArePiecesEqual(A.BlockTiles, B.BlockTiles) && ArePiecesEqual(A.Parks, B.Parks)
		&& ArePiecesEqual(A.Lawns, B.Lawns) && ArePiecesEqual(A.ParkTrees, B.ParkTrees)
		&& ArePiecesEqual(A.ParkBushes, B.ParkBushes) && ArePiecesEqual(A.Lots, B.Lots)
		&& ArePiecesEqual(A.Built, B.Built) && ArePiecesEqual(A.Buildings, B.Buildings)
		&& ArePiecesEqual(A.Lamps, B.Lamps) && ArePiecesEqual(A.Trees, B.Trees)
		&& ArePiecesEqual(A.Crosswalks, B.Crosswalks) && ArePiecesEqual(A.LaneMarkings, B.LaneMarkings) && ArePiecesEqual(A.Entrances, B.Entrances)
		&& ArePiecesEqual(A.Cars, B.Cars) && ArePiecesEqual(A.CarParts, B.CarParts)
		&& ArePiecesEqual(A.Signs, B.Signs) && ArePiecesEqual(A.SignParts, B.SignParts)
		&& ArePiecesEqual(A.TrafficLights, B.TrafficLights);
}
