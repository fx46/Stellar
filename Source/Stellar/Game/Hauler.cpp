#include "Game/Hauler.h"
#include "Game/Factory.h"
#include "Game/Roads.h"
#include "Game/Structures.h"
#include "Serialization/Archive.h"

namespace
{
	const TCHAR* TaskName(EHaulerTask T)
	{
		switch (T)
		{
		case EHaulerTask::ToSource: return TEXT("driving to load");
		case EHaulerTask::Loading: return TEXT("loading");
		case EHaulerTask::ToTarget: return TEXT("driving to unload");
		case EHaulerTask::Unloading: return TEXT("unloading");
		default: return TEXT("idle");
		}
	}

	bool IsDriving(const FHauler& H) { return H.Task == EHaulerTask::ToSource || H.Task == EHaulerTask::ToTarget; }

	bool Holds(const FHauler& H, uint64 Zone)
	{
		return H.Held.ContainsByPredicate([Zone](const TPair<uint64, double>& P) { return P.Key == Zone; });
	}

	/** Horizontal part of D at the local up of a point. */
	FVector3d Level(const FVector3d& D, const FVector3d& At)
	{
		const FVector3d U = At.GetSafeNormal();
		return D - U * D.Dot(U);
	}

	/** Whether two hauler footprints (FHaulerSet::Length by Width along their headings, grown by
	 * Margin) overlap: separating axes in the level plane at A. */
	bool Footprints(const FVector3d& PA, const FVector3d& HA, const FVector3d& PB, const FVector3d& HB, double Margin)
	{
		const FVector3d Up = PA.GetSafeNormal();
		const FVector3d FA = Level(HA, PA).GetSafeNormal(), FB = Level(HB, PA).GetSafeNormal();
		if (FA.IsNearlyZero() || FB.IsNearlyZero())
			return FVector3d::Dist(PA, PB) < FHaulerSet::Length + Margin;
		const FVector3d RA = Up.Cross(FA), RB = Up.Cross(FB);
		const double HL = FHaulerSet::Length * 0.5 + Margin * 0.5, HW = FHaulerSet::Width * .5 + Margin * 0.5;
		const FVector3d D = PB - PA;
		for (const FVector3d& Axis : {FA, RA, FB, RB})
			if (FMath::Abs(D.Dot(Axis)) > HL * (FMath::Abs(FA.Dot(Axis)) + FMath::Abs(FB.Dot(Axis))) + HW * (FMath::Abs(RA.Dot(Axis)) + FMath::Abs(RB.Dot(Axis))))
				return false;
		return true;
	}
}

FBuildCost FHaulerSet::Cost()
{
	// The Godot CargoHauler hull: core (3 ingots), two cargo pods and two wheel sets (2 each).
	return {{EItemType::IronIngot, 11}, {EItemType::Stone, 10}};
}

uint32 FHaulerSet::Add(uint32 Source, uint32 Target, const FVector3d& Position, int32 BodyId)
{
	FHauler H;
	H.Id = NextId++;
	H.BodyId = BodyId;
	H.Source = Source;
	H.Target = Target;
	H.Cargo = FInventory(Capacity);
	H.Position = Position;
	Items.Add(MoveTemp(H));
	return Items.Last().Id;
}

bool FHaulerSet::Remove(uint32 Id)
{
	return Items.RemoveAll([Id](const FHauler& H) { return H.Id == Id; }) > 0;
}

bool FCargoProgram::IsValid() const
{
	const bool Known = Item == AnyItem || Item <= 8 || (Item >= 10 && Item <= 16) || Item == 30 || Item == 31 || (Item >= 40 && Item <= 42);
	return Known && Batch >= 1 && Batch <= FHaulerSet::Capacity;
}

void FCargoProgram::Serialize(FArchive& Ar)
{
	Ar << Item << Batch << bWaitForBatch << bRepeat << bRunning;
	if (Ar.IsLoading() && !IsValid()) Ar.SetError();
}

bool FHaulerSet::Reassign(uint32 Id, uint32 Source, uint32 Target)
{
	FHauler* H = Find(Id);
	if (H == nullptr)
		return false;
	H->Source = Source;
	H->Target = Target;
	// Cargo is kept (nothing is lost): it goes to the new target first. Whatever the target
	// refuses stays aboard, reported by Unloading, until the hauler is reassigned again.
	H->Task = H->Cargo.Total() > 0 ? EHaulerTask::ToTarget : EHaulerTask::ToSource;
	H->Transfer = 0;
	H->Route.Legs.Reset();
	H->Along = 0;
	H->Velocity = 0;
	H->Held.Reset();
	H->RequestTime = -1;
	H->WaitingFor.Reset();
	H->StillTime = 0;
	H->Lane = INDEX_NONE;
	H->PathRevision = MAX_uint32;
	H->PathFor = EHaulerTask::Count;
	H->Blocked.Reset();
	H->bTrafficStatus = false;
	return true;
}

double FHaulerSet::Remaining(const FHauler& H)
{
	return H.Route.Legs.Num() == 0 ? TNumericLimits<double>::Max() : FMath::Max(0.0, H.Route.Length() - H.Along);
}

