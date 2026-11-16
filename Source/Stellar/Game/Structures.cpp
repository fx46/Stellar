#include "Game/Structures.h"
#include "Stellar.h"
#include "Game/StellarWorld.h"
#include "Game/Factory.h"
#include "Game/Construction.h"
#include "Game/FoundationPanels.h"
#include "Game/Ambience.h"
#include "Components/AudioComponent.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Serialization/Archive.h"
#include "Misc/ScopeExit.h"

using Stellar::UU;
namespace
{
	void Boxes(EStructureType Type, TFunctionRef<void(FVector3d, FVector3d)> Visit)
	{
		if (Type == EStructureType::FoundationPad)
			Visit(FVector3d(0, 0, -0.4), FVector3d(4, 4, 1));
		else if (Type == EStructureType::Depot)
		{
			Visit(FVector3d(0, 0, -0.2), FVector3d(3.2, 3.2, 0.5));
			Visit(FVector3d(0, 0, 2.3), FVector3d(3, 3, 2.1));
		}
		else if (Type == EStructureType::Beacon)
		{
			Visit(FVector3d(0, 0, 0.1), FVector3d(0.5, 0.5, 0.3));
			Visit(FVector3d(0, 0, 3.2), FVector3d(0.09, 0.09, 3));
			Visit(FVector3d(0, 0, 6.35), FVector3d(0.15));
		}
		else if (Type == EStructureType::Refinery)
		{
			Visit(FVector3d(0, 0, -0.2), FVector3d(4, 2.5, 0.5));		 // plinth, exactly the footprint
			Visit(FVector3d(-0.5, 0, 2.2), FVector3d(3, 2.2, 1.9));	 // furnace hall
			Visit(FVector3d(-1.5, 0.9, 4.6), FVector3d(0.6, 0.6, 2.5)); // stack
			Visit(FVector3d(-3.7, 0, 1.3), FVector3d(0.3, 1.2, 0.9));	 // input hopper (back)
			Visit(FVector3d(3.2, 0, 1.0), FVector3d(0.8, 1.0, 0.6));	 // output chute (front)
		}
	}
	FVector3d Local(const FStructure& S, const FVector3d& P)
	{
		const FVector3d Q = P - S.Position;
		return FVector3d(Q.Dot(S.Forward), Q.Dot(S.Up.Cross(S.Forward)), Q.Dot(S.Up));
	}
} // namespace

// ---- engine-free set ----

const TCHAR* FStructureSet::NameOf(EStructureType Type)
{
	switch (Type)
	{
	case EStructureType::FoundationPad: return TEXT("Foundation pad");
	case EStructureType::Depot: return TEXT("Depot");
	case EStructureType::Beacon: return TEXT("Survey beacon");
	case EStructureType::Refinery: return TEXT("Refinery");
	default: return TEXT("?");
	}
}

FVector3d FStructureSet::HalfSize(EStructureType Type)
{
	switch (Type)
	{
	case EStructureType::FoundationPad: return FVector3d(4, 4, 0.6);
	case EStructureType::Depot: return FVector3d(3, 3, 4.2);
	case EStructureType::Beacon: return FVector3d(0.5, 0.5, 6.5);
	case EStructureType::Refinery: return FVector3d(4, 2.5, 3.6);
	default: return FVector3d(1, 1, 1);
	}
}

double FStructureSet::Lift(EStructureType Type)
{
	return Type == EStructureType::Depot || Type == EStructureType::Refinery ? 0.7 : 0.0;
}

uint32 FStructureSet::Add(EStructureType Type, const FVector3d& Position, const FVector3d& Up, const FVector3d& Forward, int32 BodyId)
{
	FStructure S;
	S.Id = NextId++;
	if (Type == EStructureType::Beacon)
		S.Name = FString::Printf(TEXT("Survey %u"), S.Id);
	S.Type = Type;
	S.BodyId = BodyId;
	S.Position = Position;
	S.Up = Up.GetSafeNormal();
	S.Forward = (Forward - S.Up * Forward.Dot(S.Up)).GetSafeNormal();
	IndexAdd(Items.Add(S));
	++GeometryRevision;
	return S.Id;
}

bool FStructureSet::Remove(uint32 Id)
{
	const int32* Index = ById.Find(Id);
	if (Index == nullptr)
		return false;
	// Keeps insertion order (At and the factory's link order depend on it); removal is rare, so
	// the index is simply rebuilt.
	Items.RemoveAt(*Index);
	RebuildIndex();
	++GeometryRevision;
	return true;
}

bool FStructureSet::Relocate(uint32 Id, const FVector3d& Position, const FVector3d& Up, const FVector3d& Forward)
{
	const int32* Found = ById.Find(Id);
	if (Found == nullptr)
		return false;
	const int32 Index = *Found;
	FStructure& S = Items[Index];
	const FIntVector OldCell = CellOf(S.Position);
	if (TArray<int32>* Old = Cells.Find(OldCell))
	{
		Old->RemoveSingleSwap(Index);
		if (Old->Num() == 0)
			Cells.Remove(OldCell);
	}
	S.Position = Position;
	S.Up = Up.GetSafeNormal();
	S.Forward = (Forward - S.Up * Forward.Dot(S.Up)).GetSafeNormal();
	Cells.FindOrAdd(CellOf(S.Position)).Add(Index);
	++GeometryRevision;
	return true;
}

const FStructure* FStructureSet::Find(uint32 Id) const
{
	const int32* Index = ById.Find(Id);
	return Index != nullptr ? &Items[*Index] : nullptr;
}

// ---- the index ----

double FStructureSet::MaxReach()
{
	static const double Reach = []
	{
		double R = 0;
		for (int32 T = 0; T < int32(EStructureType::Count); T++)
		{
			const EStructureType Type = EStructureType(T);
			Boxes(Type, [&R](FVector3d C, FVector3d H) { R = FMath::Max(R, (C.GetAbs() + H).Length()); });
			const FVector3d Half = HalfSize(Type);
			R = FMath::Max(R, FVector3d(Half.X, Half.Y, FMath::Max(1.0, Half.Z * 2)).Length());
		}
		return R;
	}();
	return Reach;
}

FIntVector FStructureSet::CellOf(const FVector3d& P)
{
	// Clamped so absurd (but valid) positions cannot overflow; clamping is monotonic, so box
	// queries still find everything inside them.
	auto Axis = [](double V) { return int32(FMath::FloorToDouble(FMath::Clamp(V / CellSize, -1e9, 1e9))); };
	return FIntVector(Axis(P.X), Axis(P.Y), Axis(P.Z));
}

void FStructureSet::IndexAdd(int32 Index)
{
	ById.Add(Items[Index].Id, Index);
	Cells.FindOrAdd(CellOf(Items[Index].Position)).Add(Index);
}

void FStructureSet::RebuildIndex()
{
	ById.Reset();
	Cells.Reset();
	for (int32 I = 0; I < Items.Num(); I++)
		IndexAdd(I);
}

void FStructureSet::Near(const FVector3d& Center, double Radius, TArray<int32>& Out) const
{
	Out.Reset();
	if (!bSpatialIndex)
	{
		for (int32 I = 0; I < Items.Num(); I++)
			Out.Add(I);
		return;
	}
	auto Inside = [&](int32 I)
	{
		const FVector3d D = (Items[I].Position - Center).GetAbs();
		return D.X <= Radius && D.Y <= Radius && D.Z <= Radius;
	};
	const FIntVector Lo = CellOf(Center - FVector3d(Radius)), Hi = CellOf(Center + FVector3d(Radius));
	// Counted in doubles: a huge radius spans ~2e9 cells per axis, whose cube overflows an int64.
	const double Span = (double(Hi.X) - Lo.X + 1) * (double(Hi.Y) - Lo.Y + 1) * (double(Hi.Z) - Lo.Z + 1);
	if (!FMath::IsFinite(Radius) || Span > double(Cells.Num() + 27))
	{
		// A query wider than the occupied cells (a long ray, a far limit): scan the list.
		for (int32 I = 0; I < Items.Num(); I++)
			if (Inside(I))
				Out.Add(I);
		return;
	}
	for (int32 X = Lo.X; X <= Hi.X; X++)
		for (int32 Y = Lo.Y; Y <= Hi.Y; Y++)
			for (int32 Z = Lo.Z; Z <= Hi.Z; Z++)
				if (const TArray<int32>* Cell = Cells.Find(FIntVector(X, Y, Z)))
					for (int32 I : *Cell)
						if (Inside(I))
							Out.Add(I);
	Out.Sort();
}

