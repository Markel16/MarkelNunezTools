// Copyright Epic Games, Inc. All Rights Reserved.

#include "CityToolLibrary.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "City/CityLayout.h"
#include "City/CityTrafficLight.h"
#include "City/CityTrafficSubsystem.h"
#include "City/PCGCityNodes.h"
#include "Editor.h"
#include "Elements/PCGSpawnActor.h"
#include "Elements/PCGStaticMeshSpawner.h"
#include "Elements/PCGUserParameterGet.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "Helpers/PCGGraphParametersHelpers.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshSelectors/PCGMeshSelectorByAttribute.h"
#include "MeshSelectors/PCGMeshSelectorWeighted.h"
#include "Metadata/PCGObjectPropertyOverride.h"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "PCGComponent.h"
#include "PCGGraph.h"
#include "PCGInputOutputSettings.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "PCGSubgraph.h"
#include "PCGVolume.h"
#include "ScopedTransaction.h"
#include "StructUtils/PropertyBag.h"
#include "StaticMeshAttributes.h"

namespace CityTool
{
	const FName CityTag(TEXT("City"));
	const FName CityGeneratedTag(TEXT("CityGenerated"));
	const TCHAR* const CityFolder = TEXT("/MarkelNunezTool/City");
	const TCHAR* const MainGraphName = TEXT("PCG_City");

	const TCHAR* const CubeMeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
	const TCHAR* const CylinderMeshPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	const TCHAR* const TreeMeshPath = TEXT("/PCGBiomeSample/Meshes/PCG_Tree_01.PCG_Tree_01");
	const TCHAR* const ParkTreeMeshPaths[] = {
		TEXT("/PCGBiomeSample/Meshes/PCG_Tree_01.PCG_Tree_01"),
		TEXT("/PCGBiomeSample/Meshes/PCG_Tree_02.PCG_Tree_02"),
	};
	const TCHAR* const BushMeshPath = TEXT("/PCGBiomeSample/Meshes/PCG_Sapling_01.PCG_Sapling_01");
	const TCHAR* const BaseMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	const FName MaterialColorParameter(TEXT("Color"));

	// The default PCG volume brush is 200 units wide.
	constexpr double VolumeBrushSize = 200.0;
	constexpr double MetersToCm = 100.0;

	// The values the tool sends, as Graph Parameters of PCG_City (cm, seconds, degrees).
	enum class EGraphParameterType : uint8
	{
		Double,
		Bool,
		StreetLayout,
	};
	struct FGraphParameter
	{
		FName Name;
		double Default;
		EGraphParameterType Type = EGraphParameterType::Double;
	};
	const FGraphParameter GraphParameters[] = {
		{ TEXT("StreetLayout"), 0.0, EGraphParameterType::StreetLayout },
		{ TEXT("Irregularity"), 0.7 },
		{ TEXT("GeneratorDensity"), 2.8 },
		{ TEXT("MinAngle"), 40.0 },
		{ TEXT("AvenueWidth"), 1400.0 },
		{ TEXT("StreetWidth"), 800.0 },
		{ TEXT("SidewalkWidth"), 300.0 },
		{ TEXT("AvenueRatio"), 0.3 },
		{ TEXT("CitySize"), 40000.0 },
		{ TEXT("BuildingDensity"), 0.6 },
		{ TEXT("BuildingHeight"), 3000.0 },
		{ TEXT("BuildingVariation"), 0.5 },
		{ TEXT("CenterRadius"), 10000.0 },
		{ TEXT("PeripheryDensity"), 0.3 },
		{ TEXT("PeripheryHeight"), 900.0 },
		{ TEXT("ZoneTransition"), 0.5 },
		{ TEXT("ParkRatio"), 0.15 },
		{ TEXT("ParkTreeDensity"), 0.6 },
		{ TEXT("VegetationScaleVariation"), 0.4 },
		{ TEXT("ParkingOccupancy"), 0.7 },
		{ TEXT("ParkingClearance"), 500.0 },
		{ TEXT("CarVariation"), 0.7 },
		{ TEXT("StopSigns"), 1.0, EGraphParameterType::Bool },
		{ TEXT("YieldSigns"), 1.0, EGraphParameterType::Bool },
		{ TEXT("DirectionSigns"), 1.0, EGraphParameterType::Bool },
		{ TEXT("SpeedLimitSigns"), 1.0, EGraphParameterType::Bool },
		{ TEXT("SignDistance"), 400.0 },
		{ TEXT("SignSpacing"), 3000.0 },
		{ TEXT("TrafficLightRatio"), 0.3 },
		{ TEXT("GreenTime"), 10.0 },
		{ TEXT("AmberTime"), 3.0 },
		{ TEXT("RedTime"), 15.0 },
		{ TEXT("LightOffset"), 2.0 },
	};

