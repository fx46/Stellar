#include "Game/QuarryDressing.h"
#include "Game/ExcavationFrontier.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Stellar.h"

using Stellar::UU;

AQuarryDressing::AQuarryDressing()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = .25f;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("QuarryGround"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;
	SpoilRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SpoilFill"));
	SpoilRoot->SetupAttachment(Root);
	SpoilRoot->SetMobility(EComponentMobility::Movable);
}

void AQuarryDressing::Setup(AStellarWorld* World, AExcavationFrontier* InFrontier)
{
	Planet = World; Frontier = InFrontier; Terrain = World->GetTerrain();
	SetActorTransform(Frontier->GetActorTransform());
	Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Visual/Materials/M_QuarryRock.M_QuarryRock"));
	for (int32 I = 0; I < 3; ++I)
		Shapes.Add(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Visual/Meshes/SM_Quarry_Fragment%d.SM_Quarry_Fragment%d"), I, I)));
	if (!Material || Shapes.Contains(nullptr)) return;
	BuildGround(); BuildSpoil();
	for (UInstancedStaticMeshComponent* C : Batches) C->RegisterComponent();
	EditHandle = Terrain->OnEdited.AddUObject(this, &AQuarryDressing::OnEdited);
	RefreshPresentation();
	UE_LOG(LogTemp, Display, TEXT("Quarry dressing: %d batches, %d ground fragments"), NumBatches(), NumFragments());
}

UInstancedStaticMeshComponent* AQuarryDressing::Batch(int32 Shape, bool bLarge, bool bPile)
{
	const int32 Key = Shape + (bLarge ? 3 : 0) + (bPile ? 6 : 0);
	if (auto** Found = ByKind.Find(Key)) return *Found;
	auto* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetupAttachment(bPile ? SpoilRoot : Root);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Shapes[Shape]); C->SetMaterial(0, Material);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bLarge || bPile);
	C->SetVisibleInRayTracing(bLarge || bPile);
	C->bAffectDistanceFieldLighting = bLarge || bPile;
	C->SetCullDistances(int32((bLarge || bPile ? 220. : 75.) * UU), int32((bLarge || bPile ? 320. : 125.) * UU));
	C->NumCustomDataFloats = 4;
	Batches.Add(C); ByKind.Add(Key, C);
	return C;
}

void AQuarryDressing::AddFragment(const FVector3d& Hit, const FVector3d& Normal, const FVector& Size, int32 Shape)
{
	const auto* St = Planet->GetStructures();
	if (St->GetSet().At(Hit, 1.0 + Size.GetMax() * .2) || St->GetRoads().At(Hit, .5 + Size.GetMax() * .5)) return;
	const auto Basis = Frontier->GetActorQuat();
	const FVector Local = GetActorTransform().InverseTransformPosition(Terrain->PlanetToWorld(Hit));
	// The cutter envelope, gallery and access stairs remain clear.
	const FVector Metres = Local / UU;
	if ((Metres.X > -16 && Metres.X < 45 && FMath::Abs(Metres.Y) < 8) ||
		(Metres.X > -24 && Metres.X < 23 && Metres.Y > 8 && Metres.Y < 16 && Metres.Z < 5)) return;
	const FVector N = Basis.UnrotateVector(Terrain->PlanetDirToWorld(Normal));
	const FVector Axis = (FMath::Abs(N.Z) < .9 ? FVector::UpVector : FVector::ForwardVector).Cross(N).GetSafeNormal();
	const FQuat Rotation = FRotationMatrix::MakeFromZX(N, Axis).ToQuat();
	const FTransform Transform(Rotation, Local - N * (Size.GetMax() > 1.8 ? .28 : .04) * UU, Size);
	auto* C = Batch(Shape, Size.GetMax() > 1.8);
	const int32 Index = C->AddInstance(Transform);
	// Match the terrain vertex factory's byte-normalized tint. Feeding linear geology values
	// here would make the instances much darker than the terrain's gamma-encoded vertex tint.
	const FColor Tint = Terrain->GetTerrain().VertexColor(Hit,FVector3f::ZeroVector,FVector3f(Normal),Terrain->GetEdits(),.25f);
	const FLinearColor Color = FLinearColor(Tint.R/255.f,Tint.G/255.f,Tint.B/255.f) * .72f;
	for (int32 Channel = 0; Channel < 3; ++Channel) C->SetCustomDataValue(Index, Channel, Color.Component(Channel), false);
	Fragments.Add({C, Index, Hit - Normal * .22, Transform, true});
}

