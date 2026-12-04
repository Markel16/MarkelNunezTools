// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "City/CityTraffic.h"
#include "GameFramework/Actor.h"
#include "CityTrafficLight.generated.h"

class UMaterialInterface;
class UStaticMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCityLightStateChanged, ECityLightState, NewState);

// One traffic light: a pole with a head of three lamps that faces the traffic it controls (+X).
// The PCG graph spawns one per approach to a crossing with lights and fills the Traffic Light properties from
// the point attributes of the same name. At runtime the light registers with UCityTrafficSubsystem, which runs
// one cycle per crossing and tells every light what to show; the light itself only changes its lamps.
UCLASS(ClassGroup = (City), meta = (DisplayName = "City Traffic Light"))
class MARKELNUNEZTOOL_API ACityTrafficLight : public AActor
{
	GENERATED_BODY()

public:
	ACityTrafficLight();

	// Center of the crossing this light belongs to. Lights with the same center share one cycle.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traffic Light")
	FVector IntersectionCenter = FVector::ZeroVector;

	// The flow this light controls (0 = the one with priority, it starts green). Groups of a crossing take turns
	// and are never green together.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traffic Light", meta = (ClampMin = "0"))
	int32 Group = 0;

	// How many flows (groups) the crossing has.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traffic Light", meta = (ClampMin = "2"))
	int32 GroupCount = 2;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traffic Light", meta = (ClampMin = "1", Units = "s"))
	double GreenTime = 10.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traffic Light", meta = (ClampMin = "0", Units = "s"))
	double AmberTime = 3.0;

	// Raised at runtime to at least (GroupCount - 1) * (GreenTime + AmberTime) + GroupCount s: the other flows need
	// that long for their own turns.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traffic Light", meta = (ClampMin = "0", Units = "s"))
	double RedTime = 15.0;

	// Seconds this crossing's cycle runs behind the city clock, so neighbouring crossings change one after another.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traffic Light", meta = (Units = "s"))
	double CycleOffset = 0.0;

	UPROPERTY(BlueprintAssignable, Category = "Traffic Light")
	FCityLightStateChanged OnLightStateChanged;

	UFUNCTION(BlueprintPure, Category = "Traffic Light")
	ECityLightState GetLightState() const { return LightState; }

	// Called by the crossing that owns the light.
	void SetLightState(ECityLightState NewState);

	FCityTrafficTiming GetTiming() const;
	FIntPoint GetIntersectionKey() const;

	virtual void OnConstruction(const FTransform& Transform) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void UpdateLamps();
	void SetColor(UStaticMeshComponent* Mesh, const FLinearColor& Color);

	UPROPERTY(VisibleAnywhere, Category = "Traffic Light")
	TObjectPtr<UStaticMeshComponent> Pole;

	UPROPERTY(VisibleAnywhere, Category = "Traffic Light")
	TObjectPtr<UStaticMeshComponent> Head;

	UPROPERTY(VisibleAnywhere, Category = "Traffic Light")
	TObjectPtr<UStaticMeshComponent> RedLamp;

	UPROPERTY(VisibleAnywhere, Category = "Traffic Light")
	TObjectPtr<UStaticMeshComponent> AmberLamp;

	UPROPERTY(VisibleAnywhere, Category = "Traffic Light")
	TObjectPtr<UStaticMeshComponent> GreenLamp;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BaseMaterial;

	// In the editor it shows the state the light starts the game with.
	UPROPERTY(VisibleInstanceOnly, Category = "Traffic Light")
	ECityLightState LightState = ECityLightState::Red;
};
