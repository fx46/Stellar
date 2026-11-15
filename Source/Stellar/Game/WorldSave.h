#pragma once
#include "CoreMinimal.h"
#include "Game/Items.h"
#include "Game/Excavation.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Terrain/TerrainEdits.h"
#include "Terrain/PlanetField.h"
/** Plain immutable/move-only world snapshots. Worker code never accesses an actor or component. */
struct FWorldSaveData
{
	FVector3d Position = FVector3d::ZeroVector, Heading = FVector3d::ZeroVector;
	double Pitch = 0, Power = 100, Pace = 1, Brush = 2.5;
	bool bGod = false, bSite = false, bStarterYard = false;
	FInventory Inventory;
	FMiningCredit Credit;
	TSharedPtr<const FTerrainEdits> Edits;
	FStructureSet Structures;
	/** Machine buffers and depot stock; links are rebuilt from the structures. */
	FFactory Factory;
	/** Road segments (milestone 1, item 9); their graded beds are in Edits. */
	FRoadSet Roads;
	/** Haulers (milestone 1, item 10): loop, task, position and cargo; routes are replanned. */
	FHaulerSet Haulers;
	/** Optional FRNT section: live cut progress, fractional credit and freight. */
	FExcavationState Frontier;
};
struct FWorldSaveContext
{
	double Radius, Spacing;
	int32 Seed;
	FWorldSaveContext(const FPlanetField &InField, int32 InSeed, double InSpacing)
		: Radius(InField.GetRadius()), Spacing(InSpacing), Seed(InSeed)
	{
	}
};
struct FWorldSaveResult
{
	bool bSuccess = false, bRecovered = false;
	FString Error;
	TSharedPtr<FWorldSaveData> Data;
};
namespace StellarSave
{
	bool Write(const FString &Path, const FWorldSaveContext &Context, FWorldSaveData &&Data, bool bPreserveBackup, FString &OutError);
	FWorldSaveResult Read(const FString &Path, const FWorldSaveContext &Context);
} // namespace StellarSave