void FStructureSet::ForEachNear(const FVector3d& Center, double Radius, TFunctionRef<void(const FStructure&)> Visit) const
{
	TArray<int32> Indices;
	Near(Center, Radius, Indices);
	for (int32 I : Indices)
		Visit(Items[I]);
}

const FStructure* FStructureSet::Nearest(EStructureType Type, const FVector3d& P, double Radius) const
{
	const FStructure* Best = nullptr;
	double Closest = Radius;
	ForEachNear(P, Radius, [&](const FStructure& S)
	{
		const double D = FVector3d::Dist(S.Position, P);
		if (S.Type == Type && D < Closest)
		{
			Best = &S;
			Closest = D;
		}
	});
	return Best;
}

const FStructure* FStructureSet::At(const FVector3d& P, double Margin) const
{
	TArray<int32> Candidates;
	Near(P, MaxReach() + 2 * FMath::Max(0.0, Margin) + 0.1, Candidates);
	for (int32 Index : Candidates)
	{
		const FStructure& S = Items[Index];
		const FVector3d Half = HalfSize(S.Type);
		const FVector3d Q = P - S.Position;
		const FVector3d Side = S.Up.Cross(S.Forward);
		const double H = Q.Dot(S.Up);
		if (FMath::Abs(Q.Dot(S.Forward)) <= Half.X + Margin && FMath::Abs(Q.Dot(Side)) <= Half.Y + Margin && H >= -1.0 - Margin && H <= Half.Z * 2 + Margin)
			return &S;
	}
	return nullptr;
}

bool FStructureSet::RenameBeacon(uint32 Id, const FString& Name)
{
	const int32* Index = ById.Find(Id);
	FStructure* S = Index != nullptr ? &Items[*Index] : nullptr;
	FString Clean = Name.TrimStartAndEnd().Left(64);
	for (TCHAR& C : Clean)
		if (C < 32)
			C = TEXT(' ');
	if (S == nullptr || S->Type != EStructureType::Beacon || Clean.IsEmpty())
		return false;
	S->Name = Clean;
	return true;
}

double FStructureSet::Distance(const FVector3d& P, double Limit) const
{
	double Best = Limit;
	// Nothing further than Limit + 12 m passes the skip below, so look no further than that.
	TArray<int32> Candidates;
	Near(P, FMath::Max(0.0, Limit) + 12, Candidates);
	for (int32 Index : Candidates)
	{
		const FStructure& S = Items[Index];
		if (FVector3d::Dist(P, S.Position) > FMath::Max(0.0, Best) + 12)
			continue;
		const FVector3d L = Local(S, P);
		Boxes(S.Type,
			  [&](FVector3d C, FVector3d H)
			  {
				  const FVector3d Q = (L - C).GetAbs() - H;
				  const FVector3d Outside(FMath::Max(0.0, Q.X), FMath::Max(0.0, Q.Y), FMath::Max(0.0, Q.Z));
				  Best = FMath::Min(Best, Outside.Length() + FMath::Min(0.0, FMath::Max3(Q.X, Q.Y, Q.Z)));
			  });
	}
	return Best;
}

bool FStructureSet::Trace(const FVector3d& From, const FVector3d& Dir, double Reach, FVector3d& Hit) const
{
	double Best = Reach;
	bool bHit = false;
	// Structures whose solids could meet the segment: origins within MaxReach of its bounding box.
	const FVector3d HalfSpan = (Dir * (Reach * 0.5)).GetAbs();
	TArray<int32> Candidates;
	Near(From + Dir * (Reach * 0.5), HalfSpan.GetMax() + MaxReach() + 0.1, Candidates);
	for (int32 Index : Candidates)
	{
		const FStructure& S = Items[Index];
		const FVector3d O = Local(S, From);
		const FVector3d D(Dir.Dot(S.Forward), Dir.Dot(S.Up.Cross(S.Forward)), Dir.Dot(S.Up));
		Boxes(S.Type,
			  [&](FVector3d C, FVector3d H)
			  {
				  double Lo = 0, Hi = Best;
				  for (int32 A = 0; A < 3; ++A)
				  {
					  if (FMath::Abs(D[A]) < 1e-12)
					  {
						  if (FMath::Abs(O[A] - C[A]) > H[A])
							  return;
					  }
					  else
					  {
						  double T0 = (C[A] - H[A] - O[A]) / D[A], T1 = (C[A] + H[A] - O[A]) / D[A];
						  if (T0 > T1)
							  Swap(T0, T1);
						  Lo = FMath::Max(Lo, T0);
						  Hi = FMath::Min(Hi, T1);
						  if (Lo > Hi)
							  return;
					  }
				  }
				  Best = Lo;
				  bHit = true;
			  });
	}
	if (bHit)
		Hit = From + Dir * Best;
	return bHit;
}

bool FStructureSet::Overlaps(EStructureType Type, const FVector3d& Position, const FVector3d& Forward) const
{
	// SAT on the four footprint axes. Touching edges are allowed for tiled foundations.
	const FVector3d Up = Position.GetSafeNormal(), Side = Up.Cross(Forward).GetSafeNormal(), Half = HalfSize(Type);
	// Footprints can only interpenetrate when their origins are within both reaches on every axis;
	// four reaches is a generous bound.
	TArray<int32> Candidates;
	Near(Position, 4 * MaxReach(), Candidates);
	for (int32 Index : Candidates)
	{
		const FStructure& S = Items[Index];
		const FVector3d H = HalfSize(S.Type), OtherSide = S.Up.Cross(S.Forward), Delta = S.Position - Position;
		double MinA = 1e30, MaxA = -1e30, MinB = 1e30, MaxB = -1e30;
		Boxes(Type,
			  [&](FVector3d C, FVector3d B)
			  {
				  MinA = FMath::Min(MinA, C.Z - B.Z);
				  MaxA = FMath::Max(MaxA, C.Z + B.Z);
			  });
		Boxes(S.Type,
			  [&](FVector3d C, FVector3d B)
			  {
				  MinB = FMath::Min(MinB, C.Z - B.Z);
				  MaxB = FMath::Max(MaxB, C.Z + B.Z);
			  });
		const double Height = Delta.Dot(Up);
		if (MaxA <= Height + MinB + 0.02 || Height + MaxB <= MinA + 0.02)
			continue;
		bool bSeparated = false;
		const FVector3d Axes[] = {Forward, Side, S.Forward, OtherSide};
		for (const FVector3d& Axis : Axes)
		{
			const double A = Half.X * FMath::Abs(Forward.Dot(Axis)) + Half.Y * FMath::Abs(Side.Dot(Axis));
			const double B = H.X * FMath::Abs(S.Forward.Dot(Axis)) + H.Y * FMath::Abs(OtherSide.Dot(Axis));
			if (FMath::Abs(Delta.Dot(Axis)) >= A + B - 0.02)
			{
				bSeparated = true;
				break;
			}
		}
		if (!bSeparated)
			return true;
	}
	return false;
}

