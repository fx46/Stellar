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
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformTime.h"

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

bool AStructuresActor::ProgramHauler(uint32 Id, uint32 Source, uint32 Target, const FCargoProgram& Program, FString& Why)
{
	const FHauler* H = Haulers.Find(Id);
	if (!H) { Why = TEXT("Robot no longer exists"); return false; }
	if (!Program.IsValid()) { Why = TEXT("Invalid item or batch size"); return false; }
	if (!CheckHauler(Source,Target,Why)) return false;
	const auto* To = Set.Find(Target);
	for (const auto& Item : H->Cargo.Contents())
		if (!FHaulerSet::Accepts(*To,Item.Key)) { Why = TEXT("Unload carried cargo before choosing a destination that refuses it"); return false; }
	if (Program.Item != FCargoProgram::AnyItem && !FHaulerSet::Accepts(*To,EItemType(Program.Item)))
	{ Why = TEXT("Destination does not accept the selected item"); return false; }
	if (H->Source != Source || H->Target != Target) Haulers.Reassign(Id,Source,Target);
	Haulers.Find(Id)->Program = Program;
	Why.Reset();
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
	const FInventory Boarded=Haulers.Aggregate();
	for (const TPair<EItemType, int32> &P : Boarded.Contents())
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
	// Starter cargo robot: 2.6 x 1.5 m, low battery chassis, removable hopper and sensor bridge.
	// Presentation is independent of the padded CargoRobotTraffic collision profile.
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
	// The fixed body is one reusable Nanite mesh. Wheels, cargo and live status remain separate.
	if (RobotBody && !FParse::Param(FCommandLine::Get(),TEXT("legacyrobotbody")))
	{
		auto* Body=NewObject<UStaticMeshComponent>(this);
		Body->SetMobility(EComponentMobility::Movable);Body->SetupAttachment(Node);
		Body->SetStaticMesh(RobotBody);Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->SetCanEverAffectNavigation(false);Body->RegisterComponent();
	}
	else
	{
	FKit K(this, Node, M);
	K.Box(Steel, FVector(0,0,.39), FVector(2.4,1.12,.22));
	for (double Y : {-.47,.47})
	{
		K.Box(Steel,FVector(0,Y,.28),FVector(2.5,.13,.18));
		K.Box(Accent,FVector(-.82,Y,.64),FVector(.55,.13,.32));
	}
	// Rear battery cassette: cooling fins, latches and a recessed service connector.
	K.Box(ConcreteDark,FVector(-.83,0,.61),FVector(.6,.9,.3));
	for (int32 I=0; I<6; ++I)
		K.Box(ConcreteDark,FVector(-.85,-.34+I*.136,.775),FVector(.38,.065,.025));
	K.Box(Accent,FVector(-1.145,0,.63),FVector(.035,.28,.13));
	// A separate cargo module with four visible corner locks and protective side rails.
	K.Box(Steel,FVector(.15,0,.57),FVector(1.25,1.02,.15));
	for (double Y : {-.53,.53})
	{
		K.Box(Accent,FVector(.15,Y,.83),FVector(1.3,.075,.42));
		for (double X : {-.48,.78})
		{
			K.Box(ConcreteDark,FVector(X,Y,.8),FVector(.09,.1,.54));
			K.Box(ConcreteDark,FVector(X,Y,.56),FVector(.16,.16,.08));
		}
	}
	for (double X : {-.5,.8}) K.Box(ConcreteDark,FVector(X,0,.83),FVector(.08,1.04,.42));
	// Sensor bridge and front bumper: no human cab or windshield at this scale.
	for (double Y : {-.42,.42}) K.Box(ConcreteDark,FVector(.98,Y,.81),FVector(.1,.1,.75));
	K.Box(Accent,FVector(.98,0,1.16),FVector(.25,1.02,.14));
	K.Box(ConcreteDark,FVector(1.115,0,1.16),FVector(.025,.6,.075));
	K.Box(Steel,FVector(1.23,0,.4),FVector(.14,1.15,.16));
	for (double Y : {-.42,.42}) K.Box(Lamp,FVector(1.307,Y,.47),FVector(.025,.12,.055));
	}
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
		Batch->SetMaterial(0, Mesh == M.Tire ? Rubber.Get() : Steel.Get());
		Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Batch->SetCanEverAffectNavigation(false);
		Batch->RegisterComponent();
		for (double X : {-.78,.78})
			for (double Side : {-1., 1.})
				Batch->AddInstance(FTransform(FQuat::Identity, FVector(X, Side * (Mesh == M.Tire ? .63 : .715), .29) * UU,
											  FVector(Mesh == M.Tire ? .58 : .52, Mesh == M.Tire ? .22 : .07, Mesh == M.Tire ? .58 : .52)),
								   false);
		TArray<FTransform> Rest;for(int32 I=0;I<Batch->GetInstanceCount();++I){FTransform Pose;Batch->GetInstanceTransform(I,Pose,false);Rest.Add(Pose);}
		WheelTransforms.Add(Batch,MoveTemp(Rest));
		Wheels.Add(Batch);
	}
	HaulerWheelBatches.Add(H.Id, MoveTemp(Wheels));
	UStaticMeshComponent *Heap = Box(Node, ConcreteDark, FVector(.15, 0, .68), FVector(1.16, .92, 0.01));
	if (auto *OreMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Visual/Meshes/SM_Rock_3.SM_Rock_3")))
		Heap->SetStaticMesh(OreMesh);
	Heap->SetVisibility(false);
	UStaticMeshComponent *Light = Box(Node, LampWorking, FVector(.98, 0, 1.265), FVector(.09, .09, .06));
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
	HaulerPoseInputs.Remove(Id);
	if(const auto* Wheels=HaulerWheelBatches.Find(Id))for(auto* Batch:*Wheels)WheelTransforms.Remove(Batch);
	HaulerWheelBatches.Remove(Id);
	HaulerWheelAngles.Remove(Id);
}

