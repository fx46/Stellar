#include "Terrain/PlanetTerrainActor.h"
#include "Stellar.h"
#include "ProceduralMeshComponent.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"

using Stellar::UU;

APlanetTerrainActor::APlanetTerrainActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("PlanetCentre"));
	RootComponent = Root;
}

void APlanetTerrainActor::Initialize()
{
	Terrain = MakeShared<FPlanetTerrain>(RadiusMeters, Seed, LeafSizeMeters);
	Edits = MakeShared<FTerrainEdits>(Terrain->LeafStride());
	if (TerrainMaterial == nullptr)
	{
		TerrainMaterial = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/M_TerrainHQ.M_TerrainHQ"));
  if (!TerrainMaterial) TerrainMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"));
		if (TerrainMaterial == nullptr)
			TerrainMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	}
	UE_LOG(LogStellar, Log, TEXT("Planet radius %.1f km, octree root level %d, leaf %.1f m (cells %.3f m)"),
		RadiusMeters / 1000.0, Terrain->Octree.RootLevel, LeafSizeMeters, Terrain->LeafStride());
}

void APlanetTerrainActor::SetPlanetTransform(const FVector& CenterWorld, const FQuat& Rotation)
{
	SetActorLocationAndRotation(CenterWorld, Rotation);
}

FVector3d APlanetTerrainActor::WorldToPlanet(const FVector& World) const
{
	return GetActorQuat().UnrotateVector(World - GetActorLocation()) / UU;
}

FVector APlanetTerrainActor::PlanetToWorld(const FVector3d& Planet) const
{
	return GetActorLocation() + GetActorQuat().RotateVector(Planet * UU);
}

FVector3d APlanetTerrainActor::WorldDirToPlanet(const FVector& Dir) const
{
	return GetActorQuat().UnrotateVector(Dir);
}

FVector APlanetTerrainActor::PlanetDirToWorld(const FVector3d& Dir) const
{
	return GetActorQuat().RotateVector(Dir);
}

bool APlanetTerrainActor::RequestEdit(const FEditOp& Op, TFunction<void(const FEditResult&)> OnDone)
{
	if (!Terrain.IsValid() || EditJob.IsValid())
		return false;
	TSharedRef<FPlanetTerrain> T = Terrain.ToSharedRef();
	TSharedRef<const FTerrainEdits> Current = Edits;
	EditDone = MoveTemp(OnDone);
	EditJob = Async(EAsyncExecution::ThreadPool, [T, Current, Op]()
	{
		FEditJobResult R;
		R.Edits = Current->Apply(Op, T->Field, R.Result);
		return R;
	});
	return true;
}

FEditResult APlanetTerrainActor::ApplyNow(TConstArrayView<FEditOp> Ops)
{
	WaitForJobs();
	FEditResult Result;
	Edits = Edits->ApplyAll(Ops, Terrain->Field, Result);
	OnEdited.Broadcast(Result);
	return Result;
}

void APlanetTerrainActor::SetEdits(TSharedRef<const FTerrainEdits> NewEdits)
{
	WaitForJobs();
	const FBox3d Changed = Edits->DifferenceBounds(NewEdits.Get());
	Edits = NewEdits;
	// Every built node an edit may have touched before or after must be remeshed: forget the
	// versions so the next job compares against the new snapshot.
	for (TPair<FNodeKey, FBuilt>& Pair : Built)
		if (Changed.IsValid && Changed.Intersect(Terrain->ReadBox(Pair.Key)))
			Pair.Value.EditVersion = MAX_uint32;
	AppliedFor = FVector3d(TNumericLimits<double>::Max());
	AppliedEditVersion = MAX_uint32;
	if (Changed.IsValid)
	{
		FEditResult R;
		R.bChanged = true;
		R.Changed = Changed;
		OnEdited.Broadcast(R);
	}
}

bool APlanetTerrainActor::CameraPlanet(FVector3d& Out) const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World != nullptr ? World->GetFirstPlayerController() : nullptr;
	if (PC == nullptr || PC->PlayerCameraManager == nullptr)
		return false;
	Out = WorldToPlanet(PC->PlayerCameraManager->GetCameraLocation());
	return true;
}

void APlanetTerrainActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Terrain.IsValid())
		return;

	DrainReleased();
	if (EditJob.IsValid() && EditJob.IsReady())
		FlushEdits();
	if (Job.IsValid())
	{
		if (!Job.IsReady())
			return;
		Pending = MakeUnique<FJobResult>(Job.Get());
		Job.Reset();
		Pending->Meshes.GetKeys(UploadKeys);
		UploadAt = 0;
	}
	if (Pending.IsValid())
	{
		StageUploads();
		if (Pending.IsValid())
			return;
	}

	FVector3d Cam;
	if (!CameraPlanet(Cam))
		return;
	const bool bEditsChanged = Edits->GetVersion() != AppliedEditVersion;
	if (!bEditsChanged && (bFreezeLod || FVector3d::Dist(Cam, AppliedFor) < 3.0))
		return;
	if (bFreezeLod && bHasCut)
		Cam = AppliedFor;

	TMap<FNodeKey, TPair<int32, uint32>> State;
	State.Reserve(Built.Num());
	for (const TPair<FNodeKey, FBuilt>& Pair : Built)
		State.Add(Pair.Key, TPair<int32, uint32>(Pair.Value.Mask, Pair.Value.EditVersion));
	TSharedRef<FPlanetTerrain> T = Terrain.ToSharedRef();
	TSharedRef<const FTerrainEdits> E = Edits;
	Job = Async(EAsyncExecution::ThreadPool, [T, E, Cam, State = MoveTemp(State)]() mutable
	{
		return RunJob(T, E, Cam, MoveTemp(State));
	});
}

APlanetTerrainActor::FJobResult APlanetTerrainActor::RunJob(TSharedRef<FPlanetTerrain> Terrain, TSharedRef<const FTerrainEdits> Edits,
	FVector3d Camera, TMap<FNodeKey, TPair<int32, uint32>> Built)
{
	FJobResult R;
	R.Camera = Camera;
	R.EditVersion = Edits->GetVersion();
	double T0 = FPlatformTime::Seconds();
	R.Cut = Terrain->Select(Camera, &Edits.Get());
	TSet<FNodeKey> Set(R.Cut);
	TArray<FNodeKey> Todo;
	for (const FNodeKey& K : R.Cut)
	{
		const int32 Mask = Terrain->Octree.CoarserFaces(K, Set);
		const uint32 Version = Edits->IsEmpty() ? 0 : Edits->VersionIn(Terrain->ReadBox(K));
		R.Masks.Add(K, Mask);
		R.Versions.Add(K, Version);
		const TPair<int32, uint32>* Had = Built.Find(K);
		if (Had == nullptr || Had->Key != Mask || Had->Value != Version)
			Todo.Add(K);
	}
	const double T1 = FPlatformTime::Seconds();
	R.SelectMs = (T1 - T0) * 1000.0;

	TArray<TSharedPtr<FNodeMeshData>> Meshes;
	Meshes.SetNum(Todo.Num());
	ParallelFor(Todo.Num(), [&](int32 I)
	{
		const FNodeKey& K = Todo[I];
		FTransvoxelMesh Mesh;
		Terrain->Mesh(K, R.Masks[K], &Edits.Get(), Mesh);
		if (Mesh.IsEmpty())
			return;
		TSharedPtr<FNodeMeshData> Data = MakeShared<FNodeMeshData>();
		const int32 Count = Mesh.Vertices.Num();
		Data->Vertices.SetNumUninitialized(Count);
		Data->Normals.SetNumUninitialized(Count);
		for (int32 V = 0; V < Count; V++)
		{
			Data->Vertices[V] = FVector(Mesh.Vertices[V]) * UU;
			Data->Normals[V] = FVector(Mesh.Normals[V]);
		}
		Data->Colors = MoveTemp(Mesh.Colors);
		Data->Triangles = MoveTemp(Mesh.Indices);
		Meshes[I] = Data;
	});
	for (int32 I = 0; I < Todo.Num(); I++)
		R.Meshes.Add(Todo[I], Meshes[I]);
	R.MeshMs = (FPlatformTime::Seconds() - T1) * 1000.0;
	return R;
}

void APlanetTerrainActor::Apply(FJobResult& Result)
{
	TSet<FNodeKey> InCut(Result.Cut);
	for (TPair<FNodeKey, FBuilt>& Pair : Staged)
	{
		if (FBuilt* Old = Built.Find(Pair.Key))
		{
			Triangles -= Old->Triangles;
			if (Old->Component != nullptr)
				ReleaseComponent(Old->Component);
		}
		FBuilt& B = Pair.Value;
		if (B.Component != nullptr)
			B.Component->SetMeshSectionVisible(0, true);
		Triangles += B.Triangles;
		Built.Add(Pair.Key, B);
	}
	Staged.Reset();
	StagedComponents.Reset();

	// Nodes whose mask and edits did not change keep their mesh; record the version anyway.
	for (const TPair<FNodeKey, uint32>& Pair : Result.Versions)
		if (FBuilt* B = Built.Find(Pair.Key))
			B->EditVersion = Pair.Value;

	TArray<FNodeKey> Gone;
	for (const TPair<FNodeKey, FBuilt>& Pair : Built)
		if (!InCut.Contains(Pair.Key))
			Gone.Add(Pair.Key);
	for (const FNodeKey& K : Gone)
	{
		const FBuilt& B = Built[K];
		if (B.Component != nullptr)
		{
			Triangles -= B.Triangles;
			ReleaseComponent(B.Component);
		}
		Built.Remove(K);
	}
	AppliedFor = Result.Camera;
	SelectMs = Result.SelectMs;
	MeshMs = Result.MeshMs;
	MeshedNodes = Result.Meshes.Num();
	bHasCut = true;
	// The job compared against the snapshot it was given; a newer one triggers another job.
	AppliedEditVersion = Result.EditVersion;
}