	UWorld* GetEditorWorld()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			UE_LOG(LogTemp, Error, TEXT("There is no active editor world for the city."));
		}
		return World;
	}

	FString GetObjectPath(const FString& AssetName)
	{
		return FString::Printf(TEXT("%s/%s.%s"), CityFolder, *AssetName, *AssetName);
	}

	template <typename T>
	T* LoadCityAsset(const FString& AssetName)
	{
		const FString PackageName = FString::Printf(TEXT("%s/%s"), CityFolder, *AssetName);
		return FPackageName::DoesPackageExist(PackageName) ? LoadObject<T>(nullptr, *GetObjectPath(AssetName)) : nullptr;
	}

	// Loads the asset if it exists, otherwise creates it in a new package. Either way the package is collected for saving.
	template <typename T>
	T* LoadOrCreateCityAsset(const FString& AssetName, TArray<UPackage*>& OutPackages)
	{
		T* Asset = LoadCityAsset<T>(AssetName);
		if (!Asset)
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("%s/%s"), CityFolder, *AssetName));
			Asset = NewObject<T>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Asset);
		}

		Asset->Modify();
		Asset->MarkPackageDirty();
		OutPackages.AddUnique(Asset->GetPackage());
		return Asset;
	}

	UMaterialInterface* BuildMaterial(const FString& AssetName, const FLinearColor& Color, TArray<UPackage*>& OutPackages)
	{
		UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr, BaseMaterialPath);
		if (!BaseMaterial)
		{
			return nullptr;
		}

		UMaterialInstanceConstant* Material = LoadOrCreateCityAsset<UMaterialInstanceConstant>(AssetName, OutPackages);
		Material->SetParentEditorOnly(BaseMaterial);
		Material->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(MaterialColorParameter), Color);
		Material->PostEditChange();
		return Material;
	}

	// Adds nodes and edges to one graph and reports any pin that does not exist instead of failing silently.
	class FGraphBuilder
	{
	public:
		explicit FGraphBuilder(UPCGGraph* InGraph) : Graph(InGraph) {}

		template <typename T>
		UPCGNode* Add(T*& OutSettings, const int32 X, const int32 Y)
		{
			UPCGNode* Node = Graph->AddNodeOfType<T>(OutSettings);
			Node->SetNodePosition(X, Y);
			return Node;
		}

		UPCGNode* AddSubgraph(UPCGGraph* Subgraph, const int32 X, const int32 Y)
		{
			UPCGSubgraphSettings* Settings = nullptr;
			UPCGNode* Node = Add(Settings, X, Y);
			Settings->SetSubgraph(Subgraph);
			Node->UpdateAfterSettingsChangeDuringCreation();
			return Node;
		}

		void Connect(UPCGNode* From, const FName FromPin, UPCGNode* To, const FName ToPin)
		{
			if (!From->GetOutputPin(FromPin) || !To->GetInputPin(ToPin))
			{
				UE_LOG(LogTemp, Error, TEXT("%s: cannot connect %s.%s to %s.%s, the pin does not exist."), *Graph->GetName(),
					*From->GetNodeTitle(EPCGNodeTitleType::ListView).ToString(), *FromPin.ToString(),
					*To->GetNodeTitle(EPCGNodeTitleType::ListView).ToString(), *ToPin.ToString());
				bSucceeded = false;
				return;
			}
			Graph->AddEdge(From, FromPin, To, ToPin);
		}

		bool Succeeded() const { return bSucceeded; }

	private:
		UPCGGraph* Graph;
		bool bSucceeded = true;
	};

	FPCGPinProperties MakeGraphPin(const FName Label)
	{
		const bool bIsParams = Label == PCGCityPins::Params;
		return FPCGPinProperties(Label, FPCGDataTypeIdentifier{ bIsParams ? EPCGDataType::Param : EPCGDataType::Point }, /*bAllowMultipleConnections=*/!bIsParams);
	}

	// Replaces the custom pins of a graph's Input or Output node.
	void SetGraphPins(UPCGNode* InputOutputNode, TConstArrayView<FName> Labels)
	{
		UPCGGraphInputOutputSettings* Settings = CastChecked<UPCGGraphInputOutputSettings>(InputOutputNode->GetSettings());
		Settings->Modify();

		// Pins is protected; reset it through reflection so a rebuild doesn't append "Params1", "Params2"...
		if (const FArrayProperty* PinsProperty = FindFProperty<FArrayProperty>(UPCGGraphInputOutputSettings::StaticClass(), TEXT("Pins")))
		{
			PinsProperty->ContainerPtrToValuePtr<TArray<FPCGPinProperties>>(Settings)->Reset();
		}

		for (const FName Label : Labels)
		{
			(void)Settings->AddPin(MakeGraphPin(Label));
		}
		InputOutputNode->UpdateAfterSettingsChangeDuringCreation();
	}

	// Empties a graph that is about to be rebuilt, keeping the asset so existing references stay valid.
	void ClearGraph(UPCGGraph* Graph)
	{
		TArray<UPCGNode*> Nodes = Graph->GetNodes();
		Graph->RemoveNodes(Nodes);
		for (UPCGNode* InputOutputNode : { Graph->GetInputNode(), Graph->GetOutputNode() })
		{
			for (UPCGPin* Pin : InputOutputNode->GetInputPins())
			{
				Pin->BreakAllEdges();
			}
			for (UPCGPin* Pin : InputOutputNode->GetOutputPins())
			{
				Pin->BreakAllEdges();
			}
		}
	}

	// A subgraph with one city node inside: Input -> node -> Output, with one graph pin per node pin.
	template <typename SettingsType>
	UPCGGraph* BuildLayerSubgraph(const FString& AssetName, TArray<UPackage*>& OutPackages, bool& bInOutSucceeded)
	{
		UPCGGraph* Graph = LoadOrCreateCityAsset<UPCGGraph>(AssetName, OutPackages);
		ClearGraph(Graph);

		FGraphBuilder Builder(Graph);
		SettingsType* Settings = nullptr;
		UPCGNode* Node = Builder.Add(Settings, 0, 0);

		// Skip the execution dependency pin every node has; only the city data pins go through the subgraph.
		const TSet<FName> CityLabels = {
			PCGCityPins::Params, PCGCityPins::Crossings, PCGCityPins::Streets, PCGCityPins::Blocks, PCGCityPins::BlockTiles, PCGCityPins::Lots,
			PCGCityPins::Built, PCGCityPins::Buildings, PCGCityPins::Lamps, PCGCityPins::Trees, PCGCityPins::Buildable,
			PCGCityPins::Parks, PCGCityPins::Lawns, PCGCityPins::ParkTrees, PCGCityPins::ParkBushes,
			PCGCityPins::Crosswalks, PCGCityPins::CrosswalkStripes, PCGCityPins::LaneMarkings, PCGCityPins::Entrances, PCGCityPins::Cars, PCGCityPins::Signs,
			PCGCityPins::TrafficLights };

		TArray<FName> InputLabels;
		for (const UPCGPin* Pin : Node->GetInputPins())
		{
			if (CityLabels.Contains(Pin->Properties.Label))
			{
				InputLabels.Add(Pin->Properties.Label);
			}
		}

		TArray<FName> OutputLabels;
		for (const UPCGPin* Pin : Node->GetOutputPins())
		{
			OutputLabels.Add(Pin->Properties.Label);
		}

		SetGraphPins(Graph->GetInputNode(), InputLabels);
		SetGraphPins(Graph->GetOutputNode(), OutputLabels);
		Graph->GetInputNode()->SetNodePosition(-400, 0);
		Graph->GetOutputNode()->SetNodePosition(400, 0);

		for (const FName Label : InputLabels)
		{
			Builder.Connect(Graph->GetInputNode(), Label, Node, Label);
		}
		for (const FName Label : OutputLabels)
		{
			Builder.Connect(Node, Label, Graph->GetOutputNode(), Label);
		}

		bInOutSucceeded &= Builder.Succeeded();
		return Graph;
	}

	// The weighted selector picks one of the meshes per point from the point's seed, so the choice is deterministic.
	UPCGNode* AddMeshSpawner(FGraphBuilder& Builder, TConstArrayView<const TCHAR*> MeshPaths, UMaterialInterface* Material, const int32 X, const int32 Y)
	{
		UPCGStaticMeshSpawnerSettings* Settings = nullptr;
		UPCGNode* Node = Builder.Add(Settings, X, Y);
		if (UPCGMeshSelectorWeighted* Selector = Cast<UPCGMeshSelectorWeighted>(Settings->MeshSelectorParameters))
		{
			for (const TCHAR* MeshPath : MeshPaths)
			{
				FPCGMeshSelectorWeightedEntry& Entry = Selector->MeshEntries.Emplace_GetRef(TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(MeshPath)), 1);
				if (Material)
				{
					Entry.Descriptor.OverrideMaterials.Add(Material);
				}
			}
		}
		return Node;
	}

	UPCGNode* AddMeshSpawner(FGraphBuilder& Builder, const TCHAR* MeshPath, UMaterialInterface* Material, const int32 X, const int32 Y)
	{
		return AddMeshSpawner(Builder, MakeArrayView(&MeshPath, 1), Material, X, Y);
	}

	// Spawns whatever mesh and material each point names in its Mesh and Material attributes (the cars).
	UPCGNode* AddAttributeMeshSpawner(FGraphBuilder& Builder, const int32 X, const int32 Y)
	{
		UPCGStaticMeshSpawnerSettings* Settings = nullptr;
		UPCGNode* Node = Builder.Add(Settings, X, Y);
		Settings->SetMeshSelectorType(UPCGMeshSelectorByAttribute::StaticClass());
		if (UPCGMeshSelectorByAttribute* Selector = Cast<UPCGMeshSelectorByAttribute>(Settings->MeshSelectorParameters))
		{
			Selector->AttributeName = PCGCityAssets::MeshAttribute;
			Selector->bUseAttributeMaterialOverrides = true;
			Selector->MaterialOverrideAttributes = { PCGCityAssets::MaterialAttribute };
		}
		return Node;
	}

	// Spawns one City Traffic Light actor per point (not merged into instances: each light changes color on its own)
	// and copies the point attributes into the actor properties of the same name.
	UPCGNode* AddTrafficLightSpawner(UPCGGraph* Graph, const int32 X, const int32 Y)
	{
		// UPCGSpawnActorSettings is not exported from the PCG module, so the node is created from its class name.
		// Its fields are public and the setter used here is exported.
		UClass* SettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/PCG.PCGSpawnActorSettings"));
		if (!SettingsClass)
		{
			UE_LOG(LogTemp, Error, TEXT("The PCG Spawn Actor node class was not found."));
			return nullptr;
		}

		UPCGSettings* NodeSettings = nullptr;
		UPCGNode* Node = Graph->AddNodeOfType(SettingsClass, NodeSettings);
		Node->SetNodePosition(X, Y);

		UPCGSpawnActorSettings* Settings = static_cast<UPCGSpawnActorSettings*>(NodeSettings);
		Settings->Option = EPCGSpawnActorOption::NoMerging;
		Settings->AttachOptions = EPCGAttachOptions::InFolder;
		// The lights are separate actors, not instances inside the volume: the tag lets Clean up find them.
		Settings->TagsToAddOnActors = { CityGeneratedTag };
		Settings->SetTemplateActorClass(ACityTrafficLight::StaticClass());
		Settings->SpawnedActorPropertyOverrideDescriptions.Reset();
		for (const TCHAR* Name : { TEXT("IntersectionCenter"), TEXT("Group"), TEXT("GroupCount"), TEXT("CycleOffset"), TEXT("GreenTime"), TEXT("AmberTime"), TEXT("RedTime") })
		{
			FPCGAttributePropertyInputSelector Source;
			Source.SetAttributeName(Name);
			Settings->SpawnedActorPropertyOverrideDescriptions.Emplace(Source, Name);
		}
		Node->UpdateAfterSettingsChangeDuringCreation();
		return Node;
	}

	// The mesh that fills block polygons: a right-triangle prism with its legs along +X and +Y (100 units each)
	// and Z from -50 to 50, like the engine's basic shapes. Any triangle is two of these, scaled and turned.
	// Every face is written twice with opposite windings, so it shows whatever the winding convention is.
	UStaticMesh* BuildWedgeMesh(TArray<UPackage*>& OutPackages)
	{
		UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr, BaseMaterialPath);
		UStaticMesh* Mesh = LoadOrCreateCityAsset<UStaticMesh>(PCGCityAssets::WedgeMeshName, OutPackages);

		FMeshDescription Description;
		FStaticMeshAttributes Attributes(Description);
		Attributes.Register();
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> BinormalSigns = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Material");

		const auto AddFace = [&](TConstArrayView<FVector3f> Corners, const FVector3f& Normal)
		{
			const FVector3f Tangent = FMath::Abs(Normal.Z) > 0.5f ? FVector3f(1.0f, 0.0f, 0.0f) : FVector3f(0.0f, 0.0f, 1.0f);
			for (const bool bReversed : { false, true })
			{
				TArray<FVertexInstanceID> Instances;
				for (int32 Index = 0; Index < Corners.Num(); ++Index)
				{
					const FVector3f& Corner = Corners[bReversed ? Corners.Num() - 1 - Index : Index];
					const FVertexID Vertex = Description.CreateVertex();
					Positions[Vertex] = Corner;
					const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertex);
					Normals[Instance] = Normal;
					Tangents[Instance] = Tangent;
					BinormalSigns[Instance] = 1.0f;
					UVs[Instance] = FVector2f((Corner.X + Corner.Z) / 100.0f, (Corner.Y + Corner.Z) / 100.0f);
					Instances.Add(Instance);
				}
				Description.CreatePolygon(Group, Instances);
			}
		};

		const FVector3f B0(0.0f, 0.0f, -50.0f), B1(100.0f, 0.0f, -50.0f), B2(0.0f, 100.0f, -50.0f);
		const FVector3f T0(0.0f, 0.0f, 50.0f), T1(100.0f, 0.0f, 50.0f), T2(0.0f, 100.0f, 50.0f);
		AddFace({ T0, T1, T2 }, FVector3f(0.0f, 0.0f, 1.0f));
		AddFace({ B0, B2, B1 }, FVector3f(0.0f, 0.0f, -1.0f));
		AddFace({ B0, B1, T1, T0 }, FVector3f(0.0f, -1.0f, 0.0f));
		AddFace({ B2, B0, T0, T2 }, FVector3f(-1.0f, 0.0f, 0.0f));
		AddFace({ B1, B2, T2, T1 }, FVector3f(UE_INV_SQRT_2, UE_INV_SQRT_2, 0.0f));

		Mesh->GetStaticMaterials().Reset();
		Mesh->GetStaticMaterials().Add(FStaticMaterial(BaseMaterial, TEXT("Material"), TEXT("Material")));
		Mesh->SetNumSourceModels(1);
		FStaticMeshSourceModel& Source = Mesh->GetSourceModel(0);
		Source.BuildSettings.bRecomputeNormals = false;
		Source.BuildSettings.bRecomputeTangents = false;
		Source.BuildSettings.bGenerateLightmapUVs = false;
		*Mesh->CreateMeshDescription(0) = MoveTemp(Description);
		Mesh->CommitMeshDescription(0);
		Mesh->Build(/*bInSilent=*/true);
		Mesh->PostEditChange();
		return Mesh;
	}

	// Datos primero, mallas al final: the only subgraph that turns points into meshes.
	UPCGGraph* BuildSpawnSubgraph(TArray<UPackage*>& OutPackages, bool& bInOutSucceeded)
	{
		BuildWedgeMesh(OutPackages);
		const FString WedgeMeshPath = PCGCityAssets::GetMaterialPath(PCGCityAssets::WedgeMeshName).ToString();

		UMaterialInterface* RoadMaterial = BuildMaterial(TEXT("MI_CityRoad"), FLinearColor(0.02f, 0.02f, 0.025f), OutPackages);
		UMaterialInterface* SidewalkMaterial = BuildMaterial(TEXT("MI_CitySidewalk"), FLinearColor(0.35f, 0.35f, 0.33f), OutPackages);
		UMaterialInterface* BuildingMaterial = BuildMaterial(TEXT("MI_CityBuilding"), FLinearColor(0.55f, 0.42f, 0.3f), OutPackages);
		UMaterialInterface* LampMaterial = BuildMaterial(TEXT("MI_CityLamp"), FLinearColor(0.05f, 0.05f, 0.05f), OutPackages);
		UMaterialInterface* GrassMaterial = BuildMaterial(TEXT("MI_CityGrass"), FLinearColor(0.08f, 0.25f, 0.05f), OutPackages);
		UMaterialInterface* CrosswalkMaterial = BuildMaterial(TEXT("MI_CityCrosswalk"), FLinearColor(0.9f, 0.9f, 0.9f), OutPackages);
		UMaterialInterface* NoParkingMaterial = BuildMaterial(TEXT("MI_CityNoParking"), FLinearColor(0.9f, 0.65f, 0.02f), OutPackages);

		// The car points name these materials in their Material attribute.
		for (const TPair<FName, FLinearColor>& Look : CityLayout::GetLooks())
		{
			BuildMaterial(PCGCityAssets::GetLookMaterialName(Look.Key), Look.Value, OutPackages);
		}

		UPCGGraph* Graph = LoadOrCreateCityAsset<UPCGGraph>(TEXT("SG_CitySpawn"), OutPackages);
		ClearGraph(Graph);

		const TArray<FName> InputLabels = {
			PCGCityPins::Streets, PCGCityPins::Crossings, PCGCityPins::BlockTiles, PCGCityPins::Buildings, PCGCityPins::Lamps, PCGCityPins::Trees,
			PCGCityPins::Lawns, PCGCityPins::ParkTrees, PCGCityPins::ParkBushes, PCGCityPins::CrosswalkStripes, PCGCityPins::LaneMarkings, PCGCityPins::Entrances,
			PCGCityPins::Cars, PCGCityPins::Signs, PCGCityPins::TrafficLights };
		SetGraphPins(Graph->GetInputNode(), InputLabels);
		SetGraphPins(Graph->GetOutputNode(), {});
		Graph->GetInputNode()->SetNodePosition(-400, 0);
		Graph->GetOutputNode()->SetNodePosition(800, 0);

		FGraphBuilder Builder(Graph);
		UPCGNode* Input = Graph->GetInputNode();
		const FName In = PCGPinConstants::DefaultInputLabel;

		// Streets are boxes from one intersection to the next; the discs at the intersections round off the joints.
		Builder.Connect(Input, PCGCityPins::Streets, AddMeshSpawner(Builder, CubeMeshPath, RoadMaterial, 200, -500), In);
		Builder.Connect(Input, PCGCityPins::Crossings, AddMeshSpawner(Builder, CylinderMeshPath, RoadMaterial, 200, -300), In);

		// Block polygons (raised sidewalks) and park lawns are filled with wedges.
		Builder.Connect(Input, PCGCityPins::BlockTiles, AddMeshSpawner(Builder, *WedgeMeshPath, SidewalkMaterial, 200, -100), In);
		// Buildings name their material (one color per zone) in the Material attribute.
		Builder.Connect(Input, PCGCityPins::Buildings, AddAttributeMeshSpawner(Builder, 200, 100), In);
		Builder.Connect(Input, PCGCityPins::Lamps, AddMeshSpawner(Builder, CylinderMeshPath, LampMaterial, 200, 300), In);
		Builder.Connect(Input, PCGCityPins::Trees, AddMeshSpawner(Builder, TreeMeshPath, nullptr, 200, 500), In);
		Builder.Connect(Input, PCGCityPins::Lawns, AddMeshSpawner(Builder, *WedgeMeshPath, GrassMaterial, 200, 700), In);
		Builder.Connect(Input, PCGCityPins::ParkTrees, AddMeshSpawner(Builder, ParkTreeMeshPaths, nullptr, 200, 900), In);
		Builder.Connect(Input, PCGCityPins::ParkBushes, AddMeshSpawner(Builder, BushMeshPath, nullptr, 200, 1100), In);
		Builder.Connect(Input, PCGCityPins::CrosswalkStripes, AddMeshSpawner(Builder, CubeMeshPath, CrosswalkMaterial, 200, 1300), In);
		Builder.Connect(Input, PCGCityPins::LaneMarkings, AddMeshSpawner(Builder, CubeMeshPath, CrosswalkMaterial, 200, 2300), In);
		Builder.Connect(Input, PCGCityPins::Entrances, AddMeshSpawner(Builder, CubeMeshPath, NoParkingMaterial, 200, 1500), In);
		Builder.Connect(Input, PCGCityPins::Cars, AddAttributeMeshSpawner(Builder, 200, 1700), In);
		Builder.Connect(Input, PCGCityPins::Signs, AddAttributeMeshSpawner(Builder, 200, 1900), In);
		if (UPCGNode* TrafficLights = AddTrafficLightSpawner(Graph, 200, 2100))
		{
			Builder.Connect(Input, PCGCityPins::TrafficLights, TrafficLights, In);
		}
		else
		{
			bInOutSucceeded = false;
		}

		bInOutSucceeded &= Builder.Succeeded();
		return Graph;
	}

	void AddMissingGraphParameters(UPCGGraph* Graph)
	{
		// Parameters of the grid city that no longer exist.
		const FName Obsolete[] = { TEXT("BlockSize") };
		Graph->UpdateUserParametersStruct([&Obsolete](FInstancedPropertyBag& Bag)
		{
			for (const FName Name : Obsolete)
			{
				if (Bag.FindPropertyDescByName(Name))
				{
					Bag.RemovePropertyByName(Name);
				}
			}
		});

		TArray<FPropertyBagPropertyDesc> Missing;
		const FInstancedPropertyBag* Existing = Graph->GetUserParametersStruct();
		for (const FGraphParameter& Parameter : GraphParameters)
		{
			if (!Existing || !Existing->FindPropertyDescByName(Parameter.Name))
			{
				switch (Parameter.Type)
				{
				case EGraphParameterType::Bool:
					Missing.Emplace(Parameter.Name, EPropertyBagPropertyType::Bool);
					break;
				case EGraphParameterType::StreetLayout:
					Missing.Emplace(Parameter.Name, EPropertyBagPropertyType::Enum, StaticEnum<ECityStreetLayout>());
					break;
				default:
					Missing.Emplace(Parameter.Name, EPropertyBagPropertyType::Double);
					break;
				}
			}
		}

		if (!Missing.IsEmpty())
		{
			Graph->AddUserParameters(Missing);
			for (const FGraphParameter& Parameter : GraphParameters)
			{
				switch (Parameter.Type)
				{
				case EGraphParameterType::Bool:
					UPCGGraphParametersHelpers::SetBoolParameter(Graph, Parameter.Name, Parameter.Default != 0.0);
					break;
				case EGraphParameterType::StreetLayout:
					UPCGGraphParametersHelpers::SetEnumParameter(Graph, Parameter.Name, static_cast<uint8>(Parameter.Default), StaticEnum<ECityStreetLayout>());
					break;
				default:
					UPCGGraphParametersHelpers::SetDoubleParameter(Graph, Parameter.Name, Parameter.Default);
					break;
				}
			}
		}
	}

	APCGVolume* FindCityVolume(UWorld* World)
	{
		for (TActorIterator<APCGVolume> It(World); It; ++It)
		{
			if (It->ActorHasTag(CityTag))
			{
				return *It;
			}
		}
		return nullptr;
	}

	FCityParams MakeParams(const double CitySizeMeters, const ECityStreetLayout StreetLayout, const double Irregularity, const double GeneratorDensity, const double MinAngleDegrees, const double AvenueWidthMeters, const double StreetWidthMeters, const double SidewalkWidthMeters, const double AvenueRatio, const double BuildingDensity, const double BuildingHeightMeters, const double BuildingVariation, const double CenterRadiusMeters, const double PeripheryDensity, const double PeripheryHeightMeters, const double ZoneTransition, const double ParkRatio, const double ParkTreeDensity, const double VegetationScaleVariation, const double ParkingOccupancy, const double ParkingClearanceMeters, const double CarVariation, const bool bStopSigns, const bool bYieldSigns, const bool bDirectionSigns, const bool bSpeedLimitSigns, const double SignDistanceMeters, const double SignSpacingMeters, const double TrafficLightRatio, const double GreenSeconds, const double AmberSeconds, const double RedSeconds, const double LightOffsetSeconds)
	{
		FCityParams Params;
		Params.CitySize = CitySizeMeters * MetersToCm;
		Params.StreetLayout = StreetLayout;
		Params.Irregularity = Irregularity;
		Params.GeneratorDensity = GeneratorDensity;
		Params.MinAngle = MinAngleDegrees;
		Params.AvenueWidth = AvenueWidthMeters * MetersToCm;
		Params.StreetWidth = StreetWidthMeters * MetersToCm;
		Params.SidewalkWidth = SidewalkWidthMeters * MetersToCm;
		Params.AvenueRatio = AvenueRatio;
		Params.BuildingDensity = BuildingDensity;
		Params.BuildingHeight = BuildingHeightMeters * MetersToCm;
		Params.BuildingVariation = BuildingVariation;
		Params.CenterRadius = CenterRadiusMeters * MetersToCm;
		Params.PeripheryDensity = PeripheryDensity;
		Params.PeripheryHeight = PeripheryHeightMeters * MetersToCm;
		Params.ZoneTransition = ZoneTransition;
		Params.ParkRatio = ParkRatio;
		Params.ParkTreeDensity = ParkTreeDensity;
		Params.VegetationScaleVariation = VegetationScaleVariation;
		Params.ParkingOccupancy = ParkingOccupancy;
		Params.ParkingClearance = ParkingClearanceMeters * MetersToCm;
		Params.CarVariation = CarVariation;
		Params.bStopSigns = bStopSigns;
		Params.bYieldSigns = bYieldSigns;
		Params.bDirectionSigns = bDirectionSigns;
		Params.bSpeedLimitSigns = bSpeedLimitSigns;
		Params.SignDistance = SignDistanceMeters * MetersToCm;
		Params.SignSpacing = SignSpacingMeters * MetersToCm;
		Params.TrafficLightRatio = TrafficLightRatio;
		Params.GreenTime = GreenSeconds;
		Params.AmberTime = AmberSeconds;
		Params.RedTime = RedSeconds;
		Params.LightOffset = LightOffsetSeconds;
		return Params;
	}
}