uint32 FHaulerSet::StopOf(const FHauler& H)
{
	switch (H.Task)
	{
	case EHaulerTask::ToSource:
	case EHaulerTask::Loading: return H.Source;
	case EHaulerTask::ToTarget:
	case EHaulerTask::Unloading: return H.Target;
	default: return 0;
	}
}

FHauler* FHaulerSet::Find(uint32 Id)
{
	return Items.FindByPredicate([Id](const FHauler& H) { return H.Id == Id; });
}

const FHauler* FHaulerSet::Find(uint32 Id) const
{
	return Items.FindByPredicate([Id](const FHauler& H) { return H.Id == Id; });
}

bool FHaulerSet::Accepts(const FStructure& Target, EItemType Item)
{
	if (!FFactory::HasNode(Target.Type))
		return false;
	return FFactory::IsMachine(Target.Type) ? Recipes::Accepts(Target.Type, Item) : true;
}

FVector3d FHaulerSet::StopFor(const FStructure& S, const FVector3d& Toward)
{
	const FVector3d Side = S.Up.Cross(S.Forward);
	const FVector3d Half = FStructureSet::HalfSize(S.Type);
	const double Hx = Half.X + StopMargin, Hy = Half.Y + StopMargin;
	const FVector3d Q = Toward - S.Position;
	double X = FMath::Clamp(Q.Dot(S.Forward), -Hx, Hx);
	double Y = FMath::Clamp(Q.Dot(Side), -Hy, Hy);
	// Toward inside the margin ring: push out to the nearest edge of it.
	if (FMath::Abs(X) < Hx && FMath::Abs(Y) < Hy)
	{
		if (Hx - FMath::Abs(X) < Hy - FMath::Abs(Y))
			X = X < 0 ? -Hx : Hx;
		else
			Y = Y < 0 ? -Hy : Hy;
	}
	// At ground level (the structure's origin stands on its plinth).
	return S.Position + S.Forward * X + Side * Y - S.Up * FStructureSet::Lift(S.Type);
}

bool FHaulerSet::FindPath(const FRoadSet& Roads, const FVector3d& From, const FVector3d& To, TArray<FVector3d>& OutPath, FString& OutWhy)
{
	FLaneGraph Graph;
	Graph.Build(Roads);
	FRoute Route;
	OutPath.Reset();
	if (!Graph.FindRoute(From, FVector3d::ZeroVector, To, AccessReach, 0, 0, Route, OutWhy))
		return false;
	Route.Flatten(OutPath);
	return true;
}

bool FHaulerSet::Goal(const FHauler& H, const FStructureSet& Structures, const FRoadSet& Roads, FVector3d& Out) const
{
	const bool bSource = H.Task == EHaulerTask::ToSource || H.Task == EHaulerTask::Loading;
	const FStructure* S = Structures.Find(bSource ? H.Source : H.Target);
	const FStructure* Other = Structures.Find(bSource ? H.Target : H.Source);
	if (S == nullptr)
		return false;
	// Stop on the side facing the road the hauler arrives by: the nearest road end within reach of
	// the footprint, or else the side facing the other end of the loop.
	const FVector3d Half = FStructureSet::HalfSize(S->Type);
	FVector3d End;
	FVector3d Toward = Other != nullptr ? Other->Position : H.Position;
	const double BayRadius=FMath::Sqrt(FMath::Square(Half.X+StopMargin)+FMath::Square(Half.Y+StopMargin));
	if (Roads.NearestEnd(S->Position, BayRadius + AccessReach, End))
		Toward = End;
	Out = StopFor(*S, Toward);
	return true;
}

int32 FHaulerSet::Boundary(const FHauler& H)
{
	const TArray<FRouteLeg>& Legs = H.Route.Legs;
	if (Legs.Num() == 0)
		return INDEX_NONE;
	for (int32 K = H.Route.LegAt(FMath::Max(0.0, H.Along - Length * 0.5)); K < Legs.Num(); K++)
		for (const uint64 Z : Legs[K].Zones)
			if (!Holds(H, Z))
				return K;
	return INDEX_NONE;
}

double FHaulerSet::HoldPoint(const FHauler& H, int32 B) const
{
	const TArray<FRouteLeg>& Legs = H.Route.Legs;
	// The front half a metre short of the unreserved leg.
	double Stop = Legs[B].StartS - Length * 0.5 - 0.5;
	// A busy stop: also clear of the hauler standing at it (it may stand across the road end),
	// but never so far back that its own rear stays in the junction behind.
	if (B == Legs.Num() - 1 && B > 0)
		for (const uint64 Z : Legs[B].Zones)
		{
			const uint32* Who = LaneZones::KindOf(Z) == LaneZones::Bay && !Holds(H, Z) ? Reserved.Find(Z) : nullptr;
			const FHauler* There = Who != nullptr ? Find(*Who) : nullptr;
			if (There == nullptr || IsDriving(*There))
				continue;
			const double Floor = Legs[B - 1].Kind == ERouteLeg::Lane ? FMath::Min(Stop, Legs[B - 1].StartS + Length * 0.5 + 0.5) : Stop;
			FVector3d Dir;
			while (Stop > Floor)
			{
				const FVector3d P = H.Route.At(Stop, &Dir);
				if (!Footprints(P, Level(Dir, P), There->Position, There->Heading, 0.5))
					break;
				Stop = FMath::Max(Floor, Stop - 0.5);
			}
		}
	return Stop;
}