void FStructureSet::Serialize(FArchive& Ar)
{
	ON_SCOPE_EXIT
	{
		if (Ar.IsLoading())
		{
			RebuildIndex();
			++GeometryRevision;
		}
	};
	int32 Version = 2;
	Ar << Version << NextId;
	int32 Num = Items.Num();
	Ar << Num;
	if (Ar.IsLoading())
	{
		if (Ar.IsError() || Version < 1 || Version > 2 || NextId == 0 || Num < 0 || Num > 100000 || int64(Num) * 81 > Ar.TotalSize() - Ar.Tell())
		{
			Ar.SetError();
			return;
		}
		Items.SetNum(Num);
	}
	TSet<uint32> Ids;
	for (FStructure& S : Items)
	{
		uint8 Type = uint8(S.Type);
		Ar << S.Id << Type << S.BodyId << S.Position << S.Up << S.Forward;
		S.Type = EStructureType(Type);
		if (Version >= 2)
		{
			int32 Length = S.Name.Len();
			Ar << Length;
			if (Ar.IsLoading() && (Ar.IsError() || Length < 0 || Length > 64 || int64(Length) * 2 > Ar.TotalSize() - Ar.Tell()))
			{
				Ar.SetError();
				return;
			}
			if (Ar.IsLoading())
				S.Name.Reset();
			for (int32 I = 0; I < Length; ++I)
			{
				uint16 C = Ar.IsLoading() ? 0 : uint16(S.Name[I]);
				Ar << C;
				if (Ar.IsLoading())
				{
					if (C < 32)
					{
						Ar.SetError();
						return;
					}
					S.Name.AppendChar(TCHAR(C));
				}
			}
		}
		else if (S.Type == EStructureType::Beacon)
			S.Name = FString::Printf(TEXT("Survey %u"), S.Id);
		if (Ar.IsLoading())
		{
			if (Ar.IsError() || S.Id == 0 || S.Id >= NextId || Ids.Contains(S.Id) || Type >= uint8(EStructureType::Count) || S.BodyId != 0 ||
				S.Position.ContainsNaN() || S.Position.Length() > 1e12 || S.Up.ContainsNaN() || S.Forward.ContainsNaN() ||
				!FMath::IsNearlyEqual(S.Up.SizeSquared(), 1.0, 1e-5) || !FMath::IsNearlyEqual(S.Forward.SizeSquared(), 1.0, 1e-5) ||
				FMath::Abs(S.Up.Dot(S.Forward)) > 1e-5)
			{
				Ar.SetError();
				return;
			}
			Ids.Add(S.Id);
		}
	}
}

// ---- actor ----

AStructuresActor::AStructuresActor()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Factory = MakeShared<FFactory>();
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;
}

void AStructuresActor::Setup(AStellarWorld* InWorld, APlanetTerrainActor* InTerrain)
{
	Planet = InWorld;
	Terrain = InTerrain;
	RobotBody = LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Visual/Meshes/SM_Robot_CargoBody.SM_Robot_CargoBody"));
	Cube = LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Visual/Meshes/SM_BevelBox.SM_BevelBox"));
 if (!Cube) Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto Lin = [](uint8 R, uint8 G, uint8 B) { return FLinearColor::FromSRGBColor(FColor(R, G, B)); };
	// Brutalist kit: restrained concrete, one yellow safety accent, small lights.
	Concrete = Planet->SolidMaterial(Lin(150, 147, 140), 0.92f);
	ConcreteDark = Planet->SolidMaterial(Lin(98, 97, 94), 0.95f);
	Accent = Planet->SolidMaterial(Lin(214, 162, 34), 0.6f, 0.1f);
	Steel = Planet->SolidMaterial(Lin(80, 82, 84), 0.45f, 0.8f);
	Lamp = Planet->SolidMaterial(Lin(255, 220, 160), 0.5f, 0.f, 60.f);
	GhostValid = Planet->GhostMaterial(FLinearColor(0.2f, 0.9f, 0.4f));
	GhostInvalid = Planet->GhostMaterial(FLinearColor(1.f, 0.25f, 0.2f));
	Selected = Planet->GhostMaterial(FLinearColor(0.3f, 0.7f, 1.f));
	// Machine status lights: green working, amber starved or blocked, red with no supply connected.
	LampWorking = Planet->SolidMaterial(Lin(90, 255, 120), 0.5f, 0.f, 40.f);
	LampStarved = Planet->SolidMaterial(Lin(255, 170, 40), 0.5f, 0.f, 40.f);
	LampDisconnected = Planet->SolidMaterial(Lin(255, 50, 30), 0.5f, 0.f, 40.f);
	// Navigation foundations: dusty deck panels and small muted registration tabs, without road paint.
	RoadSurface=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/MI_Workshop_Floor.MI_Workshop_Floor"));
	if(!RoadSurface)RoadSurface=Planet->SolidMaterial(Lin(115,111,100),.86f);
	Rubber=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/MI_Workshop_Rubber.MI_Workshop_Rubber"));
	if(!Rubber)Rubber=ConcreteDark;
	RoadMarking = Planet->SolidMaterial(Lin(91, 146, 149), 0.72f);
}

UStaticMeshComponent* AStructuresActor::Box(USceneComponent* Parent, UMaterialInterface* M, const FVector& Center, const FVector& Size)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Cube);
	C->SetMaterial(0, M);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetupAttachment(Parent);
	C->SetRelativeLocation(Center * UU);
	C->SetRelativeScale3D(Size);
	C->RegisterComponent();
	return C;
}

void AStructuresActor::Describe(EStructureType Type, TArray<FBoxSpec>& Out) const
{
	Out.Reset();
	auto Add = [&Out](UMaterialInterface* M, const FVector& Center, const FVector& Size, bool bLamp = false) { Out.Add({M, Center, Size, bLamp}); };
	// Local frame: X forward, Y right, Z up (metres), origin at the ground. The cube is 1 m.
	switch (Type)
	{
	case EStructureType::FoundationPad:
		Add(Concrete, FVector(0, 0, -0.4), FVector(8, 8, 2.0)); // sunk into the ground
		for (int32 I = 0; I < 4; I++)
		{
			const bool bAlongX = I < 2;
			const double S = (I % 2 == 0 ? 1 : -1) * 3.85;
			Add(Accent, bAlongX ? FVector(0, S, 0.61) : FVector(S, 0, 0.61), bAlongX ? FVector(7.6, 0.18, 0.02) : FVector(0.18, 7.6, 0.02));
		}
		break;
	case EStructureType::Depot:
		Add(ConcreteDark, FVector(0, 0, -0.42), FVector(6.4, 6.4, 1.44));
		Add(Concrete, FVector(0, 0, 2.3), FVector(6, 6, 4.2));
		Add(Steel, FVector(3.02, 0, 1.6), FVector(0.06, 3.2, 3.0)); // the loading door
		Add(Accent, FVector(0, 0, 3.6), FVector(6.04, 6.04, 0.16));
		Add(Steel,FVector(3.6,0,3.65),FVector(1.8,4.6,.16));
		for(double Y:{-2.2,2.2})
		{
			Add(Steel,FVector(4.2,Y,1.25),FVector(.12,.12,4.7));
			Add(ConcreteDark,FVector(4.2,Y,-.8),FVector(.34,.34,.45));
		}
		Add(Steel,FVector(-1,-3.03,1.7),FVector(.9,.07,2.05));
		for(int32 I=0;I<7;++I)Add(Steel,FVector(-1.7+I*.3,3.04,2.8),FVector(.08,.06,.65));
		Add(Lamp, FVector(3.05, 0, 3.25), FVector(0.05, 1.4, 0.12));
		break;
	case EStructureType::Beacon:
		Add(ConcreteDark, FVector(0, 0, 0.1), FVector(1.0, 1.0, 0.6));
		Add(Steel, FVector(0, 0, 3.2), FVector(0.18, 0.18, 6.0));
		Add(Accent, FVector(0, 0, 5.0), FVector(0.2, 0.9, 0.6));
		Add(Lamp, FVector(0, 0, 6.35), FVector(0.3, 0.3, 0.3));
		break;
	case EStructureType::Refinery:
		Add(ConcreteDark, FVector(0, 0, -0.2), FVector(8, 5, 1.0));
		// Refractory core within an exposed service frame, not a solid concrete cabinet.
		Add(ConcreteDark,FVector(-.4,0,2),FVector(3.2,2.7,3.3));
		for(double X:{-3.,2.})for(double Y:{-2.1,2.1})
			Add(Steel,FVector(X,Y,2.2),FVector(.22,.22,3.6));
		for(double Y:{-2.1,2.1})
		{
			Add(Steel,FVector(-.5,Y,4),FVector(6,.24,.22));
			Add(Steel,FVector(-.5,Y,1),FVector(6,.24,.18));
			Add(Steel,FVector(-.5,Y,1.9),FVector(5,.07,.07));
			for(int32 I=0;I<9;++I)Add(Steel,FVector(-2.3+I*.42,Y*.9,3.3),FVector(.07,.3,.9));
		}
		Add(Accent,FVector(.6,-1.4,2.1),FVector(1,.08,2));
		Add(Accent, FVector(-0.5, 0, 3.6), FVector(6.04, 4.44, 0.3));
		Add(Steel, FVector(-1.5, 0.9, 4.6), FVector(1.2, 1.2, 5.0));
		Add(Accent, FVector(-1.5, 0.9, 7.0), FVector(1.3, 1.3, 0.2));
		Add(Accent, FVector(-3.7, 0, 1.3), FVector(0.6, 2.4, 1.8)); // input hopper
		Add(Steel, FVector(3.2, 0, 1.0), FVector(1.6, 2.0, 1.2));	// output chute
		Add(Lamp, FVector(2.52, 0, 2.3), FVector(0.04, 1.6, 0.5));	// furnace window
		for (const double Y : {-2.22, 2.22})
		{
			Add(Lamp, FVector(0.4, Y, 1.5), FVector(3.0, 0.04, 0.22));		   // furnace slit, both long sides
			Add(Steel, FVector(-2.6, Y * 1.03, 2.6), FVector(0.35, 0.3, 3.4)); // riser pipe
		}
		Add(Steel, FVector(1.6, 0, 4.2), FVector(0.9, 0.9, 0.2));
		// The status light on the roof, visible from every side and from the planning view.
		Add(LampDisconnected, FVector(1.6, 0, 4.5), FVector(0.6, 0.6, 0.4), true);
		break;
	default:
		break;
	}
}

