#include "Game/Factory.h"
#include "Serialization/Archive.h"
#include "Misc/ScopeExit.h"

// ---- recipes ----

namespace
{
	FRecipe R(const TCHAR* Id, const TCHAR* Name, EStructureType Machine, double Seconds, TArray<TPair<EItemType, int32>> In,
			  TArray<TPair<EItemType, int32>> Out)
	{
		FRecipe Recipe;
		Recipe.Id = Id;
		Recipe.Name = Name;
		Recipe.Machine = Machine;
		Recipe.Seconds = Seconds;
		Recipe.In = MoveTemp(In);
		Recipe.Out = MoveTemp(Out);
		return Recipe;
	}

	TArray<FRecipe> BuildRecipes()
	{
		// The Godot refinery set. Crushers and assemblers join with their machines.
		using E = EItemType;
		const EStructureType Refinery = EStructureType::Refinery;
		return {
			R(TEXT("smelt.crushed_iron"), TEXT("Smelt crushed iron"), Refinery, 3, {{E::CrushedIron, 3}}, {{E::IronIngot, 1}}),
			R(TEXT("smelt.crushed_copper"), TEXT("Smelt crushed copper"), Refinery, 3, {{E::CrushedCopper, 3}}, {{E::CopperIngot, 1}}),
			R(TEXT("smelt.iron"), TEXT("Smelt iron"), Refinery, 4, {{E::IronOre, 3}}, {{E::IronIngot, 1}}),
			R(TEXT("smelt.copper"), TEXT("Smelt copper"), Refinery, 4, {{E::CopperOre, 3}}, {{E::CopperIngot, 1}}),
			R(TEXT("smelt.silicon"), TEXT("Refine silicon"), Refinery, 5, {{E::Quartz, 2}}, {{E::Silicon, 1}}),
		};
	}

	int32 Sum(const TArray<TPair<EItemType, int32>>& List)
	{
		int32 N = 0;
		for (const TPair<EItemType, int32>& P : List)
			N += P.Value;
		return N;
	}

	bool HasAll(const FInventory& Inv, const TArray<TPair<EItemType, int32>>& List)
	{
		for (const TPair<EItemType, int32>& P : List)
			if (Inv.Count(P.Key) < P.Value)
				return false;
		return true;
	}
} // namespace

const TArray<FRecipe>& Recipes::All()
{
	static const TArray<FRecipe> List = BuildRecipes();
	return List;
}

int32 Recipes::IndexOf(const FString& Id)
{
	const TArray<FRecipe>& List = All();
	for (int32 I = 0; I < List.Num(); I++)
		if (Id == List[I].Id)
			return I;
	return INDEX_NONE;
}

bool Recipes::Accepts(EStructureType Machine, EItemType Item)
{
	for (const FRecipe& Recipe : All())
		if (Recipe.Machine == Machine)
			for (const TPair<EItemType, int32>& P : Recipe.In)
				if (P.Key == Item)
					return true;
	return false;
}

// ---- nodes ----

int32 FFactoryNode::Holds() const
{
	int32 N = Input.Total() + Output.Total();
	if (Recipes::All().IsValidIndex(Running))
		N += Sum(Recipes::All()[Running].In);
	return N;
}

FFactoryNode FFactory::MakeNode(uint32 Id, EStructureType Type)
{
	FFactoryNode N;
	N.Id = Id;
	N.Type = Type;
	N.Input.Capacity = IsMachine(Type) ? MachineBufferCapacity : DepotCapacity;
	N.Output.Capacity = IsMachine(Type) ? MachineBufferCapacity : 0;
	return N;
}

// ---- ports and links ----

TArray<FPortSpec> FFactory::PortsOf(EStructureType Type)
{
	// Ports sit on the footprint's faces, 1 m above the structure's origin, so two structures
	// standing face to face on the same ground dock.
	switch (Type)
	{
	case EStructureType::Depot:
		return {{EPortKind::Storage, FVector3d(3, 0, 1), FVector3d(1, 0, 0)}};
	case EStructureType::Refinery:
		return {{EPortKind::Input, FVector3d(-4, 0, 1), FVector3d(-1, 0, 0)}, {EPortKind::Output, FVector3d(4, 0, 1), FVector3d(1, 0, 0)}};
	default:
		return {};
	}
}

