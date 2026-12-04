// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "City/CityGeometry.h"
#include "City/CityStreetLayout.h"

// Pure C++ version of the city algorithm. The PCG nodes in PCGCityNodes.h call these functions one layer at a
// time, and the automation tests call them directly. All distances are in cm.
//
// The street network is not a grid: it is a graph of intersections (nodes) joined by straight streets at any
// angle, drawn by a Voronoi diagram or by irregular subdivision. Blocks are the areas the streets enclose, and
// everything else (lots, buildings, props, parks, cars, signs, traffic lights) is placed relative to them.

// Engine basic shape a piece is drawn with when its mesh comes from an attribute (cars, signs). Wedge is the
// right-triangle prism the graph builder creates to fill block polygons.
enum class ECityShape : uint8
{
	Cube,
	Cylinder,
	Cone,
	Wedge,
};

enum class ECitySignType : int32
{
	Stop,
	Yield,
	Direction,
	SpeedLimit,
};

struct MARKELNUNEZTOOL_API FCityParams
{
	// Street network: algorithm, how far it strays from a regular pattern (0 = regular, 1 = fully irregular),
	// generator points (Voronoi) or blocks (subdivision) per hectare, and the smallest angle allowed between two
	// streets that meet.
	ECityStreetLayout StreetLayout = ECityStreetLayout::Voronoi;
	double Irregularity = 0.7;
	double GeneratorDensity = 2.8;
	double MinAngle = 40.0;

	// Values the tool sends.
	double CitySize = 40000.0;
	// BuildingDensity and BuildingHeight are the values of the city center (zoning below).
	double BuildingDensity = 0.6;
	double BuildingHeight = 3000.0;
	double BuildingVariation = 0.5;

	// Urban zoning (improvement): a dense, tall center of radius CenterRadius (cm) and a low, sparse periphery with
	// its own density and height (cm). ZoneTransition is how gradual the change between them is: 0 = a sharp edge at
	// CenterRadius, 1 = a gradient that spans the whole half of the city.
	double CenterRadius = 10000.0;
	double PeripheryDensity = 0.3;
	double PeripheryHeight = 900.0;
	double ZoneTransition = 0.5;

	// Parks (improvement): share of blocks that become parks, chance of a tree in each park cell,
	// and how much the vegetation scale varies (0 = all the same size).
	double ParkRatio = 0.15;
	double ParkTreeDensity = 0.6;
	double VegetationScaleVariation = 0.4;

	// Parked cars (improvement): share of free curb slots with a car, minimum distance (cm) from a car to
	// crossings and crosswalks, and how many models and colors are used (0 = all cars identical).
	double ParkingOccupancy = 0.7;
	double ParkingClearance = 500.0;
	double CarVariation = 0.7;

	// Traffic signs (improvement): which types are placed, how far before the intersection (cm),
	// and the spacing (cm) of speed limit signs along each street segment (0 = none).
	bool bStopSigns = true;
	bool bYieldSigns = true;
	bool bDirectionSigns = true;
	bool bSpeedLimitSigns = true;
	double SignDistance = 400.0;
	double SignSpacing = 3000.0;

	// Traffic lights (improvement): share of the intersections controlled by traffic lights instead of signs,
	// how long (seconds) each light stays green, amber and red, and the delay (seconds) between one intersection's
	// cycle and the next one's, so the greens follow each other along the streets.
	double TrafficLightRatio = 0.3;
	double GreenTime = 10.0;
	double AmberTime = 3.0;
	double RedTime = 15.0;
	double LightOffset = 2.0;

	// Road hierarchy (improvement): carriageway width (cm) of avenues and of secondary streets, sidewalk width (cm),
	// and the share of streets that are avenues (the longest continuous streets of the network).
	double AvenueWidth = 1400.0;
	double StreetWidth = 800.0;
	double SidewalkWidth = 300.0;
	double AvenueRatio = 0.3;

	// Internal constants.
	double LotSize = 1000.0;
	double PropSpacing = 1200.0;

	// Street network: shortest street segment, and how much a street may bend at an intersection and still count
	// as the same street.
	double MinStreetLength = 1200.0;
	double StrokeMaxBend = 30.0;

	double RoadThickness = 10.0;
	double SidewalkHeight = 15.0;
	double MinBuildingHeight = 300.0;
	double LampHeight = 450.0;
	double LampRadius = 15.0;
	double TreeScale = 0.5;
	double TreeCrown = 300.0;