uint32 FHaulerSet::HolderOf(uint64 Zone) const
{
	const uint32* Who = Reserved.Find(Zone);
	return Who != nullptr ? *Who : 0;
}

void FHaulerSet::Request(FHauler& H, const TMap<int32, TArray<FOccupant>>& OnLane)
{
	H.WaitingFor.Reset();
	H.WaitZone = 0;
	H.bWaitRoom = false;
	const int32 B = Boundary(H);
	if (B == INDEX_NONE)
	{
		H.RequestTime = -1;
		return;
	}
	const TArray<FRouteLeg>& Legs = H.Route.Legs;
	// Ask once it is within braking distance (plus a margin) of where it would have to stop.
	if (HoldPoint(H, B) - H.Along > H.Velocity * H.Velocity / (2 * Brake) + 2.5)
		return;
	// Reserve through: every zone up to the next lane it may wait on (or the end of the route).
	TArray<TPair<uint64, double>, TInlineAllocator<8>> Want;
	int32 RoomLane = INDEX_NONE;
	double RoomFrom = 0;
	for (int32 K = B; K < Legs.Num(); K++)
	{
		const FRouteLeg& Leg = Legs[K];
		if (Leg.Zones.Num() == 0)
		{
			if (Leg.Kind == ERouteLeg::Lane)
			{
				RoomLane = Leg.Lane;
				RoomFrom = Leg.LaneFrom;
				break;
			}
			continue;
		}
		for (const uint64 Z : Leg.Zones)
		{
			TPair<uint64, double>* Have = Want.FindByPredicate([Z](const TPair<uint64, double>& P) { return P.Key == Z; });
			if (Have != nullptr)
				Have->Value = FMath::Max(Have->Value, Leg.EndS());
			else
				Want.Add({Z, Leg.EndS()});
		}
	}
	bool bOk = true;
	for (const TPair<uint64, double>& W : Want)
		if (const uint32* Who = Reserved.Find(W.Key))
			if (*Who != H.Id)
			{
				bOk = false;
				H.WaitingFor.AddUnique(*Who);
				if (H.WaitZone == 0)
					H.WaitZone = W.Key;
			}
	// Room past the junction: the whole hauler plus its gap must fit at the lane's entry.
	if (RoomLane != INDEX_NONE)
		if (const TArray<FOccupant>* Occ = OnLane.Find(RoomLane))
			for (const FOccupant& O : *Occ)
				if (O.Id != H.Id && O.Front > RoomFrom && O.Rear < RoomFrom + Length + StandGap + 0.5)
				{
					bOk = false;
					H.bWaitRoom = H.WaitZone == 0;
					H.WaitingFor.AddUnique(O.Id);
				}
	if (!bOk)
	{
		if (H.RequestTime < 0)
			H.RequestTime = Clock;
		return;
	}
	for (const TPair<uint64, double>& W : Want)
	{
		TPair<uint64, double>* Have = H.Held.FindByPredicate([&W](const TPair<uint64, double>& P) { return P.Key == W.Key; });
		if (Have != nullptr)
			Have->Value = FMath::Max(Have->Value, W.Value);
		else
			H.Held.Add(W);
		Reserved.Add(W.Key, H.Id);
	}
	H.RequestTime = -1;
}

