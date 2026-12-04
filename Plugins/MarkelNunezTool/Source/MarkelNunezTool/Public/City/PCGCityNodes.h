// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "City/CityLayout.h"
#include "PCGSettings.h"
#include "PCGCityNodes.generated.h"

struct FCityParams;
struct FCityPiece;

// Pin labels shared by the nodes, the subgraphs and the graph builder.
namespace PCGCityPins
{
	MARKELNUNEZTOOL_API extern const FName Params;
	MARKELNUNEZTOOL_API extern const FName Crossings;
	MARKELNUNEZTOOL_API extern const FName Streets;
	MARKELNUNEZTOOL_API extern const FName Blocks;
	MARKELNUNEZTOOL_API extern const FName BlockTiles;
	MARKELNUNEZTOOL_API extern const FName Lots;
	MARKELNUNEZTOOL_API extern const FName Built;
	MARKELNUNEZTOOL_API extern const FName Buildings;
	MARKELNUNEZTOOL_API extern const FName Lamps;
	MARKELNUNEZTOOL_API extern const FName Trees;
	MARKELNUNEZTOOL_API extern const FName Buildable;
	MARKELNUNEZTOOL_API extern const FName Parks;
	MARKELNUNEZTOOL_API extern const FName Lawns;
	MARKELNUNEZTOOL_API extern const FName ParkTrees;
	MARKELNUNEZTOOL_API extern const FName ParkBushes;
	MARKELNUNEZTOOL_API extern const FName Crosswalks;
	MARKELNUNEZTOOL_API extern const FName CrosswalkStripes;
	MARKELNUNEZTOOL_API extern const FName LaneMarkings;
	MARKELNUNEZTOOL_API extern const FName Entrances;
	MARKELNUNEZTOOL_API extern const FName Cars;
	MARKELNUNEZTOOL_API extern const FName Signs;
	MARKELNUNEZTOOL_API extern const FName TrafficLights;
}

// Assets the car and sign points name in their Mesh and Material attributes. The graph builder creates the materials.
namespace PCGCityAssets
{
	MARKELNUNEZTOOL_API extern const TCHAR* const CityFolder;
	MARKELNUNEZTOOL_API extern const FName MeshAttribute;
	MARKELNUNEZTOOL_API extern const FName MaterialAttribute;
	// The right-triangle prism the graph builder creates to fill block polygons (ECityShape::Wedge).
	MARKELNUNEZTOOL_API extern const TCHAR* const WedgeMeshName;

	MARKELNUNEZTOOL_API FString GetLookMaterialName(FName Look);
	MARKELNUNEZTOOL_API FSoftObjectPath GetShapeMeshPath(ECityShape Shape);
	MARKELNUNEZTOOL_API FSoftObjectPath GetMaterialPath(const FString& AssetName);
}