USceneComponent* AStructuresActor::Build(EStructureType Type, UMaterialInterface* Override)
{
	USceneComponent* Node = NewObject<USceneComponent>(this);
	Node->SetMobility(EComponentMobility::Movable);
	Node->SetupAttachment(Root);
	Node->RegisterComponent();
	TArray<FBoxSpec> Boxes;
	Describe(Type, Boxes);
	for (const FBoxSpec& B : Boxes)
		Box(Node, Override != nullptr ? Override : B.Material, B.Center, B.Size);
	return Node;
}

FTransform AStructuresActor::Frame(const FVector3d& Position, const FVector3d& Up, const FVector3d& Forward) const
{
	const FQuat Rotation = FRotationMatrix::MakeFromXZ(Terrain->PlanetDirToWorld(Forward), Terrain->PlanetDirToWorld(Up)).ToQuat();
	return FTransform(Rotation, Terrain->PlanetToWorld(Position));
}

UInstancedStaticMeshComponent* AStructuresActor::Batch(const FIntVector& Region, UMaterialInterface* Material, bool bShadow)
{
	const FBatchKey Key{Region, Material, bShadow};
	if (UInstancedStaticMeshComponent** Found = Batches.Find(Key))
		return *Found;
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetupAttachment(Root);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Cube);
	C->SetMaterial(0, Material);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	C->SetRemoveSwap();
	C->SetUsingAbsoluteLocation(true);
	C->SetUsingAbsoluteRotation(true);
	C->SetUsingAbsoluteScale(true);
	C->SetWorldLocationAndRotation(FVector(Region) * RegionSize * UU, FQuat::Identity);
	C->RegisterComponent();
	AllBatches.Add(C);
	Batches.Add(Key, C);
	return C;
}

void AStructuresActor::AddVisuals(const FStructure& S)
{
	const FTransform Structure = Frame(S.Position, S.Up, S.Forward);
	const FVector World = Structure.GetLocation();
	const double Cell = RegionSize * UU;
	const FIntVector Region(int32(FMath::FloorToDouble(World.X / Cell)), int32(FMath::FloorToDouble(World.Y / Cell)), int32(FMath::FloorToDouble(World.Z / Cell)));
	const FVector RegionOrigin = FVector(Region) * Cell;
	TArray<FBoxSpec> Boxes;
	Describe(S.Type, Boxes);
	TArray<FBoxInstance>& Mine = Visuals.FindOrAdd(S.Id);
	for (const FBoxSpec& B : Boxes)
	{
		const FTransform Local(FQuat::Identity, B.Center * UU, B.Size);
		FTransform Placed = Local * Structure;
		if (B.bStatusLamp)
		{
			// Its own component: the light changes material with the machine's status.
			UStaticMeshComponent* Light = NewObject<UStaticMeshComponent>(this);
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetStaticMesh(Cube);
			Light->SetMaterial(0, B.Material);
			Light->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Light->SetCastShadow(false);
			Light->SetupAttachment(Root);
			Light->SetUsingAbsoluteLocation(true);
			Light->SetUsingAbsoluteRotation(true);
			Light->SetUsingAbsoluteScale(true);
			Light->SetWorldTransform(Placed);
			Light->RegisterComponent();
			StatusLamps.Add(S.Id, Light);
			continue;
		}
		// Thin trim (edge bands, light strips, the door skin) lies on a larger box: its shadow adds
		// nothing, so it skips shadow casting as the stand-ins' detail parts do.
		const bool bShadow = B.Size.GetMin() >= 0.1;
		UInstancedStaticMeshComponent* C = Batch(Region, B.Material, bShadow);
		Placed.AddToTranslation(-RegionOrigin);
		Mine.Add({C, C->AddInstanceById(Placed, false)});
	}
}

void AStructuresActor::RemoveVisuals(uint32 Id)
{
	if (TArray<FBoxInstance>* Mine = Visuals.Find(Id))
	{
		for (const FBoxInstance& I : *Mine)
			I.Batch->RemoveInstanceById(I.Id);
		Visuals.Remove(Id);
	}
	if (TObjectPtr<UStaticMeshComponent>* Light = StatusLamps.Find(Id))
	{
		if (*Light != nullptr)
			(*Light)->DestroyComponent();
		StatusLamps.Remove(Id);
	}
	ShownStatus.Remove(Id);
}

int32 AStructuresActor::NumVisualInstances() const
{
	int32 N = 0;
	for (const TPair<uint32, TArray<FBoxInstance>>& Pair : Visuals)
		N += Pair.Value.Num();
	return N;
}

int32 AStructuresActor::NumVisualInstances(uint32 Id) const
{
	const TArray<FBoxInstance>* Mine = Visuals.Find(Id);
	return Mine != nullptr ? Mine->Num() : 0;
}

UStaticMeshComponent* AStructuresActor::GetStatusLamp(uint32 Id) const
{
	const TObjectPtr<UStaticMeshComponent>* Light = StatusLamps.Find(Id);
	return Light != nullptr ? Light->Get() : nullptr;
}

void AStructuresActor::PlaceComponent(USceneComponent* C, const FVector3d& Position, const FVector3d& Up, const FVector3d& Forward)
{
	const FQuat Frame = FRotationMatrix::MakeFromXZ(Terrain->PlanetDirToWorld(Forward), Terrain->PlanetDirToWorld(Up)).ToQuat();
	C->SetWorldLocationAndRotation(Terrain->PlanetToWorld(Position), Frame);
}