bool FHaulerSet::Drive(FHauler& H, double Dt, const TMap<int32, TArray<FOccupant>>& OnLane, const FStructureSet& Structures)
{
	const FRoute& R = H.Route;
	const TArray<FRouteLeg>& Legs = R.Legs;
	double Limit = R.Length();
	enum class ECause : uint8 { None, Zone, Leader } Cause = ECause::None;
	const int32 B = Boundary(H);
	if (B != INDEX_NONE)
	{
		const double Stop = HoldPoint(H, B);
		if (Stop < Limit)
		{
			Limit = Stop;
			Cause = ECause::Zone;
		}
	}
	// The hauler ahead in the same lane, within braking range: stop a standing gap behind its rear.
	H.Leader = 0;
	const double Front = H.Along + Length * 0.5;
	const double Range = Front + H.Velocity * H.Velocity / (2 * Brake) + StandGap + 12.0;
	for (int32 K = R.LegAt(FMath::Max(0.0, H.Along - Length * 0.5)); K < Legs.Num() && Legs[K].StartS <= Range; K++)
	{
		const FRouteLeg& Leg = Legs[K];
		const TArray<FOccupant>* Occ = Leg.Kind == ERouteLeg::Lane ? OnLane.Find(Leg.Lane) : nullptr;
		if (Occ == nullptr)
			continue;
		for (const FOccupant& O : *Occ)
		{
			if (O.Id == H.Id || O.Front <= Leg.LaneFrom || O.Front > Leg.LaneFrom + Leg.Length() + 1e-6)
				continue;
			const double TheirFront = Leg.StartS + (O.Front - Leg.LaneFrom);
			if (TheirFront <= Front + 1e-6)
				continue; // behind (or beside) it
			const double Stop = Leg.StartS + (O.Rear - Leg.LaneFrom) - StandGap - Length * 0.5;
			if (Stop < Limit)
			{
				Limit = Stop;
				Cause = ECause::Leader;
				H.Leader = O.Id;
			}
		}
	}
	// Top speed here: slower uphill by grade against the steepest ramp, more so loaded; slower turning.
	FVector3d Dir;
	const FVector3d P0 = R.At(H.Along, &Dir);
	const FVector3d Up = P0.GetSafeNormal();
	const double Rise = Dir.Dot(Up);
	const double Run = FMath::Sqrt(FMath::Max(1e-9, 1.0 - Rise * Rise));
	const double Grade = Rise / Run;
	const double Fill = double(H.Cargo.Total()) / Capacity;
	const double Climb = FMath::Clamp(Grade / Roads::MaxGrade, 0.0, 1.5);
	double Top = Speed * (1.0 - 0.45 * Climb * (0.4 + 0.6 * Fill)) * (Grade < -0.06 ? 0.85 : 1.0);
	const int32 Here = R.LegAt(H.Along);
	if (Here != INDEX_NONE && Legs[Here].Kind == ERouteLeg::Connector)
		Top = FMath::Min(Top, TurnSpeed);
	const double Room = FMath::Max(0.0, Limit - H.Along);
	const double V = FMath::Min3(H.Velocity + Accel * Dt, Top, FMath::Sqrt(2 * Brake * Room));
	H.Along += FMath::Min(V * Dt, Room);
	H.Velocity = Room - V * Dt < 1e-4 ? 0.0 : V;
	H.Position = R.At(H.Along, &Dir);
	const FVector3d Flat = Level(Dir, H.Position);
	if (!Flat.IsNearlyZero(1e-6))
		H.Heading = Flat.GetSafeNormal();
	// Release what its rear has left behind.
	const double Rear = H.Along - Length * 0.5;
	H.Held.RemoveAll([Rear](const TPair<uint64, double>& P) { return P.Value < Rear + 1e-6; });
	const int32 Now = R.LegAt(H.Along);
	H.Lane = Now != INDEX_NONE && Legs[Now].Kind == ERouteLeg::Lane ? Legs[Now].Lane : INDEX_NONE;
	H.LaneS = H.Lane != INDEX_NONE ? Legs[Now].LaneFrom + (H.Along - Legs[Now].StartS) : 0.0;

	const bool bArrived = H.Along >= R.Length() - 1e-4 && B == INDEX_NONE;
	// Why it stands still, when another hauler is the reason.
	if (!bArrived && H.Velocity < 0.05 && Cause != ECause::None)
	{
		if (Cause == ECause::Leader)
		{
			H.WaitingFor = {H.Leader};
			H.Blocked = FString::Printf(TEXT("following #%u"), H.Leader);
		}
		else if (H.WaitingFor.Num() > 0)
		{
			const uint32 Who = H.WaitingFor[0];
			const LaneZones::EKind Kind = LaneZones::KindOf(H.WaitZone);
			if (H.bWaitRoom)
				H.Blocked = FString::Printf(TEXT("waiting for room past the junction (#%u in the way)"), Who);
			else if (Kind == LaneZones::Bay)
			{
				const FStructure* S = Structures.Find(LaneZones::IdOf(H.WaitZone));
				H.Blocked = FString::Printf(TEXT("queued at %s #%u (#%u there)"), S != nullptr ? FStructureSet::NameOf(S->Type) : TEXT("stop"),
					LaneZones::IdOf(H.WaitZone), Who);
			}
			else if (Kind == LaneZones::Node && Graph.Nodes().IsValidIndex(int32(LaneZones::IdOf(H.WaitZone))) &&
					 !Graph.Nodes()[LaneZones::IdOf(H.WaitZone)].IsJunction())
				H.Blocked = FString::Printf(TEXT("waiting for #%u to clear the road end"), Who);
			else
				H.Blocked = FString::Printf(TEXT("waiting for junction (#%u crossing)"), Who);
		}
		else
			H.Blocked = TEXT("waiting for junction");
		H.bTrafficStatus = true;
		H.StillTime = H.WaitingFor.Num() > 0 ? H.StillTime + Dt : 0.0;
	}
	else
	{
		if (H.bTrafficStatus)
		{
			H.Blocked.Reset();
			H.bTrafficStatus = false;
		}
		H.StillTime = 0;
		if (Cause != ECause::Zone || H.Velocity > 0.05)
			H.WaitingFor.Reset();
	}
	return bArrived;
}

