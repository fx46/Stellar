#pragma once

#include "CoreMinimal.h"
#include "Game/Items.h"
#include "Game/Construction.h"

class FFactory;
class FStructureSet;
class FRoadSet;
struct FStructure;

/**
 * Milestone 1, item 10: a wheeled hauler running a fixed loop between two structures, engine-free
 * (like FFactory; AStructuresActor draws it). The Godot drone's cargo program reduced to its
 * surface core: load at the source, drive the road route, unload at the target, drive back.
 *
 * - Destinations are structures. A hauler stops at the edge of the structure's footprint nearest
 *   the road it arrives by and moves items with the factory's own Collect / Deliver, so counts
 *   are conserved exactly as for hand delivery: it loads a depot's stock or a machine's output,
 *   and unloads into a depot's stock or a machine's input (only what one of its recipes uses).
 *   What it carries is whatever the source holds that the target accepts.
 * - Routes run over the road graph (ends that meet within a metre are one node; a road is an edge
 *   both ways unless one-way), with short off-road legs (at most AccessReach) from a stop or the
 *   hauler's position to a road end. No road, no route: the hauler stops and says so; it replans
 *   whenever the roads change, so reconnecting the road resumes the loop.
 * - Driving is kinematic along the path at Speed, slower climbing a ramp (more so loaded).
 */
enum class EHaulerTask : uint8
{
	ToSource,
	Loading,
	ToTarget,
	Unloading,
	Count
};

struct FHauler
{
	uint32 Id = 0;
	int32 BodyId = 0;
	/** Structure IDs: load at Source, unload at Target. */
	uint32 Source = 0;
	uint32 Target = 0;
	FInventory Cargo;
	EHaulerTask Task = EHaulerTask::ToSource;
	/** Planet frame, metres: the hauler's centre at road level, and its horizontal heading. */
	FVector3d Position = FVector3d::ZeroVector;
	FVector3d Heading = FVector3d(1, 0, 0);
	/** Fractional items owed by the current load or unload (items per second times time). */
	double Transfer = 0;

	// Transient, rebuilt by Tick (never saved).
	TArray<FVector3d> Path;
	int32 PathAt = 0;
	uint32 PathRevision = MAX_uint32;
	EHaulerTask PathFor = EHaulerTask::Count;
	/** Why it is not moving or not transferring (empty while it works). */
	FString Blocked;
	/** Trips completed (unloads finished) since it was built or loaded; for tests and the HUD. */
	int32 Trips = 0;
	/** Haulers ahead of it at its next stop (0: its turn); set by Tick. */
	int32 Queued = 0;
};

class STELLAR_API FHaulerSet
{
public:
	static constexpr int32 Capacity = 40;
	/** Metres per second on a level road. */
	static constexpr double Speed = 6.0;
	/** Items per second loaded or unloaded. */
	static constexpr double TransferRate = 10.0;
	/** The longest off-road leg: from a stop (or the hauler) to a road end, or stop to stop. */
	static constexpr double AccessReach = 16.0;
	/** How far outside a structure's footprint a hauler stops. */
	static constexpr double StopMargin = 2.5;
	/** One stop serves one hauler at a time; the next waits this far back along its path per hauler ahead. */
	static constexpr double QueueGap = 8.0;

	/** What one hauler costs: the Godot cargo hauler's parts (core, two cargo pods, two wheel sets) in ingots, plus a stone chassis bed. */
	static FBuildCost Cost();

	/** A new hauler at Position, idle at the start of its loop (driving to the source). */
	uint32 Add(uint32 Source, uint32 Target, const FVector3d& Position, int32 BodyId = 0);
	bool Remove(uint32 Id);
	/**
	 * Give a hauler a new loop, keeping its cargo: with cargo it drives on to unload at the new
	 * target, otherwise to load at the new source. Checks nothing about the structures (the
	 * actor's CheckHauler does); false if there is no such hauler.
	 */
	bool Reassign(uint32 Id, uint32 Source, uint32 Target);
	/** The structure the hauler is driving to or working at (0 when idle). */
	static uint32 StopOf(const FHauler& H);
	/** Metres left along the hauler's path (the largest double without one). */
	static double Remaining(const FHauler& H);
	FHauler* Find(uint32 Id);
	const FHauler* Find(uint32 Id) const;
	const TArray<FHauler>& All() const { return Items; }

	/** Whether Target accepts anything the source could supply (a machine takes only recipe inputs). */
	static bool Accepts(const FStructure& Target, EItemType Item);
	/** Where a hauler stops at S when it comes from Toward: just outside the footprint edge nearest Toward. */
	static FVector3d StopFor(const FStructure& S, const FVector3d& Toward);
	/**
	 * A drivable path from From to To over the roads (both ends join the network by straight legs
	 * of at most AccessReach, or by standing on a road). False with a reason when there is none.
	 */
	static bool FindPath(const FRoadSet& Roads, const FVector3d& From, const FVector3d& To, TArray<FVector3d>& OutPath, FString& OutWhy);

	/** Advance every hauler: drive, load and unload through the factory. RoadRevision changes whenever the roads do. */
	void Tick(double Dt, FFactory& Factory, const FStructureSet& Structures, const FRoadSet& Roads, uint32 RoadRevision);

	/** Everything carried. For planning only (the site's view-only stock). */
	FInventory Aggregate() const;
	/** Inspect / HUD lines for one hauler. */
	TArray<FString> Describe(uint32 Id, const FStructureSet& Structures) const;

	void Serialize(FArchive& Ar);

private:
	/** Where the hauler's current leg ends: the stop at the source or the target. */
	bool Goal(const FHauler& H, const FStructureSet& Structures, const FRoadSet& Roads, FVector3d& Out) const;
	/** Drive along the path for Dt, stopping HoldBack metres short of its end (queueing). */
	void Drive(FHauler& H, double Dt, double HoldBack) const;

	TArray<FHauler> Items;
	uint32 NextId = 1;
};
