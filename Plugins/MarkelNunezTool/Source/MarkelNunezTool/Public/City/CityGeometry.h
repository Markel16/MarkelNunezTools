// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

// 2D geometry for the irregular city. Every polygon is convex and counter-clockwise (X to Y), in cm.
namespace CityGeometry
{
	using FPolygon = TArray<FVector2D>;

	MARKELNUNEZTOOL_API double SignedArea(TConstArrayView<FVector2D> Polygon);
	MARKELNUNEZTOOL_API FVector2D Centroid(TConstArrayView<FVector2D> Polygon);
	MARKELNUNEZTOOL_API FBox2D Bounds(TConstArrayView<FVector2D> Polygon);

	// Keeps the part of the polygon where dot(P - Point, Normal) <= 0.
	MARKELNUNEZTOOL_API FPolygon ClipHalfPlane(TConstArrayView<FVector2D> Polygon, const FVector2D& Point, const FVector2D& Normal);

	// Moves every edge Distance inwards. Empty if nothing is left.
	MARKELNUNEZTOOL_API FPolygon Inset(TConstArrayView<FVector2D> Polygon, double Distance);

	// Moves edge i Distances[i] inwards (edge i goes from corner i to corner i + 1).
	MARKELNUNEZTOOL_API FPolygon Inset(TConstArrayView<FVector2D> Polygon, TConstArrayView<double> Distances);

	// True when the point is inside and at least Margin away from every edge.
	MARKELNUNEZTOOL_API bool Contains(TConstArrayView<FVector2D> Polygon, const FVector2D& Point, double Margin = 0.0);

	// Separating axis test. Shapes that overlap by less than Tolerance only touch and do not count.
	MARKELNUNEZTOOL_API bool Overlap(TConstArrayView<FVector2D> A, TConstArrayView<FVector2D> B, double Tolerance = 1.0);

	MARKELNUNEZTOOL_API FPolygon ConvexHull(TArray<FVector2D> Points);
	MARKELNUNEZTOOL_API FPolygon MakeRectangle(const FVector2D& Center, const FVector2D& Axis, double HalfLength, double HalfWidth);
	MARKELNUNEZTOOL_API FPolygon MakeCircle(const FVector2D& Center, double Radius, int32 Sides = 12);

	MARKELNUNEZTOOL_API double DistanceToSegment(const FVector2D& Point, const FVector2D& A, const FVector2D& B);

	// True when the segments cross at a point that is not an end of both.
	MARKELNUNEZTOOL_API bool SegmentsCross(const FVector2D& A1, const FVector2D& A2, const FVector2D& B1, const FVector2D& B2);

	// Angle in degrees between two directions, from 0 to 180.
	MARKELNUNEZTOOL_API double AngleBetween(const FVector2D& A, const FVector2D& B);
}