void FHaulerSet::Tick(double Dt, FFactory& Factory, const FStructureSet& Structures, const FRoadSet& Roads, uint32 RoadRevision)
{
	if (Dt <= 0)
		return;
	Clock += Dt;
	if (GraphRevision != RoadRevision)
	{
		FLaneGraph Previous=MoveTemp(Graph);
		Graph.Build(Roads);
		// Unrelated construction must not turn a robot around partway through a depot approach.
		// Keep geometrically unchanged routes and translate their transient graph indices.
		TArray<int32> Nodes,Lanes;
		for(const auto& Old:Previous.Nodes())
		{
			const int32 N=Graph.NodeAt(Old.Position);
			Nodes.Add(N!=INDEX_NONE&&Graph.Nodes()[N].Ends==Old.Ends&&FMath::IsNearlyEqual(Graph.Nodes()[N].Radius,Old.Radius,.001)?N:INDEX_NONE);
		}
		TMap<uint32,TArray<int32>> ByRoad;
		for(int32 I=0;I<Graph.Lanes().Num();++I)ByRoad.FindOrAdd(Graph.Lanes()[I].Road).Add(I);
		for(const auto& Old:Previous.Lanes())
		{
			int32 Match=INDEX_NONE;
			if(const auto* Candidates=ByRoad.Find(Old.Road))for(int32 I:*Candidates)
				if(Graph.Lanes()[I].Start.Equals(Old.Start,.001)&&Graph.Lanes()[I].End.Equals(Old.End,.001)){Match=I;break;}
			Lanes.Add(Match);
		}
		auto Zone=[&](uint64 Z)->uint64
		{
			const auto Kind=LaneZones::KindOf(Z);const int32 I=int32(LaneZones::IdOf(Z));
			if(Kind==LaneZones::Bay)return Z;
			const auto& Map=Kind==LaneZones::Node?Nodes:Lanes;
			return Map.IsValidIndex(I)&&Map[I]!=INDEX_NONE?LaneZones::Make(Kind,uint32(Map[I])):0;
		};
		for(auto& H:Items)
		{
			if(!IsDriving(H)||H.PathRevision!=GraphRevision||H.PathFor!=H.Task||H.Route.Legs.IsEmpty())continue;
			bool Valid=true;
			for(const auto& Leg:H.Route.Legs)
			{
				if(Leg.Kind==ERouteLeg::Lane)Valid&=Lanes.IsValidIndex(Leg.Lane)&&Lanes[Leg.Lane]!=INDEX_NONE;
				if(Leg.Kind==ERouteLeg::Connector)Valid&=Nodes.IsValidIndex(Leg.Node)&&Nodes[Leg.Node]!=INDEX_NONE;
				for(auto Z:Leg.Zones)Valid&=Zone(Z)!=0;
			}
			for(const auto& Held:H.Held)Valid&=Zone(Held.Key)!=0;
			if(!Valid)continue;
			for(auto& Leg:H.Route.Legs)
			{
				if(Leg.Kind==ERouteLeg::Lane)Leg.Lane=Lanes[Leg.Lane];
				if(Leg.Kind==ERouteLeg::Connector)Leg.Node=Nodes[Leg.Node];
				for(auto& Z:Leg.Zones)Z=Zone(Z);
			}
			for(auto& Held:H.Held)Held.Key=Zone(Held.Key);
			H.Lane=Lanes.IsValidIndex(H.Lane)?Lanes[H.Lane]:INDEX_NONE;
			H.PathRevision=RoadRevision;
		}
		GraphRevision = RoadRevision;
	}
	// 1. Routes for driving haulers whose roads or task changed. A replan drops every reservation
	// but the bay it stands in, which it frees once it has driven out of it.
	for (FHauler& H : Items)
	{
		const FStructure* Src = Structures.Find(H.Source);
		const FStructure* Tgt = Structures.Find(H.Target);
		if (!IsDriving(H) || Src == nullptr || Tgt == nullptr || (H.PathRevision == RoadRevision && H.PathFor == H.Task))
			continue;
		H.PathRevision = RoadRevision;
		H.PathFor = H.Task;
		uint32 Bay = 0;
		for (const TPair<uint64, double>& P : H.Held)
			if (LaneZones::KindOf(P.Key) == LaneZones::Bay)
				Bay = LaneZones::IdOf(P.Key);
		H.Held.RemoveAll([](const TPair<uint64, double>& P) { return LaneZones::KindOf(P.Key) != LaneZones::Bay; });
		H.Along = 0;
		H.RequestTime = -1;
		FVector3d G;
		FString Why;
		if (Goal(H, Structures, Roads, G) && Graph.FindRoute(H.Position, H.Heading, G, AccessReach, Bay, StopOf(H), H.Route, Why))
		{
			H.Blocked.Reset();
			H.bTrafficStatus = false;
			const uint64 Zone = LaneZones::Make(LaneZones::Bay, Bay);
			const bool bInFirst = H.Route.Legs[0].Zones.Contains(Zone);
			for (TPair<uint64, double>& P : H.Held)
				P.Value = bInFirst ? H.Route.Legs[0].EndS() : -1.0;
			H.Held.RemoveAll([](const TPair<uint64, double>& P) { return P.Value < 0; });
			// Restore/replan may begin inside a crossing, before any new route boundary.
			// Claim the physically occupied node before approaching haulers request it.
			for(int32 N=0;N<Graph.Nodes().Num();++N)
			{
				const auto& Node=Graph.Nodes()[N];
				const double Reach=Node.Radius+Length*.5-.1;
				if(!Node.IsJunction() || FVector3d::DistSquared(H.Position,Node.Position)>=Reach*Reach)continue;
				double Exit=0;
				while(Exit<H.Route.Length() && FVector3d::DistSquared(H.Route.At(Exit),Node.Position)<FMath::Square(Reach+.6)) Exit+=.5;
				H.Held.Add({LaneZones::Make(LaneZones::Node,uint32(N)),Exit});
			}

		}
		else
		{
			const FStructure* To = H.Task == EHaulerTask::ToSource ? Src : Tgt;
			H.Route.Legs.Reset();
			H.Velocity = 0;
			H.Lane = INDEX_NONE;
			H.Blocked = FString::Printf(TEXT("no route to %s #%u: %s"), FStructureSet::NameOf(To->Type), To->Id, *Why);
			H.bTrafficStatus = false;
		}
	}
	// 2. Who holds what. A hauler at work holds the bay of its stop.
	Reserved.Reset();
	for (FHauler& H : Items)
	{
		if (H.Task == EHaulerTask::Loading || H.Task == EHaulerTask::Unloading)
		{
			const uint64 Bay = LaneZones::Make(LaneZones::Bay, StopOf(H));
			if (!Holds(H, Bay))
				H.Held.Add({Bay, TNumericLimits<double>::Max()});
		}
		for (const TPair<uint64, double>& P : H.Held)
			if (!Reserved.Contains(P.Key))
				Reserved.Add(P.Key, H.Id);
	}
	// 3. Who is on which lane, in lane coordinates.
	TMap<int32, TArray<FOccupant>> OnLane;
	for (const FHauler& H : Items)
	{
		if (!IsDriving(H))
			continue;
		const double Rear = H.Along - Length * 0.5, Front = H.Along + Length * 0.5;
		for (const FRouteLeg& Leg : H.Route.Legs)
			if (Leg.Kind == ERouteLeg::Lane && Leg.EndS() > Rear && Leg.StartS < Front)
				OnLane.FindOrAdd(Leg.Lane).Add({H.Id, Leg.StartS<.001&&Leg.LaneFrom>0 ? FMath::Max(0.,Leg.LaneFrom+Rear-Leg.StartS) : Leg.LaneFrom + FMath::Max(Rear, Leg.StartS) - Leg.StartS,
													Leg.LaneFrom + FMath::Min(Front, Leg.EndS()) - Leg.StartS});
	}
	// 4. Reservations, first come first served, then by ID.
	TArray<int32> Order;
	for (int32 I = 0; I < Items.Num(); I++)
		if (IsDriving(Items[I]) && Items[I].Route.Legs.Num() > 0)
			Order.Add(I);
	Order.Sort([this](int32 A, int32 B) {
		const double TA = Items[A].RequestTime < 0 ? TNumericLimits<double>::Max() : Items[A].RequestTime;
		const double TB = Items[B].RequestTime < 0 ? TNumericLimits<double>::Max() : Items[B].RequestTime;
		return TA != TB ? TA < TB : Items[A].Id < Items[B].Id;
	});
	for (const int32 I : Order)
		Request(Items[I], OnLane);
	// 5. Drive, load and unload.
	for (FHauler& H : Items)
	{
		const FStructure* Src = Structures.Find(H.Source);
		const FStructure* Tgt = Structures.Find(H.Target);
		if (Src == nullptr || Tgt == nullptr || !FFactory::HasNode(Src->Type) || !FFactory::HasNode(Tgt->Type))
		{
			H.Blocked = Src == nullptr || !FFactory::HasNode(Src->Type) ? TEXT("its source is gone") : TEXT("its target is gone");
			H.bTrafficStatus = false;
			H.Velocity = 0;
			continue;
		}
		switch (H.Task)
		{
		case EHaulerTask::ToSource:
		case EHaulerTask::ToTarget:
		{
			if (H.Route.Legs.Num() == 0)
				break; // no route (pass 1 says why)
			if (Drive(H, Dt, OnLane, Structures))
			{
				// At the stop: keep only its bay.
				const uint64 Bay = LaneZones::Make(LaneZones::Bay, StopOf(H));
				H.Held.RemoveAll([Bay](const TPair<uint64, double>& P) { return P.Key != Bay; });
				for (TPair<uint64, double>& P : H.Held)
					P.Value = TNumericLimits<double>::Max();
				H.Task = H.Task == EHaulerTask::ToSource ? EHaulerTask::Loading : EHaulerTask::Unloading;
				H.Transfer = 0;
				H.Route.Legs.Reset();
				H.Along = 0;
				H.Velocity = 0;
				H.Lane = INDEX_NONE;
				H.Leader = 0;
				H.WaitingFor.Reset();
				H.PathFor = EHaulerTask::Count;
			}
			break;
		}
		case EHaulerTask::Loading:
		{
			if (!H.Program.bRunning)
			{
				// Pause at the source bay, never inside a junction. Finish any carried delivery first.
				if (H.Cargo.Total() > 0) H.Task = EHaulerTask::ToTarget;
				else H.Blocked = TEXT("waiting: program paused at source / R edit");
				H.Transfer = 0;
				break;
			}
			if (H.Cargo.Total() >= H.Program.Batch) { H.Task = EHaulerTask::ToTarget; H.Blocked.Reset(); break; }
			H.Transfer += Dt * TransferRate;
			const int32 Want = FMath::FloorToInt32(H.Transfer);
			if (Want <= 0)
				break;
			int32 Moved = 0;
			if (const FFactoryNode* N = Factory.Find(H.Source))
			{
				TArray<EItemType> Kinds;
				(FFactory::IsMachine(N->Type) ? N->Output : N->Input).Contents().GetKeys(Kinds);
				Kinds.Sort();
				for (EItemType Item : Kinds)
					if (Moved < Want && H.Program.Matches(Item) && Accepts(*Tgt, Item))
						Moved += Factory.Collect(H.Source, H.Cargo, Item, FMath::Min(Want - Moved, H.Program.Batch - H.Cargo.Total()));
			}
			H.Transfer = Moved == Want ? H.Transfer - Want : 0;
			if (H.Cargo.Total() >= H.Program.Batch || (!H.Program.bWaitForBatch && Moved == 0 && H.Cargo.Total() > 0))
			{
				H.Task = EHaulerTask::ToTarget;
				H.Blocked.Reset();
			}
			else if (Moved == 0)
				H.Blocked = FString::Printf(TEXT("waiting: nothing at %s #%u for %s #%u"), FStructureSet::NameOf(Src->Type), Src->Id,
					FStructureSet::NameOf(Tgt->Type), Tgt->Id);
			else
				H.Blocked.Reset();
			H.bTrafficStatus = false;
			break;
		}
		case EHaulerTask::Unloading:
		{
			H.Transfer += Dt * TransferRate;
			const int32 Want = FMath::FloorToInt32(H.Transfer);
			if (Want <= 0)
				break;
			int32 Moved = 0;
			TArray<EItemType> Kinds;
			H.Cargo.Contents().GetKeys(Kinds);
			Kinds.Sort();
			for (EItemType Item : Kinds)
				if (Moved < Want)
					Moved += Factory.Deliver(H.Cargo, H.Target, Item, Want - Moved);
			H.Transfer = Moved == Want ? H.Transfer - Want : 0;
			if (H.Cargo.Total() == 0)
			{
				H.Task = EHaulerTask::ToSource;
				H.Blocked.Reset();
				H.Trips++;
				if (!H.Program.bRepeat) H.Program.bRunning = false;
			}
			else if (Moved == 0)
				H.Blocked = FString::Printf(TEXT("waiting: %s #%u takes no more"), FStructureSet::NameOf(Tgt->Type), Tgt->Id);
			else
				H.Blocked.Reset();
			H.bTrafficStatus = false;
			break;
		}
		default:
			break;
		}
	}
	DetectDeadlocks();
}