const TCHAR* FFactory::StatusName(EMachineStatus Status)
{
	switch (Status)
	{
	case EMachineStatus::Working: return TEXT("working");
	case EMachineStatus::Starved: return TEXT("starved - nothing it can use is arriving");
	case EMachineStatus::Disconnected: return TEXT("no supply connected to its input");
	case EMachineStatus::Blocked: return TEXT("blocked - output full");
	default: return TEXT("idle");
	}
}

void FFactory::PortFrame(const FStructure& S, const FPortSpec& Port, FVector3d& OutPosition, FVector3d& OutNormal)
{
	const FVector3d Side = S.Up.Cross(S.Forward);
	OutPosition = S.Position + S.Forward * Port.Local.X + Side * Port.Local.Y + S.Up * Port.Local.Z;
	OutNormal = S.Forward * Port.Normal.X + Side * Port.Normal.Y + S.Up * Port.Normal.Z;
}

void FFactory::Sync(const FStructureSet& Structures)
{
	Items.RemoveAll([&](const FFactoryNode& N) {
		const FStructure* S = Structures.Find(N.Id);
		return S == nullptr || S->Type != N.Type;
	});
	RebuildIndex();
	for (const FStructure& S : Structures.All())
		if (HasNode(S.Type) && Find(S.Id) == nullptr)
			ById.Add(S.Id, Items.Add(MakeNode(S.Id, S.Type)));
	Relink(Structures);
}

void FFactory::RebuildIndex()
{
	ById.Reset();
	for (int32 I = 0; I < Items.Num(); I++)
		ById.Add(Items[I].Id, I);
}

void FFactory::Relink(const FStructureSet& Structures)
{
	LinkList.Reset();
	struct FPlaced
	{
		FPortRef Ref;
		EPortKind Kind;
		FVector3d Position, Normal, Up;
	};
	TArray<FPlaced> Ports;
	for (const FFactoryNode& N : Items)
		if (const FStructure* S = Structures.Find(N.Id))
		{
			const TArray<FPortSpec> Specs = PortsOf(S->Type);
			for (int32 I = 0; I < Specs.Num(); I++)
			{
				FPlaced P{{N.Id, uint8(I)}, Specs[I].Kind, FVector3d::ZeroVector, FVector3d::ZeroVector, S->Up};
				PortFrame(*S, Specs[I], P.Position, P.Normal);
				Ports.Add(P);
			}
		}
	auto Supplies = [](EPortKind K) { return K == EPortKind::Output || K == EPortKind::Storage; };
	auto Accepts = [](EPortKind K) { return K == EPortKind::Input || K == EPortKind::Storage; };
	// Docked ports are at most sqrt(DockAcross^2 + DockHeight^2) apart, under one cell: only the
	// 27 cells around a port can hold its partners. Partners are visited in port order, so links
	// come out in the same order as an all-pairs pass (the order Tick shares pull budget in).
	constexpr double Cell = 2.0;
	static_assert(DockAcross * DockAcross + DockHeight * DockHeight < Cell * Cell, "dock reach must fit in one cell");
	auto CellOf = [](const FVector3d& P)
	{
		auto Axis = [](double V) { return int32(FMath::FloorToDouble(FMath::Clamp(V / Cell, -1e9, 1e9))); };
		return FIntVector(Axis(P.X), Axis(P.Y), Axis(P.Z));
	};
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 I = 0; I < Ports.Num(); I++)
		Grid.FindOrAdd(CellOf(Ports[I].Position)).Add(I);
	TArray<int32> Partners;
	for (const FPlaced& A : Ports)
	{
		if (!Supplies(A.Kind))
			continue;
		Partners.Reset();
		const FIntVector C = CellOf(A.Position);
		for (int32 X = -1; X <= 1; X++)
			for (int32 Y = -1; Y <= 1; Y++)
				for (int32 Z = -1; Z <= 1; Z++)
					if (const TArray<int32>* In = Grid.Find(C + FIntVector(X, Y, Z)))
						Partners.Append(*In);
		Partners.Sort();
		for (int32 PartnerIndex : Partners)
		{
			const FPlaced& B = Ports[PartnerIndex];
			if (A.Ref.Structure == B.Ref.Structure || !Supplies(A.Kind) || !Accepts(B.Kind))
				continue;
			// Two depots side by side would only pass items back and forth.
			if (A.Kind == EPortKind::Storage && B.Kind == EPortKind::Storage)
				continue;
			const FVector3d D = B.Position - A.Position;
			const double Height = D.Dot(A.Up);
			const double Across = (D - A.Up * Height).Length();
			if (Across <= DockAcross && FMath::Abs(Height) <= DockHeight && A.Normal.Dot(B.Normal) <= -0.8)
				LinkList.Add({A.Ref, B.Ref});
		}
	}
}

