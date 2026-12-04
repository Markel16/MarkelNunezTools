// Copyright Epic Games, Inc. All Rights Reserved.

#include "MarkelNunezToolEditorModule.h"

#include "CityToolLibrary.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

const FName FMarkelNunezToolEditorModule::CityTabName(TEXT("MarkelNunezCityTab"));

namespace CityToolTab
{
	template <typename T>
	TSharedRef<SWidget> MakeRow(const FText& Label, T& Value, const T MinValue, const T MaxValue)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.45f)
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(STextBlock).Text(Label)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.55f)
			[
				SNew(SSpinBox<T>)
				.MinValue(MinValue)
				.MaxValue(MaxValue)
				.Value_Lambda([&Value]() { return Value; })
				.OnValueChanged_Lambda([&Value](const T NewValue) { Value = NewValue; })
			];
	}

	TSharedRef<SWidget> MakeCheckRow(const FText& Label, bool& Value)
	{
		return SNew(SCheckBox)
			.IsChecked_Lambda([&Value]() { return Value ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([&Value](const ECheckBoxState State) { Value = State == ECheckBoxState::Checked; })
			[
				SNew(STextBlock).Text(Label)
			];
	}

	TSharedRef<SWidget> MakeButton(const FText& Label, TFunction<void()> OnClicked)
	{
		return SNew(SButton)
			.HAlign(HAlign_Center)
			.Text(Label)
			.OnClicked_Lambda([OnClicked = MoveTemp(OnClicked)]()
			{
				OnClicked();
				return FReply::Handled();
			});
	}
}

TSharedRef<SDockTab> FMarkelNunezToolEditorModule::OnSpawnCityTab(const FSpawnTabArgs& Args)
{
	using namespace CityToolTab;

	const auto Generate = [this]()
	{
		const bool bGenerated = UCityToolLibrary::GenerateCity(CitySizeMeters, StreetLayout, Irregularity, GeneratorDensity, MinAngleDegrees, AvenueWidthMeters, StreetWidthMeters, SidewalkWidthMeters, AvenueRatio, BuildingDensity, BuildingHeightMeters, BuildingVariation, CenterRadiusMeters, PeripheryDensity, PeripheryHeightMeters, ZoneTransition, ParkRatio, ParkTreeDensity, VegetationScaleVariation, ParkingOccupancy, ParkingClearanceMeters, CarVariation, bStopSigns, bYieldSigns, bDirectionSigns, bSpeedLimitSigns, SignDistanceMeters, SignSpacingMeters, TrafficLightRatio, GreenSeconds, AmberSeconds, RedSeconds, LightOffsetSeconds, CitySeed);
		CityStatus = bGenerated
			? FText::Format(NSLOCTEXT("MarkelNunezTool", "CityGenerated", "Generated with seed {0}."), FText::AsNumber(CitySeed))
			: NSLOCTEXT("MarkelNunezTool", "CityGenerateFailed", "Generation failed, see the Output Log (LogTemp / LogPCG).");
	};

	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "CitySizeLabel", "City size (m)"), CitySizeMeters, 50.0, 3000.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(0.45f)
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(STextBlock).Text(NSLOCTEXT("MarkelNunezTool", "StreetLayoutLabel", "Street layout"))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(0.55f)
					[
						SNew(SSegmentedControl<ECityStreetLayout>)
						.Value_Lambda([this]() { return StreetLayout; })
						.OnValueChanged_Lambda([this](const ECityStreetLayout NewLayout) { StreetLayout = NewLayout; })
						+ SSegmentedControl<ECityStreetLayout>::Slot(ECityStreetLayout::Voronoi).Text(NSLOCTEXT("MarkelNunezTool", "VoronoiLabel", "Voronoi"))
						+ SSegmentedControl<ECityStreetLayout>::Slot(ECityStreetLayout::Subdivision).Text(NSLOCTEXT("MarkelNunezTool", "SubdivisionLabel", "Subdivision"))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "IrregularityLabel", "Irregularity (0 = regular, 1 = irregular)"), Irregularity, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "GeneratorDensityLabel", "Street density (generator points per ha)"), GeneratorDensity, 0.5, 11.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "MinAngleLabel", "Minimum intersection angle (degrees)"), MinAngleDegrees, 0.0, 85.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "AvenueWidthLabel", "Avenue carriageway width (m)"), AvenueWidthMeters, 4.0, 40.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "StreetWidthLabel", "Secondary street width (m)"), StreetWidthMeters, 4.0, 40.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "SidewalkWidthLabel", "Sidewalk width (m)"), SidewalkWidthMeters, 1.0, 10.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "AvenueRatioLabel", "Avenues vs secondary streets (0-1)"), AvenueRatio, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "BuildingDensityLabel", "Center building density (0-1)"), BuildingDensity, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "BuildingHeightLabel", "Center building height (m)"), BuildingHeightMeters, 3.0, 300.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "BuildingVariationLabel", "Building variation (0-1)"), BuildingVariation, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "CenterRadiusLabel", "Center zone radius (m)"), CenterRadiusMeters, 0.0, 1500.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "PeripheryDensityLabel", "Periphery building density (0-1)"), PeripheryDensity, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "PeripheryHeightLabel", "Periphery building height (m)"), PeripheryHeightMeters, 3.0, 300.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "ZoneTransitionLabel", "Zone transition (0 = sharp, 1 = gradual)"), ZoneTransition, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "ParkRatioLabel", "Park blocks (0-1)"), ParkRatio, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "ParkTreeDensityLabel", "Park tree density (0-1)"), ParkTreeDensity, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "VegetationScaleVariationLabel", "Vegetation scale variation (0-1)"), VegetationScaleVariation, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "ParkingOccupancyLabel", "Parking occupancy (0-1)"), ParkingOccupancy, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "ParkingClearanceLabel", "Min distance to crossings (m)"), ParkingClearanceMeters, 0.0, 30.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "CarVariationLabel", "Car model and color variation (0-1)"), CarVariation, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 12.0f, 0.0f)
					[
						MakeCheckRow(NSLOCTEXT("MarkelNunezTool", "StopSignsLabel", "Stop"), bStopSigns)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 12.0f, 0.0f)
					[
						MakeCheckRow(NSLOCTEXT("MarkelNunezTool", "YieldSignsLabel", "Yield"), bYieldSigns)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 12.0f, 0.0f)
					[
						MakeCheckRow(NSLOCTEXT("MarkelNunezTool", "DirectionSignsLabel", "Direction"), bDirectionSigns)
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						MakeCheckRow(NSLOCTEXT("MarkelNunezTool", "SpeedLimitSignsLabel", "Speed limit"), bSpeedLimitSigns)
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "SignDistanceLabel", "Sign distance to intersection (m)"), SignDistanceMeters, 0.0, 20.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "SignSpacingLabel", "Speed sign every (m, 0 = none)"), SignSpacingMeters, 0.0, 200.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "TrafficLightRatioLabel", "Traffic light crossings (0-1)"), TrafficLightRatio, 0.0, 1.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "GreenLabel", "Green (s)"), GreenSeconds, 1.0, 120.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "AmberLabel", "Amber (s)"), AmberSeconds, 0.0, 10.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "RedLabel", "Red (s, min green + amber + 2)"), RedSeconds, 0.0, 240.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "LightOffsetLabel", "Offset between crossings (s)"), LightOffsetSeconds, 0.0, 60.0)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeRow(NSLOCTEXT("MarkelNunezTool", "CitySeedLabel", "Seed"), CitySeed, 0, 999999)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f, 12.0f, 4.0f, 4.0f)
				[
					MakeButton(NSLOCTEXT("MarkelNunezTool", "GenerateCityButton", "Generate"), Generate)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeButton(NSLOCTEXT("MarkelNunezTool", "CleanupCityButton", "Clean up"), [this]()
					{
						UCityToolLibrary::CleanupCity();
						CityStatus = NSLOCTEXT("MarkelNunezTool", "CityCleaned", "City removed. Check the Outliner: nothing should be left.");
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeButton(NSLOCTEXT("MarkelNunezTool", "TestDeterminismButton", "Test determinism"), [this]()
					{
						FString Report;
						const bool bPassed = UCityToolLibrary::TestDeterminism(Report, CitySizeMeters, StreetLayout, Irregularity, GeneratorDensity, MinAngleDegrees, AvenueWidthMeters, StreetWidthMeters, SidewalkWidthMeters, AvenueRatio, BuildingDensity, BuildingHeightMeters, BuildingVariation, CenterRadiusMeters, PeripheryDensity, PeripheryHeightMeters, ZoneTransition, ParkRatio, ParkTreeDensity, VegetationScaleVariation, ParkingOccupancy, ParkingClearanceMeters, CarVariation, bStopSigns, bYieldSigns, bDirectionSigns, bSpeedLimitSigns, SignDistanceMeters, SignSpacingMeters, TrafficLightRatio, GreenSeconds, AmberSeconds, RedSeconds, LightOffsetSeconds);
						CityStatus = FText::FromString(FString::Printf(TEXT("%s %s"), bPassed ? TEXT("PASSED.") : TEXT("FAILED."), *Report));
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeButton(NSLOCTEXT("MarkelNunezTool", "TestTrafficLightsButton", "Test traffic lights"), [this]()
					{
						FString Report;
						const bool bPassed = UCityToolLibrary::TestTrafficLights(Report);
						CityStatus = FText::FromString(FString::Printf(TEXT("%s %s"), bPassed ? TEXT("PASSED.") : TEXT("FAILED."), *Report));
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					MakeButton(NSLOCTEXT("MarkelNunezTool", "RebuildGraphsButton", "Rebuild PCG graphs"), [this]()
					{
						CityStatus = UCityToolLibrary::BuildCityGraphs()
							? NSLOCTEXT("MarkelNunezTool", "GraphsBuilt", "PCG_City and its subgraphs were rebuilt in /MarkelNunezTool/City.")
							: NSLOCTEXT("MarkelNunezTool", "GraphsFailed", "Some graph connections failed, see the Output Log.");
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f, 12.0f, 4.0f, 4.0f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Text_Lambda([this]() { return CityStatus; })
				]
			]
		];
}