FPlacementCheck AStructuresActor::Check(EStructureType Type, const FVector3d& Point, const FVector3d& Forward, bool bSnap) const
{
	FPlacementCheck R;
	const FPlanetTerrain& T = Terrain->GetTerrain();
	const FTerrainEdits* Edits = Terrain->GetEdits();
	auto Density = [&](const FVector3d& P)
	{ return Roads.FloorDistance(P,Type == EStructureType::FoundationPad ? T.Density(P, Edits) : Set.Distance(P, T.Density(P, Edits))); };
	R.Up = Point.GetSafeNormal();
	R.Forward = (Forward - R.Up * Forward.Dot(R.Up)).GetSafeNormal();
	const FVector3d Side = R.Up.Cross(R.Forward);
	const FVector3d Half = FStructureSet::HalfSize(Type);
	// The ground under the footprint: highest and lowest of a 3 x 3 sample, found by tracing down.
	double Highest = -1e30, Lowest = 1e30;
	for (int32 I = -1; I <= 1; I++)
		for (int32 J = -1; J <= 1; J++)
		{
			// Inset slightly, so a neighbour's plinth lip does not count as this footprint's ground.
			const FVector3d Column = Point + R.Forward * (I * Half.X * 0.9) + Side * (J * Half.Y * 0.9);
			// Rise through open air only (a cave's roof must not count as the ground), then trace down.
			double Rise = 0;
			while (Rise < 12.0 && Density(Column + R.Up * Rise) < 0)
				Rise += 0.25;
			while (Rise < 12.0 && Density(Column + R.Up * (Rise + 0.5)) > 0)
				Rise += 0.5;
			FVector3d Hit;
			const FVector3d From = Column + R.Up * Rise;
			bool bGround = T.Trace(From, -R.Up, Rise + 18.0, Edits, Hit);
			FVector3d StructureHit;
			if (Type != EStructureType::FoundationPad && TraceBuilt(From, -R.Up, bGround ? FVector3d::Dist(From, Hit) : Rise + 18.0, StructureHit))
			{
				Hit = StructureHit;
				bGround = true;
			}
			if (!bGround)
			{
				R.Reason = TEXT("no ground under the footprint");
				return R;
			}

			const double H = (Hit - Point).Dot(R.Up);
			Highest = FMath::Max(Highest, H);
			Lowest = FMath::Min(Lowest, H);
		}
	R.Position = Point + R.Up * Highest;
	const double Uneven = Highest - Lowest;
	if (bSnap && Type == EStructureType::FoundationPad)
	{
		const FStructure* Anchor = Set.Nearest(EStructureType::FoundationPad, Point, 32);
		if (Anchor)
		{
			const double Height = (Anchor->Position - Point).Dot(R.Up);
			if (Highest > Height + 0.5 || Lowest < Height - 1.4)
			{
				R.Reason = TEXT("grade the ground to the neighbouring foundation height");
				return R;
			}
			R.Position = Point + R.Up * Height;
		}
	}
	if (Type != EStructureType::Beacon && Uneven > 1.2)
		R.Reason = FString::Printf(TEXT("ground uneven by %.1f m - grade it first (Ctrl+RMB)"), Uneven);
	else if (Set.Overlaps(Type, R.Position + R.Up * FStructureSet::Lift(Type), R.Forward))
		R.Reason = TEXT("overlaps another structure");
	else
	{
		R.bValid = true;
		R.Reason = Uneven > 0.05 ? FString::Printf(TEXT("ok (%.1f m of footing)"), Uneven) : FString(TEXT("ok"));
	}
	return R;
}

uint32 AStructuresActor::Place(const FPlacementCheck& Where, EStructureType Type)
{
	if (!Where.bValid)
		return 0;
	const FVector3d Position = Where.Position + Where.Up * FStructureSet::Lift(Type);
	const uint32 Id = Set.Add(Type, Position, Where.Up, Where.Forward);
	AddVisuals(*Set.Find(Id));
	Factory->Sync(Set);
	return Id;
}

bool AStructuresActor::Remove(uint32 Id)
{
	if (const FFactoryNode* N = Factory->Find(Id); N != nullptr && N->Holds() > 0)
		return false;
	if (!Set.Remove(Id))
		return false;
	Factory->Sync(Set);
	RemoveVisuals(Id);
	if (HighlightId == Id)
		Highlight(0);
	return true;
}

void AStructuresActor::Rebuild()
{
	TArray<uint32> Ids;
	Visuals.GetKeys(Ids);
	for (const TPair<uint32, TObjectPtr<UStaticMeshComponent>>& Pair : StatusLamps)
		Ids.AddUnique(Pair.Key);
	for (const uint32 Id : Ids)
		RemoveVisuals(Id);
	TArray<uint32> RoadIds;
	RoadVisuals.GetKeys(RoadIds);
	for (const uint32 Id : RoadIds)
		RemoveRoadVisuals(Id);
	// Batches emptied by the removal are kept: the structures coming back usually refill them.
	for (const FStructure& S : Set.All())
		AddVisuals(S);
	for (const FRoad& R : Roads.All())
		AddRoadVisuals(R);
	RefreshFloorVisuals();
	Factory->Sync(Set);
	Highlight(0);
}

void AStructuresActor::Restore(FStructureSet&& InSet, FFactory&& InFactory)
{
	Restore(MoveTemp(InSet), MoveTemp(InFactory), FRoadSet());
}

void AStructuresActor::Restore(FStructureSet&& InSet, FFactory&& InFactory, FRoadSet&& InRoads)
{
	Restore(MoveTemp(InSet), MoveTemp(InFactory), MoveTemp(InRoads), FHaulerSet());
}

void AStructuresActor::Restore(FStructureSet&& InSet, FFactory&& InFactory, FRoadSet&& InRoads, FHaulerSet&& InHaulers)
{
	for (const FHauler& H : Haulers.All())
		RemoveHaulerVisuals(H.Id);
	Haulers = MoveTemp(InHaulers);
	for (const FHauler& H : Haulers.All())
		AddHaulerVisuals(H);
	Set = MoveTemp(InSet);
	*Factory = MoveTemp(InFactory);
	Roads = MoveTemp(InRoads);
	// The loaded terrain edits already hold every saved road's graded bed.
	PendingGrades.Reset();
	FactoryClock = 0;
	Rebuild();
}

void AStructuresActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	constexpr double Step = 0.1;
	FactoryClock = FMath::Min(FactoryClock + DeltaSeconds * SimulationSpeed, 1.0 * FMath::Max(1.0, SimulationSpeed));
	while (FactoryClock >= Step)
	{
		Factory->Tick(Step);
		Haulers.Tick(Step, *Factory, Set, Roads, Roads.GetRevision());
		FactoryClock -= Step;
	}
	UpdateStatusLamps();
	UpdateMachineHums();
	UpdateHaulerVisuals();
	UpdateJunctionVisuals();
	// Road beds go to the terrain one edit at a time, whenever it is free.
	if (PendingGrades.Num() > 0 && Terrain != nullptr && Terrain->IsInitialized() && !Terrain->IsEditPending() &&
		Terrain->RequestEdit(PendingGrades[0], nullptr))
		PendingGrades.RemoveAt(0);
}

void AStructuresActor::UpdateStatusLamps()
{
	for (TPair<uint32, TObjectPtr<UStaticMeshComponent>>& Pair : StatusLamps)
	{
		const FFactoryNode* N = Factory->Find(Pair.Key);
		if (N == nullptr || Pair.Value == nullptr)
			continue;
		const uint8 Status = uint8(N->Status);
		if (const uint8* Shown = ShownStatus.Find(Pair.Key); Shown != nullptr && *Shown == Status)
			continue;
		ShownStatus.Add(Pair.Key, Status);
		UMaterialInterface* M = N->Status == EMachineStatus::Working		 ? LampWorking.Get()
								: N->Status == EMachineStatus::Disconnected ? LampDisconnected.Get()
																			: LampStarved.Get();
		Pair.Value->SetMaterial(0, M);
	}
}