FFactoryNode* FFactory::Find(uint32 Id)
{
	const int32* Index = ById.Find(Id);
	return Index != nullptr ? &Items[*Index] : nullptr;
}

const FFactoryNode* FFactory::Find(uint32 Id) const
{
	const int32* Index = ById.Find(Id);
	return Index != nullptr ? &Items[*Index] : nullptr;
}

bool FFactory::IsLinked(const FPortRef& From, const FPortRef& To) const
{
	return LinkList.ContainsByPredicate([&](const FPortLink& L) { return L.From == From && L.To == To; });
}

bool FFactory::HasSupply(uint32 Machine) const
{
	return LinkList.ContainsByPredicate([Machine](const FPortLink& L) { return L.To.Structure == Machine; });
}

// ---- transfers ----

FInventory* FFactory::PortInventory(const FPortRef& Port, EPortKind& OutKind)
{
	FFactoryNode* N = Find(Port.Structure);
	if (N == nullptr)
		return nullptr;
	const TArray<FPortSpec> Specs = PortsOf(N->Type);
	if (!Specs.IsValidIndex(Port.Index))
		return nullptr;
	OutKind = Specs[Port.Index].Kind;
	return OutKind == EPortKind::Output ? &N->Output : &N->Input;
}

int32 FFactory::MoveInto(FInventory& From, FFactoryNode& To, EPortKind ToKind, EItemType Item, int32 Amount)
{
	if (ToKind == EPortKind::Output || (ToKind == EPortKind::Input && !Recipes::Accepts(To.Type, Item)))
		return 0;
	const int32 Moved = To.Input.Add(Item, FMath::Min(Amount, From.Count(Item)));
	const int32 Taken = From.Remove(Item, Moved);
	check(Taken == Moved);
	return Moved;
}

int32 FFactory::Transfer(const FPortRef& From, const FPortRef& To, EItemType Item, int32 Amount)
{
	if (Amount <= 0 || !IsLinked(From, To))
		return 0;
	EPortKind FromKind, ToKind;
	FInventory* Source = PortInventory(From, FromKind);
	FFactoryNode* Target = Find(To.Structure);
	if (Source == nullptr || FromKind == EPortKind::Input || Target == nullptr || PortInventory(To, ToKind) == nullptr)
		return 0;
	return MoveInto(*Source, *Target, ToKind, Item, Amount);
}

int32 FFactory::Deliver(FInventory& Carrier, uint32 Target, EItemType Item, int32 Amount)
{
	FFactoryNode* N = Find(Target);
	if (N == nullptr || Amount <= 0)
		return 0;
	return MoveInto(Carrier, *N, IsMachine(N->Type) ? EPortKind::Input : EPortKind::Storage, Item, Amount);
}

int32 FFactory::Collect(uint32 Source, FInventory& Carrier, EItemType Item, int32 Amount)
{
	FFactoryNode* N = Find(Source);
	if (N == nullptr || Amount <= 0)
		return 0;
	FInventory& From = IsMachine(N->Type) ? N->Output : N->Input;
	const int32 Moved = Carrier.Add(Item, FMath::Min(Amount, From.Count(Item)));
	From.Remove(Item, Moved);
	return Moved;
}

// ---- simulation ----