void AQuarryDressing::BuildGround()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarQuarryGroundSetup);
	FRandomStream Rng(48271);
	const FVector3d O = Frontier->At(0, 0, 0);
	const FVector3d Up = (Frontier->At(0,0,1)-O), Right = (Frontier->At(0,1,0)-O), Forward = (Frontier->At(1,0,0)-O);
	auto Ground = [&](double X, double Y, double Scale)
	{
		FVector3d Hit;
		if (!Terrain->GetTerrain().Trace(Frontier->At(X,Y,30), -Up, 36, Terrain->GetEdits(), Hit)) return;
		const auto N = Terrain->Normal(Hit);
		if (N.Dot(Up) < .62) return;
		AddFragment(Hit, N, FVector(Scale, Scale * Rng.FRandRange(.65f,1.1f), Scale * Rng.FRandRange(.3f,.65f)), Rng.RandRange(0,2));
	};
	// Talus gathers against wall feet, not uniformly over the working floor.
	for (double Side : {-1., 1.})
		for (int32 I = 0; I < 130; ++I)
		{
			const double X = Rng.FRandRange(-21, 23), Y = Side * Rng.FRandRange(17.8,21.0);
			if (Side < 0 && FMath::Abs(X-3) < 7) continue; // original cavern access
			Ground(X, Y, Rng.FRandRange(.18f,.95f));
		}
	// The cliff silhouette is real terrain. Loose fragments gather on the new bench ledges.
	for (double Side : {-1.,1.})
		for (int32 I=0; I<90; ++I)
		{
			const double Centre = Side < 0 || I%2 ? 17. : -16.;
			Ground(Centre+Rng.FRandRange(-5,5),Side*Rng.FRandRange(23.5f,29.5f),Rng.FRandRange(.18f,.8f));
		}
	// Compacted gravel skirts the road edge; the travel lane and loading bays stay clear.
	for (const auto& Road : Planet->GetStructures()->GetRoads().All())
	{
		if (FVector3d::Dist((Road.Start+Road.End)*.5, O) > 140) continue;
		for (double D = 1; D < Road.Length(); D += 2.5)
			for (double Side : {-1., 1.})
			{
				const auto P = FMath::Lerp(Road.Start,Road.End,D/Road.Length()) + Road.Right()*Side*(Road.Width*.5+Rng.FRandRange(.75f,1.5f));
				const auto Delta = P-O;
				Ground(Delta.Dot(Forward), Delta.Dot(Right), Rng.FRandRange(.12f,.32f));
			}
	}
}

void AQuarryDressing::BuildSpoil()
{
	SpoilRoot->SetRelativeLocation(FVector(-18,-15,0)*UU);
	FRandomStream Rng(19237);
	for (int32 I = 0; I < 70; ++I)
	{
		const double A = I * 2.39996323, R = 2.1 * FMath::Sqrt((I+.5)/70.);
		const double Z = .15 + 1.3 * (1-R/2.5);
		const FTransform T(FRotator(Rng.FRandRange(-34,34),Rng.FRandRange(-180,180),Rng.FRandRange(-30,30)),
			FVector(FMath::Cos(A)*R,FMath::Sin(A)*R,Z)*UU, FVector(Rng.FRandRange(.55f,1.05f),Rng.FRandRange(.45f,.9f),Rng.FRandRange(1.2f,2.2f)));
		auto* C = Batch(I%3, false, true);
		const int32 Index = C->AddInstance(T);
		const FLinearColor Color = FLinearColor(.18f,.155f,.125f) * Rng.FRandRange(.65f,1.1f);
		for (int32 Channel = 0; Channel < 3; ++Channel) C->SetCustomDataValue(Index,Channel,Color.Component(Channel),false);
	}
}

