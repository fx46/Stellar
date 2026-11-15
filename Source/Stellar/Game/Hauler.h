#pragma once

#include "CoreMinimal.h"
#include "Game/Items.h"
#include "Game/Construction.h"
#include "Game/Roads.h"
#include "Game/RobotTrafficProfile.h"

class FFactory;
class FStructureSet;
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
 * - Routes run over the lanes (FLaneGraph, milestone 2): a hauler drives in its lane, through
 *   junction connectors, with short off-road legs (at most AccessReach) between a stop and a road
 *   end that is not a junction. No road, no route: the hauler stops and says so; it replans
 *   whenever the roads change, so reconnecting the road resumes the loop.
 * - Traffic (milestone 2): a hauler accelerates and brakes smoothly, follows the hauler ahead in
 *   its lane at a safe gap (it can always stop short of it), and reserves what it enters
 *   exclusively - junction nodes, lanes too short to wait on, and the bay of its stop - before it
 *   enters them. It reserves through: everything up to the next lane with room for it beyond the
 *   junction (or its stop), all or nothing, so it never stops inside a junction. Simultaneous
 *   requests go first come, first served, then by lower ID. One hauler works a stop at a time;
 *   the rest queue on the road. A loop of haulers waiting on each other is detected and reported,
 *   not prevented.
 * - Driving is slower climbing a ramp (more so loaded) and through junction turns.
 */
enum class EHaulerTask : uint8
{
	ToSource,
	Loading,
	ToTarget,
	Unloading,
	Count
};

/** A small cargo program. Defaults exactly match the legacy load-available/repeat loop. */
struct STELLAR_API FCargoProgram
{
	static constexpr uint8 AnyItem = 255;
	uint8 Item = AnyItem;
	int32 Batch = 40;
	bool bWaitForBatch = false, bRepeat = true, bRunning = true;
	bool IsValid() const;
	bool Matches(EItemType Kind) const { return Item == AnyItem || Item == uint8(Kind); }
	void Serialize(FArchive& Ar);
};

struct FHauler
{
	uint32 Id = 0;
	int32 BodyId = 0;
	/** Structure IDs: load at Source, unload at Target. */
	uint32 Source = 0;
	uint32 Target = 0;
	FInventory Cargo;
	FCargoProgram Program;
	EHaulerTask Task = EHaulerTask::ToSource;
	/** Planet frame, metres: the hauler's centre at road level, and its horizontal heading. */
	FVector3d Position = FVector3d::ZeroVector;
	FVector3d Heading = FVector3d(1, 0, 0);
	/** Fractional items owed by the current load or unload (items per second times time). */
	double Transfer = 0;

	// Transient, rebuilt by Tick (never saved).
	FRoute Route;
	/** Distance along Route of the hauler's centre, and its speed (m/s). */
	double Along = 0;
	double Velocity = 0;
	uint32 PathRevision = MAX_uint32;
	EHaulerTask PathFor = EHaulerTask::Count;
	/** Zones it has reserved, each with the distance along Route where its rear frees it. */
	TArray<TPair<uint64, double>> Held;
	/** When it first asked for the zones it waits for (first come, first served); negative: not waiting. */
	double RequestTime = -1;
	/** The haulers it is waiting for, and what for (a zone, or room on the lane past it). */
	TArray<uint32> WaitingFor;
	uint64 WaitZone = 0;
	bool bWaitRoom = false;
	/** The hauler ahead it is following (0: none in braking range). */
	uint32 Leader = 0;
	/** Seconds stopped while waiting for another hauler (deadlock detection). */
	double StillTime = 0;
	/** The lane its centre is on (INDEX_NONE off the lanes), and how far along it. */
	int32 Lane = INDEX_NONE;
	double LaneS = 0;
	/** Why it is not moving or not transferring (empty while it works). */
	FString Blocked;
	/** Blocked holds a traffic reason (cleared as soon as it moves). */
	bool bTrafficStatus = false;
	/** Trips completed (unloads finished) since it was built or loaded; for tests and the HUD. */
	int32 Trips = 0;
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
	static constexpr double StopMargin = CargoRobotTraffic::StopMargin;
	/** Body length; the gap it keeps to the hauler ahead when stopped. */
	static constexpr double Length = CargoRobotTraffic::Length;
	static constexpr double Width = CargoRobotTraffic::Width;
	static constexpr double StandGap = CargoRobotTraffic::StandGap;
	/** m/s^2: gentle acceleration, firm but comfortable braking. */
	static constexpr double Accel = 1.5;
	static constexpr double Brake = 3.0;
	/** Through a junction connector. */
	static constexpr double TurnSpeed = 3.5;
	/** Stopped this long in a loop of haulers waiting on each other: reported as a deadlock. */
	static constexpr double DeadlockDelay = 4.0;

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
	/** Metres left along the hauler's route (the largest double without one). */
	static double Remaining(const FHauler& H);
	FHauler* Find(uint32 Id);
	const FHauler* Find(uint32 Id) const;
	const TArray<FHauler>& All() const { return Items; }