// Gathers the city parameters into one Attribute Set that travels to every layer on the Params pin.
// The five values the tool controls are overridable, so the main graph wires its Graph Parameters into them.
UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityParamsSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityParams"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "ParamsTitle", "City Params"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "ParamsTooltip", "Packs the city parameters into an Attribute Set for the layer nodes."); }
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Param; }
#endif

	FCityParams ToCityParams() const;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "City", meta = (PCG_Overridable, ClampMin = "100"))
	double CitySize = 40000.0;

	// Street network algorithm.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Street Network", meta = (PCG_Overridable))
	ECityStreetLayout StreetLayout = ECityStreetLayout::Voronoi;

	// 0 = regular pattern, 1 = fully irregular.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Street Network", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double Irregularity = 0.7;

	// Generator points (Voronoi) or blocks (subdivision) per hectare: the density of streets.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Street Network", meta = (PCG_Overridable, ClampMin = "0.1"))
	double GeneratorDensity = 2.8;

	// Smallest angle in degrees allowed between two streets that meet.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Street Network", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "85"))
	double MinAngle = 40.0;

	// Share of the lots built in the city center.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "City", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double BuildingDensity = 0.6;

	// Building height in the city center, in cm.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "City", meta = (PCG_Overridable, ClampMin = "300"))
	double BuildingHeight = 3000.0;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "City", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double BuildingVariation = 0.5;

	// Radius of the center zone in cm, measured from the middle of the city.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Zoning", meta = (PCG_Overridable, ClampMin = "0"))
	double CenterRadius = 10000.0;

	// Share of the lots built in the periphery.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Zoning", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double PeripheryDensity = 0.3;

	// Building height in the periphery, in cm.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Zoning", meta = (PCG_Overridable, ClampMin = "300"))
	double PeripheryHeight = 900.0;

	// 0 = sharp edge between center and periphery, 1 = gradient across the whole half of the city.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Zoning", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double ZoneTransition = 0.5;

	// Share of blocks that become parks instead of being built.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Parks", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double ParkRatio = 0.15;

	// Chance of a tree in each park cell; cells without a tree may get a bush.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Parks", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double ParkTreeDensity = 0.6;

	// 0 = every plant the same size, 1 = from half to one and a half times the base size.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Parks", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double VegetationScaleVariation = 0.4;

	// Share of the legal curb slots that get a parked car.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Parking", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double ParkingOccupancy = 0.7;

	// Minimum distance in cm from a parked car to any crossing or crosswalk.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Parking", meta = (PCG_Overridable, ClampMin = "0"))
	double ParkingClearance = 500.0;

	// 0 = every car the same model and color, 1 = all models and colors.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Parking", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double CarVariation = 0.7;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Signs", meta = (PCG_Overridable))
	bool StopSigns = true;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Signs", meta = (PCG_Overridable))
	bool YieldSigns = true;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Signs", meta = (PCG_Overridable))
	bool DirectionSigns = true;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Signs", meta = (PCG_Overridable))
	bool SpeedLimitSigns = true;

	// Distance in cm from the edge of the intersection to the stop, yield and direction signs.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Signs", meta = (PCG_Overridable, ClampMin = "0"))
	double SignDistance = 400.0;

	// One speed limit sign every SignSpacing cm along each street segment; 0 places none.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Signs", meta = (PCG_Overridable, ClampMin = "0"))
	double SignSpacing = 3000.0;

	// Share of the crossings with traffic lights instead of stop and yield signs (the busiest ones first).
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Traffic Lights", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double TrafficLightRatio = 0.3;

	// Seconds each light stays green.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Traffic Lights", meta = (PCG_Overridable, ClampMin = "1"))
	double GreenTime = 10.0;

	// Seconds each light stays amber.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Traffic Lights", meta = (PCG_Overridable, ClampMin = "0"))
	double AmberTime = 3.0;

	// Seconds each light stays red; at least GreenTime + AmberTime + 2 so crossing flows are never green together.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Traffic Lights", meta = (PCG_Overridable, ClampMin = "0"))
	double RedTime = 15.0;

	// Seconds between the cycles of neighbouring crossings (a green wave); 0 = all crossings change together.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Traffic Lights", meta = (PCG_Overridable))
	double LightOffset = 2.0;

	// Carriageway width of avenues, in cm.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Roads", meta = (PCG_Overridable, ClampMin = "100"))
	double AvenueWidth = 1400.0;

	// Carriageway width of secondary streets, in cm.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Roads", meta = (PCG_Overridable, ClampMin = "100"))
	double StreetWidth = 800.0;

	// Sidewalk width on every street, in cm.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Roads", meta = (PCG_Overridable, ClampMin = "0"))
	double SidewalkWidth = 300.0;

	// Share of the streets that are avenues: the longest continuous streets of the network.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Roads", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1"))
	double AvenueRatio = 0.3;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Constants", meta = (PCG_Overridable, ClampMin = "100"))
	double LotSize = 1200.0;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Constants", meta = (PCG_Overridable, ClampMin = "100"))
	double PropSpacing = 1200.0;

	// Uniform scale applied to the tree mesh.
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Constants", meta = (PCG_Overridable, ClampMin = "0.01"))
	double TreeScale = 0.5;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override { return {}; }
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