void APlanetTerrainActor::StageUploads(bool bUnlimited)
{
	const double Deadline = FPlatformTime::Seconds() + 0.002;
	int32 Uploaded = 0;
	while (Pending.IsValid() && UploadAt < UploadKeys.Num())
	{
		const FNodeKey K = UploadKeys[UploadAt++];
		FBuilt B;
		B.Mask = Pending->Masks[K];
		B.EditVersion = Pending->Versions[K];
		TSharedPtr<FNodeMeshData>& Mesh = Pending->Meshes[K];
		if (Mesh.IsValid())
		{
			FNodeMeshData& Data = *Mesh;
			UProceduralMeshComponent* C = AcquireComponent();
			C->SetVisibility(true);
			C->SetRelativeLocation(Terrain->Octree.Min(K) * UU);
			C->CreateMeshSection(0, Data.Vertices, Data.Triangles, Data.Normals, TArray<FVector2D>(), Data.Colors, TArray<FProcMeshTangent>(), false);
			// Keep the primitive registered/visible so resources are uploaded during staging.
			// Section visibility switches the cut without rebuilding thousands of render proxies.
			C->SetMeshSectionVisible(0, false);
			C->SetCustomPrimitiveDataVector3(0, Stellar::WrapPosition(Terrain->Octree.Min(K)));
   const FVector3d NodeMin=Terrain->Octree.Min(K);
   C->SetCustomPrimitiveDataFloat(3,float(FMath::Fmod(NodeMin.Length()-RadiusMeters,64.0)));
   C->SetCustomPrimitiveDataVector3(4,FVector(NodeMin.GetSafeNormal()));
			C->SetMaterial(0, TerrainMaterial);
			B.Component = C;
			B.Triangles = Data.Triangles.Num() / 3;
			StagedComponents.Add(C);
			Mesh.Reset(); // release worker buffers as soon as the component owns its copy
		}
		Staged.Add(K, B);
		++Uploaded;
		if (!bUnlimited && (Uploaded >= 32 || FPlatformTime::Seconds() >= Deadline))
			return;
	}
	if (Pending.IsValid() && UploadAt == UploadKeys.Num())
	{
		Apply(*Pending);
		Pending.Reset();
		UploadKeys.Reset();
	}
}

void APlanetTerrainActor::DrainReleased()
{
	const double Deadline = FPlatformTime::Seconds() + 0.001;
	while (Released.Num() > 0)
	{
		UProceduralMeshComponent* C = Released.Pop();
		C->ClearAllMeshSections();
		Pool.Add(C);
		if (FPlatformTime::Seconds() >= Deadline)
			break;
	}
}

UProceduralMeshComponent* APlanetTerrainActor::AcquireComponent()
{
	if (Pool.Num() > 0)
		return Pool.Pop();
	if (Released.Num() > 0)
		return Released.Pop();
	UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(this, NAME_None, RF_Transient);
	C->SetupAttachment(Root);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCollisionResponseToAllChannels(ECR_Ignore);
	C->bUseAsyncCooking = true;
	C->SetCastShadow(true);
	C->RegisterComponent();
	return C;
}

void APlanetTerrainActor::ReleaseComponent(UProceduralMeshComponent* Component)
{
	Component->SetMeshSectionVisible(0, false);
	Released.Add(Component);
}

void APlanetTerrainActor::FlushEdits()
{
	if (!EditJob.IsValid())
		return;
	FEditJobResult R = EditJob.Get();
	EditJob.Reset();
	Edits = R.Edits.ToSharedRef();
	TFunction<void(const FEditResult&)> Done = MoveTemp(EditDone);
	EditDone.Reset();
	if (Done)
		Done(R.Result);
	OnEdited.Broadcast(R.Result);
}

void APlanetTerrainActor::WaitForJobs()
{
	FlushEdits();
	if (Job.IsValid())
	{
		Pending = MakeUnique<FJobResult>(Job.Get());
		Job.Reset();
		Pending->Meshes.GetKeys(UploadKeys);
		UploadAt = 0;
	}
	if (Pending.IsValid())
		StageUploads(true);
}

void APlanetTerrainActor::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Job.IsValid())
		Job.Wait();
	if (EditJob.IsValid())
		EditJob.Wait();
	Super::EndPlay(Reason);
}