void FHaulerSet::DetectDeadlocks()
{
	// Haulers stopped a while for another hauler; a loop among them is a deadlock. Those merely
	// queued behind a loop are stuck by it, and say so.
	Deadlocks.Reset();
	TMap<uint32, const FHauler*> Still;
	for (const FHauler& H : Items)
		if (IsDriving(H) && H.StillTime >= DeadlockDelay && H.WaitingFor.Num() > 0)
			Still.Add(H.Id, &H);
	if (Still.Num() == 0)
		return;
	auto InLoop = [&Still](uint32 Start)
	{
		TArray<uint32> Stack = Still[Start]->WaitingFor;
		TSet<uint32> Seen;
		while (Stack.Num() > 0)
		{
			const uint32 X = Stack.Pop(EAllowShrinking::No);
			if (X == Start)
				return true;
			const FHauler* const* Next = Still.Find(X);
			if (Next == nullptr || Seen.Contains(X))
				continue;
			Seen.Add(X);
			Stack.Append((*Next)->WaitingFor);
		}
		return false;
	};
	TSet<uint32> Looped;
	for (const TPair<uint32, const FHauler*>& P : Still)
		if (InLoop(P.Key))
			Looped.Add(P.Key);
	// Group the loops: haulers that wait on each other (both ways) are one loop.
	TSet<uint32> Placed;
	for (const uint32 Id : Looped)
	{
		if (Placed.Contains(Id))
			continue;
		TArray<uint32> Group = {Id};
		Placed.Add(Id);
		for (int32 I = 0; I < Group.Num(); I++)
			for (const uint32 Other : Looped)
				if (!Placed.Contains(Other) && (Still[Group[I]]->WaitingFor.Contains(Other) || Still[Other]->WaitingFor.Contains(Group[I])))
				{
					Group.Add(Other);
					Placed.Add(Other);
				}
		Group.Sort();
		Deadlocks.Add(Group);
	}
	for (FHauler& H : Items)
	{
		if (!Still.Contains(H.Id))
			continue;
		const TArray<uint32>* Mine = Deadlocks.FindByPredicate([&H](const TArray<uint32>& G) { return G.Contains(H.Id); });
		FString Ids;
		const TArray<uint32>& List = Mine != nullptr ? *Mine : H.WaitingFor;
		for (const uint32 Id : List)
			if (Id != H.Id)
				Ids += FString::Printf(TEXT("%s#%u"), Ids.IsEmpty() ? TEXT("") : TEXT(", "), Id);
		if (Mine != nullptr)
			H.Blocked = FString::Printf(TEXT("deadlocked: waiting in a loop with %s - remove or reassign one"), *Ids);
		else
		{
			bool bBehind = false;
			for (const uint32 W : H.WaitingFor)
				bBehind |= Looped.Contains(W) || (Still.Contains(W) && Still[W]->Blocked.StartsWith(TEXT("deadlocked")));
			if (!bBehind)
				continue;
			H.Blocked = FString::Printf(TEXT("stuck behind a deadlock (%s)"), *Ids);
		}
		H.bTrafficStatus = true;
	}
}

