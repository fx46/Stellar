#pragma once

#include "CoreMinimal.h"
#include "Game/Construction.h"
#include "Terrain/TerrainEdits.h"

class FStructureSet;

/**
 * A straight road segment (milestone 1, item 9): the first road kit, a flat run or a ramp.
 * Identity follows the structures' rule (development plan): a stable ID, the owning body, and
 * positions local to that body (here the planet frame). Start and End are on the road surface's
 * centre line. Milestone 2 builds lanes and junctions on this record: Lanes and bOneWay say what
 * the road will carry; nothing routes over them yet.
 */
struct FRoad
{
	uint32 Id = 0;
	int32 BodyId = 0;
	FVector3d Start = FVector3d::ZeroVector;
	FVector3d End = FVector3d::ZeroVector;
	double Width = 6.0;
	/** Lanes across the road (2: one each way, unless one-way). */
	uint8 Lanes = 2;
	bool bOneWay = false;

	/** The local up at the middle of the segment. */
	FVector3d Up() const { return ((Start + End) * 0.5).GetSafeNormal(); }
	/** Horizontal direction from Start to End (in the tangent plane at the middle). */
	FVector3d Axis() const;
	/** Across the road, to the right of Axis. */
	FVector3d Right() const { return Up().Cross(Axis()).GetSafeNormal(); }
	/** Horizontal length. */
	double Run() const;
	/** Rise from Start to End (metres, radial). */
	double Rise() const { return End.Length() - Start.Length(); }
	/** Rise per horizontal metre, signed. */
	double Grade() const { const double R = Run(); return R > 1e-6 ? Rise() / R : 0.0; }
	/** Length along the surface. */
	double Length() const { return FVector3d::Dist(Start, End); }
};

/** Why a road can (not) be built, for the preview and the HUD. */
struct FRoadCheck
{
	bool bValid = false;
	FString Reason;
	FRoad Road;
	FBuildCost Cost;
	/** Deepest cut and highest fill the road bed needs (metres). */
	double Cut = 0, Fill = 0;
};

/** Engine-free road bookkeeping: IDs, lookup, persistence. */
class STELLAR_API FRoadSet
{
public:
	uint32 Add(const FRoad& Road);
	bool Remove(uint32 Id);
	const FRoad* Find(uint32 Id) const;
	/** The road whose surface rectangle contains P (within Margin across, 3 m vertically). */
	const FRoad* At(const FVector3d& P, double Margin = 0.3) const;
	/** The road end nearest P within Radius; false if none. */
	bool NearestEnd(const FVector3d& P, double Radius, FVector3d& OutEnd, uint32* OutRoad = nullptr) const;

	const TArray<FRoad>& All() const { return Items; }
	/** Changes whenever a road is added, removed or loaded (haulers replan on it). Not saved. */
	uint32 GetRevision() const { return Revision; }
	void Serialize(FArchive& Ar);

private:
	TArray<FRoad> Items;
	uint32 NextId = 1;
	uint32 Revision = 1;
};

namespace Roads
{
	constexpr double DefaultWidth = 6.0;
	/** The steepest ramp: 12 % (about 6.8 degrees), what a loaded hauler is expected to climb. */
	constexpr double MaxGrade = 0.12;
	constexpr double MinLength = 4.0;
	constexpr double MaxLength = 64.0;
	/** Snapped lengths are whole multiples of this. */
	constexpr double LengthStep = 2.0;
	/** The deepest cut or highest fill one segment's bed may need. */
	constexpr double MaxRelief = 6.0;

	/** The terrain edit that grades the road bed: a (tilted) Flatten along the segment, with 2 m of
	 * blended shoulder past each edge and end (so consecutive segments overlap by 2 m at a joint). */
	STELLAR_API FEditOp GradeOp(const FRoad& Road);

	/**
	 * Validate a segment: length, grade, how much the bed must cut or fill (from Ground, the
	 * ground's radius under a column through a point along Up, false where there is none), and
	 * structures in the way. Fills Cost.
	 */
	STELLAR_API FRoadCheck Evaluate(const FRoad& Road, TFunctionRef<bool(const FVector3d& Point, const FVector3d& Up, double& OutRadius)> Ground,
		const FStructureSet& Structures);
}