	/** Whether Target accepts anything the source could supply (a machine takes only recipe inputs). */
	static bool Accepts(const FStructure& Target, EItemType Item);
	/** Where a hauler stops at S when it comes from Toward: just outside the footprint edge nearest Toward. */
	static FVector3d StopFor(const FStructure& S, const FVector3d& Toward);
	/**
	 * A drivable path from From to To over the lanes (both ends join the network by straight legs
	 * of at most AccessReach, or by standing on a road), as points. False with a reason when there is none.
	 */
	static bool FindPath(const FRoadSet& Roads, const FVector3d& From, const FVector3d& To, TArray<FVector3d>& OutPath, FString& OutWhy);

	/** Advance every hauler: drive, load and unload through the factory. RoadRevision changes whenever the roads do. */
	void Tick(double Dt, FFactory& Factory, const FStructureSet& Structures, const FRoadSet& Roads, uint32 RoadRevision);

	/** Everything carried. For planning only (the site's view-only stock). */
	FInventory Aggregate() const;
	/** The lanes the haulers route over (rebuilt when the roads change). */
	const FLaneGraph& GetGraph() const { return Graph; }
	/** Haulers stopped in a loop waiting on each other, one sorted list per loop; refreshed by Tick. */
	const TArray<TArray<uint32>>& GetDeadlocks() const { return Deadlocks; }
	/** Who holds a zone (0: free). */
	uint32 HolderOf(uint64 Zone) const;
	/** Inspect / HUD lines for one hauler. */
	TArray<FString> Describe(uint32 Id, const FStructureSet& Structures) const;

	void Serialize(FArchive& Ar);

private:
	/** Where the hauler's current leg ends: the stop at the source or the target. */
	bool Goal(const FHauler& H, const FStructureSet& Structures, const FRoadSet& Roads, FVector3d& Out) const;
	/** The first leg from the hauler's rear on whose zones it does not hold all (INDEX_NONE: none). */
	static int32 Boundary(const FHauler& H);
	/** Where its centre must stop for the unreserved leg B (clear of a hauler standing at its stop). */
	double HoldPoint(const FHauler& H, int32 B) const;
	/** One hauler's lane occupancy, in lane coordinates. */
	struct FOccupant
	{
		uint32 Id;
		double Rear, Front;
	};
	/** Reserve the next stretch if the hauler is close enough to need it. */
	void Request(FHauler& H, const TMap<int32, TArray<FOccupant>>& OnLane);
	/** Drive for Dt; true when it reached the end of its route. */
	bool Drive(FHauler& H, double Dt, const TMap<int32, TArray<FOccupant>>& OnLane, const FStructureSet& Structures);
	/** Find loops of stopped haulers waiting on each other; fill Deadlocks and their reasons. */
	void DetectDeadlocks();

	TArray<FHauler> Items;
	uint32 NextId = 1;
	// Transient traffic state.
	FLaneGraph Graph;
	uint32 GraphRevision = MAX_uint32;
	double Clock = 0;
	TMap<uint64, uint32> Reserved;
	TArray<TArray<uint32>> Deadlocks;
};