void AStructuresActor::UpdateMachineHums()
{
	// Audio, kept apart from the visuals: a hum at each refinery's status light, playing only
	// while the machine works. Hums of removed machines go with their lights.
	if (!UStellarAmbience::CanPlay(GetWorld()))
		return;
	for (auto It = MachineHums.CreateIterator(); It; ++It)
		// Gone, or its light was replaced (a rebuild, a load): it is made again below.
		if (const TObjectPtr<UStaticMeshComponent>* Light = StatusLamps.Find(It.Key());
			Light == nullptr || It.Value() == nullptr || It.Value()->GetAttachParent() != Light->Get())
		{
			if (It.Value())
				It.Value()->DestroyComponent();
			HumsOn.Remove(It.Key());
			It.RemoveCurrent();
		}
	for (const TPair<uint32, TObjectPtr<UStaticMeshComponent>>& Pair : StatusLamps)
	{
		const FStructure* S = Set.Find(Pair.Key);
		const FFactoryNode* N = Factory->Find(Pair.Key);
		if (S == nullptr || N == nullptr || Pair.Value == nullptr || S->Type != EStructureType::Refinery)
			continue;
		const bool bWorking = N->Status == EMachineStatus::Working;
		TObjectPtr<UAudioComponent>* Hum = MachineHums.Find(Pair.Key);
		if (Hum == nullptr)
		{
			if (!bWorking)
				continue;
			UAudioComponent* A = UStellarAmbience::MakeLoop(this, Pair.Value, TEXT("SW_Refinery"), UStellarAmbience::SmallMachine(), 0.7f, false);
			if (A == nullptr)
				continue;
			// The lamp is a scaled cube: keep the hum at its spot without inheriting the scale.
			A->SetUsingAbsoluteScale(true);
			Hum = &MachineHums.Add(Pair.Key, A);
		}
		if (bWorking == HumsOn.Contains(Pair.Key))
			continue;
		if (bWorking)
		{
			(*Hum)->FadeIn(0.5f, 1.f, FMath::FRandRange(0.f, 3.5f));
			HumsOn.Add(Pair.Key);
			UE_LOG(LogStellar, Log, TEXT("Ambience: refinery %u hum on"), Pair.Key);
		}
		else
		{
			(*Hum)->FadeOut(1.0f, 0.f);
			HumsOn.Remove(Pair.Key);
			UE_LOG(LogStellar, Log, TEXT("Ambience: refinery %u hum off"), Pair.Key);
		}
	}
}

void AStructuresActor::ShowPreview(EStructureType Type, const FPlacementCheck& Where)
{
	if (Previews.Num() == 0)
		for (int32 I = 0; I < int32(EStructureType::Count) * 2; I++)
		{
			USceneComponent* C = Build(EStructureType(I / 2), I % 2 == 0 ? GhostValid.Get() : GhostInvalid.Get());
			C->SetVisibility(false, true);
			Previews.Add(C);
		}
	for (int32 I = 0; I < Previews.Num(); I++)
	{
		const bool bShow = I / 2 == int32(Type) && (I % 2 == 0) == Where.bValid;
		Previews[I]->SetVisibility(bShow, true);
		if (bShow)
			PlaceComponent(Previews[I], Where.Position + Where.Up * FStructureSet::Lift(Type), Where.Up, Where.Forward);
	}
}

void AStructuresActor::HidePreview()
{
	for (USceneComponent* C : Previews)
		C->SetVisibility(false, true);
}

void AStructuresActor::Highlight(uint32 Id)
{
	if (Selection != nullptr)
	{
		TArray<USceneComponent*> Parts;
		Selection->GetChildrenComponents(true, Parts);
		for (USceneComponent* Child : Parts)
			Child->DestroyComponent();
		Selection->DestroyComponent();
		Selection = nullptr;
	}
	HighlightId = Id;
	const FStructure* S = Set.Find(Id);
	if (S == nullptr)
		return;
	// A slightly larger translucent copy around the selected structure.
	Selection = Build(S->Type, Selected);
	Selection->SetRelativeScale3D(FVector(1.04));
	PlaceComponent(Selection, S->Position, S->Up, S->Forward);
}

FVector3d AStructuresActor::Snap(EStructureType Type, const FVector3d& Point, FVector3d& Forward) const
{
	const FStructure* Anchor = Set.Nearest(EStructureType::FoundationPad, Point, 32);
	const FVector3d Up = Anchor ? Anchor->Up : Point.GetSafeNormal();
	FVector3d X = Anchor ? Anchor->Forward : (Planet->SiteForward - Up * Planet->SiteForward.Dot(Up)).GetSafeNormal();
	if (X.IsNearlyZero())
		X = Up.Cross(FVector3d(0, 1, 0)).GetSafeNormal();
	const FVector3d Y = Up.Cross(X), Origin = Anchor ? Anchor->Position : Planet->SiteSurface, Q = Point - Origin;
	const double Grid = Type == EStructureType::FoundationPad ? 8.0 : 1.0;
	const FVector3d P =
		Point + X * (FMath::RoundToDouble(Q.Dot(X) / Grid) * Grid - Q.Dot(X)) + Y * (FMath::RoundToDouble(Q.Dot(Y) / Grid) * Grid - Q.Dot(Y));
	const double Step = UE_DOUBLE_PI / 12;
	const double A = FMath::RoundToDouble(FMath::Atan2(Forward.Dot(Y), Forward.Dot(X)) / Step) * Step;
	Forward = (X * FMath::Cos(A) + Y * FMath::Sin(A)).GetSafeNormal();
	return P;
}

// ---- paid construction ----

uint32 AStructuresActor::PlacePaid(const FPlacementCheck& Where, EStructureType Type, FInventory& Bag, bool bFree, FString& OutWhy)
{
	if (!Where.bValid)
	{
		OutWhy = Where.Reason;
		return 0;
	}
	const FBuildCost Cost = bFree ? FBuildCost() : Construction::CostOf(Type);
	if (!Construction::Pay(Bag, Cost))
	{
		OutWhy = FString::Printf(TEXT("%s needs %s"), FStructureSet::NameOf(Type), *Construction::Describe(Cost, &Bag));
		return 0;
	}
	return Place(Where, Type);
}

bool AStructuresActor::RemovePaid(uint32 Id, FInventory& Bag, bool bFree, FString& OutWhy)
{
	const FStructure* S = Set.Find(Id);
	if (S == nullptr)
	{
		OutWhy = TEXT("nothing there");
		return false;
	}
	const EStructureType Type = S->Type;
	if (const FFactoryNode* N = Factory->Find(Id); N != nullptr && N->Holds() > 0)
	{
		OutWhy = TEXT("still holds items - empty it first (Shift+E)");
		return false;
	}
	const FBuildCost Refund = bFree ? FBuildCost() : Construction::RefundOf(Construction::CostOf(Type));
	if (!Construction::CanReceive(Bag, Refund))
	{
		OutWhy = FString::Printf(TEXT("pockets too full for the refund (%s)"), *Construction::Describe(Refund));
		return false;
	}
	if (!Remove(Id))
	{
		OutWhy = TEXT("can't remove it");
		return false;
	}
	Construction::Receive(Bag, Refund);
	OutWhy = Refund.Num() > 0 ? FString::Printf(TEXT("recovered %s"), *Construction::Describe(Refund)) : FString();
	return true;
}

// ---- roads ----