	// Park vegetation. Mesh sizes are in mesh units (PCG_Tree_02 is the widest park tree, PCG_Sapling_01 the bush).
	double LawnThickness = 5.0;
	double ParkCellSize = 1000.0;
	double ParkTreeScale = 0.6;
	double ParkTreeCrownLocal = 680.0;
	double ParkTreeHeightLocal = 1250.0;
	double ParkBushChance = 0.5;
	double ParkBushScale = 0.8;
	double ParkBushSizeLocal = 220.0;

	// Street markings and parking.
	double MarkingThickness = 2.0;
	double CrosswalkLength = 300.0;
	double CrosswalkStripePitch = 100.0;
	double CrosswalkStripeWidth = 50.0;
	double LaneLineWidth = 15.0;
	double LaneDashLength = 300.0;
	double LaneDashGap = 300.0;
	double EntranceWidth = 400.0;
	double ParkingLaneWidth = 220.0;
	double CarSlotLength = 600.0;
	double CarLift = 20.0;
	double WheelSize = 60.0;
	double WheelWidth = 25.0;

	// Traffic signs.
	double SignCurbOffset = 50.0;
	double SignPoleHeight = 230.0;
	double SignPoleRadius = 4.0;
	double SignPropClearance = 80.0;
	double DirectionSignSetback = 500.0;

	// Box around a traffic light (pole plus head), in cm with the pivot at the base of the pole; it must match
	// ACityTrafficLight. The head faces +X.
	FVector TrafficLightBoundsMin = FVector(-13.0, -18.0, 0.0);
	FVector TrafficLightBoundsMax = FVector(24.0, 18.0, 395.0);

	// Average distance between generator points (cm), from GeneratorDensity (points per hectare).
	double Spacing() const;
	int32 GeneratorCount() const;
	bool IsValid(FString* OutError = nullptr) const;
};

// One city element, stored the way a PCG point stores it: a transform plus a box in mesh-local units.
struct MARKELNUNEZTOOL_API FCityPiece
{
	FVector Location = FVector::ZeroVector;
	double Yaw = 0.0;
	double Pitch = 0.0;
	double Roll = 0.0;
	FVector Scale = FVector::OneVector;
	FBox LocalBounds = FBox(FVector(-50.0), FVector(50.0));
	int32 Seed = 0;
	float Density = 1.0f;

	int32 BlockID = INDEX_NONE;
	bool bFrontage = false;
	FVector BlockCenter = FVector::ZeroVector;
	double Height = 0.0;

	// Zoning: 0 in the center, 1 in the periphery, in between in the transition.
	double Zone = 0.0;

	// Streets: main streets get priority, and Stroke numbers the continuous streets a segment belongs to,
	// longest first (0 = the longest street of the city).
	bool bMajor = false;
	int32 Stroke = INDEX_NONE;

	// Parked cars: which model the piece belongs to and its color (INDEX_NONE for tires).
	int32 ModelIndex = INDEX_NONE;
	int32 ColorIndex = INDEX_NONE;

	// Pieces drawn from attributes (cars, signs): the shape and the material key, see CityLayout::GetLooks().
	ECityShape Shape = ECityShape::Cube;
	FName Look;
	int32 SignType = INDEX_NONE;

	// Crossings: true when traffic lights control it instead of stop and yield signs.
	bool bTrafficLight = false;

	// Traffic lights: the crossing they belong to, the flow they control (0 = the main one), how many flows the
	// crossing has, and how many seconds that crossing's cycle is delayed.
	FVector IntersectionCenter = FVector::ZeroVector;
	int32 LightGroup = INDEX_NONE;
	int32 GroupCount = 0;
	double CycleOffset = 0.0;

	// Box sized for the engine's 100 cm basic shapes, which have their pivot at the center.
	static FCityPiece MakeBox(const FVector& Center, const FVector& Size, double Yaw = 0.0);

	FTransform GetTransform() const;
	FBox GetWorldBox() const;
	FBox2D GetFootprint() const;

	// The exact outline seen from above (the box can be rotated), for overlap tests.
	CityGeometry::FPolygon GetFootprintPolygon() const;
};

// The street network as a graph. Node i is crossing i and edge j is street j of the pieces it was made from.
struct MARKELNUNEZTOOL_API FCityNetwork
{
	struct FNode
	{
		FVector2D Position = FVector2D::ZeroVector;
		// Counter-clockwise around the node.
		TArray<int32> Edges;
	};

