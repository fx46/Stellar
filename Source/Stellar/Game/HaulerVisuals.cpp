// AStructuresActor's hauler side (milestone 1, item 10): placing, dismantling and drawing the
// haulers that FHaulerSet simulates. Kept apart from Structures.cpp, which draws the static kit.

#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Game/Construction.h"
#include "Game/TestSite.h"
#include "Stellar.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Components/StaticMeshComponent.h"

using Stellar::UU;

bool AStructuresActor::CheckHauler(uint32 Source, uint32 Target, FString& OutWhy) const
{
	const FStructure* S = Set.Find(Source);
	const FStructure* T = Set.Find(Target);
	if (S == nullptr || T == nullptr || !FFactory::HasNode(S->Type) || !FFactory::HasNode(T->Type))
	{
		OutWhy = TEXT("a hauler runs between depots or machines");
		return false;
	}
	if (Source == Target)
	{
		OutWhy = TEXT("pick a different structure to unload at");
		return false;
	}
	OutWhy.Reset();
	return true;
}

uint32 AStructuresActor::PlaceHauler(uint32 Source, uint32 Target)
{
	FString Why;
	if (!CheckHauler(Source, Target, Why))
		return 0;
	const FStructure* S = Set.Find(Source);
	const FStructure* T = Set.Find(Target);
	FVector3d End;
	FVector3d Toward = T->Position;
	if (Roads.NearestEnd(S->Position, 24.0, End))
		Toward = End;
	const uint32 Id = Haulers.Add(Source, Target, FHaulerSet::StopFor(*S, Toward));
	if (const FHauler* H = Haulers.Find(Id))
		AddHaulerVisuals(*H);
	return Id;
}

uint32 AStructuresActor::PlaceHaulerPaid(uint32 Source, uint32 Target, FInventory& Bag, bool bFree, FString& OutWhy)
{
	if (!CheckHauler(Source, Target, OutWhy))
		return 0;
	const FBuildCost Cost = bFree ? FBuildCost() : FHaulerSet::Cost();
	if (!Construction::Pay(Bag, Cost))
	{
		OutWhy = TEXT("a hauler needs ") + Construction::Describe(Cost, &Bag);
		return 0;
	}
	return PlaceHauler(Source, Target);
}

bool AStructuresActor::RemoveHaulerPaid(uint32 Id, FInventory& Bag, bool bFree, FString& OutWhy)
{
	const FHauler* H = Haulers.Find(Id);
	if (H == nullptr)
	{
		OutWhy = TEXT("nothing there");
		return false;
	}
	// Its cargo comes back with the refund, all or nothing, so no item is lost.
	FBuildCost Back = bFree ? FBuildCost() : Construction::RefundOf(FHaulerSet::Cost());
	for (const TPair<EItemType, int32>& P : H->Cargo.Contents())
		Back.Add({P.Key, P.Value});
	if (!Construction::CanReceive(Bag, Back))
	{
		OutWhy = FString::Printf(TEXT("pockets too full for its cargo and parts (%s)"), *Construction::Describe(Back));
		return false;
	}
	Construction::Receive(Bag, Back);
	OutWhy = Back.Num() > 0 ? FString::Printf(TEXT("recovered %s"), *Construction::Describe(Back)) : FString();
	RemoveHaulerVisuals(Id);
	Haulers.Remove(Id);
	return true;
}

bool AStructuresActor::ReassignHauler(uint32 Id, uint32 Source, uint32 Target, FString& OutWhy)
{
	if (Haulers.Find(Id) == nullptr)
	{
		OutWhy = TEXT("no such hauler");
		return false;
	}
	if (!CheckHauler(Source, Target, OutWhy))
		return false;
	return Haulers.Reassign(Id, Source, Target);
}

uint32 AStructuresActor::HaulerAt(const FVector3d& P, double Radius) const
{
	uint32 Best = 0;
	double Closest = Radius;
	for (const FHauler& H : Haulers.All())
	{
		const double D = FVector3d::Dist(H.Position, P);
		if (D < Closest)
		{
			Closest = D;
			Best = H.Id;
		}
	}
	return Best;
}