FVector3d AStructuresActor::SnapRoadStart(const FVector3d& Point) const
{
	FVector3d End;
	if (Roads.NearestEnd(Point, 4.0, End))
		return End;
	// The middle of the nearest pad edge: roads leave foundations square to them.
	FVector3d Best = Point;
	double Closest = 6.0;
	Set.ForEachNear(Point, 12.0, [&](const FStructure& S)
	{
		if (S.Type != EStructureType::FoundationPad)
			return;
		const FVector3d Side = S.Up.Cross(S.Forward);
		for (const FVector3d& Edge : {S.Forward, -S.Forward, Side, -Side})
		{
			const FVector3d Mid = S.Position + Edge * 4.0;
			const double D = FVector3d::Dist(Mid, Point);
			if (D < Closest)
			{
				Closest = D;
				Best = Mid;
			}
		}
	});
	return Best;
}

FRoadCheck AStructuresActor::CheckRoad(const FVector3d& StartPoint, const FVector3d& EndPoint, bool bSnap) const
{
	const FPlanetTerrain& T = Terrain->GetTerrain();
	const FTerrainEdits* Edits = Terrain->GetEdits();
	// The ground's radius under a column: traced down from well above the deepest allowed cut.
	auto GroundAt = [&](const FVector3d& P, const FVector3d& Up, double& OutRadius)
	{
		const double Above = Roads::MaxRelief + 6.0;
		FVector3d Hit;
		if (!T.Trace(P + Up * Above, -Up, Above * 2.0 + 6.0, Edits, Hit))
			return false;
		OutRadius = Hit.Length();
		return true;
	};
	FRoad R;
	R.Width = Roads::DefaultWidth;
	R.Start = bSnap ? SnapRoadStart(StartPoint) : StartPoint;
	R.End = EndPoint;
	if (bSnap)
	{
		FVector3d Joined;
		if (Roads.NearestEnd(EndPoint, 4.0, Joined) && FVector3d::Dist(Joined, R.Start) > 1.0)
			R.End = Joined; // meets another road's end exactly
		else
		{
			// Heading in 15 degree steps in the nearest pad's frame (or the site's), length in 2 m
			// steps, the end on the ground there.
			const FVector3d Up = R.Start.GetSafeNormal();
			const FStructure* Anchor = Set.Nearest(EStructureType::FoundationPad, R.Start, 32);
			FVector3d X = Anchor ? Anchor->Forward : Planet->SiteForward;
			X = (X - Up * X.Dot(Up)).GetSafeNormal();
			if (X.IsNearlyZero())
				X = Up.Cross(FVector3d(0, 1, 0)).GetSafeNormal();
			const FVector3d Y = Up.Cross(X);
			const FVector3d D = EndPoint - R.Start;
			const FVector3d H = D - Up * D.Dot(Up);
			const double Step = UE_DOUBLE_PI / 12;
			const double A = FMath::RoundToDouble(FMath::Atan2(H.Dot(Y), H.Dot(X)) / Step) * Step;
			const double Length = FMath::Max(Roads::LengthStep, FMath::RoundToDouble(H.Length() / Roads::LengthStep) * Roads::LengthStep);
			const FVector3d Flat = R.Start + (X * FMath::Cos(A) + Y * FMath::Sin(A)) * Length;
			double Radius = 0;
			R.End = GroundAt(Flat, Flat.GetSafeNormal(), Radius) ? Flat.GetSafeNormal() * Radius : Flat;
		}
	}
	if (FVector3d::Dist(R.Start, R.End) < 0.5)
	{
		FRoadCheck C;
		C.Road = R;
		C.Reason = TEXT("click where the road should end");
		return C;
	}
	for(const auto& Floor:Roads.AllFloors())if(Floor.OverlapsSpan(R))
	{FRoadCheck C;C.Road=R;C.Reason=TEXT("span overlaps a floor; connect at a teal edge port");return C;}
	auto C=Roads::Evaluate(R,GroundAt,Set);if(!C.bValid)return C;
	if(!Roads.ConnectionSplits(R,C.Splits,C.Reason)){C.bValid=false;return C;}
	for(auto Id:C.Splits)if(RoadIsOccupied(*Roads.Find(Id)))
	{C.bValid=false;C.Reason=TEXT("branch span is occupied; let robots clear it before splitting");return C;}
	if(C.Splits.Num())C.Reason=FString::Printf(TEXT("branch / splits %d existing span(s) / "),C.Splits.Num())+C.Reason;
	return C;
}

FVector3d AStructuresActor::SnapFoundationStart(const FVector3d& Point) const
{
	FVector3d Joined;
	if(Roads.NearestSocket(Point,4.,Joined))return Joined;
	const auto Origin=Planet->IsStarterYard()?Planet->YardAt(0,0):Planet->SiteSurface;
	auto P=FoundationPanels::Snap(Point,Origin,Planet->SiteForward);
	FVector3d Hit;const auto Up=P.GetSafeNormal();
	if(Terrain->GetTerrain().Trace(P+Up*12,-Up,30,Terrain->GetEdits(),Hit))P=Hit;
	return P;
}

FRoadCheck AStructuresActor::CheckFoundationPanel(const FVector3d& Start,const FVector3d& Aim,double HeightOffset) const
{
	FVector3d End=FoundationPanels::End(Start,Aim,Planet->SiteForward);
	if(!End.Equals(Start,1e-6))
	{
		FVector3d Joined,Hit;
		if(FMath::Abs(HeightOffset)<.001&&Roads.NearestSocket(End,.8,Joined))End=Joined;
		else if(Terrain->GetTerrain().Trace(End+End.GetSafeNormal()*12,-End.GetSafeNormal(),30,Terrain->GetEdits(),Hit))End=Hit;
	}
	End+=End.GetSafeNormal()*HeightOffset;
	auto C=CheckRoad(Start,End,false);
	if(!C.bValid)return C;
	C.Reason=TEXT("6 m panel / ")+C.Reason;
	return C;
}

uint32 AStructuresActor::PlaceRoad(const FRoadCheck& Check)
{
	if(!Check.bValid)return 0;
	TArray<uint32> Changed;FString Why;const auto Id=Roads.AddConnected(Check.Road,Changed,Why);if(!Id)return 0;
	for(auto Updated:Changed){RemoveRoadVisuals(Updated);AddRoadVisuals(*Roads.Find(Updated));}
	PendingGrades.Add(Roads::GradeOp(Check.Road));return Id;
}

uint32 AStructuresActor::PlaceRoadPaid(const FRoadCheck& Draft,FInventory& Bag,bool Free,FString& Why)
{
	const auto C=CheckRoad(Draft.Road.Start,Draft.Road.End,false);
	if(!Draft.bValid||!C.bValid){Why=C.Reason;return 0;}
	const auto Cost=Free?FBuildCost():C.Cost;
	if(!Construction::Pay(Bag,Cost)){Why=TEXT("foundation needs ")+Construction::Describe(Cost,&Bag);return 0;}
	const auto Id=PlaceRoad(C);if(!Id){Construction::Receive(Bag,Cost);Why=TEXT("foundation connection changed; preview again");}
	return Id;
}

bool AStructuresActor::RoadIsOccupied(const FRoad& Road) const
{
	for(const auto& H:Haulers.All())
	{
		const auto D=H.Position-Road.Start,Side=H.Position.GetSafeNormal().Cross(H.Heading);
		const double Extra=FHaulerSet::Length*.5*FMath::Abs(H.Heading.Dot(Road.Axis()))+FHaulerSet::Width*.5*FMath::Abs(Side.Dot(Road.Axis()));
		const double Lateral=FHaulerSet::Length*.5*FMath::Abs(H.Heading.Dot(Road.Right()))+FHaulerSet::Width*.5*FMath::Abs(Side.Dot(Road.Right()));
		const double Along=D.Dot(Road.Axis());
		if(Along>=-Extra&&Along<=Road.Length()+Extra&&FMath::Abs(D.Dot(Road.Right()))<=Road.Width*.5+Lateral&&FMath::Abs(D.Dot(Road.Up()))<3)return true;
	}
	return false;
}

bool AStructuresActor::RemoveRoad(uint32 Id)
{
	const FRoad* Road=Roads.Find(Id);
	if(!Road)return false;
	if(RoadIsOccupied(*Road))return false;
	if (!Roads.Remove(Id)) return false;
	RemoveRoadVisuals(Id);
	return true;
}