void FFactory::Tick(double Dt)
{
	if (Dt <= 0)
		return;
	const TArray<FRecipe>& All = Recipes::All();

	// 1. Supply: each machine's input port pulls what its recipes use, two runs' worth at most,
	// from the ports linked to it, LinkRate items a second.
	for (FFactoryNode& N : Items)
		if (IsMachine(N.Type))
			N.PullBudget = FMath::Min(N.PullBudget + LinkRate * Dt, LinkRate);
	for (const FPortLink& L : LinkList)
	{
		FFactoryNode* To = Find(L.To.Structure);
		EPortKind FromKind, ToKind;
		FInventory* Source = PortInventory(L.From, FromKind);
		if (To == nullptr || Source == nullptr || !IsMachine(To->Type) || PortInventory(L.To, ToKind) == nullptr || ToKind != EPortKind::Input)
			continue;
		for (const FRecipe& Recipe : All)
		{
			if (Recipe.Machine != To->Type)
				continue;
			for (const TPair<EItemType, int32>& P : Recipe.In)
			{
				const int32 Budget = int32(To->PullBudget);
				const int32 Want = FMath::Min(Budget, P.Value * 2 - To->Input.Count(P.Key));
				if (Want > 0)
					To->PullBudget -= MoveInto(*Source, *To, EPortKind::Input, P.Key, Want);
			}
		}
	}

	// 2. Work.
	for (FFactoryNode& N : Items)
	{
		if (!IsMachine(N.Type))
		{
			N.Status = EMachineStatus::Idle;
			continue;
		}
		if (!All.IsValidIndex(N.Running))
		{
			N.Running = -1;
			for (int32 I = 0; I < All.Num(); I++)
				if (All[I].Machine == N.Type && HasAll(N.Input, All[I].In))
				{
					for (const TPair<EItemType, int32>& P : All[I].In)
						N.Input.Remove(P.Key, P.Value);
					N.Running = I;
					N.Progress = 0;
					break;
				}
		}
		if (N.Running < 0)
		{
			N.Status = HasSupply(N.Id) ? EMachineStatus::Starved : EMachineStatus::Disconnected;
			continue;
		}
		const FRecipe& Recipe = All[N.Running];
		N.Progress = FMath::Min(N.Progress + Dt, Recipe.Seconds);
		N.Status = EMachineStatus::Working;
		if (N.Progress < Recipe.Seconds)
			continue;
		if (N.Output.FreeSpace() < Sum(Recipe.Out))
		{
			N.Status = EMachineStatus::Blocked; // the finished run holds until there is room
			continue;
		}
		for (const TPair<EItemType, int32>& P : Recipe.Out)
			N.Output.Add(P.Key, P.Value);
		N.Running = -1;
		N.Progress = 0;
	}

	// 3. Delivery: output ports push to whatever is linked downstream.
	for (FFactoryNode& N : Items)
		if (IsMachine(N.Type))
			N.PushBudget = FMath::Min(N.PushBudget + LinkRate * Dt, LinkRate);
	for (const FPortLink& L : LinkList)
	{
		FFactoryNode* From = Find(L.From.Structure);
		FFactoryNode* To = Find(L.To.Structure);
		EPortKind FromKind, ToKind;
		if (From == nullptr || To == nullptr || PortInventory(L.From, FromKind) == nullptr || FromKind != EPortKind::Output ||
			PortInventory(L.To, ToKind) == nullptr)
			continue;
		TArray<EItemType> Kinds;
		From->Output.Contents().GetKeys(Kinds);
		for (EItemType Item : Kinds)
		{
			const int32 Budget = int32(From->PushBudget);
			if (Budget > 0)
				From->PushBudget -= MoveInto(From->Output, *To, ToKind, Item, Budget);
		}
	}
}

TArray<FString> FFactory::Describe(uint32 Id, const FStructureSet& Structures) const
{
	TArray<FString> Lines;
	const FFactoryNode* N = Find(Id);
	if (N == nullptr)
		return Lines;
	auto List = [](const FInventory& Inv)
	{
		if (Inv.Total() == 0)
			return FString(TEXT("empty"));
		TArray<FString> Parts;
		for (const TPair<EItemType, int32>& P : Inv.Contents())
			Parts.Add(FString::Printf(TEXT("%d %s"), P.Value, Items::NameOf(P.Key)));
		return FString::Join(Parts, TEXT(", "));
	};
	auto Name = [&](uint32 Other)
	{
		const FStructure* S = Structures.Find(Other);
		return FString::Printf(TEXT("%s #%u"), S != nullptr ? FStructureSet::NameOf(S->Type) : TEXT("?"), Other);
	};
	if (IsMachine(N->Type))
	{
		if (Recipes::All().IsValidIndex(N->Running))
		{
			const FRecipe& R = Recipes::All()[N->Running];
			Lines.Add(FString::Printf(TEXT("%s: %.0f%%%s"), R.Name, 100.0 * N->Progress / R.Seconds,
									  N->Status == EMachineStatus::Blocked ? TEXT(" - output full") : TEXT("")));
		}
		else
			Lines.Add(FString(TEXT("Status: ")) + StatusName(N->Status));
		Lines.Add(FString::Printf(TEXT("in  %d/%d: %s"), N->Input.Total(), N->Input.Capacity, *List(N->Input)));
		Lines.Add(FString::Printf(TEXT("out %d/%d: %s"), N->Output.Total(), N->Output.Capacity, *List(N->Output)));
	}
	else
		Lines.Add(FString::Printf(TEXT("stock %d/%d: %s"), N->Input.Total(), N->Input.Capacity, *List(N->Input)));
	for (const FPortLink& L : LinkList)
	{
		if (L.To.Structure == Id)
			Lines.Add(TEXT("fed by ") + Name(L.From.Structure));
		if (L.From.Structure == Id)
			Lines.Add(TEXT("feeds ") + Name(L.To.Structure));
	}
	if (IsMachine(N->Type) && !HasSupply(Id))
		Lines.Add(TEXT("input port open - dock a depot at the hopper, or carry ore in"));
	return Lines;
}