void AQuarryDressing::OnEdited(const FEditResult& R)
{
	if (R.bChanged && R.Changed.IsValid) Dirty += R.Changed.ExpandBy(3);
}

void AQuarryDressing::RefreshPresentation()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarQuarryPresentation);
	if (!Frontier || !Terrain) return;
	SetActorHiddenInGame(!Frontier->GetState().bPresent);
	const auto* St = Planet->GetStructures();
	const bool LayoutChanged = RoadRevision != St->GetRoads().GetRevision() || StructureRevision != St->GetSet().GetGeometryRevision();
	RoadRevision = St->GetRoads().GetRevision(); StructureRevision = St->GetSet().GetGeometryRevision();
	TSet<UInstancedStaticMeshComponent*> Changed;
	if (Dirty.IsValid || LayoutChanged)
	{
		for (auto& F : Fragments)
		{
			if (!LayoutChanged && !Dirty.IsInsideOrOn(F.Anchor)) continue;
			const bool Visible = Terrain->Density(F.Anchor) < -.015 && !St->GetSet().At(F.Anchor, .8) && !St->GetRoads().At(F.Anchor,.8);
			if (Visible == F.bVisible) continue;
			F.bVisible = Visible;
			FTransform T = F.Transform;
			if (!Visible) T.SetScale3D(FVector::ZeroVector);
			F.Batch->UpdateInstanceTransform(F.Index,T,false,false,true);
			Changed.Add(F.Batch);
		}
		for (auto* C : Changed) C->MarkRenderStateDirty();
		Dirty = FBox3d(ForceInit);
	}
	const auto* Bin = St->GetFactory().Find(Frontier->GetState().SpoilDepot);
	const auto* Structure = St->GetSet().Find(Frontier->GetState().SpoilDepot);
	const bool AtChute = Structure && FVector3d::Dist(Structure->Position,Frontier->At(-19,-10,0)) < 1.;
	const int32 Stone = Bin && AtChute && Terrain->Density(Frontier->At(-18,-15,-.3)) < 0 ? Bin->Input.Count(EItemType::Stone) : 0;
	if (Stone != ShownStone)
	{
		ShownStone = Stone;
		SpoilRoot->SetVisibility(Stone > 0,true);
		const float Fill = FMath::Pow(float(Stone)/FFactory::DepotCapacity,1.f/3.f);
		SpoilRoot->SetRelativeScale3D(FVector(.4f+.6f*Fill,.4f+.6f*Fill,Fill*1.7f));
	}
}

int32 AQuarryDressing::VisibleFragments() const
{
	int32 Count = 0;
	for (const auto& F : Fragments)
	{
		FTransform T;
		Count += F.Batch->GetInstanceTransform(F.Index,T,false) && !T.GetScale3D().IsNearlyZero();
	}
	return Count;
}

bool AQuarryDressing::IsStockpileVisible() const { return SpoilRoot->IsVisible() && !IsHidden(); }

FVector3d AQuarryDressing::SampleAnchor() const
{
	for (const auto& F : Fragments) if (F.bVisible) return F.Anchor;
	return Frontier->At(0,0,0);
}

void AQuarryDressing::Tick(float Dt) { Super::Tick(Dt); RefreshPresentation(); }
void AQuarryDressing::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Terrain) Terrain->OnEdited.Remove(EditHandle);
	Super::EndPlay(Reason);
}
