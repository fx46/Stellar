#include "Game/Hauler.h"
#include "Game/Factory.h"
#include "Game/Roads.h"
#include "Game/Structures.h"
#include "Serialization/Archive.h"

namespace
{
	/** Road ends closer than this are one junction node. */
	constexpr double JoinTolerance = 1.0;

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

	/** Horizontal part of D at the local up of a point. */
	FVector3d Level(const FVector3d& D, const FVector3d& At)
	{
		const FVector3d U = At.GetSafeNormal();
		return D - U * D.Dot(U);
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
	H->Path.Reset();
	H->PathAt = 0;
	H->PathRevision = MAX_uint32;
	H->PathFor = EHaulerTask::Count;
	H->Blocked.Reset();
	H->Queued = 0;
	return true;
}

double FHaulerSet::Remaining(const FHauler& H)
{
	if (H.Path.Num() == 0)
		return TNumericLimits<double>::Max();
	double R = 0;
	FVector3d At = H.Position;
	for (int32 I = H.PathAt + 1; I < H.Path.Num(); I++)
	{
		R += FVector3d::Dist(At, H.Path[I]);
		At = H.Path[I];
	}
	return R;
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
	OutPath.Reset();
	// Nodes: 0 = From, 1 = To, then road junctions (ends within JoinTolerance merge).
	TArray<FVector3d> Nodes = {From, To};
	auto NodeOf = [&Nodes](const FVector3d& P)
	{
		for (int32 I = 2; I < Nodes.Num(); I++)
			if (FVector3d::Dist(Nodes[I], P) <= JoinTolerance)
				return I;
		return Nodes.Add(P);
	};
	struct FEdge
	{
		int32 To;
		double Length;
	};
	TArray<TArray<FEdge>> Out;
	auto Link = [&Out, &Nodes](int32 A, int32 B, double L)
	{
		if (Out.Num() < Nodes.Num())
			Out.SetNum(Nodes.Num());
		Out[A].Add({B, L});
	};
	for (const FRoad& R : Roads.All())
	{
		const int32 A = NodeOf(R.Start), B = NodeOf(R.End);
		Link(A, B, R.Length());
		if (!R.bOneWay)
			Link(B, A, R.Length());
	}
	Out.SetNum(Nodes.Num());
	// Joining the network: a road the point stands on (both its ends, or the end it leads to if
	// one-way), else road ends within AccessReach by a straight off-road leg.
	auto Join = [&](int32 Point, bool bOutgoing)
	{
		const FVector3d P = Nodes[Point];
		if (const FRoad* On = Roads.At(P, 0.5))
		{
			const int32 A = NodeOf(On->Start), B = NodeOf(On->End);
			Out.SetNum(Nodes.Num());
			const bool bToA = !On->bOneWay || !bOutgoing, bToB = !On->bOneWay || bOutgoing;
			if (bOutgoing)
			{
				if (bToA) Link(Point, A, FVector3d::Dist(P, Nodes[A]));
				if (bToB) Link(Point, B, FVector3d::Dist(P, Nodes[B]));
			}
			else
			{
				if (bToA) Link(A, Point, FVector3d::Dist(P, Nodes[A]));
				if (bToB) Link(B, Point, FVector3d::Dist(P, Nodes[B]));
			}
		}
		for (int32 I = 2; I < Nodes.Num(); I++)
		{
			const double D = FVector3d::Dist(P, Nodes[I]);
			if (D <= AccessReach)
				bOutgoing ? Link(Point, I, D) : Link(I, Point, D);
		}
	};
	Join(0, true);
	Join(1, false);
	if (FVector3d::Dist(From, To) <= AccessReach)
		Link(0, 1, FVector3d::Dist(From, To));
	Out.SetNum(Nodes.Num());

	// Dijkstra over a handful of nodes.
	TArray<double> Best;
	Best.Init(TNumericLimits<double>::Max(), Nodes.Num());
	TArray<int32> Prev;
	Prev.Init(INDEX_NONE, Nodes.Num());
	TArray<bool> Done;
	Done.Init(false, Nodes.Num());
	Best[0] = 0;
	for (;;)
	{
		int32 U = INDEX_NONE;
		for (int32 I = 0; I < Nodes.Num(); I++)
			if (!Done[I] && Best[I] < TNumericLimits<double>::Max() && (U == INDEX_NONE || Best[I] < Best[U]))
				U = I;
		if (U == INDEX_NONE || U == 1)
			break;
		Done[U] = true;
		for (const FEdge& E : Out[U])
			if (Best[U] + E.Length < Best[E.To])
			{
				Best[E.To] = Best[U] + E.Length;
				Prev[E.To] = U;
			}
	}
	if (Prev[1] == INDEX_NONE && FVector3d::Dist(From, To) > 1e-3)
	{
		OutWhy = Roads.All().Num() == 0 ? TEXT("no roads") : TEXT("no road connects it");
		return false;
	}
	for (int32 N = 1; N != INDEX_NONE; N = Prev[N])
		OutPath.Insert(Nodes[N], 0);
	if (OutPath[0] != From)
		OutPath.Insert(From, 0);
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
	if (Roads.NearestEnd(S->Position, FMath::Max(Half.X, Half.Y) + StopMargin + AccessReach, End))
		Toward = End;
	Out = StopFor(*S, Toward);
	return true;
}

void FHaulerSet::Drive(FHauler& H, double Dt, double HoldBack) const
{
	double Budget = Dt;
	const double Fill = double(H.Cargo.Total()) / Capacity;
	// Queueing: never closer than HoldBack to the end of the path.
	double Allowed = HoldBack > 0 ? Remaining(H) - HoldBack : TNumericLimits<double>::Max();
	while (Budget > 0 && H.PathAt < H.Path.Num() - 1 && Allowed > 1e-6)
	{
		const FVector3d A = H.Position, B = H.Path[H.PathAt + 1];
		const FVector3d D = B - A;
		const double Length = D.Length();
		if (Length < 1e-3)
		{
			H.PathAt++;
			continue;
		}
		// Slower uphill, by grade against the steepest ramp, more so loaded.
		const double Rise = B.Length() - A.Length();
		const double Run = Level(D, A).Length();
		const double Grade = Run > 1e-3 ? Rise / Run : 0.0;
		const double Climb = FMath::Clamp(Grade / Roads::MaxGrade, 0.0, 1.5);
		const double V = Speed * (1.0 - 0.45 * Climb * (0.4 + 0.6 * Fill)) * (Grade < -0.06 ? 0.85 : 1.0);
		const FVector3d Flat = Level(D, A);
		if (!Flat.IsNearlyZero())
			H.Heading = Flat.GetSafeNormal();
		const double Step = FMath::Min(V * Budget, Allowed);
		if (Step >= Length)
		{
			H.Position = B;
			H.PathAt++;
			Budget -= Length / V;
			Allowed -= Length;
		}
		else
		{
			H.Position = A + D / Length * Step;
			Budget = 0;
			Allowed -= Step;
		}
	}
}

void FHaulerSet::Tick(double Dt, FFactory& Factory, const FStructureSet& Structures, const FRoadSet& Roads, uint32 RoadRevision)
{
	if (Dt <= 0)
		return;
	// Pass 1: every driving hauler's path, so the queue below compares current distances.
	for (FHauler& H : Items)
	{
		const bool bDriving = H.Task == EHaulerTask::ToSource || H.Task == EHaulerTask::ToTarget;
		const FStructure* Src = Structures.Find(H.Source);
		const FStructure* Tgt = Structures.Find(H.Target);
		if (!bDriving || Src == nullptr || Tgt == nullptr || (H.PathRevision == RoadRevision && H.PathFor == H.Task))
			continue;
		FVector3d G;
		FString Why;
		H.PathRevision = RoadRevision;
		H.PathFor = H.Task;
		H.PathAt = 0;
		if (Goal(H, Structures, Roads, G) && FindPath(Roads, H.Position, G, H.Path, Why))
			H.Blocked.Reset();
		else
		{
			const FStructure* To = H.Task == EHaulerTask::ToSource ? Src : Tgt;
			H.Path.Reset();
			H.Blocked = FString::Printf(TEXT("no route to %s #%u: %s"), FStructureSet::NameOf(To->Type), To->Id, *Why);
		}
	}
	// Pass 2: one hauler at a stop at a time. Ahead of a driving hauler: whoever is loading or
	// unloading at its stop, and whoever drives to the same stop with less of the way left (ties by
	// ID), so arrivals queue back along the road in order.
	TArray<double> Left;
	Left.SetNum(Items.Num());
	for (int32 I = 0; I < Items.Num(); I++)
		Left[I] = Remaining(Items[I]);
	for (int32 I = 0; I < Items.Num(); I++)
	{
		FHauler& H = Items[I];
		H.Queued = 0;
		if (H.Task != EHaulerTask::ToSource && H.Task != EHaulerTask::ToTarget)
			continue;
		const uint32 Stop = StopOf(H);
		for (int32 J = 0; J < Items.Num(); J++)
		{
			const FHauler& X = Items[J];
			if (J == I || StopOf(X) != Stop)
				continue;
			const bool bWorking = X.Task == EHaulerTask::Loading || X.Task == EHaulerTask::Unloading;
			const bool bNearer = !bWorking && X.Path.Num() > 0 && (Left[J] < Left[I] || (Left[J] == Left[I] && X.Id < H.Id));
			if (bWorking || bNearer)
				H.Queued++;
		}
	}
	for (FHauler& H : Items)
	{
		const FStructure* Src = Structures.Find(H.Source);
		const FStructure* Tgt = Structures.Find(H.Target);
		if (Src == nullptr || Tgt == nullptr || !FFactory::HasNode(Src->Type) || !FFactory::HasNode(Tgt->Type))
		{
			H.Blocked = Src == nullptr || !FFactory::HasNode(Src->Type) ? TEXT("its source is gone") : TEXT("its target is gone");
			continue;
		}
		switch (H.Task)
		{
		case EHaulerTask::ToSource:
		case EHaulerTask::ToTarget:
		{
			if (H.Path.Num() == 0)
				break; // no route (pass 1 says why)
			const FStructure* To = H.Task == EHaulerTask::ToSource ? Src : Tgt;
			const double HoldBack = H.Queued * QueueGap;
			Drive(H, Dt, HoldBack);
			if (H.Queued > 0)
			{
				// Waiting its turn behind whoever is at the stop or nearer to it.
				if (Remaining(H) <= HoldBack + 0.05)
					H.Blocked = FString::Printf(TEXT("queued at %s #%u (%d ahead)"), FStructureSet::NameOf(To->Type), To->Id, H.Queued);
				break;
			}
			if (H.Blocked.StartsWith(TEXT("queued")))
				H.Blocked.Reset();
			if (H.PathAt >= H.Path.Num() - 1)
			{
				H.Task = H.Task == EHaulerTask::ToSource ? EHaulerTask::Loading : EHaulerTask::Unloading;
				H.Transfer = 0;
				H.Path.Reset();
				H.PathFor = EHaulerTask::Count;
			}
			break;
		}
		case EHaulerTask::Loading:
		{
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
					if (Moved < Want && Accepts(*Tgt, Item))
						Moved += Factory.Collect(H.Source, H.Cargo, Item, Want - Moved);
			}
			H.Transfer = Moved == Want ? H.Transfer - Want : 0;
			if (H.Cargo.IsFull() || (Moved == 0 && H.Cargo.Total() > 0))
			{
				H.Task = EHaulerTask::ToTarget;
				H.Blocked.Reset();
			}
			else if (Moved == 0)
				H.Blocked = FString::Printf(TEXT("waiting: nothing at %s #%u for %s #%u"), FStructureSet::NameOf(Src->Type), Src->Id,
					FStructureSet::NameOf(Tgt->Type), Tgt->Id);
			else
				H.Blocked.Reset();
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
			}
			else if (Moved == 0)
				H.Blocked = FString::Printf(TEXT("waiting: %s #%u takes no more"), FStructureSet::NameOf(Tgt->Type), Tgt->Id);
			else
				H.Blocked.Reset();
			break;
		}
		default:
			break;
		}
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
	Lines.Add(FString::Printf(TEXT("Hauler #%u: %s -> %s, %s"), H->Id, *Name(H->Source), *Name(H->Target), TaskName(H->Task)));
	FString Cargo;
	for (const TPair<EItemType, int32>& P : H->Cargo.Contents())
		Cargo += FString::Printf(TEXT("%s%d %s"), Cargo.IsEmpty() ? TEXT("") : TEXT(", "), P.Value, Items::NameOf(P.Key));
	Lines.Add(FString::Printf(TEXT("  cargo %d / %d%s%s, %d trips"), H->Cargo.Total(), Capacity, Cargo.IsEmpty() ? TEXT("") : TEXT(": "), *Cargo, H->Trips));
	if (!H->Blocked.IsEmpty())
		Lines.Add(TEXT("  ") + H->Blocked);
	return Lines;
}

void FHaulerSet::Serialize(FArchive& Ar)
{
	int32 Version = 1;
	Ar << Version << NextId;
	int32 Num = Items.Num();
	Ar << Num;
	if (Ar.IsLoading())
	{
		if (Ar.IsError() || Version != 1 || NextId == 0 || Num < 0 || Num > 10000 || int64(Num) * 70 > Ar.TotalSize() - Ar.Tell())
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
			H.Path.Reset();
			H.PathRevision = MAX_uint32;
			H.PathFor = EHaulerTask::Count;
			H.Blocked.Reset();
		}
	}
}
