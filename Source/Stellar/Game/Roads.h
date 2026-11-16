#pragma once

#include "CoreMinimal.h"
#include "Game/Construction.h"
#include "Game/RobotTrafficProfile.h"
#include "Terrain/TerrainEdits.h"

class FStructureSet;
struct FRoad;

/** Saved rectangular floor, tiled in 6 m panels. Navigation is a sparse four-port cross. */
struct FFoundationFloor
{
	uint32 Id=0;int32 BodyId=0;
	FVector3d Center=FVector3d::ZeroVector,Forward=FVector3d(1,0,0);
	int32 CellsX=3,CellsY=3;
	FVector3d Up() const {return Center.GetSafeNormal();}
	FVector3d X() const {return (Forward-Up()*Forward.Dot(Up())).GetSafeNormal();}
	FVector3d Y() const {return Up().Cross(X());}
	double HalfX() const {return CellsX*3.;}double HalfY() const {return CellsY*3.;}
	FVector3d Local(const FVector3d& P) const {const auto D=P-Center;return {D.Dot(X()),D.Dot(Y()),D.Dot(Up())};}
	bool Contains(const FVector3d& P,double Margin=0) const {const auto L=Local(P);return FMath::Abs(L.X)<=HalfX()+Margin&&FMath::Abs(L.Y)<=HalfY()+Margin&&FMath::Abs(L.Z)<=3.;}
	bool IsValid() const;
	bool OverlapsSpan(const FRoad& Road) const;
};

/**
 * A straight road segment (milestone 1, item 9): the first road kit, a flat run or a ramp.
 * Identity follows the structures' rule (development plan): a stable ID, the owning body, and
 * positions local to that body (here the planet frame). Start and End are on the road surface's
 * centre line. Milestone 2 derives lanes and junctions from this record (FLaneGraph): Lanes and
 * bOneWay say what the road carries.
 */
struct FRoad
{
	uint32 Id = 0;
	int32 BodyId = 0;
	FVector3d Start = FVector3d::ZeroVector;
	FVector3d End = FVector3d::ZeroVector;
	double Width = 6.0;
	/** Lanes across the road: 2 is one each way (right-hand traffic), or both one way on a one-way
	 * road; 1 is a single centred lane, one-way only (a two-way road is drawn and routed with 2). */
	uint8 Lanes = 2;
	bool bOneWay = false;
	/** Transient generated corridor; never serialized as a separate span. */
	bool bFloorLink=false;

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

struct FFloorCheck
{
	bool bValid=false;FString Reason;FFoundationFloor Floor;FBuildCost Cost;double Cut=0,Fill=0;
};

/** Why a road can (not) be built, for the preview and the HUD. */
struct FRoadCheck
{
	bool bValid = false;
	FString Reason;
	FRoad Road;
	TArray<uint32> Splits;
	FBuildCost Cost;
	/** Deepest cut and highest fill the road bed needs (metres). */
	double Cut = 0, Fill = 0;
};

/** Engine-free road bookkeeping: IDs, lookup, persistence. */
class STELLAR_API FRoadSet
{
public:
	uint32 Add(const FRoad& Road);
	bool NearestSocket(const FVector3d& P,double Radius,FVector3d& Out) const;
	bool ConnectionSplits(const FRoad& R,TArray<uint32>& Splits,FString& Why) const;
	uint32 AddConnected(const FRoad& R,TArray<uint32>& Changed,FString& Why);
	bool Remove(uint32 Id);
	const FRoad* Find(uint32 Id) const;
	/** The road whose surface rectangle contains P (within Margin across, 3 m vertically). */
	const FRoad* At(const FVector3d& P, double Margin = 0.3) const;
	/** The road end nearest P within Radius; false if none. */
	bool NearestEnd(const FVector3d& P, double Radius, FVector3d& OutEnd, uint32* OutRoad = nullptr) const;