	struct FEdge
	{
		int32 A = INDEX_NONE;
		int32 B = INDEX_NONE;
		bool bMajor = false;
		int32 Stroke = INDEX_NONE;
		// Carriageway width (cm): AvenueWidth for main streets, StreetWidth for the rest.
		double Width = 800.0;
	};

	TArray<FNode> Nodes;
	TArray<FEdge> Edges;
	double GroundZ = 0.0;

	int32 Other(int32 Edge, int32 Node) const;
	FVector2D Direction(int32 Edge, int32 FromNode) const;
	double Length(int32 Edge) const;
	FVector2D Midpoint(int32 Edge) const;
	double HalfWidth(int32 Edge) const;

	// Radius of the intersection disc: half the width of its widest street.
	double NodeRadius(int32 Node) const;
	void SortEdges();

	// The middle of the city: the center of the box around all intersections.
	FVector2D GetCenter() const;
};

// A block: the area enclosed by streets (Face, through the street centers), its curb (the outer edge of the
// sidewalk) and the inside of the sidewalk where lots, buildings and lawns go.
struct MARKELNUNEZTOOL_API FCityBlockShape
{
	int32 ID = INDEX_NONE;
	CityGeometry::FPolygon Face;
	CityGeometry::FPolygon Curb;
	CityGeometry::FPolygon Inner;
	// Edges[i] is the street along Face side i (from corner i to corner i + 1); the sidewalk follows its width.
	TArray<int32> Edges;
	FVector2D Center = FVector2D::ZeroVector;
};

struct MARKELNUNEZTOOL_API FCityLayout
{
	FCityNetwork Network;
	TArray<FCityBlockShape> BlockShapes;

	TArray<FCityPiece> Crossings;
	TArray<FCityPiece> Streets;
	TArray<FCityPiece> Blocks;
	TArray<FCityPiece> BlockTiles;
	TArray<FCityPiece> BuildableBlocks;
	TArray<FCityPiece> Parks;
	TArray<FCityPiece> Lawns;
	TArray<FCityPiece> ParkTrees;
	TArray<FCityPiece> ParkBushes;
	TArray<FCityPiece> Lots;
	TArray<FCityPiece> Built;
	TArray<FCityPiece> Buildings;
	TArray<FCityPiece> Lamps;
	TArray<FCityPiece> Trees;
	TArray<FCityPiece> Crosswalks;
	TArray<FCityPiece> CrosswalkStripes;
	TArray<FCityPiece> LaneMarkings;
	TArray<FCityPiece> Entrances;
	TArray<FCityPiece> Cars;
	TArray<FCityPiece> CarParts;
	TArray<FCityPiece> Signs;
	TArray<FCityPiece> SignParts;
	TArray<FCityPiece> TrafficLights;
};

struct MARKELNUNEZTOOL_API FCityOverlapReport
{
	int32 RemovedBuildings = 0;
	int32 RemovedLamps = 0;
	int32 RemovedTrees = 0;
	TArray<FString> FailedChecks;
};

namespace CityLayout
{
	// Stable per-point seed taken from the position, like $Seed in PCG.
	MARKELNUNEZTOOL_API int32 SeedFromPosition(const FVector& Position);

	// Street network: draws the streets inside a CitySize square centered on Origin with the chosen algorithm,
	// then fixes every intersection with an angle below MinAngle and every street shorter than MinStreetLength
	// (Voronoi: moves the generator points to the center of their area, and removes one if that is not enough;
	// subdivision: only accepts cuts that respect both). Crossings are the intersections (discs), Streets the
	// segments between them (boxes along the segment) with bMajor and Stroke.
	MARKELNUNEZTOOL_API void BuildNetwork(const FCityParams& Params, const FVector& Origin, int32 Seed, TArray<FCityPiece>& OutCrossings, TArray<FCityPiece>& OutStreets);

	// Rebuilds the graph from the crossing and street points, as every layer receives them.
	MARKELNUNEZTOOL_API FCityNetwork MakeNetwork(TConstArrayView<FCityPiece> Crossings, TConstArrayView<FCityPiece> Streets);

	// Road hierarchy: carriageway width of a street.
	MARKELNUNEZTOOL_API double GetStreetWidth(const FCityParams& Params, bool bAvenue);

	// Blocks are the faces of the street graph: every closed area the streets enclose. Each side is moved in by half
	// the width of its own street (the curb), then by the sidewalk width (the inside), so avenues get narrower blocks.
	MARKELNUNEZTOOL_API TArray<FCityBlockShape> BuildBlockShapes(const FCityParams& Params, const FCityNetwork& Network);