FInventory FHaulerSet::Aggregate() const
{
	FInventory Sum;
	for (const FHauler& H : Items)
		for (const TPair<EItemType, int32>& P : H.Cargo.Contents())
			Sum.Add(P.Key, P.Value);
	return Sum;
}

TArray<FString> FHaulerSet::Describe(uint32 Id, const FStructureSet& Structures) const
{
	TArray<FString> Lines;
	const FHauler* H = Find(Id);
	if (H == nullptr)
		return Lines;
	auto Name = [&Structures](uint32 S)
	{
		const FStructure* St = Structures.Find(S);
		return St != nullptr ? FString::Printf(TEXT("%s #%u"), FStructureSet::NameOf(St->Type), S) : FString::Printf(TEXT("#%u (gone)"), S);
	};
	Lines.Add(FString::Printf(TEXT("Cargo bot #%u: %s -> %s, %s"), H->Id, *Name(H->Source), *Name(H->Target), TaskName(H->Task)));
	FString Cargo;
	for (const TPair<EItemType, int32>& P : H->Cargo.Contents())
		Cargo += FString::Printf(TEXT("%s%d %s"), Cargo.IsEmpty() ? TEXT("") : TEXT(", "), P.Value, Items::NameOf(P.Key));
	Lines.Add(FString::Printf(TEXT("  cargo %d / %d%s%s, %d trips"), H->Cargo.Total(), Capacity, Cargo.IsEmpty() ? TEXT("") : TEXT(": "), *Cargo, H->Trips));
	Lines.Add(FString::Printf(TEXT("Program: %s / batch %d / %s / %s"),H->Program.Item==FCargoProgram::AnyItem?TEXT("any accepted item"):Items::NameOf(EItemType(H->Program.Item)),H->Program.Batch,
		H->Program.bWaitForBatch?TEXT("wait for batch"):TEXT("available load"),H->Program.bRepeat?TEXT("repeat"):TEXT("one delivery")));
	Lines.Add(TEXT("[R] edit robot program"));
	if (!H->Blocked.IsEmpty())
		Lines.Add(TEXT("  ") + H->Blocked);
	return Lines;
}

