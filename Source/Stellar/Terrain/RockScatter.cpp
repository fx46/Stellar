#include "Terrain/RockScatter.h"
#include "Stellar.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
using Stellar::UU;

ARockScatter::ARockScatter()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("PlanetCentre"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;
}
void ARockScatter::Setup(APlanetTerrainActor *InTerrain, UMaterialInterface *InMaterial)
{
	Terrain = InTerrain;
	Material=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/M_WorkshopRock.M_WorkshopRock"));
	if(!Material)Material=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/M_Rock.M_Rock"));
	if (!Material)
		Material = InMaterial;
	SetActorLocationAndRotation(Terrain->GetActorLocation(), Terrain->GetActorQuat());
	EditHandle = Terrain->OnEdited.AddUObject(this, &ARockScatter::OnTerrainEdited);
	for (int32 I = 0; I < 8; ++I)
	{
		UStaticMesh *Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Visual/Meshes/SM_Rock_%d.SM_Rock_%d"), I, I));
		if (!Mesh)
			Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		Shapes.Add(Mesh);
	}
}
void ARockScatter::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Job.IsValid())
		Job.Wait();
	if (Terrain)
		Terrain->OnEdited.Remove(EditHandle);
	Super::EndPlay(Reason);
}
void ARockScatter::OnTerrainEdited(const FEditResult &R)
{
	if (!R.bChanged)
		return;
	++Epoch;
	const FBox3d Box = R.Changed.ExpandBy(3);
	for (const auto &Pair : Tiles)
	{
		const FVector3d Lo = FVector3d(Pair.Key) * TileSize;
		if (Box.Intersect(FBox3d(Lo, Lo + FVector3d(TileSize))))
			Dirty.Add(Pair.Key);
	}
}
UInstancedStaticMeshComponent *ARockScatter::Batch(const FIntVector &Region, int32 Shape, bool bShadow)
{
	const FIntVector Key(Region.X * 16 + Shape + (bShadow ? 8 : 0), Region.Y, Region.Z);
	if (auto *Found = Batches.Find(Key))
		return Found->Get();
	UInstancedStaticMeshComponent *C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetupAttachment(Root);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Shapes[Shape]);
	C->SetMaterial(0, Material);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	C->bAffectDistanceFieldLighting = bShadow;
	C->bAffectDynamicIndirectLighting = bShadow;
	C->NumCustomDataFloats = 4;
	C->SetRemoveSwap();
	C->SetRelativeLocation(FVector3d(Region) * BatchSize * UU);
	C->SetCullDistances(bShadow ? 15000 : 9000, bShadow ? 20000 : 13000);
	C->RegisterComponent();
	AllBatches.Add(C);
	Batches.Add(Key, C);
	return C;
}
void ARockScatter::ReleaseTile(const FIntVector &Key)
{
	FTile *T = Tiles.Find(Key);
	if (!T)
		return;
	for (const FInstance &I : T->Instances)
		if (I.Component)
			I.Component->RemoveInstanceById(I.Id);
	Rocks -= T->Instances.Num();
	Tiles.Remove(Key);
}
void ARockScatter::Apply(FTileResult &R)
{
	if (R.Epoch != Epoch || !Wanted.Contains(R.Key))
		return;
	ReleaseTile(R.Key);
	FTile &Tile = Tiles.Add(R.Key);
	for (const FPlacement &P : R.Placements)
	{
		const FIntVector Region(int32(FMath::FloorToDouble(P.Position.X / BatchSize)), int32(FMath::FloorToDouble(P.Position.Y / BatchSize)),
								int32(FMath::FloorToDouble(P.Position.Z / BatchSize)));
		UInstancedStaticMeshComponent *C = Batch(Region, P.Shape, P.bShadow);
		const FTransform Transform(P.Rotation, (P.Position - FVector3d(Region) * BatchSize) * UU, P.Scale);
		const FPrimitiveInstanceId Id = C->AddInstanceById(Transform, false);
		const float Color[] = {P.Color.R, P.Color.G, P.Color.B, 1.f};
		C->SetCustomDataById(Id, MakeArrayView(Color));
		Tile.Instances.Add({C, Id});
		++Rocks;
	}
	Dirty.Remove(R.Key);
}
void ARockScatter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarRockScatter);
	if (!Terrain || !Terrain->HasTerrain())
		return;
	const APlayerController *PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager)
		return;
	const FVector3d Cam = Terrain->WorldToPlanet(PC->PlayerCameraManager->GetCameraLocation());
	if (FVector3d::Dist(Cam, WantedFor) > 8)
	{
		WantedFor = Cam;
		Wanted.Reset();
		const FIntVector C(int32(FMath::FloorToDouble(Cam.X / TileSize)), int32(FMath::FloorToDouble(Cam.Y / TileSize)),
						   int32(FMath::FloorToDouble(Cam.Z / TileSize)));
		const int32 N = int32(FMath::CeilToDouble(Reach / TileSize));
		for (int32 X = -N; X <= N; ++X)
			for (int32 Y = -N; Y <= N; ++Y)
				for (int32 Z = -N; Z <= N; ++Z)
				{
					const FIntVector Key = C + FIntVector(X, Y, Z);
					const FVector3d Centre = (FVector3d(Key) + .5) * TileSize;
					if (FVector3d::Dist(Centre, Cam) <= Reach && FMath::Abs(Terrain->Density(Centre)) <= TileSize * .9)
						Wanted.Add(Key);
				}
		Wanted.Sort([&](const FIntVector &A, const FIntVector &B) {
			return FVector3d::DistSquared((FVector3d(A) + .5) * TileSize, Cam) < FVector3d::DistSquared((FVector3d(B) + .5) * TileSize, Cam);
		});
		TArray<FIntVector> Gone;
		for (const auto &Pair : Tiles)
			if (FVector3d::Dist((FVector3d(Pair.Key) + .5) * TileSize, Cam) > Reach * 1.3)
				Gone.Add(Pair.Key);
		for (const FIntVector &Key : Gone)
			ReleaseTile(Key);
		for (auto It = Batches.CreateIterator(); It; ++It)
			if (It.Value()->GetInstanceCount() == 0)
			{
				UInstancedStaticMeshComponent *C0 = It.Value();
				C0->DestroyComponent();
				AllBatches.RemoveSwap(C0);
				It.RemoveCurrent();
			}
	}
	if (Job.IsValid())
	{
		if (!Job.IsReady())
			return;
		TArray<FTileResult> Results = Job.Get();
		Job.Reset();
		for (FTileResult &R : Results)
			Apply(R);
	}
	TArray<FIntVector> Todo;
	for (const FIntVector &Key : Wanted)
		if (!Tiles.Contains(Key) || Dirty.Contains(Key))
		{
			Todo.Add(Key);
			if (Todo.Num() >= 3)
				break;
		}
	if (Todo.IsEmpty())
		return;
	const TSharedRef<const FPlanetTerrain> T = Terrain->GetTerrainSnapshot();
	const TSharedRef<const FTerrainEdits> E = Terrain->GetEditsSnapshot();
	Job = Async(EAsyncExecution::ThreadPool, [T, E, Todo = MoveTemp(Todo), C = Clearings, Version = Epoch]() {
		TRACE_CPUPROFILER_EVENT_SCOPE(StellarRockPlacementWorker);
		TArray<FTileResult> Out;
		Out.SetNum(Todo.Num());
		ParallelFor(Todo.Num(), [&](int32 I) { Out[I] = PlaceTile(Todo[I], Version, T.Get(), &E.Get(), C); });
		return Out;
	});
}