bool UCityToolLibrary::BuildCityGraphs()
{
	using namespace CityTool;

	const FScopedTransaction Transaction(NSLOCTEXT("MarkelNunezTool", "BuildCityGraphsTransaction", "Build city PCG graphs"));
	TArray<UPackage*> Packages;
	bool bSucceeded = true;

	UPCGGraph* NetworkGraph = BuildLayerSubgraph<UPCGCityNetworkSettings>(TEXT("SG_CityNetwork"), Packages, bSucceeded);
	UPCGGraph* BlocksGraph = BuildLayerSubgraph<UPCGCityBlocksSettings>(TEXT("SG_CityBlocks"), Packages, bSucceeded);
	UPCGGraph* ParksGraph = BuildLayerSubgraph<UPCGCityParksSettings>(TEXT("SG_CityParks"), Packages, bSucceeded);
	UPCGGraph* ParkVegetationGraph = BuildLayerSubgraph<UPCGCityParkVegetationSettings>(TEXT("SG_CityParkVegetation"), Packages, bSucceeded);
	UPCGGraph* LotsGraph = BuildLayerSubgraph<UPCGCityLotsSettings>(TEXT("SG_CityLots"), Packages, bSucceeded);
	UPCGGraph* DensityGraph = BuildLayerSubgraph<UPCGCityDensitySettings>(TEXT("SG_CityDensity"), Packages, bSucceeded);
	UPCGGraph* BuildingsGraph = BuildLayerSubgraph<UPCGCityBuildingsSettings>(TEXT("SG_CityBuildings"), Packages, bSucceeded);
	UPCGGraph* PropsGraph = BuildLayerSubgraph<UPCGCityPropsSettings>(TEXT("SG_CityProps"), Packages, bSucceeded);
	UPCGGraph* OverlapsGraph = BuildLayerSubgraph<UPCGCityOverlapsSettings>(TEXT("SG_CityOverlaps"), Packages, bSucceeded);
	UPCGGraph* CrosswalksGraph = BuildLayerSubgraph<UPCGCityCrosswalksSettings>(TEXT("SG_CityCrosswalks"), Packages, bSucceeded);
	UPCGGraph* EntrancesGraph = BuildLayerSubgraph<UPCGCityEntrancesSettings>(TEXT("SG_CityEntrances"), Packages, bSucceeded);
	UPCGGraph* ParkingGraph = BuildLayerSubgraph<UPCGCityParkingSettings>(TEXT("SG_CityParking"), Packages, bSucceeded);
	UPCGGraph* SignsGraph = BuildLayerSubgraph<UPCGCitySignsSettings>(TEXT("SG_CitySigns"), Packages, bSucceeded);
	UPCGGraph* IntersectionsGraph = BuildLayerSubgraph<UPCGCityIntersectionsSettings>(TEXT("SG_CityIntersections"), Packages, bSucceeded);
	UPCGGraph* TrafficLightsGraph = BuildLayerSubgraph<UPCGCityTrafficLightsSettings>(TEXT("SG_CityTrafficLights"), Packages, bSucceeded);
	UPCGGraph* SpawnGraph = BuildSpawnSubgraph(Packages, bSucceeded);

	// Main graph: it only wires the systems together.
	UPCGGraph* Main = LoadOrCreateCityAsset<UPCGGraph>(MainGraphName, Packages);
	ClearGraph(Main);
	AddMissingGraphParameters(Main);
	SetGraphPins(Main->GetInputNode(), {});
	SetGraphPins(Main->GetOutputNode(), {});
	Main->GetInputNode()->SetNodePosition(-800, -400);
	Main->GetOutputNode()->SetNodePosition(3200, -400);

	FGraphBuilder Builder(Main);
	UPCGCityParamsSettings* ParamsSettings = nullptr;
	UPCGNode* Params = Builder.Add(ParamsSettings, -300, 0);

	int32 ParameterY = -200;
	for (const FGraphParameter& Parameter : GraphParameters)
	{
		const FPropertyBagPropertyDesc* Desc = Main->GetUserParametersStruct()->FindPropertyDescByName(Parameter.Name);
		UPCGUserParameterGetSettings* GetSettings = nullptr;
		UPCGNode* GetNode = Builder.Add(GetSettings, -700, ParameterY);
		GetSettings->PropertyGuid = Desc ? Desc->ID : FGuid();
		GetSettings->PropertyName = Parameter.Name;
		GetNode->UpdateAfterSettingsChangeDuringCreation();
		Builder.Connect(GetNode, Parameter.Name, Params, Parameter.Name);
		ParameterY += 100;
	}

	UPCGNode* Network = Builder.AddSubgraph(NetworkGraph, 100, -300);
	UPCGNode* Blocks = Builder.AddSubgraph(BlocksGraph, 500, -100);
	UPCGNode* Parks = Builder.AddSubgraph(ParksGraph, 900, -100);
	UPCGNode* ParkVegetation = Builder.AddSubgraph(ParkVegetationGraph, 1300, 550);
	UPCGNode* Lots = Builder.AddSubgraph(LotsGraph, 1300, -100);
	UPCGNode* Density = Builder.AddSubgraph(DensityGraph, 1700, -100);
	UPCGNode* Buildings = Builder.AddSubgraph(BuildingsGraph, 2100, -100);
	UPCGNode* Props = Builder.AddSubgraph(PropsGraph, 1300, 250);
	UPCGNode* Overlaps = Builder.AddSubgraph(OverlapsGraph, 2500, -200);
	UPCGNode* Crosswalks = Builder.AddSubgraph(CrosswalksGraph, 900, -500);
	UPCGNode* Entrances = Builder.AddSubgraph(EntrancesGraph, 2900, 100);
	UPCGNode* Parking = Builder.AddSubgraph(ParkingGraph, 3300, 100);
	UPCGNode* Signs = Builder.AddSubgraph(SignsGraph, 3300, 450);
	UPCGNode* Intersections = Builder.AddSubgraph(IntersectionsGraph, 2900, 650);
	UPCGNode* TrafficLights = Builder.AddSubgraph(TrafficLightsGraph, 3300, 800);
	UPCGNode* Spawn = Builder.AddSubgraph(SpawnGraph, 3800, -200);

	for (UPCGNode* Layer : { Network, Blocks, Parks, ParkVegetation, Lots, Density, Buildings, Props, Overlaps, Crosswalks, Entrances, Parking, Signs, Intersections, TrafficLights })
	{
		Builder.Connect(Params, PCGCityPins::Params, Layer, PCGCityPins::Params);
	}

	// The street network is the base of everything: the layers that need the block polygons rebuild them from it,
	// because blocks are the areas the streets enclose.
	for (UPCGNode* Consumer : { Blocks, ParkVegetation, Lots, Props, Overlaps, Crosswalks, Entrances, Parking, Intersections, TrafficLights, Spawn })
	{
		Builder.Connect(Network, PCGCityPins::Streets, Consumer, PCGCityPins::Streets);
	}
	for (UPCGNode* Consumer : { Blocks, ParkVegetation, Lots, Props, Overlaps, Crosswalks, Entrances, Parking, Intersections, Spawn })
	{
		Builder.Connect(Network, PCGCityPins::Crossings, Consumer, PCGCityPins::Crossings);
	}
	Builder.Connect(Network, PCGCityPins::Streets, Signs, PCGCityPins::Streets);

	// Parks take some blocks out of the building pipeline; every block keeps its sidewalk and street props.
	Builder.Connect(Blocks, PCGCityPins::Blocks, Parks, PCGCityPins::Blocks);
	Builder.Connect(Blocks, PCGCityPins::BlockTiles, Spawn, PCGCityPins::BlockTiles);
	Builder.Connect(Parks, PCGCityPins::Buildable, Lots, PCGCityPins::Blocks);
	Builder.Connect(Parks, PCGCityPins::Parks, ParkVegetation, PCGCityPins::Parks);
	for (const FName Label : { PCGCityPins::Lawns, PCGCityPins::ParkTrees, PCGCityPins::ParkBushes })
	{
		Builder.Connect(ParkVegetation, Label, Spawn, Label);
	}
	Builder.Connect(Lots, PCGCityPins::Lots, Density, PCGCityPins::Lots);
	Builder.Connect(Density, PCGCityPins::Built, Buildings, PCGCityPins::Built);
	Builder.Connect(Buildings, PCGCityPins::Buildings, Overlaps, PCGCityPins::Buildings);
	Builder.Connect(Props, PCGCityPins::Lamps, Overlaps, PCGCityPins::Lamps);
	Builder.Connect(Props, PCGCityPins::Trees, Overlaps, PCGCityPins::Trees);
	for (const FName Label : { PCGCityPins::Buildings, PCGCityPins::Lamps, PCGCityPins::Trees })
	{
		Builder.Connect(Overlaps, Label, Spawn, Label);
	}

	// Parked cars: crosswalks and entrances are the forbidden zones the parking layer avoids.
	Builder.Connect(Overlaps, PCGCityPins::Buildings, Entrances, PCGCityPins::Buildings);
	Builder.Connect(Crosswalks, PCGCityPins::Crosswalks, Parking, PCGCityPins::Crosswalks);
	Builder.Connect(Entrances, PCGCityPins::Entrances, Parking, PCGCityPins::Entrances);
	Builder.Connect(Crosswalks, PCGCityPins::CrosswalkStripes, Spawn, PCGCityPins::CrosswalkStripes);
	Builder.Connect(Crosswalks, PCGCityPins::LaneMarkings, Spawn, PCGCityPins::LaneMarkings);
	Builder.Connect(Entrances, PCGCityPins::Entrances, Spawn, PCGCityPins::Entrances);
	Builder.Connect(Parking, PCGCityPins::Cars, Spawn, PCGCityPins::Cars);

	// Traffic signs: on the sidewalks, clear of the final lamps and trees.
	Builder.Connect(Overlaps, PCGCityPins::Lamps, Signs, PCGCityPins::Lamps);
	Builder.Connect(Overlaps, PCGCityPins::Trees, Signs, PCGCityPins::Trees);
	Builder.Connect(Signs, PCGCityPins::Signs, Spawn, PCGCityPins::Signs);

	// Traffic lights: Intersections decides which crossings get lights; signs and lights both read that choice,
	// so a crossing has either stop/yield signs or traffic lights, never both.
	Builder.Connect(Intersections, PCGCityPins::Crossings, Signs, PCGCityPins::Crossings);
	Builder.Connect(Intersections, PCGCityPins::Crossings, TrafficLights, PCGCityPins::Crossings);
	Builder.Connect(Overlaps, PCGCityPins::Lamps, TrafficLights, PCGCityPins::Lamps);
	Builder.Connect(Overlaps, PCGCityPins::Trees, TrafficLights, PCGCityPins::Trees);
	Builder.Connect(TrafficLights, PCGCityPins::TrafficLights, Spawn, PCGCityPins::TrafficLights);

	// The grid city had its own grid and streets subgraphs; the street network replaces both.
	TArray<UObject*> Obsolete;
	for (const TCHAR* const OldName : { TEXT("SG_CityGrid"), TEXT("SG_CityStreets") })
	{
		if (UPCGGraph* OldGraph = LoadCityAsset<UPCGGraph>(OldName))
		{
			Obsolete.Add(OldGraph);
		}
	}
	if (!Obsolete.IsEmpty())
	{
		ObjectTools::ForceDeleteObjects(Obsolete, /*ShowConfirmation=*/false);
	}

	bSucceeded &= Builder.Succeeded();
	UEditorLoadingAndSavingUtils::SavePackages(Packages, /*bOnlyDirty=*/false);

	UE_LOG(LogTemp, Display, TEXT("City graphs %s in %s (%d assets)."), bSucceeded ? TEXT("built") : TEXT("built with errors"), CityFolder, Packages.Num());
	return bSucceeded;
}