FInventory AStructuresActor::SiteStock() const
{
	FInventory Sum = Factory->Aggregate();
	for (const TPair<EItemType, int32>& P : Haulers.Aggregate().Contents())
		Sum.Add(P.Key, P.Value);
	return Sum;
}

void AStructuresActor::PlaceSiteLogistics(const FTestSitePlan& Plan)
{
	for (const TPair<FVector3d, FVector3d>& R : Plan.Roads)
	{
		const FRoadCheck C = CheckRoad(R.Key, R.Value, false);
		if (C.bValid)
			PlaceRoad(C);
		else
			UE_LOG(LogStellar, Warning, TEXT("Test site road not placed: %s"), *C.Reason);
	}
	for (const TPair<FVector3d, FVector3d>& Loop : {TPair<FVector3d, FVector3d>(Plan.HaulerSource, Plan.HaulerTarget),
													 TPair<FVector3d, FVector3d>(Plan.OnwardSource, Plan.OnwardTarget)})
	{
		const FStructure* Source = Set.At(Loop.Key);
		const FStructure* Target = Set.At(Loop.Value);
		if (Source == nullptr || Target == nullptr || PlaceHauler(Source->Id, Target->Id) == 0)
			UE_LOG(LogStellar, Warning, TEXT("Test site hauler not placed"));
	}
}

int32 AStructuresActor::NumRoadInstances() const
{
	int32 N = 0;
	for (const TPair<uint32, TArray<FBoxInstance>>& Pair : RoadVisuals)
		N += Pair.Value.Num();
	return N;
}

int32 AStructuresActor::NumHaulerComponents() const
{
	int32 N = 0;
	for (const TPair<uint32, TObjectPtr<USceneComponent>>& Pair : HaulerVisuals)
		if (Pair.Value != nullptr)
		{
			TArray<USceneComponent*> Parts;
			Pair.Value->GetChildrenComponents(true, Parts);
			N += 1 + Parts.Num();
		}
	return N;
}

void AStructuresActor::AddHaulerVisuals(const FHauler& H)
{
	if (Cube == nullptr || HaulerVisuals.Contains(H.Id))
		return;
	// A six-wheeled ore hauler, 6 m long (local X forward, Y right, Z up, metres, origin on the
	// ground): steel chassis, a yellow cab, a steel bed whose heap grows with the cargo, headlights,
	// and a roof light: green driving or transferring, amber waiting, red with no route.
	USceneComponent* Node = NewObject<USceneComponent>(this);
	Node->SetMobility(EComponentMobility::Movable);
	Node->SetupAttachment(Root);
	Node->RegisterComponent();
	Box(Node, Steel, FVector(0, 0, 0.95), FVector(6.0, 2.4, 0.45));
	Box(Node, Accent, FVector(2.15, 0, 1.95), FVector(1.5, 2.3, 1.55));
	Box(Node, ConcreteDark, FVector(2.91, 0, 2.2), FVector(0.04, 1.9, 0.55));
	Box(Node, Steel, FVector(-0.85, 0, 1.25), FVector(3.9, 2.5, 0.16));
	for (const double S : {-1.0, 1.0})
		Box(Node, Steel, FVector(-0.85, S * 1.2, 1.7), FVector(3.9, 0.1, 0.8));
	Box(Node, Steel, FVector(-2.75, 0, 1.7), FVector(0.1, 2.5, 0.8));
	for (const double X : {2.0, -0.7, -2.1})
		for (const double S : {-1.0, 1.0})
			Box(Node, ConcreteDark, FVector(X, S * 1.3, 0.55), FVector(1.1, 0.5, 1.1));
	for (const double S : {-1.0, 1.0})
		Box(Node, Lamp, FVector(2.92, S * 0.85, 1.25), FVector(0.05, 0.35, 0.18));
	UStaticMeshComponent* Heap = Box(Node, ConcreteDark, FVector(-0.85, 0, 1.4), FVector(3.5, 2.2, 0.01));
	Heap->SetVisibility(false);
	UStaticMeshComponent* Light = Box(Node, LampWorking, FVector(2.15, 0, 2.85), FVector(0.4, 0.4, 0.25));
	HaulerVisuals.Add(H.Id, Node);
	HaulerParts.Add(H.Id, TPair<UStaticMeshComponent*, UStaticMeshComponent*>(Heap, Light));
}