	const TArray<FRoad>& All() const { return Floors.IsEmpty()?Items:Combined; }
	const TArray<FFoundationFloor>& AllFloors() const {return Floors;}
	bool CanAddFloor(const FFoundationFloor& Floor,FString& Why) const;
	uint32 AddFloor(const FFoundationFloor& Floor);
	bool RemoveFloor(uint32 Id);
	const FFoundationFloor* FloorAt(const FVector3d& P,double Margin=0) const;
	double FloorDistance(const FVector3d& P,double Limit) const;
	bool TraceFloors(const FVector3d& From,const FVector3d& Dir,double Reach,FVector3d& Hit) const;
	/** Changes whenever a road is added, removed or loaded (haulers replan on it). Not saved. */
	uint32 GetRevision() const { return Revision; }
	void Serialize(FArchive& Ar);

private:
	TArray<FRoad> Items,Combined;
	TArray<FFoundationFloor> Floors;
	uint32 NextFloorId=1;
	void RebuildNavigation();
	void CommitConnections();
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

/**
 * Milestone 2: the lanes, junction nodes and connectors derived from the roads. Rebuilt whenever
 * the roads change and never saved (it cannot disagree with them).
 *
 * - Nodes: road ends within JoinTolerance are one node. A node where three or more ends meet is a
 *   junction; two ends make a joint (a bend or a straight continuation); one end is a dead end.
 * - Lanes: directed, offset from the centre line (a quarter of the width each side on a two-lane
 *   road, right-hand traffic) and trimmed back from each node by its Radius, so the turn through it
 *   fits. A lane too short to wait on (MinWaitingLane) is reserved as a whole, like a junction.
 * - Connectors: short curves across a node from each incoming lane to each outgoing lane of
 *   another road; a dead end also has a U-turn connector.
 * - Zones: what a vehicle reserves before entering - a node, a short lane, or a stop's bay (the
 *   hauler's destination structure, given by the caller).
 */
struct FLaneNode
{
	FVector3d Position = FVector3d::ZeroVector;
	/** Road ends meeting here. */
	int32 Ends = 0;
	bool bFloorOnly=false;
	/** Lanes stop this far from Position; the connectors cross the rest. At a junction it depends on
	 * the narrowest angle between its arms (wider for sharper ones), never more than 40 % of a road. */
	double Radius = 0;
	bool IsJunction() const { return Ends >= 3; }
	/** Off-road legs may join terminals/bends, never junctions or straight panel seams. */
	bool IsAccessible() const { return Ends <= 2 && (Ends != 2 || (!bFloorOnly && Radius > .001)); }
};

struct FLane
{
	uint32 Road = 0;
	int32 From = INDEX_NONE, To = INDEX_NONE;
	FVector3d Start = FVector3d::ZeroVector, End = FVector3d::ZeroVector;
	double Length = 0;
	/** Across the road, metres right of the road's Start -> End axis. */
	double Offset = 0;
	/** Too short to wait on: reserved as a whole. */
	bool bShort = false;
	FVector3d Dir() const { return (End - Start).GetSafeNormal(); }
};

struct FLaneConnector
{
	int32 Node = INDEX_NONE;
	int32 From = INDEX_NONE, To = INDEX_NONE;
	TArray<FVector3d> Points;
	double Length = 0;
};

namespace LaneZones
{
	enum EKind : uint8 { Node = 1, Bay = 2, Lane = 3 };
	inline uint64 Make(EKind Kind, uint32 Id) { return uint64(Kind) << 32 | Id; }
	inline EKind KindOf(uint64 Zone) { return EKind(Zone >> 32); }
	inline uint32 IdOf(uint64 Zone) { return uint32(Zone & 0xffffffffu); }
}

enum class ERouteLeg : uint8
{
	/** From a vehicle standing on a road onto its lane. */
	Join,
	/** Off road, between a stop (or the vehicle) and a lane end at a node, or stop to stop. */
	Access,
	Lane,
	Connector,
};

struct FRouteLeg
{
	ERouteLeg Kind = ERouteLeg::Join;
	/** Lane legs: the lane, and how far along it the leg starts. */
	int32 Lane = INDEX_NONE;
	double LaneFrom = 0;
	/** Connector legs: the node crossed. */
	int32 Node = INDEX_NONE;
	TArray<FVector3d> Points;
	/** Distance along the leg at each point. */
	TArray<double> Cum;
	/** Distance along the route where the leg starts. */
	double StartS = 0;
	/** What must be reserved before entering it. */
	TArray<uint64, TInlineAllocator<2>> Zones;

	double Length() const { return Cum.Num() > 0 ? Cum.Last() : 0.0; }
	double EndS() const { return StartS + Length(); }
};

/** A planned route: legs end to end, measured by distance along it. */
struct STELLAR_API FRoute
{
	TArray<FRouteLeg> Legs;

	double Length() const { return Legs.Num() > 0 ? Legs.Last().EndS() : 0.0; }
	/** The leg holding distance S (clamped to the route). */
	int32 LegAt(double S) const;
	/** The point at distance S, and the direction of travel there. */
	FVector3d At(double S, FVector3d* OutDir = nullptr) const;
	/** Append a leg (sets its start and lengths). */
	void Add(FRouteLeg&& Leg);
	/** Every point in order (duplicates at the joins removed). */
	void Flatten(TArray<FVector3d>& Out) const;
};

class STELLAR_API FLaneGraph
{
public:
	/** Road ends closer than this are one node. */
	static constexpr double JoinTolerance = 1.0;
	/** Lanes shorter than this are reserved whole: a vehicle may not stop on them. */
	static constexpr double MinWaitingLane = CargoRobotTraffic::MinWaitingLane;
	static constexpr double JointRadius = 2.5;
	/** The smallest and largest junction radius. Between, it grows as the arms close up, so that a
	 * vehicle waiting at one arm's stop line is clear of traffic turning between the others. */
	static constexpr double JunctionRadius = 3.5;
	static constexpr double MaxJunctionRadius = 8.0;
	/** Conservative legacy junction reach, retained while the smaller body/gap permits denser lanes. */
	static constexpr double VehicleReach = 2.75;

	void Build(const FRoadSet& Roads);

	const TArray<FLaneNode>& Nodes() const { return NodeList; }
	const TArray<FLane>& Lanes() const { return LaneList; }
	const TArray<FLaneConnector>& Connectors() const { return ConnectorList; }
	/** Connectors leaving the end of a lane. */
	const TArray<int32>& ConnectorsFrom(int32 Lane) const { return Out[Lane]; }
	/** The node within JoinTolerance of P, or INDEX_NONE. */
	int32 NodeAt(const FVector3d& P) const;
	/** The lanes of a road. */
	TArray<int32> LanesOf(uint32 Road) const;

	/**
	 * The shortest drivable route from From to To. A vehicle standing on a road (and not leaving a
	 * stop) starts in the lane running its way (Heading; zero: either), otherwise it joins by an off-road leg of at most
	 * Reach to a lane starting at an accessible node. It leaves the lanes the same way near To, or
	 * goes straight there when To is within Reach. FromBay / ToBay (structure IDs, 0 for none) are
	 * the zones of the off-road legs at either end. False with a reason when there is no route.
	 */
	bool FindRoute(const FVector3d& From, const FVector3d& Heading, const FVector3d& To, double Reach, uint32 FromBay, uint32 ToBay,
		FRoute& OutRoute, FString& OutWhy) const;

private:
	FRoadSet Source;
	TArray<FLaneNode> NodeList;
	TArray<FLane> LaneList;
	TArray<FLaneConnector> ConnectorList;
	TArray<TArray<int32>> Out;
};