bool UCityToolLibrary::GenerateCity(
	const double CitySizeMeters,
	const ECityStreetLayout StreetLayout,
	const double Irregularity,
	const double GeneratorDensity,
	const double MinAngleDegrees,
	const double AvenueWidthMeters,
	const double StreetWidthMeters,
	const double SidewalkWidthMeters,
	const double AvenueRatio,
	const double BuildingDensity,
	const double BuildingHeightMeters,
	const double BuildingVariation,
	const double CenterRadiusMeters,
	const double PeripheryDensity,
	const double PeripheryHeightMeters,
	const double ZoneTransition,
	const double ParkRatio,
	const double ParkTreeDensity,
	const double VegetationScaleVariation,
	const double ParkingOccupancy,
	const double ParkingClearanceMeters,
	const double CarVariation,
	const bool bStopSigns,
	const bool bYieldSigns,
	const bool bDirectionSigns,
	const bool bSpeedLimitSigns,
	const double SignDistanceMeters,
	const double SignSpacingMeters,
	const double TrafficLightRatio,
	const double GreenSeconds,
	const double AmberSeconds,
	const double RedSeconds,
	const double LightOffsetSeconds,
	const int32 Seed)
{
	using namespace CityTool;

	const FCityParams Params = MakeParams(CitySizeMeters, StreetLayout, Irregularity, GeneratorDensity, MinAngleDegrees, AvenueWidthMeters, StreetWidthMeters, SidewalkWidthMeters, AvenueRatio, BuildingDensity, BuildingHeightMeters, BuildingVariation, CenterRadiusMeters, PeripheryDensity, PeripheryHeightMeters, ZoneTransition, ParkRatio, ParkTreeDensity, VegetationScaleVariation, ParkingOccupancy, ParkingClearanceMeters, CarVariation, bStopSigns, bYieldSigns, bDirectionSigns, bSpeedLimitSigns, SignDistanceMeters, SignSpacingMeters, TrafficLightRatio, GreenSeconds, AmberSeconds, RedSeconds, LightOffsetSeconds);
	FString Error;
	if (!Params.IsValid(&Error))
	{
		UE_LOG(LogTemp, Error, TEXT("Cannot generate the city: %s"), *Error);
		return false;
	}

	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return false;
	}

	UPCGGraph* Graph = LoadCityAsset<UPCGGraph>(MainGraphName);
	if (!Graph && BuildCityGraphs())
	{
		Graph = LoadCityAsset<UPCGGraph>(MainGraphName);
	}
	if (!Graph)
	{
		UE_LOG(LogTemp, Error, TEXT("Failed to load or build %s."), *GetObjectPath(MainGraphName));
		return false;
	}

	const FScopedTransaction Transaction(NSLOCTEXT("MarkelNunezTool", "GenerateCityTransaction", "Generate city"));
	APCGVolume* Volume = FindCityVolume(World);
	if (!Volume)
	{
		Volume = Cast<APCGVolume>(GEditor->AddActor(World->GetCurrentLevel(), APCGVolume::StaticClass(), FTransform::Identity));
		if (!Volume)
		{
			UE_LOG(LogTemp, Error, TEXT("Failed to spawn the City volume."));
			return false;
		}
		Volume->Tags.Add(CityTag);
		Volume->Tags.Add(CityGeneratedTag);
		Volume->SetActorLabel(TEXT("City"));
	}

	Volume->Modify();
	const double BoxScale = Params.CitySize / VolumeBrushSize;
	Volume->SetActorScale3D(FVector(BoxScale, BoxScale, FMath::Max(1.0, Params.BuildingHeight * 2.0 / VolumeBrushSize)));

	UPCGComponent* PCGComponent = Volume->PCGComponent;
	if (!PCGComponent)
	{
		UE_LOG(LogTemp, Error, TEXT("The City volume has no PCG component."));
		return false;
	}

	PCGComponent->Modify();
	if (PCGComponent->GetGraph() != Graph)
	{
		PCGComponent->SetGraph(Graph);
	}

	UPCGGraphInterface* GraphInstance = PCGComponent->GetGraphInstance();
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("CitySize"), Params.CitySize);
	UPCGGraphParametersHelpers::SetEnumParameter(GraphInstance, TEXT("StreetLayout"), static_cast<uint8>(Params.StreetLayout), StaticEnum<ECityStreetLayout>());
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("Irregularity"), Params.Irregularity);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("GeneratorDensity"), Params.GeneratorDensity);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("MinAngle"), Params.MinAngle);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("AvenueWidth"), Params.AvenueWidth);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("StreetWidth"), Params.StreetWidth);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("SidewalkWidth"), Params.SidewalkWidth);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("AvenueRatio"), Params.AvenueRatio);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("BuildingDensity"), Params.BuildingDensity);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("BuildingHeight"), Params.BuildingHeight);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("BuildingVariation"), Params.BuildingVariation);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("CenterRadius"), Params.CenterRadius);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("PeripheryDensity"), Params.PeripheryDensity);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("PeripheryHeight"), Params.PeripheryHeight);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("ZoneTransition"), Params.ZoneTransition);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("ParkRatio"), Params.ParkRatio);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("ParkTreeDensity"), Params.ParkTreeDensity);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("VegetationScaleVariation"), Params.VegetationScaleVariation);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("ParkingOccupancy"), Params.ParkingOccupancy);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("ParkingClearance"), Params.ParkingClearance);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("CarVariation"), Params.CarVariation);
	UPCGGraphParametersHelpers::SetBoolParameter(GraphInstance, TEXT("StopSigns"), Params.bStopSigns);
	UPCGGraphParametersHelpers::SetBoolParameter(GraphInstance, TEXT("YieldSigns"), Params.bYieldSigns);
	UPCGGraphParametersHelpers::SetBoolParameter(GraphInstance, TEXT("DirectionSigns"), Params.bDirectionSigns);
	UPCGGraphParametersHelpers::SetBoolParameter(GraphInstance, TEXT("SpeedLimitSigns"), Params.bSpeedLimitSigns);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("SignDistance"), Params.SignDistance);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("SignSpacing"), Params.SignSpacing);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("TrafficLightRatio"), Params.TrafficLightRatio);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("GreenTime"), Params.GreenTime);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("AmberTime"), Params.AmberTime);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("RedTime"), Params.RedTime);
	UPCGGraphParametersHelpers::SetDoubleParameter(GraphInstance, TEXT("LightOffset"), Params.LightOffset);
	PCGComponent->Seed = Seed;
	PCGComponent->Generate(true);
	return true;
}

