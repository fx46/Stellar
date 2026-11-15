#pragma once
#include "CoreMinimal.h"
#include "Game/Items.h"
#include "Terrain/TerrainEdits.h"

/** A feed endpoint along the installed rig's fixed axis, in metres from its initial head position. */
struct STELLAR_API FExcavationPlan
{
	static constexpr double ReachMetres = 14.0;
	double EndMetres = ReachMetres;
	bool IsValid(double Advance = 0) const;
	void Serialize(FArchive& Ar);
};

/** The first cut plan. Authoritative state is independent of actors/rendering and copied with saves. */
struct STELLAR_API FExcavationState
{
	static constexpr double CutRadius = 4.0;
	static constexpr double StepMetres = 0.35;
	static constexpr double PlanMetres = FExcavationPlan::ReachMetres; // legacy reach, not the chosen endpoint
	static constexpr int32 BufferCapacity = 768;
	// A whole radius-4 sphere is < 403 items, plus at most one rounded item per material.
	// Reserve before submitting an edit, so a completed edit never loses freight.
	static constexpr int32 CutReservation = 416;
	bool bPresent = false, bEnabled = false;
	uint32 OreDepot = 0, SpoilDepot = 0;
	double Advance = 0, RemovedVolume = 0;
	int64 Produced = 0;
	FInventory Buffer = FInventory(BufferCapacity);
	FMiningCredit Credit;
	FExcavationPlan Plan;
	double NextStep() const { return FMath::Min(StepMetres, FMath::Max(0.0, Plan.EndMetres - Advance)); }
	bool CanCut() const
	{
		return bPresent && bEnabled && Plan.IsValid(Advance) && NextStep() > 1e-6 && Buffer.FreeSpace() >= CutReservation;
	}
	/** Called exactly once, only after a terrain transaction commits. Includes already-empty cuts. */
	void Commit(const FEditResult &Result, double Step = StepMetres);
	/** Legacy FRNT payload; Plan is stored in the separate versioned XPLN save section. */
	void Serialize(FArchive &Ar);
};