bool AStructuresActor::RemoveRoadPaid(uint32 Id, FInventory& Bag, bool bFree, FString& OutWhy)
{
	const FRoad* R = Roads.Find(Id);
	if (R == nullptr)
	{
		OutWhy = TEXT("nothing there");
		return false;
	}
	// The graded bed stays (it is terrain); the slab's materials come half back.
	const FBuildCost Refund = bFree ? FBuildCost() : Construction::RefundOf(Construction::RoadCost(R->Length(), R->Width));
	if (!Construction::CanReceive(Bag, Refund))
	{
		OutWhy = FString::Printf(TEXT("pockets too full for the refund (%s)"), *Construction::Describe(Refund));
		return false;
	}
	if(!RemoveRoad(Id)) { OutWhy=TEXT("road occupied - move or reassign the hauler first");return false; }
	Construction::Receive(Bag, Refund);
	OutWhy = Refund.Num() > 0 ? FString::Printf(TEXT("recovered %s"), *Construction::Describe(Refund)) : FString();
	return true;
}

void AStructuresActor::DescribeRoad(const FRoad& Road, TArray<FBoxSpec>& Out) const
{
	Out.Reset();
	const double L = Road.Length(), W = Road.Width;
	// Navigation foundation: assembled deck cassettes, service edges and small registration tabs.
	// Top remains +5 cm, matching vehicle contact and the existing graded support bed.
	Out.Add({ConcreteDark,FVector(0,0,-.2),FVector(L,W,.22),false});
	const int32 Panels=FMath::Max(1,FMath::CeilToInt(L/4.));
	const double Span=L/Panels;
	for (int32 I=0; I<Panels; ++I)
	{
		const double X=-L*.5+(I+.5)*Span;
		for (double Side : {-1.,1.})
            Out.Add({RoadSurface,FVector(X,Side*W*.25,-.02),FVector(Span-.035,W*.5-.14,.14),false});
		if (I%2==0)
			Out.Add({RoadMarking,FVector(X,-W*.5+.34,.055),FVector(.16,.12,.01),false});
	}
	for (double Side : {-1.,1.})
	{
		Out.Add({Steel,FVector(0,Side*(W*.5-.065),-.02),FVector(L,.1,.14),false});
		for (double X : {-L*.5+.18,L*.5-.18})
			Out.Add({Steel,FVector(X,Side*(W*.5-.34),.055),FVector(.15,.28,.01),false});
	}
}

FTransform AStructuresActor::RoadFrame(const FRoad& Road) const
{
	const FVector3d Along = (Road.End - Road.Start).GetSafeNormal();
	const FVector3d Up = Road.Up();
	const FVector3d Tilted = (Up - Along * Up.Dot(Along)).GetSafeNormal();
	return Frame((Road.Start + Road.End) * 0.5, Tilted, Along);
}

void AStructuresActor::AddInstances(const FTransform& Placement, const TArray<FBoxSpec>& Boxes, TArray<FBoxInstance>& Out)
{
	const FVector World = Placement.GetLocation();
	const double Cell = RegionSize * UU;
	const FIntVector Region(int32(FMath::FloorToDouble(World.X / Cell)), int32(FMath::FloorToDouble(World.Y / Cell)),
		int32(FMath::FloorToDouble(World.Z / Cell)));
	const FVector RegionOrigin = FVector(Region) * Cell;
	for (const FBoxSpec& B : Boxes)
	{
		FTransform Placed = FTransform(FQuat::Identity, B.Center * UU, B.Size) * Placement;
		UInstancedStaticMeshComponent* C = Batch(Region, B.Material, B.Size.GetMin() >= 0.1);
		Placed.AddToTranslation(-RegionOrigin);
		Out.Add({C, C->AddInstanceById(Placed, false)});
	}
}

void AStructuresActor::AddRoadVisuals(const FRoad& Road)
{
	if(Road.bFloorLink)return;
	TArray<FBoxSpec> Boxes;
	DescribeRoad(Road, Boxes);
	AddInstances(RoadFrame(Road), Boxes, RoadVisuals.FindOrAdd(Road.Id));
}

void AStructuresActor::RemoveRoadVisuals(uint32 Id)
{
	if (TArray<FBoxInstance>* Mine = RoadVisuals.Find(Id))
	{
		for (const FBoxInstance& I : *Mine)
			I.Batch->RemoveInstanceById(I.Id);
		RoadVisuals.Remove(Id);
	}
}

void AStructuresActor::UpdateJunctionVisuals()
{
	if (JunctionRevision == Roads.GetRevision() || Cube == nullptr)
		return;
	JunctionRevision = Roads.GetRevision();
	for (const FBoxInstance& I : JunctionVisuals)
		I.Batch->RemoveInstanceById(I.Id);
	JunctionVisuals.Reset();
	FLaneGraph Graph;
	Graph.Build(Roads);
	for (int32 N = 0; N < Graph.Nodes().Num(); N++)
	{
		const FLaneNode& Node = Graph.Nodes()[N];
		if (!Node.IsJunction() || Node.bFloorOnly)
			continue;
		// A pad filling the corners between the arms (its top just under the road slabs'), and a
		// small inset registration plate at each entering lane.
		const FVector3d Up = Node.Position.GetSafeNormal();
		FVector3d Fwd = FVector3d::ZeroVector;
		for (const FLane& L : Graph.Lanes())
			if (L.To == N)
			{
				Fwd = L.Dir();
				break;
			}
		Fwd = (Fwd - Up * Fwd.Dot(Up)).GetSafeNormal();
		if (Fwd.IsNearlyZero())
			continue;
		const double Side = 2.0 * Node.Radius + 4.0;
		AddInstances(Frame(Node.Position, Up, Fwd), {{RoadSurface, FVector(0, 0, -0.11), FVector(Side, Side, 0.3), false}}, JunctionVisuals);
		for (const FLane& L : Graph.Lanes())
			if (L.To == N)
			{
				const FVector3d D = L.Dir();
				const FVector3d LaneUp = (Up - D * Up.Dot(D)).GetSafeNormal();
				AddInstances(Frame(L.End - D * 0.3, LaneUp, D), {{RoadMarking, FVector(0, 0, 0.055), FVector(0.22, .3, 0.01), false}}, JunctionVisuals);
			}
	}
}

void AStructuresActor::ShowRoadPreview(const FRoadCheck& Check)
{
	if (RoadPreviews.Num() == 0)
		for (UMaterialInterface* M : {GhostValid.Get(), GhostInvalid.Get()})
		{
			USceneComponent* Node = NewObject<USceneComponent>(this);
			Node->SetMobility(EComponentMobility::Movable);
			Node->SetupAttachment(Root);
			Node->RegisterComponent();
			Box(Node, M, FVector(0, 0, -0.05), FVector(1, 1, 0.3));
			Node->SetVisibility(false, true);
			RoadPreviews.Add(Node);
		}
	const FRoad& R = Check.Road;
	const bool bDrawable = FVector3d::Dist(R.Start, R.End) > 0.1;
	for (int32 I = 0; I < RoadPreviews.Num(); I++)
	{
		const bool bShow = bDrawable && (I == 0) == Check.bValid;
		RoadPreviews[I]->SetVisibility(bShow, true);
		if (!bShow)
			continue;
		RoadPreviews[I]->SetWorldTransform(RoadFrame(R));
		TArray<USceneComponent*> Parts;
		RoadPreviews[I]->GetChildrenComponents(false, Parts);
		if (Parts.Num() > 0)
			Parts[0]->SetRelativeScale3D(FVector(R.Length(), R.Width, 0.3));
	}
}

void AStructuresActor::HideRoadPreview()
{
	for (USceneComponent* C : RoadPreviews)
		C->SetVisibility(false, true);
}