void UCityToolLibrary::CleanupCity()
{
	using namespace CityTool;

	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return;
	}

	const FScopedTransaction Transaction(NSLOCTEXT("MarkelNunezTool", "CleanupCityTransaction", "Clean up city"));
	if (APCGVolume* Volume = FindCityVolume(World))
	{
		if (Volume->PCGComponent)
		{
			// Immediate, so the spawned actors (traffic lights) go before the volume that tracks them is destroyed.
			Volume->PCGComponent->CleanupLocalImmediate(/*bRemoveComponents=*/true, /*bCleanupLocalComponents=*/true);
		}
	}

	TArray<AActor*> Generated;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(CityGeneratedTag))
		{
			Generated.Add(*It);
		}
	}
	for (AActor* Actor : Generated)
	{
		World->EditorDestroyActor(Actor, true);
	}
	UE_LOG(LogTemp, Display, TEXT("City cleaned up: removed %d actors."), Generated.Num());
}

bool UCityToolLibrary::TestDeterminism(
	FString& Report,
	const double CitySizeMeters,
	const ECityStreetLayout StreetLayout,
	const double Irregularity,
	const double GeneratorDensity,
	const double MinAngleDegrees,
	const double AvenueWidthMeters,
	const double StreetWidthMeters,
	const double SidewalkWidthMeters,
	const double AvenueRatio,
	const double BuildingDensity,
	const double BuildingHeightMeters,
	const double BuildingVariation,
	const double CenterRadiusMeters,
	const double PeripheryDensity,
	const double PeripheryHeightMeters,
	const double ZoneTransition,
	const double ParkRatio,
	const double ParkTreeDensity,
	const double VegetationScaleVariation,
	const double ParkingOccupancy,
	const double ParkingClearanceMeters,
	const double CarVariation,
	const bool bStopSigns,
	const bool bYieldSigns,
	const bool bDirectionSigns,
	const bool bSpeedLimitSigns,
	const double SignDistanceMeters,
	const double SignSpacingMeters,
	const double TrafficLightRatio,
	const double GreenSeconds,
	const double AmberSeconds,
	const double RedSeconds,
	const double LightOffsetSeconds)
{
	const FCityParams Params = CityTool::MakeParams(CitySizeMeters, StreetLayout, Irregularity, GeneratorDensity, MinAngleDegrees, AvenueWidthMeters, StreetWidthMeters, SidewalkWidthMeters, AvenueRatio, BuildingDensity, BuildingHeightMeters, BuildingVariation, CenterRadiusMeters, PeripheryDensity, PeripheryHeightMeters, ZoneTransition, ParkRatio, ParkTreeDensity, VegetationScaleVariation, ParkingOccupancy, ParkingClearanceMeters, CarVariation, bStopSigns, bYieldSigns, bDirectionSigns, bSpeedLimitSigns, SignDistanceMeters, SignSpacingMeters, TrafficLightRatio, GreenSeconds, AmberSeconds, RedSeconds, LightOffsetSeconds);
	FString Error;
	if (!Params.IsValid(&Error))
	{
		Report = Error;
		return false;
	}

	const FCityLayout First = CityLayout::Generate(Params, FVector::ZeroVector, 7);
	const FCityLayout Second = CityLayout::Generate(Params, FVector::ZeroVector, 7);
	const FCityLayout Other = CityLayout::Generate(Params, FVector::ZeroVector, 8);

	const bool bSameSeedMatches = CityLayout::AreEqual(First, Second);
	const bool bNewSeedDiffers = !CityLayout::AreEqual(First, Other);
	Report = FString::Printf(TEXT("Seed 7 twice: %s (%d buildings, %d lamps, %d trees, %d parks, %d cars, %d signs, %d traffic lights). Seed 8: %s (%d buildings)."),
		bSameSeedMatches ? TEXT("same city") : TEXT("DIFFERENT city"),
		First.Buildings.Num(), First.Lamps.Num(), First.Trees.Num(), First.Parks.Num(), First.Cars.Num(), First.Signs.Num(), First.TrafficLights.Num(),
		bNewSeedDiffers ? TEXT("different city") : TEXT("SAME city"),
		Other.Buildings.Num());

	UE_LOG(LogTemp, Display, TEXT("City determinism: %s"), *Report);
	return bSameSeedMatches && bNewSeedDiffers;
}