bool AStructuresActor::GetHaulerVisualPose(uint32 Id, FTransform& Pose) const
{
	const auto* Node=HaulerVisuals.Find(Id);
	if (!Node || !*Node) return false;
	Pose=(*Node)->GetComponentTransform(); return true;
}

void AStructuresActor::UpdateHaulerVisuals()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarHaulerPresentation);
	static const bool Measure=FCString::Strifind(FCommandLine::Get(),TEXT("-fleetbench=")) != nullptr;
	static const bool LegacyWheels=FParse::Param(FCommandLine::Get(),TEXT("legacywheelupdates"));
	static const bool DisableCache=FParse::Param(FCommandLine::Get(),TEXT("nofleetposecache"));
    const double Start=Measure?FPlatformTime::Seconds():0;
	HaulerGroundQueries=0;HaulerWheelMs=0;HaulerWheelInstances=0;
	if (Terrain == nullptr || !Terrain->IsInitialized())
		return;
	const uint32 TerrainVersion=Terrain->GetEdits()->GetVersion(), RoadVersion=Roads.GetRevision();
	if(!HaulerPlanetFrame.Equals(Terrain->GetActorTransform(),.0001))
	{ HaulerPoseInputs.Reset(); HaulerPlanetFrame=Terrain->GetActorTransform(); }
	const auto *Viewer = GetWorld()->GetFirstPlayerController();
	const FVector Eye = Viewer && Viewer->PlayerCameraManager ? Viewer->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	for (const FHauler &H : Haulers.All())
	{
		TObjectPtr<USceneComponent> *Node = HaulerVisuals.Find(H.Id);
		if (Node == nullptr || *Node == nullptr)
			continue;
		FTransform Pose=(*Node)->GetComponentTransform();
		auto& Cached=HaulerPoseInputs.FindOrAdd(H.Id);
		if(DisableCache || !Cached.Position.Equals(H.Position,1e-9) || !Cached.Heading.Equals(H.Heading,1e-9) ||
			Cached.TerrainVersion!=TerrainVersion || Cached.RoadVersion!=RoadVersion)
		{
			const FVector3d Up = H.Position.GetSafeNormal();
			// Stand on the road slab where there is one (its top is 5 cm above the centre line),
			// otherwise on the ground under the hauler.
			FVector3d Ground = H.Position;
			FVector3d Along = H.Heading;
			if(const auto* Floor=Roads.FloorAt(H.Position))
			{
				Ground=H.Position-Floor->Up()*Floor->Local(H.Position).Z+Floor->Up()*.05;
				Along=H.Heading;
			}
			else if (const FRoad *Road = Roads.At(H.Position, 0.5))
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
				++HaulerGroundQueries;
				if (Terrain->GetTerrain().Trace(H.Position + Up * 4.0, -Up, 10.0, Terrain->GetEdits(), Hit))
					Ground = Hit;
			}
			const FVector3d Fwd = Along.GetSafeNormal();
			const FVector3d Tilted = (Up - Fwd * Up.Dot(Fwd)).GetSafeNormal();
			Pose = Frame(Ground, Tilted, Fwd);
			if (!(*Node)->GetComponentTransform().Equals(Pose, .001))
				(*Node)->SetWorldTransform(Pose);
			Cached.Position=H.Position;Cached.Heading=H.Heading;
			Cached.TerrainVersion=TerrainVersion;Cached.RoadVersion=RoadVersion;
		}
		if (H.Velocity > .05 && FVector::DistSquared(Pose.GetLocation(), Eye) < FMath::Square(90 * UU))
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(StellarRobotWheels);
            const double WheelStart=Measure?FPlatformTime::Seconds():0;
			double &Angle = HaulerWheelAngles.FindOrAdd(H.Id);
			Angle = FMath::Fmod(Angle + H.Velocity * GetWorld()->GetDeltaSeconds() / .29, UE_DOUBLE_TWO_PI);
			if (const auto *Wheels = HaulerWheelBatches.Find(H.Id))
				for (auto *Batch : *Wheels)
                {
                    HaulerWheelInstances+=Batch->GetInstanceCount();
                    if(!LegacyWheels)
                    {
                        auto& Poses=WheelTransforms.FindChecked(Batch);
                        for(auto& T:Poses)T.SetRotation(FQuat(FVector::YAxisVector,Angle));
                        Batch->BatchUpdateInstancesTransforms(0,Poses,false,true,true);
                        continue;
                    }
					for (int32 I = 0; I < Batch->GetInstanceCount(); ++I)
					{
						FTransform T;
						Batch->GetInstanceTransform(I, T, false);
						T.SetRotation(FQuat(FVector::YAxisVector, Angle));
						Batch->UpdateInstanceTransform(I, T, false, I == Batch->GetInstanceCount() - 1, true);
					}
                }
            if(Measure)HaulerWheelMs+=(FPlatformTime::Seconds()-WheelStart)*1000.;
		}
		if (const TPair<UStaticMeshComponent *, UStaticMeshComponent *> *Parts = HaulerParts.Find(H.Id))
		{
			const double Fill = double(H.Cargo.Total()) / FHaulerSet::Capacity;
			const float Height = float(0.36 * Fill);
			if (Parts->Key->IsVisible() != (Fill > 0.0)) Parts->Key->SetVisibility(Fill > 0.0);
			if (Fill > 0.0)
			{
				const FVector Position = FVector(.15, 0, .65 + Height * 0.5) * UU;
				if (!Parts->Key->GetRelativeLocation().Equals(Position, .001)) Parts->Key->SetRelativeLocation(Position);
				const FVector Scale(1.16, .92, FMath::Max(0.02f, Height));
				if (!Parts->Key->GetRelativeScale3D().Equals(Scale, .0001)) Parts->Key->SetRelativeScale3D(Scale);
			}
			// Green working, amber waiting its turn (queued, following, at a junction), red stuck (no route, deadlock).
			const bool bWaiting =
				H.Blocked.StartsWith(TEXT("waiting")) || H.Blocked.StartsWith(TEXT("queued")) || H.Blocked.StartsWith(TEXT("following"));
			UMaterialInterface *M = H.Blocked.IsEmpty() ? LampWorking.Get() : bWaiting ? LampStarved.Get() : LampDisconnected.Get();
			if (Parts->Value->GetMaterial(0) != M)
				Parts->Value->SetMaterial(0, M);
		}
	}
	if (Measure) HaulerPresentationMs=(FPlatformTime::Seconds()-Start)*1000.;
}