ARockScatter::FTileResult ARockScatter::PlaceTile(const FIntVector &Key, uint64 Version, const FPlanetTerrain &T, const FTerrainEdits *Edits,
												  const TArray<TPair<FVector3d, double>> &Clearings)
{
	FTileResult Result;
	Result.Key = Key;
	Result.Epoch = Version;
	const FVector3d Origin = FVector3d(Key) * TileSize;
	const uint32 Seed = HashCombineFast(HashCombineFast(GetTypeHash(Key.X), GetTypeHash(Key.Y)), GetTypeHash(Key.Z));
	FRandomStream Rng{int32(Seed)};

	const FVector3d Mid = Origin + FVector3d(TileSize * 0.5);
	const FVector3d MidUp = Mid.GetSafeNormal();
	const FHeightLayers L = T.Field.Layers(MidUp.X * T.Field.GetRadius(), MidUp.Y * T.Field.GetRadius(), MidUp.Z * T.Field.GetRadius());
	// More and bigger rock near outcrops and in the ranges' foothills; a scatter everywhere else.
	const double Rocky = FMath::Clamp(L.Outcrop / 6.0 + L.RangeMask, 0.0, 1.0);
	// Scree: rock that fell and gathered at the foot of a slope - where the ground rises steeply
	// within 20 m of the tile, there are more stones and boulders, and they may lie on the apron's
	// own grade.
	double Rise = 0;
	{
		const double Rr = T.Field.GetRadius(), H0 = L.Total();
		const FVector3d Side = (FMath::Abs(MidUp.Z) < .9 ? FVector3d(0, 0, 1) : FVector3d(1, 0, 0)).Cross(MidUp).GetSafeNormal();
		const FVector3d Fore = MidUp.Cross(Side);
		for (const FVector3d &D : {Side, -Side, Fore, -Fore})
			Rise = FMath::Max(Rise, T.Field.Height((MidUp * Rr + D * 20.0).GetSafeNormal()) - H0);
	}
	const double Scree = FMath::Clamp((Rise - 3.0) / 15.0, 0.0, 1.0);
	const int32 Count = 7 + Rng.RandRange(0, 6) + int32(Rocky * 22) + int32(Scree * 30);

	for (int32 I = 0; I < Count; I++)
	{
		const FVector3d Try = Origin + FVector3d(Rng.FRand(), Rng.FRand(), Rng.FRand()) * TileSize;
		const double Kind = Rng.FRand();
		const double Size = Kind < 0.7 - Scree * 0.25 ? Rng.FRandRange(0.12, 0.4)
			: Kind < 0.95 - Rocky * 0.1 - Scree * 0.1 ? Rng.FRandRange(0.4, 1.0) : Rng.FRandRange(1.2, 2.8);
		const FVector3d Up = Try.GetSafeNormal();
		FVector3d Hit;
		if (!T.Trace(Try + Up * 30.0, -Up, 60.0, Edits, Hit))
			continue;
		// Each ground point belongs to one tile.
		if (FIntVector(int32(FMath::FloorToDouble(Hit.X / TileSize)), int32(FMath::FloorToDouble(Hit.Y / TileSize)),
					   int32(FMath::FloorToDouble(Hit.Z / TileSize))) != Key)
			continue;
		const FVector3d N = T.Normal(Hit, Edits, 0.5);
		if (N.Dot(Up) < 0.8 - Scree * 0.15)
			continue;
		if (Edits != nullptr && !Edits->IsEmpty() && Edits->Touches(FBox3d(Hit, Hit).ExpandBy(Size + 1.0)))
			continue;
		if (Clearings.ContainsByPredicate(
				[&Hit](const TPair<FVector3d, double> &C) { return FVector3d::DistSquared(Hit, C.Key) < C.Value * C.Value; }))
			continue;

		// Colour: the ground's, a little darker and greyer - bare stone.
		const FHeightLayers Here = T.Field.Layers(Up.X * T.Field.GetRadius(), Up.Y * T.Field.GetRadius(), Up.Z * T.Field.GetRadius());
		FLinearColor Stone =
			FMath::Lerp(T.Field.SurfaceColor(Here, Hit.Length() - T.Field.GetRadius(), 1.f), T.Field.CliffColor(Hit, Here, 0.25), 0.55f);
		Stone *= Rng.FRandRange(0.7f, 0.95f);

		const FVector3d Scale = FVector3d(Rng.FRandRange(.8, 1.3), Rng.FRandRange(.8, 1.3), Rng.FRandRange(.45, .85)) * Size;
		const FVector3d Side = (FMath::Abs(N.Z) < .9 ? FVector3d(0, 0, 1) : FVector3d(1, 0, 0)).Cross(N).GetSafeNormal();
		const double Turn = Rng.FRandRange(0, UE_DOUBLE_PI * 2);
		const FVector3d Ax = Side * FMath::Cos(Turn) + N.Cross(Side) * FMath::Sin(Turn);
		FPlacement P;
		P.Position = Hit + N * (Scale.Z * .175);
		P.Scale = Scale;
		P.Rotation = FRotationMatrix::MakeFromXZ(Ax, N).ToQuat();
		P.Color = Stone;
		P.Shape = Rng.RandRange(0, 7);
		P.bShadow = Size >= .6;
		Result.Placements.Add(P);
	}
	return Result;
}