bool UCityToolLibrary::TestTrafficLights(FString& Report)
{
	UWorld* World = CityTool::GetEditorWorld();
	if (!World)
	{
		Report = TEXT("There is no editor world.");
		return false;
	}

	// The same network the game runs, fed with the lights the PCG graph spawned.
	FCityTrafficNetwork Network;
	TArray<ACityTrafficLight*> Lights;
	TMap<FIntPoint, uint32> GroupsByCrossing;
	TMap<FIntPoint, int32> GroupCountByCrossing;
	double Cycle = 0.0;
	for (TActorIterator<ACityTrafficLight> It(World); It; ++It)
	{
		Lights.Add(*It);
		Network.AddLight(*It);
		GroupsByCrossing.FindOrAdd(It->GetIntersectionKey()) |= 1u << FMath::Clamp(It->Group, 0, 31);
		GroupCountByCrossing.Add(It->GetIntersectionKey(), FMath::Clamp(It->GroupCount, 2, 31));
		Cycle = FMath::Max(Cycle, It->GetTiming().GetCycle());
	}
	if (Lights.IsEmpty())
	{
		Report = TEXT("There are no traffic lights in the level. Generate the city with Traffic light crossings above 0.");
		return false;
	}

	// Two full cycles from the start of the game in 0.1 s steps, counting every step where a crossing showed
	// green or amber to both flows, and which light groups got their green.
	constexpr double Step = 0.1;
	const int32 Steps = FMath::CeilToInt32(2.0 * Cycle / Step);
	int32 ConflictSteps = 0;
	TSet<FIntVector> GreenGroups;
	for (int32 Index = 0; Index <= Steps; ++Index)
	{
		ConflictSteps += Network.Update(Index * Step);
		for (const ACityTrafficLight* Light : Lights)
		{
			if (Light->GetLightState() == ECityLightState::Green)
			{
				GreenGroups.Add(FIntVector(Light->GetIntersectionKey().X, Light->GetIntersectionKey().Y, Light->Group));
			}
		}
	}
	Network.Update(0.0);

	int32 NeverGreen = 0;
	int32 SingleFlowCrossings = 0;
	for (const TPair<FIntPoint, uint32>& Crossing : GroupsByCrossing)
	{
		const int32 Groups = GroupCountByCrossing.FindRef(Crossing.Key);
		SingleFlowCrossings += Crossing.Value != (1u << Groups) - 1 ? 1 : 0;
		for (int32 Group = 0; Group < Groups; ++Group)
		{
			NeverGreen += (Crossing.Value & (1u << Group)) && !GreenGroups.Contains(FIntVector(Crossing.Key.X, Crossing.Key.Y, Group)) ? 1 : 0;
		}
	}

	const bool bPassed = ConflictSteps == 0 && NeverGreen == 0 && SingleFlowCrossings == 0;
	Report = FString::Printf(TEXT("%d crossings with %d lights, %.1f s cycle simulated twice: %d moments with crossing flows both allowed (must be 0), %d light groups that never turned green, %d crossings missing the lights of a flow."),
		Network.GetNumIntersections(), Lights.Num(), Cycle, ConflictSteps, NeverGreen, SingleFlowCrossings);
	UE_LOG(LogTemp, Display, TEXT("City traffic lights: %s %s"), bPassed ? TEXT("PASSED.") : TEXT("FAILED."), *Report);
	return bPassed;
}