// Base for the layer nodes: each one reads points from named input pins, runs one step of the
// algorithm in CityLayout.h and writes points with attributes to named output pins.
UCLASS(Abstract, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityLayerSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif

	// Makes the PCG component's Seed reach Context->GetSeed() and the cache key, so a new seed regenerates the city.
	virtual bool UseSeed() const override { return true; }

	// Runs the layer. Returns false if the inputs were invalid; errors are logged on the node.
	virtual bool RunLayer(struct FPCGContext* Context, const FCityParams& Params) const PURE_VIRTUAL(UPCGCityLayerSettings::RunLayer, return false;);

	// The street network depends on where the actor is, so it must not be served from the cache after the actor moves.
	virtual bool DependsOnActorTransform() const { return false; }

protected:
	virtual TArray<FName> GetInputLabels() const PURE_VIRTUAL(UPCGCityLayerSettings::GetInputLabels, return {};);
	virtual TArray<FName> GetOutputLabels() const PURE_VIRTUAL(UPCGCityLayerSettings::GetOutputLabels, return {};);

	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityNetworkSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityStreetNetwork"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "NetworkTitle", "City Street Network"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "NetworkTooltip", "Steps 03-04: the street network (Voronoi or subdivision), centered on the actor. Crossings are the intersections; Streets the segments between them, with Major and Stroke."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;
	virtual bool DependsOnActorTransform() const override { return true; }

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityBlocksSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityBlocks"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "BlocksTitle", "City Blocks"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "BlocksTooltip", "Step 05: the blocks are the areas the streets enclose: one point per block (BlockID) and BlockTiles, the wedges that fill each raised sidewalk."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityLotsSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityLots"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "LotsTitle", "City Lots"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "LotsTooltip", "Step 06: lots along every side of each block, facing that street."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityDensitySettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityDensity"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "DensityTitle", "City Density"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "DensityTooltip", "Step 07: keeps the lots whose seeded value is below BuildingDensity."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityBuildingsSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityBuildings"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "BuildingsTitle", "City Buildings"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "BuildingsTooltip", "Step 08: one building per lot with seeded height, size and position, turned like its lot to face the street."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityPropsSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityProps"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "PropsTitle", "City Props"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "PropsTooltip", "Step 09: lamps and trees alternating along the middle of every sidewalk, away from the corners."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityOverlapsSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityCleanOverlaps"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "OverlapsTitle", "City Clean Overlaps"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "OverlapsTooltip", "Step 10: removes anything on the road or inside a building, then checks every layer."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityParksSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityParks"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "ParksTitle", "City Parks"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "ParksTooltip", "Parks: turns ParkRatio of the blocks into parks; the rest go on as buildable blocks."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityParkVegetationSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityParkVegetation"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "ParkVegetationTitle", "City Park Vegetation"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "ParkVegetationTooltip", "Parks: a lawn in each park and trees or bushes scattered over a grid of cells."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityCrosswalksSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityCrosswalks"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "CrosswalksTitle", "City Crosswalks"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "CrosswalksTooltip", "Road markings: a crosswalk zone and its zebra stripes at each end of every street, and lane markings (dashed center line on streets, double line and lane lines on avenues)."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityEntrancesSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityEntrances"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "EntrancesTitle", "City Entrances"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "EntrancesTooltip", "Parking: a no-parking entrance in the curb lane in front of each building."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityParkingSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityParking"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "ParkingTitle", "City Parking"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "ParkingTooltip", "Parking: cars along the curb, aligned with the street, away from crossings, crosswalks and entrances."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCitySignsSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CitySigns"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "SignsTitle", "City Signs"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "SignsTooltip", "Signs: stop or yield before intersections, direction signs where main streets cross and speed limits along the streets, on the sidewalk facing the traffic."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityIntersectionsSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityIntersections"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "IntersectionsTitle", "City Intersections"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "IntersectionsTooltip", "Traffic lights: marks TrafficLightRatio of the crossings, the busiest first, as controlled by traffic lights (TrafficLight attribute). The rest keep their signs."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};

UCLASS(BlueprintType, ClassGroup = (Procedural))
class MARKELNUNEZTOOL_API UPCGCityTrafficLightsSettings : public UPCGCityLayerSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("CityTrafficLights"); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGCity", "TrafficLightsTitle", "City Traffic Lights"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGCity", "TrafficLightsTooltip", "Traffic lights: one light per approach to each controlled crossing, on the sidewalk facing its traffic, with the attributes the City Traffic Light actor reads (IntersectionCenter, Group, CycleOffset, GreenTime, AmberTime, RedTime)."); }
#endif

	virtual bool RunLayer(FPCGContext* Context, const FCityParams& Params) const override;

protected:
	virtual TArray<FName> GetInputLabels() const override;
	virtual TArray<FName> GetOutputLabels() const override;
};
