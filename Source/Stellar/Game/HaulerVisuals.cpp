// AStructuresActor's hauler side (milestone 1, item 10): placing, dismantling and drawing the
// haulers that FHaulerSet simulates. Kept apart from Structures.cpp, which draws the static kit.

#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Game/StandIns.h"
#include "Game/StellarWorld.h"
#include "Game/ExcavationFrontier.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Game/Construction.h"
#include "Game/TestSite.h"
#include "Stellar.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Components/StaticMeshComponent.h"

using Stellar::UU;

bool AStructuresActor::CheckHauler(uint32 Source, uint32 Target, FString &OutWhy) const
{
	const FStructure *S = Set.Find(Source);
	const FStructure *T = Set.Find(Target);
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
	const FStructure *S = Set.Find(Source);
	const FStructure *T = Set.Find(Target);
	FVector3d End;
	FVector3d Toward = T->Position;
	if (Roads.NearestEnd(S->Position, 24.0, End))
		Toward = End;
	const FVector3d Spawn = FHaulerSet::StopFor(*S, Toward);
	for (const auto &Existing : Haulers.All())
		if (FVector3d::DistSquared(Existing.Position, Spawn) < FMath::Square(FHaulerSet::Length + 1.))
			return 0;
	const uint32 Id = Haulers.Add(Source, Target, Spawn);
	if (auto *H = Haulers.Find(Id))
	{
		const FVector3d D = Toward - Spawn;
		H->Heading = (D - S->Up * D.Dot(S->Up)).GetSafeNormal();
	}
	if (const FHauler *H = Haulers.Find(Id))
		AddHaulerVisuals(*H);
	return Id;
}

uint32 AStructuresActor::PlaceHaulerPaid(uint32 Source, uint32 Target, FInventory &Bag, bool bFree, FString &OutWhy)
{
	if (!CheckHauler(Source, Target, OutWhy))
		return 0;
	const FBuildCost Cost = bFree ? FBuildCost() : FHaulerSet::Cost();
	if (!Construction::Pay(Bag, Cost))
	{
		OutWhy = TEXT("a hauler needs ") + Construction::Describe(Cost, &Bag);
		return 0;
	}
	const uint32 Id = PlaceHauler(Source, Target);
	if (!Id)
	{
		Construction::Receive(Bag, Cost);
		OutWhy = TEXT("source bay occupied - wait for the hauler to leave");
	}
	return Id;
}