FInventory FFactory::Aggregate() const
{
	FInventory Sum;
	for (const FFactoryNode& N : Items)
		for (const FInventory* Inv : {&N.Input, &N.Output})
			for (const TPair<EItemType, int32>& P : Inv->Contents())
				Sum.Add(P.Key, P.Value);
	return Sum;
}

// ---- persistence ----

void FFactory::Serialize(FArchive& Ar)
{
	int32 Version = 1;
	int32 Num = Items.Num();
	Ar << Version << Num;
	ON_SCOPE_EXIT
	{
		if (Ar.IsLoading())
			RebuildIndex();
	};
	if (Ar.IsLoading())
	{
		if (Ar.IsError() || Version != 1 || Num < 0 || Num > 100000 || int64(Num) * 30 > Ar.TotalSize() - Ar.Tell())
		{
			Ar.SetError();
			return;
		}
		Items.Reset();
	}
	TSet<uint32> Ids;
	for (int32 I = 0; I < Num && !Ar.IsError(); I++)
	{
		FFactoryNode Loaded;
		FFactoryNode& N = Ar.IsLoading() ? Loaded : Items[I];
		uint8 Type = uint8(N.Type);
		// The run's recipe by its ID (stable when recipes are reordered), as bounded ASCII.
		FString Recipe = Recipes::All().IsValidIndex(N.Running) ? FString(Recipes::All()[N.Running].Id) : FString();
		uint8 Length = uint8(FMath::Min(Recipe.Len(), 64));
		Ar << N.Id << Type << Length;
		if (Ar.IsLoading())
		{
			Recipe.Reset();
			if (Length > 64 || Length > Ar.TotalSize() - Ar.Tell())
			{
				Ar.SetError();
				return;
			}
		}
		for (int32 C = 0; C < Length; C++)
		{
			uint8 Char = Ar.IsLoading() ? 0 : uint8(Recipe[C]);
			Ar << Char;
			if (Ar.IsLoading())
				Recipe.AppendChar(TCHAR(Char));
		}
		Ar << N.Progress;
		N.Input.Serialize(Ar);
		N.Output.Serialize(Ar);
		if (!Ar.IsLoading())
			continue;
		N.Type = EStructureType(Type);
		N.Running = Recipe.IsEmpty() ? -1 : Recipes::IndexOf(Recipe);
		const bool bMachine = Type < uint8(EStructureType::Count) && IsMachine(N.Type);
		if (Ar.IsError() || N.Id == 0 || Ids.Contains(N.Id) || Type >= uint8(EStructureType::Count) || !HasNode(N.Type) ||
			(!Recipe.IsEmpty() && (N.Running < 0 || Recipes::All()[N.Running].Machine != N.Type)) || !FMath::IsFinite(N.Progress) ||
			N.Progress < 0 || N.Progress > 3600 || N.Input.Capacity != (bMachine ? MachineBufferCapacity : DepotCapacity) ||
			N.Output.Capacity != (bMachine ? MachineBufferCapacity : 0) || N.Input.Total() > N.Input.Capacity ||
			(N.Output.Capacity > 0 ? N.Output.Total() > N.Output.Capacity : N.Output.Total() > 0))
		{
			Ar.SetError();
			return;
		}
		Ids.Add(N.Id);
		Items.Add(MoveTemp(Loaded));
	}
}

bool FFactory::MatchesStructures(const FStructureSet& Structures) const
{
	for (const FFactoryNode& N : Items)
	{
		const FStructure* S = Structures.Find(N.Id);
		if (S == nullptr || S->Type != N.Type)
			return false;
	}
	return true;
}
