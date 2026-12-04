// Copyright Epic Games, Inc. All Rights Reserved.

#include "City/CityTrafficLight.h"

#include "City/CityTrafficSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const FName ColorParameter(TEXT("Color"));

	// Engine basic shapes are 100 cm with the pivot at the center. Sizes in cm; must match FCityParams::TrafficLightBounds.
	constexpr double PoleHeight = 300.0;
	constexpr double PoleRadius = 6.0;
	const FVector HeadSize(25.0, 35.0, 95.0);
	constexpr double LampSize = 22.0;
	constexpr double LampSpacing = 30.0;

	const FLinearColor FrameColor(0.02f, 0.02f, 0.02f);
	const FLinearColor RedOn(1.0f, 0.02f, 0.01f);
	const FLinearColor RedOff(0.06f, 0.005f, 0.005f);
	const FLinearColor AmberOn(1.0f, 0.45f, 0.0f);
	const FLinearColor AmberOff(0.06f, 0.03f, 0.0f);
	const FLinearColor GreenOn(0.05f, 1.0f, 0.15f);
	const FLinearColor GreenOff(0.005f, 0.06f, 0.01f);

	UStaticMeshComponent* MakePart(AActor* Owner, const FName Name, UStaticMesh* Mesh, const FVector& Location, const FVector& Size, USceneComponent* Parent)
	{
		UStaticMeshComponent* Part = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Parent);
		Part->SetStaticMesh(Mesh);
		Part->SetRelativeLocation(Location);
		Part->SetRelativeScale3D(Size / 100.0);
		return Part;
	}
}

ACityTrafficLight::ACityTrafficLight()
{
	PrimaryActorTick.bCanEverTick = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	BaseMaterial = ShapeMaterial.Object;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	const double HeadZ = PoleHeight + HeadSize.Z / 2.0;
	Pole = MakePart(this, TEXT("Pole"), CylinderMesh.Object, FVector(0.0, 0.0, PoleHeight / 2.0), FVector(2.0 * PoleRadius, 2.0 * PoleRadius, PoleHeight), Root);
	Head = MakePart(this, TEXT("Head"), CubeMesh.Object, FVector(0.0, 0.0, HeadZ), HeadSize, Root);

	// Lamps sit half inside the front of the head: red on top, green at the bottom.
	const FVector LampExtent(LampSize);
	RedLamp = MakePart(this, TEXT("RedLamp"), SphereMesh.Object, FVector(HeadSize.X / 2.0, 0.0, HeadZ + LampSpacing), LampExtent, Root);
	AmberLamp = MakePart(this, TEXT("AmberLamp"), SphereMesh.Object, FVector(HeadSize.X / 2.0, 0.0, HeadZ), LampExtent, Root);
	GreenLamp = MakePart(this, TEXT("GreenLamp"), SphereMesh.Object, FVector(HeadSize.X / 2.0, 0.0, HeadZ - LampSpacing), LampExtent, Root);
	for (UStaticMeshComponent* Lamp : { RedLamp.Get(), AmberLamp.Get(), GreenLamp.Get() })
	{
		Lamp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Lamp->SetCastShadow(false);
	}
}

FCityTrafficTiming ACityTrafficLight::GetTiming() const
{
	FCityTrafficTiming Timing;
	Timing.Green = GreenTime;
	Timing.Amber = AmberTime;
	Timing.Red = RedTime;
	Timing.Groups = GroupCount;
	return Timing.MakeSafe();
}

FIntPoint ACityTrafficLight::GetIntersectionKey() const
{
	return FIntPoint(FMath::RoundToInt32(IntersectionCenter.X), FMath::RoundToInt32(IntersectionCenter.Y));
}

void ACityTrafficLight::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// Show the state the light will have when the game starts, so the city reads right in the editor too.
	SetColor(Pole, FrameColor);
	SetColor(Head, FrameColor);
	LightState = CityTraffic::GetLightState(CityTraffic::GetPhase(GetTiming(), -CycleOffset), Group);
	UpdateLamps();
}

void ACityTrafficLight::BeginPlay()
{
	Super::BeginPlay();
	if (UCityTrafficSubsystem* Traffic = GetWorld()->GetSubsystem<UCityTrafficSubsystem>())
	{
		Traffic->RegisterLight(this);
	}
}

void ACityTrafficLight::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UCityTrafficSubsystem* Traffic = GetWorld()->GetSubsystem<UCityTrafficSubsystem>())
	{
		Traffic->UnregisterLight(this);
	}
	Super::EndPlay(EndPlayReason);
}

void ACityTrafficLight::SetLightState(const ECityLightState NewState)
{
	if (NewState == LightState)
	{
		return;
	}

	LightState = NewState;
	UpdateLamps();
	OnLightStateChanged.Broadcast(LightState);
}

void ACityTrafficLight::UpdateLamps()
{
	SetColor(RedLamp, LightState == ECityLightState::Red ? RedOn : RedOff);
	SetColor(AmberLamp, LightState == ECityLightState::Amber ? AmberOn : AmberOff);
	SetColor(GreenLamp, LightState == ECityLightState::Green ? GreenOn : GreenOff);
}

void ACityTrafficLight::SetColor(UStaticMeshComponent* Mesh, const FLinearColor& Color)
{
	if (!Mesh || !BaseMaterial)
	{
		return;
	}

	UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0));
	if (!Material)
	{
		Material = Mesh->CreateDynamicMaterialInstance(0, BaseMaterial);
	}
	if (Material)
	{
		Material->SetVectorParameterValue(ColorParameter, Color);
	}
}