	// One point per block at its center, with BlockID, and the wedges that fill each block's curb polygon (the raised sidewalk).
	MARKELNUNEZTOOL_API TArray<FCityPiece> BuildBlocks(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes);
	MARKELNUNEZTOOL_API TArray<FCityPiece> BuildBlockTiles(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes);

	// Fills a convex polygon with right-triangle prisms (ECityShape::Wedge), CenterZ being the middle of the slab.
	MARKELNUNEZTOOL_API TArray<FCityPiece> FillPolygon(TConstArrayView<FVector2D> Polygon, double CenterZ, double Thickness);

	// Parks: turns round(ParkRatio * blocks) blocks into parks, picked by a seeded value per block.
	// The rest are returned as buildable blocks for the lots.
	MARKELNUNEZTOOL_API void SplitParks(const FCityParams& Params, TConstArrayView<FCityPiece> Blocks, int32 Seed, TArray<FCityPiece>& OutBuildable, TArray<FCityPiece>& OutParks);

	// Parks: a lawn over the inside of each park and, in a grid of cells, one tree (chance ParkTreeDensity)
	// or one bush per cell, jittered inside its cell and kept whole inside the park.
	MARKELNUNEZTOOL_API void BuildParkVegetation(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Parks, int32 Seed, TArray<FCityPiece>& OutLawns, TArray<FCityPiece>& OutTrees, TArray<FCityPiece>& OutBushes);

	// Lots along every edge of each block's inner polygon, facing that street (+X of the lot points to it),
	// as many as fit LotSize wide; lots that leave the block or overlap a previous one at the corners are dropped.
	MARKELNUNEZTOOL_API TArray<FCityPiece> BuildLots(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Blocks);

	// Zoning: how far into the periphery a point is (0 = center, 1 = periphery), from its distance to the city center.
	MARKELNUNEZTOOL_API double GetZone(const FCityParams& Params, const FVector2D& Point, const FVector2D& CityCenter);

	// Zoning: 0 = center, 1 = transition, 2 = periphery.
	MARKELNUNEZTOOL_API int32 GetZoneID(double Zone);

	// Zoning: the building density and height that apply at a zone value, blending center and periphery.
	MARKELNUNEZTOOL_API double GetZoneDensity(const FCityParams& Params, double Zone);
	MARKELNUNEZTOOL_API double GetZoneHeight(const FCityParams& Params, double Zone);

	// Zoning: gives each building the color of its zone (Look).
	MARKELNUNEZTOOL_API void AssignBuildingLooks(TArray<FCityPiece>& InOutBuildings);

	// Lots whose seeded random value is below the density of their zone.
	MARKELNUNEZTOOL_API TArray<FCityPiece> PickBuiltLots(const FCityParams& Params, TConstArrayView<FCityPiece> Lots, int32 Seed);

	// One building per built lot, inside it and turned like it, with seeded height, size and offset.
	MARKELNUNEZTOOL_API TArray<FCityPiece> BuildBuildings(const FCityParams& Params, TConstArrayView<FCityPiece> BuiltLots, int32 Seed);

	// Lamps and trees alternating along the middle of every sidewalk, away from the block corners.
	MARKELNUNEZTOOL_API void BuildProps(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, int32 Seed, TArray<FCityPiece>& OutLamps, TArray<FCityPiece>& OutTrees);

	// Removes buildings on the road or overlapping a larger building, and props on the road or inside a building,
	// then checks every layer.
	MARKELNUNEZTOOL_API FCityOverlapReport CleanOverlaps(const FCityParams& Params, TConstArrayView<FCityPiece> Streets, TConstArrayView<FCityPiece> Crossings, TArray<FCityPiece>& InOutBuildings, TArray<FCityPiece>& InOutLamps, TArray<FCityPiece>& InOutTrees);

	// How far from the node center a street stops overlapping the other streets of that intersection (cm): the
	// sharper the angle, the further. Crosswalks, cars, signs and lights all start from here.
	MARKELNUNEZTOOL_API double GetSetback(const FCityParams& Params, const FCityNetwork& Network, int32 Edge, int32 Node);

	// Road outlines (street rectangles and intersection discs) for overlap tests.
	MARKELNUNEZTOOL_API TArray<CityGeometry::FPolygon> GetRoadPolygons(const FCityParams& Params, const FCityNetwork& Network);

	// Parking: a crosswalk zone at each end of every street segment, past the intersection, plus its zebra stripes.
	MARKELNUNEZTOOL_API void BuildCrosswalks(const FCityParams& Params, const FCityNetwork& Network, TArray<FCityPiece>& OutZones, TArray<FCityPiece>& OutStripes);