void FHaulerSet::Serialize(FArchive& Ar)
{
	int32 Version = 2;
	Ar << Version << NextId;
	int32 Num = Items.Num();
	Ar << Num;
	if (Ar.IsLoading())
	{
		if (Ar.IsError() || (Version < 1 || Version > 2) || NextId == 0 || Num < 0 || Num > 10000 || int64(Num) * 70 > Ar.TotalSize() - Ar.Tell())
		{
			Ar.SetError();
			return;
		}
		Items.Reset();
		Items.SetNum(Num);
	}
	TSet<uint32> Ids;
	for (FHauler& H : Items)
	{
		uint8 Task = uint8(H.Task);
		Ar << H.Id << H.BodyId << H.Source << H.Target << Task << H.Position << H.Heading << H.Transfer;
		H.Cargo.Serialize(Ar);
		if (Version >= 2) H.Program.Serialize(Ar);
		else if (Ar.IsLoading()) H.Program = FCargoProgram();
		if (Ar.IsLoading())
		{
			H.Task = EHaulerTask(Task);
			H.Cargo.Capacity = Capacity;
			if (Ar.IsError() || H.Id == 0 || H.Id >= NextId || Ids.Contains(H.Id) || H.BodyId != 0 || Task >= uint8(EHaulerTask::Count) ||
				H.Position.ContainsNaN() || H.Position.Length() > 1e12 || H.Heading.ContainsNaN() || !FMath::IsFinite(H.Transfer) ||
				H.Transfer < 0 || H.Transfer > 1e6 || H.Cargo.Total() > Capacity)
			{
				Ar.SetError();
				return;
			}
			for (const TPair<EItemType, int32>& P : H.Cargo.Contents())
				if (P.Value < 0)
				{
					Ar.SetError();
					return;
				}
			Ids.Add(H.Id);
			H.Route.Legs.Reset();
			H.Along = 0;
			H.Velocity = 0;
			H.Held.Reset();
			H.RequestTime = -1;
			H.WaitingFor.Reset();
			H.Lane = INDEX_NONE;
			H.bTrafficStatus = false;
			H.PathRevision = MAX_uint32;
			H.PathFor = EHaulerTask::Count;
			H.Blocked.Reset();
		}
	}
}
