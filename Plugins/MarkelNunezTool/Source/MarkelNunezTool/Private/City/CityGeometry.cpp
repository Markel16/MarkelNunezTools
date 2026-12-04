// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityGeometry.h"

namespace
{
	constexpr double DuplicateTolerance = 0.01;

	double Cross(const FVector2D& A, const FVector2D& B)
	{
		return A.X * B.Y - A.Y * B.X;
	}

	void RemoveDuplicates(CityGeometry::FPolygon& Polygon)
	{
		for (int32 Index = Polygon.Num() - 1; Index >= 0 && Polygon.Num() > 1; --Index)
		{
			const FVector2D& Next = Polygon[(Index + 1) % Polygon.Num()];
			if (FVector2D::DistSquared(Polygon[Index], Next) < DuplicateTolerance * DuplicateTolerance)
			{
				Polygon.RemoveAt(Index);
			}
		}
	}
}

double CityGeometry::SignedArea(TConstArrayView<FVector2D> Polygon)
{
	double Area = 0.0;
	for (int32 Index = 0; Index < Polygon.Num(); ++Index)
	{
		Area += Cross(Polygon[Index], Polygon[(Index + 1) % Polygon.Num()]);
	}
	return Area / 2.0;
}

FVector2D CityGeometry::Centroid(TConstArrayView<FVector2D> Polygon)
{
	const double Area = SignedArea(Polygon);
	if (FMath::Abs(Area) < UE_KINDA_SMALL_NUMBER)
	{
		FVector2D Sum = FVector2D::ZeroVector;
		for (const FVector2D& Point : Polygon)
		{
			Sum += Point;
		}
		return Polygon.IsEmpty() ? Sum : Sum / Polygon.Num();
	}

	FVector2D Sum = FVector2D::ZeroVector;
	for (int32 Index = 0; Index < Polygon.Num(); ++Index)
	{
		const FVector2D& A = Polygon[Index];
		const FVector2D& B = Polygon[(Index + 1) % Polygon.Num()];
		Sum += (A + B) * Cross(A, B);
	}
	return Sum / (6.0 * Area);
}

FBox2D CityGeometry::Bounds(TConstArrayView<FVector2D> Polygon)
{
	FBox2D Box(ForceInit);
	for (const FVector2D& Point : Polygon)
	{
		Box += Point;
	}
	return Box;
}

CityGeometry::FPolygon CityGeometry::ClipHalfPlane(TConstArrayView<FVector2D> Polygon, const FVector2D& Point, const FVector2D& Normal)
{
	FPolygon Result;
	for (int32 Index = 0; Index < Polygon.Num(); ++Index)
	{
		const FVector2D& A = Polygon[Index];
		const FVector2D& B = Polygon[(Index + 1) % Polygon.Num()];
		const double DA = FVector2D::DotProduct(A - Point, Normal);
		const double DB = FVector2D::DotProduct(B - Point, Normal);
		if (DA <= 0.0)
		{
			Result.Add(A);
		}
		if ((DA < 0.0 && DB > 0.0) || (DA > 0.0 && DB < 0.0))
		{
			Result.Add(A + (B - A) * (DA / (DA - DB)));
		}
	}
	RemoveDuplicates(Result);
	if (Result.Num() < 3 || FMath::Abs(SignedArea(Result)) < 1.0)
	{
		Result.Reset();
	}
	return Result;
}

CityGeometry::FPolygon CityGeometry::Inset(TConstArrayView<FVector2D> Polygon, const double Distance)
{
	TArray<double> Distances;
	Distances.Init(Distance, Polygon.Num());
	return Inset(Polygon, Distances);
}