	// Road hierarchy: lane markings between the crosswalks of each segment. Secondary streets get a dashed center
	// line; avenues a double center line and dashed lines between the two lanes of each direction.
	MARKELNUNEZTOOL_API TArray<FCityPiece> BuildLaneMarkings(const FCityParams& Params, const FCityNetwork& Network);

	// Parking: one entrance in the curb lane of the street each building faces, in front of the building.
	MARKELNUNEZTOOL_API TArray<FCityPiece> BuildEntrances(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityPiece> Buildings);

	// Parking: slots along the curb of every street, aligned with it, skipping any slot closer than
	// ParkingClearance to an intersection or crosswalk or touching an entrance; ParkingOccupancy of the rest get a car.
	// OutCars holds one body per car (for tests and overlap checks), OutParts the cabins and wheels.
	MARKELNUNEZTOOL_API void BuildParkedCars(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Crosswalks, TConstArrayView<FCityPiece> Entrances, int32 Seed, TArray<FCityPiece>& OutCars, TArray<FCityPiece>& OutParts);

	// Car body colors, indexed by FCityPiece::ColorIndex.
	MARKELNUNEZTOOL_API TConstArrayView<FLinearColor> GetCarPalette();
	MARKELNUNEZTOOL_API int32 GetCarModelCount();

	// Every material key a piece's Look can name, with its color. The graph builder makes one material per entry.
	MARKELNUNEZTOOL_API TConstArrayView<TPair<FName, FLinearColor>> GetLooks();

	// The intersection's flows: the streets that cross it, each one a continuous street (stroke), the one with
	// priority first (main streets, then the longest). Returns the stroke of each flow; FlowOfEdge maps each
	// edge of the node to its flow.
	MARKELNUNEZTOOL_API TArray<int32> GetFlows(const FCityNetwork& Network, int32 Node, TMap<int32, int32>* OutFlowOfEdge = nullptr);

	// Traffic lights: marks round(TrafficLightRatio * intersections) intersections (nodes where three or more
	// streets meet) as controlled by traffic lights, the busiest first (main streets, then more streets, ties
	// broken by a seeded value). The rest keep their stop and yield signs.
	MARKELNUNEZTOOL_API void PickTrafficLightCrossings(const FCityParams& Params, const FCityNetwork& Network, TArray<FCityPiece>& InOutCrossings, int32 Seed);

	// Traffic signs on the sidewalk, on the driver's right, facing the traffic they address: before each
	// intersection, nothing for the street with priority, stop for a minor street meeting a main one and yield
	// otherwise; direction signs where two main streets cross, and speed limits every SignSpacing along each
	// segment. Signs move along the curb to stay clear of lamps and trees. OutSigns holds one pole per sign
	// (with SignType), OutParts the panels. Crossings with bTrafficLight get no stop or yield signs.
	MARKELNUNEZTOOL_API void BuildSigns(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityPiece> Crossings, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Lamps, TConstArrayView<FCityPiece> Trees, TArray<FCityPiece>& OutSigns, TArray<FCityPiece>& OutParts);

	// Traffic lights: one light on every approach to a crossing with bTrafficLight, where its stop or yield sign
	// would stand (sidewalk on the driver's right, or the left one where there is no right one, SignDistance past
	// the intersection, facing the traffic it controls). Each light carries its crossing, its flow and how many
	// flows the crossing has, and the crossing's delay: LightOffset times the number of streets from the corner.
	MARKELNUNEZTOOL_API TArray<FCityPiece> BuildTrafficLights(const FCityParams& Params, const FCityNetwork& Network, TConstArrayView<FCityPiece> Crossings, TConstArrayView<FCityBlockShape> Shapes, TConstArrayView<FCityPiece> Lamps, TConstArrayView<FCityPiece> Trees);

	// Smallest angle between two streets that meet, over the whole network (degrees).
	MARKELNUNEZTOOL_API double GetMinIntersectionAngle(const FCityNetwork& Network);

	// Runs every step in order. Used by the tests and the determinism check.
	MARKELNUNEZTOOL_API FCityLayout Generate(const FCityParams& Params, const FVector& Origin, int32 Seed, FCityOverlapReport* OutReport = nullptr);

	// True when both layouts place the same pieces in the same places.
	MARKELNUNEZTOOL_API bool AreEqual(const FCityLayout& A, const FCityLayout& B);
}