bool AStructuresActor::RemoveHaulerPaid(uint32 Id, FInventory &Bag, bool bFree, FString &OutWhy)
{
	const FHauler *H = Haulers.Find(Id);
	if (H == nullptr)
	{
		OutWhy = TEXT("nothing there");
		return false;
	}
	// Its cargo comes back with the refund, all or nothing, so no item is lost.
	FBuildCost Back = bFree ? FBuildCost() : Construction::RefundOf(FHaulerSet::Cost());
	for (const TPair<EItemType, int32> &P : H->Cargo.Contents())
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

bool AStructuresActor::ReassignHauler(uint32 Id, uint32 Source, uint32 Target, FString &OutWhy)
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

uint32 AStructuresActor::HaulerAt(const FVector3d &P, double Radius) const
{
	uint32 Best = 0;
	double Closest = Radius;
	for (const FHauler &H : Haulers.All())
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
	for (const TPair<EItemType, int32> &P : Haulers.Aggregate().Contents())
		Sum.Add(P.Key, P.Value);
	if (Planet && Planet->GetFrontier() && Planet->GetFrontier()->GetState().bPresent)
		for (const auto &Item : Planet->GetFrontier()->GetState().Buffer.Contents())
			Sum.Add(Item.Key, Item.Value);
	return Sum;
}

void AStructuresActor::PlaceSiteLogistics(const FTestSitePlan &Plan)
{
	for (const TPair<FVector3d, FVector3d> &R : Plan.Roads)
	{
		const FRoadCheck C = CheckRoad(R.Key, R.Value, false);
		if (C.bValid)
			PlaceRoad(C);
		else
			UE_LOG(LogStellar, Warning, TEXT("Test site road not placed: %s"), *C.Reason);
	}
	for (const TPair<FVector3d, FVector3d> &Loop : {TPair<FVector3d, FVector3d>(Plan.HaulerSource, Plan.HaulerTarget),
													TPair<FVector3d, FVector3d>(Plan.OnwardSource, Plan.OnwardTarget)})
	{
		const FStructure *Source = Set.At(Loop.Key);
		const FStructure *Target = Set.At(Loop.Value);
		if (Source == nullptr || Target == nullptr || PlaceHauler(Source->Id, Target->Id) == 0)
			UE_LOG(LogStellar, Warning, TEXT("Test site hauler not placed"));
	}
}

int32 AStructuresActor::NumRoadInstances() const
{
	int32 N = 0;
	for (const TPair<uint32, TArray<FBoxInstance>> &Pair : RoadVisuals)
		N += Pair.Value.Num();
	return N;
}

int32 AStructuresActor::NumHaulerComponents() const
{
	int32 N = 0;
	for (const TPair<uint32, TObjectPtr<USceneComponent>> &Pair : HaulerVisuals)
		if (Pair.Value != nullptr)
		{
			TArray<USceneComponent *> Parts;
			Pair.Value->GetChildrenComponents(true, Parts);
			N += 1 + Parts.Num();
		}
	return N;
}

void AStructuresActor::AddHaulerVisuals(const FHauler &H)
{
	if (Cube == nullptr || HaulerVisuals.Contains(H.Id))
		return;
	// A six-wheeled ore hauler, 6 m long (local X forward, Y right, Z up, metres, origin on the
	// ground): steel chassis, a yellow cab, a steel bed whose heap grows with the cargo, headlights,
	// and a roof light: green driving or transferring, amber waiting, red with no route.
	USceneComponent *Node = NewObject<USceneComponent>(this);
	Node->SetMobility(EComponentMobility::Movable);
	Node->SetupAttachment(Root);
	Node->RegisterComponent();
	// One instanced batch per mesh/material instead of one component per body panel/wheel.
	FKit::FMeshes M;
	M.Cube = Cube;
	M.Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	M.Tire = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Visual/Meshes/SM_Frontier_Tire.SM_Frontier_Tire"));
	M.Wheel = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Visual/Meshes/SM_Frontier_Wheel.SM_Frontier_Wheel"));
	FKit K(this, Node, M);
	K.Box(Steel, FVector(-.2, 0, .95), FVector(5.8, 2.15, .35));
	for (double Y : {-.85, .85})
		K.Box(Steel, FVector(-.2, Y, .68), FVector(5.7, .18, .36));
	K.Box(Accent, FVector(2, 0, 1.9), FVector(1.6, 2.05, 1.55));
	K.Box(ConcreteDark, FVector(2.82, 0, 2.13), FVector(.035, 1.8, .62));
	K.Box(ConcreteDark, FVector(2, 1.04, 2.13), FVector(1.2, .035, .62));
	K.Box(ConcreteDark, FVector(2, -1.04, 2.13), FVector(1.2, .035, .62));
	K.Box(Steel, FVector(-.85, 0, 1.22), FVector(3.8, 2.2, .12));
	for (double Y : {-1.1, 1.1})
	{
		K.Box(Accent, FVector(-.85, Y, 1.7), FVector(3.8, .08, .9));
		for (double X : {-2.5, -1.6, -.7, .2, .9})
			K.Box(Steel, FVector(X, Y * 1.04, 1.7), FVector(.07, .09, .95));
	}
	K.Box(Steel, FVector(-2.75, 0, 1.7), FVector(.1, 2.2, .9));
	for (double X : {2., -.7, -2.1})
		K.PipeBetween(Steel, FVector(X, -1.08, .55), FVector(X, 1.08, .55), .12);
	for (double Y : {-.8, .8})
		K.Box(Lamp, FVector(2.82, Y, 1.35), FVector(.04, .28, .12));
	K.Box(Steel, FVector(1.1, -1.15, 1.15), FVector(.65, .25, .12));
	// Wheel positions are immutable; only their local pitch changes, under a shared vehicle root.
	TArray<UInstancedStaticMeshComponent *> Wheels;
	for (UStaticMesh *Mesh : {M.Tire, M.Wheel})
	{
		if (!Mesh)
			continue;
		auto *Batch = NewObject<UInstancedStaticMeshComponent>(this);
		Batch->SetMobility(EComponentMobility::Movable);
		Batch->SetupAttachment(Node);
		Batch->SetStaticMesh(Mesh);
		Batch->SetMaterial(0, Mesh == M.Tire ? ConcreteDark.Get() : Steel.Get());
		Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Batch->SetCanEverAffectNavigation(false);
		Batch->RegisterComponent();
		for (double X : {2., -.7, -2.1})
			for (double Side : {-1., 1.})
				Batch->AddInstance(FTransform(FQuat::Identity, FVector(X, Side * (Mesh == M.Tire ? 1.08 : 1.18), .55) * UU,
											  FVector(Mesh == M.Tire ? 1.1 : 1., Mesh == M.Tire ? .35 : .12, Mesh == M.Tire ? 1.1 : 1.)),
								   false);
		Wheels.Add(Batch);
	}
	HaulerWheelBatches.Add(H.Id, MoveTemp(Wheels));
	UStaticMeshComponent *Heap = Box(Node, ConcreteDark, FVector(-0.85, 0, 1.4), FVector(3.5, 2.2, 0.01));
	if (auto *OreMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Visual/Meshes/SM_Rock_3.SM_Rock_3")))
		Heap->SetStaticMesh(OreMesh);
	Heap->SetVisibility(false);
	UStaticMeshComponent *Light = Box(Node, LampWorking, FVector(2.15, 0, 2.85), FVector(0.2, 0.18, 0.12));
	HaulerVisuals.Add(H.Id, Node);
	HaulerParts.Add(H.Id, TPair<UStaticMeshComponent *, UStaticMeshComponent *>(Heap, Light));
}

void AStructuresActor::RemoveHaulerVisuals(uint32 Id)
{
	if (TObjectPtr<USceneComponent> *Node = HaulerVisuals.Find(Id))
	{
		if (*Node != nullptr)
		{
			TArray<USceneComponent *> Parts;
			(*Node)->GetChildrenComponents(true, Parts);
			for (USceneComponent *Child : Parts)
				Child->DestroyComponent();
			(*Node)->DestroyComponent();
		}
		HaulerVisuals.Remove(Id);
	}
	HaulerParts.Remove(Id);
	HaulerWheelBatches.Remove(Id);
	HaulerWheelAngles.Remove(Id);
}

void AStructuresActor::UpdateHaulerVisuals()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarHaulerPresentation);
	if (Terrain == nullptr || !Terrain->IsInitialized())
		return;
	const auto *Viewer = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Viewer && Viewer->PlayerCameraManager ? Viewer->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	for (const FHauler &H : Haulers.All())
	{
		TObjectPtr<USceneComponent> *Node = HaulerVisuals.Find(H.Id);
		if (Node == nullptr || *Node == nullptr)
			continue;
		const FVector3d Up = H.Position.GetSafeNormal();
		// Stand on the road slab where there is one (its top is 5 cm above the centre line),
		// otherwise on the ground under the hauler.
		FVector3d Ground = H.Position;
		FVector3d Along = H.Heading;
		if (const FRoad *Road = Roads.At(H.Position, 0.5))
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
		const FTransform Pose = Frame(Ground, Tilted, Fwd);
		if (!(*Node)->GetComponentTransform().Equals(Pose, .001))
			(*Node)->SetWorldTransform(Pose);
		if (H.Velocity > .05 && FVector::DistSquared(Pose.GetLocation(), Eye) < FMath::Square(180 * UU))
		{
			double &Angle = HaulerWheelAngles.FindOrAdd(H.Id);
			Angle = FMath::Fmod(Angle + H.Velocity * GetWorld()->GetDeltaSeconds() / .55, UE_DOUBLE_TWO_PI);
			if (const auto *Wheels = HaulerWheelBatches.Find(H.Id))
				for (auto *Batch : *Wheels)
					for (int32 I = 0; I < Batch->GetInstanceCount(); ++I)
					{
						FTransform T;
						Batch->GetInstanceTransform(I, T, false);
						T.SetRotation(FQuat(FVector::YAxisVector, Angle));
						Batch->UpdateInstanceTransform(I, T, false, I == Batch->GetInstanceCount() - 1, true);
					}
		}
		if (const TPair<UStaticMeshComponent *, UStaticMeshComponent *> *Parts = HaulerParts.Find(H.Id))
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
			const bool bWaiting =
				H.Blocked.StartsWith(TEXT("waiting")) || H.Blocked.StartsWith(TEXT("queued")) || H.Blocked.StartsWith(TEXT("following"));
			UMaterialInterface *M = H.Blocked.IsEmpty() ? LampWorking.Get() : bWaiting ? LampStarved.Get() : LampDisconnected.Get();
			if (Parts->Value->GetMaterial(0) != M)
				Parts->Value->SetMaterial(0, M);
		}
	}
}