CityGeometry::FPolygon CityGeometry::Inset(TConstArrayView<FVector2D> Polygon, TConstArrayView<double> Distances)
{
	FPolygon Result(Polygon);
	for (int32 Index = 0; Index < Polygon.Num() && !Result.IsEmpty(); ++Index)
	{
		const FVector2D& A = Polygon[Index];
		const FVector2D& B = Polygon[(Index + 1) % Polygon.Num()];
		const FVector2D Edge = B - A;
		if (Edge.SizeSquared() < UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const FVector2D Inward = FVector2D(-Edge.Y, Edge.X).GetSafeNormal();
		Result = ClipHalfPlane(Result, A + Inward * Distances[Index], -Inward);
	}
	return Result;
}

bool CityGeometry::Contains(TConstArrayView<FVector2D> Polygon, const FVector2D& Point, const double Margin)
{
	if (Polygon.Num() < 3)
	{
		return false;
	}
	for (int32 Index = 0; Index < Polygon.Num(); ++Index)
	{
		const FVector2D& A = Polygon[Index];
		const FVector2D Edge = Polygon[(Index + 1) % Polygon.Num()] - A;
		const double Length = Edge.Size();
		if (Length > UE_KINDA_SMALL_NUMBER && Cross(Edge, Point - A) / Length < Margin)
		{
			return false;
		}
	}
	return true;
}

bool CityGeometry::Overlap(TConstArrayView<FVector2D> A, TConstArrayView<FVector2D> B, const double Tolerance)
{
	if (A.Num() < 2 || B.Num() < 2)
	{
		return false;
	}

	for (TConstArrayView<FVector2D> Shape : { A, B })
	{
		for (int32 Index = 0; Index < Shape.Num(); ++Index)
		{
			const FVector2D Edge = Shape[(Index + 1) % Shape.Num()] - Shape[Index];
			const FVector2D Axis = FVector2D(-Edge.Y, Edge.X).GetSafeNormal();
			if (Axis.IsNearlyZero())
			{
				continue;
			}

			double MinA = TNumericLimits<double>::Max();
			double MaxA = TNumericLimits<double>::Lowest();
			double MinB = MinA;
			double MaxB = MaxA;
			for (const FVector2D& Point : A)
			{
				const double Projection = FVector2D::DotProduct(Point, Axis);
				MinA = FMath::Min(MinA, Projection);
				MaxA = FMath::Max(MaxA, Projection);
			}
			for (const FVector2D& Point : B)
			{
				const double Projection = FVector2D::DotProduct(Point, Axis);
				MinB = FMath::Min(MinB, Projection);
				MaxB = FMath::Max(MaxB, Projection);
			}
			if (FMath::Min(MaxA, MaxB) - FMath::Max(MinA, MinB) < Tolerance)
			{
				return false;
			}
		}
	}
	return true;
}

CityGeometry::FPolygon CityGeometry::ConvexHull(TArray<FVector2D> Points)
{
	Points.Sort([](const FVector2D& A, const FVector2D& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
	if (Points.Num() < 3)
	{
		return Points;
	}

	// Andrew's monotone chain.
	FPolygon Hull;
	Hull.SetNum(2 * Points.Num());
	int32 Count = 0;
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		while (Count >= 2 && Cross(Hull[Count - 1] - Hull[Count - 2], Points[Index] - Hull[Count - 2]) <= 0.0)
		{
			--Count;
		}
		Hull[Count++] = Points[Index];
	}
	for (int32 Index = Points.Num() - 2, Lower = Count + 1; Index >= 0; --Index)
	{
		while (Count >= Lower && Cross(Hull[Count - 1] - Hull[Count - 2], Points[Index] - Hull[Count - 2]) <= 0.0)
		{
			--Count;
		}
		Hull[Count++] = Points[Index];
	}
	Hull.SetNum(Count - 1);
	RemoveDuplicates(Hull);
	return Hull;
}

CityGeometry::FPolygon CityGeometry::MakeRectangle(const FVector2D& Center, const FVector2D& Axis, const double HalfLength, const double HalfWidth)
{
	const FVector2D Along = Axis.GetSafeNormal() * HalfLength;
	const FVector2D Side = FVector2D(-Axis.Y, Axis.X).GetSafeNormal() * HalfWidth;
	return { Center - Along - Side, Center + Along - Side, Center + Along + Side, Center - Along + Side };
}

CityGeometry::FPolygon CityGeometry::MakeCircle(const FVector2D& Center, const double Radius, const int32 Sides)
{
	FPolygon Circle;
	for (int32 Index = 0; Index < Sides; ++Index)
	{
		const double Angle = 2.0 * UE_DOUBLE_PI * Index / Sides;
		Circle.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
	}
	return Circle;
}

double CityGeometry::DistanceToSegment(const FVector2D& Point, const FVector2D& A, const FVector2D& B)
{
	const FVector2D Edge = B - A;
	const double LengthSquared = Edge.SizeSquared();
	const double T = LengthSquared > 0.0 ? FMath::Clamp(FVector2D::DotProduct(Point - A, Edge) / LengthSquared, 0.0, 1.0) : 0.0;
	return FVector2D::Distance(Point, A + Edge * T);
}

bool CityGeometry::SegmentsCross(const FVector2D& A1, const FVector2D& A2, const FVector2D& B1, const FVector2D& B2)
{
	const FVector2D DA = A2 - A1;
	const FVector2D DB = B2 - B1;
	const double Denominator = Cross(DA, DB);
	if (FMath::Abs(Denominator) < UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const double T = Cross(B1 - A1, DB) / Denominator;
	const double U = Cross(B1 - A1, DA) / Denominator;
	constexpr double EndTolerance = 1e-4;
	return T > EndTolerance && T < 1.0 - EndTolerance && U > EndTolerance && U < 1.0 - EndTolerance;
}

double CityGeometry::AngleBetween(const FVector2D& A, const FVector2D& B)
{
	const double Cosine = FVector2D::DotProduct(A.GetSafeNormal(), B.GetSafeNormal());
	return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Cosine, -1.0, 1.0)));
}