void AStructuresActor::RemoveHaulerVisuals(uint32 Id)
{
	if (TObjectPtr<USceneComponent>* Node = HaulerVisuals.Find(Id))
	{
		if (*Node != nullptr)
		{
			TArray<USceneComponent*> Parts;
			(*Node)->GetChildrenComponents(true, Parts);
			for (USceneComponent* Child : Parts)
				Child->DestroyComponent();
			(*Node)->DestroyComponent();
		}
		HaulerVisuals.Remove(Id);
	}
	HaulerParts.Remove(Id);
}

void AStructuresActor::UpdateHaulerVisuals()
{
	if (Terrain == nullptr || !Terrain->IsInitialized())
		return;
	for (const FHauler& H : Haulers.All())
	{
		TObjectPtr<USceneComponent>* Node = HaulerVisuals.Find(H.Id);
		if (Node == nullptr || *Node == nullptr)
			continue;
		const FVector3d Up = H.Position.GetSafeNormal();
		// Stand on the road slab where there is one (its top is 5 cm above the centre line),
		// otherwise on the ground under the hauler.
		FVector3d Ground = H.Position;
		FVector3d Along = H.Heading;
		if (const FRoad* Road = Roads.At(H.Position, 0.5))
		{
			const FVector3d D = Road->End - Road->Start;
			const double T = FMath::Clamp((H.Position - Road->Start).Dot(D) / FMath::Max(D.SizeSquared(), 1e-6), 0.0, 1.0);
			const FVector3d OnLine = Road->Start + D * T;
			Ground = H.Position + Up * ((OnLine.Length() - H.Position.Length()) + 0.05);
			// Pitch with the ramp along the hauler's own heading (it may be turning across the road).
			const double Slope = Road->Grade() * H.Heading.Dot(Road->Axis());
			Along = H.Heading + Up * Slope;
		}
		else
		{
			FVector3d Hit;
			if (Terrain->GetTerrain().Trace(H.Position + Up * 4.0, -Up, 10.0, Terrain->GetEdits(), Hit))
				Ground = Hit;
		}
		const FVector3d Fwd = Along.GetSafeNormal();
		const FVector3d Tilted = (Up - Fwd * Up.Dot(Fwd)).GetSafeNormal();
		(*Node)->SetWorldTransform(Frame(Ground, Tilted, Fwd));
		if (const TPair<UStaticMeshComponent*, UStaticMeshComponent*>* Parts = HaulerParts.Find(H.Id))
		{
			const double Fill = double(H.Cargo.Total()) / FHaulerSet::Capacity;
			const float Height = float(0.75 * Fill);
			Parts->Key->SetVisibility(Fill > 0.0);
			if (Fill > 0.0)
			{
				Parts->Key->SetRelativeLocation(FVector(-0.85, 0, 1.33 + Height * 0.5) * UU);
				Parts->Key->SetRelativeScale3D(FVector(3.5, 2.2, FMath::Max(0.02f, Height)));
			}
			// Green working, amber waiting its turn (queued, following, at a junction), red stuck (no route, deadlock).
			const bool bWaiting = H.Blocked.StartsWith(TEXT("waiting")) || H.Blocked.StartsWith(TEXT("queued")) || H.Blocked.StartsWith(TEXT("following"));
			UMaterialInterface* M = H.Blocked.IsEmpty() ? LampWorking.Get() : bWaiting ? LampStarved.Get() : LampDisconnected.Get();
			if (Parts->Value->GetMaterial(0) != M)
				Parts->Value->SetMaterial(0, M);
		}
	}
}
