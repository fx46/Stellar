#include "Terrain/PlanetTerrainActor.h"
#include "Stellar.h"
#include "Terrain/TerrainSectionComponent.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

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
	FParse::Value(FCommandLine::Get(), TEXT("-terraingroupmin="), Grouping.MinLevel);
	FParse::Value(FCommandLine::Get(), TEXT("-terraingrouplevels="), Grouping.Levels);
	Grouping.Levels = FMath::Clamp(Grouping.Levels, 1, 4);
	if (TerrainMaterial == nullptr) TerrainMaterial=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/M_WorkshopTerrain.M_WorkshopTerrain"));
	if (TerrainMaterial == nullptr)
	{
		if (!FParse::Param(FCommandLine::Get(), TEXT("noquarrydress")) && !FParse::Param(FCommandLine::Get(), TEXT("nofrontier")) &&
			!FParse::Param(FCommandLine::Get(), TEXT("notestsite")))
			TerrainMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Visual/Materials/M_TerrainQuarry.M_TerrainQuarry"));
		if (TerrainMaterial == nullptr)
			TerrainMaterial = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/M_TerrainHQ.M_TerrainHQ"));
  if (!TerrainMaterial) TerrainMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"));
		if (TerrainMaterial == nullptr)
			TerrainMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	}
	UE_LOG(LogStellar, Log, TEXT("Planet radius %.1f km, octree root level %d, leaf %.1f m (cells %.3f m), merged sections from level %d, %d levels up"),
		RadiusMeters / 1000.0, Terrain->Octree.RootLevel, LeafSizeMeters, Terrain->LeafStride(), Grouping.MinLevel, Grouping.Levels);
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
		BeginStaging(Job.Consume());
		Job.Reset();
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

	FJobInput Input;
	Input.Built.Reserve(Built.Num());
	for (const TPair<FNodeKey, FBuilt>& Pair : Built)
		Input.Built.Add(Pair.Key, TPair<int32, uint32>(Pair.Value.Mask, Pair.Value.EditVersion));
	Input.Parts = Parts;
	Input.Grouping = Grouping;
	Input.Groups.Reserve(Groups.Num());
	for (const TPair<FNodeKey, FGroup>& Pair : Groups)
		Input.Groups.Add(Pair.Key, Pair.Value.Members);
	TSharedRef<FPlanetTerrain> T = Terrain.ToSharedRef();
	TSharedRef<const FTerrainEdits> E = Edits;
	Job = Async(EAsyncExecution::ThreadPool, [T, E, Cam, Input = MoveTemp(Input)]() mutable
	{
		return RunJob(T, E, Cam, MoveTemp(Input));
	});
}

APlanetTerrainActor::FJobResult APlanetTerrainActor::RunJob(TSharedRef<FPlanetTerrain> Terrain, TSharedRef<const FTerrainEdits> Edits,
	FVector3d Camera, FJobInput Input)
{
	FJobResult R;
	R.Camera = Camera;
	R.EditVersion = Edits->GetVersion();
	double T0 = FPlatformTime::Seconds();
	const TArray<FNodeKey> Selected = Terrain->Select(Camera, &Edits.Get());
	// Transition masks see the whole selection, so leaving empty nodes out changes no mesh.
	const TSet<FNodeKey> Set(Selected);
	TArray<FNodeKey> Todo;
	R.Cut.Reserve(Selected.Num());
	for (const FNodeKey& K : Selected)
	{
		const uint32 Version = Edits->IsEmpty() ? 0 : Edits->VersionIn(Terrain->ReadBox(K));
		// The height bounds are conservative: around the rough ground most selected nodes "may hold"
		// surface and mesh to nothing. A node that did, with no edit in reach, stays out of the cut
		// (it is neither meshed again nor kept resident) until an edit reaches it.
		if (Version == 0 && Terrain->IsKnownEmpty(K))
			continue;
		R.Cut.Add(K);
		const int32 Mask = Terrain->Octree.CoarserFaces(K, Set);
		R.Masks.Add(K, Mask);
		R.Versions.Add(K, Version);
		const TPair<int32, uint32>* Had = Input.Built.Find(K);
		if (Had == nullptr || Had->Key != Mask || Had->Value != Version)
			Todo.Add(K);
	}
	const double T1 = FPlatformTime::Seconds();
	R.SelectMs = (T1 - T0) * 1000.0;

	// Mesh what changed. Standalone nodes get their section's buffers filled here; grouped nodes
	// keep their mesh for the group's section, built below.
	TArray<FNodeResult> Out;
	Out.SetNum(Todo.Num());
	ParallelFor(Todo.Num(), [&](int32 I)
	{
		const FNodeKey& K = Todo[I];
		FTransvoxelMesh Mesh;
		Terrain->Mesh(K, R.Masks[K], &Edits.Get(), Mesh);
		if (Mesh.IsEmpty())
		{
			if (R.Versions[K] == 0) // no edit reaches it: empty for good
				Terrain->RememberEmpty(K);
			return;
		}
		FTerrainMeshPartPtr Part = FTerrainMeshPart::FromMesh(MoveTemp(Mesh.Vertices), Mesh.Normals, MoveTemp(Mesh.Colors),
			MoveTemp(Mesh.Indices), float(UU));
		Out[I].Triangles = Part->NumTriangles();
		if (Input.Grouping.IsGrouped(K))
		{
			Out[I].Part = MoveTemp(Part);
			return;
		}
		const FTerrainMeshPart* P = Part.Get();
		const FVector3f Zero = FVector3f::ZeroVector;
		Out[I].Section = UTerrainSectionComponent::BuildRenderData(MakeArrayView(&P, 1), MakeArrayView(&Zero, 1));
	});
	for (int32 I = 0; I < Todo.Num(); I++)
		R.Nodes.Add(Todo[I], MoveTemp(Out[I]));

	// Groups: rebuilt when a member was remeshed or the set of meshed members changed.
	auto PartOf = [&R, &Input](const FNodeKey& K) -> const FTerrainMeshPart*
	{
		if (const FNodeResult* N = R.Nodes.Find(K))
			return N->Part.Get();
		const FTerrainMeshPartPtr* P = Input.Parts.Find(K);
		return P != nullptr ? P->Get() : nullptr;
	};
	TMap<FNodeKey, TArray<FNodeKey>> NewGroups;
	TSet<FNodeKey> Dirty;
	for (const FNodeKey& K : R.Cut)
	{
		if (!Input.Grouping.IsGrouped(K))
			continue;
		const FNodeKey G = Input.Grouping.GroupOf(K);
		const FNodeResult* N = R.Nodes.Find(K);
		if (N != nullptr && N->Part.IsValid())
			Dirty.Add(G);
		if (PartOf(K) != nullptr)
			NewGroups.FindOrAdd(G).Add(K);
	}
	for (TPair<FNodeKey, TArray<FNodeKey>>& Pair : NewGroups)
	{
		Pair.Value.Sort([](const FNodeKey& A, const FNodeKey& B)
		{
			return A.X != B.X ? A.X < B.X : A.Y != B.Y ? A.Y < B.Y : A.Z < B.Z;
		});
		const TArray<FNodeKey>* Old = Input.Groups.Find(Pair.Key);
		if (Old == nullptr || *Old != Pair.Value)
			Dirty.Add(Pair.Key);
	}
	for (const TPair<FNodeKey, TArray<FNodeKey>>& Pair : Input.Groups)
		if (!NewGroups.Contains(Pair.Key))
			Dirty.Add(Pair.Key);
	const TArray<FNodeKey> DirtyGroups = Dirty.Array();
	TArray<FGroupResult> GroupOut;
	GroupOut.SetNum(DirtyGroups.Num());
	ParallelFor(DirtyGroups.Num(), [&](int32 I)
	{
		const TArray<FNodeKey>* Members = NewGroups.Find(DirtyGroups[I]);
		if (Members == nullptr)
			return; // nothing meshed left: the group's section goes
		const FVector3d Origin = Terrain->Octree.Min(DirtyGroups[I]);
		TArray<const FTerrainMeshPart*> Ps;
		TArray<FVector3f> Offsets;
		Ps.Reserve(Members->Num());
		Offsets.Reserve(Members->Num());
		FGroupResult& G = GroupOut[I];
		for (const FNodeKey& M : *Members)
		{
			const FTerrainMeshPart* P = PartOf(M);
			Ps.Add(P);
			Offsets.Add(FVector3f((Terrain->Octree.Min(M) - Origin) * UU));
			G.Triangles += P->NumTriangles();
		}
		G.Members = *Members;
		G.Section = UTerrainSectionComponent::BuildRenderData(Ps, Offsets);
	});
	for (int32 I = 0; I < DirtyGroups.Num(); I++)
		R.Groups.Add(DirtyGroups[I], MoveTemp(GroupOut[I]));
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
			B.Component->SetVisibility(true); // adds the proxy over buffers uploaded while staging
		Triangles += B.Triangles;
		Built.Add(Pair.Key, B);
	}
	Staged.Reset();
	for (TPair<FNodeKey, FGroup>& Pair : StagedGroups)
	{
		if (FGroup* Old = Groups.Find(Pair.Key))
		{
			Triangles -= Old->Triangles;
			if (Old->Component != nullptr)
				ReleaseComponent(Old->Component);
			Groups.Remove(Pair.Key);
		}
		FGroup& G = Pair.Value;
		if (G.Component != nullptr)
		{
			G.Component->SetVisibility(true);
			Triangles += G.Triangles;
			Groups.Add(Pair.Key, MoveTemp(G));
		}
	}
	StagedGroups.Reset();
	StagedComponents.Reset();

	// Keep the meshes of remeshed grouped nodes for the next group rebuilds.
	for (TPair<FNodeKey, FNodeResult>& Pair : Result.Nodes)
		if (Grouping.IsGrouped(Pair.Key))
		{
			if (Pair.Value.Part.IsValid())
				Parts.Add(Pair.Key, MoveTemp(Pair.Value.Part));
			else
				Parts.Remove(Pair.Key);
		}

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
		Parts.Remove(K);
	}
	AppliedFor = Result.Camera;
	SelectMs = Result.SelectMs;
	MeshMs = Result.MeshMs;
	MeshedNodes = Result.Nodes.Num();
	bHasCut = true;
	// The job compared against the snapshot it was given; a newer one triggers another job.
	AppliedEditVersion = Result.EditVersion;
	LogStats();
}

void APlanetTerrainActor::BeginStaging(FJobResult&& Result)
{
	Pending = MakeUnique<FJobResult>(MoveTemp(Result));
	Pending->Nodes.GetKeys(UploadKeys);
	Pending->Groups.GetKeys(GroupKeys);
	UploadAt = 0;
	GroupAt = 0;
}

UTerrainSectionComponent* APlanetTerrainActor::StageSection(const FNodeKey& Origin, FTerrainSectionDataPtr&& Section)
{
	UTerrainSectionComponent* C = AcquireComponent();
	// Hidden while staged: no scene proxy yet, but the buffers start uploading now, so the swap
	// only creates proxies (static draw path, cached draw commands) over ready buffers.
	const FVector3d Min = Terrain->Octree.Min(Origin);
	C->SetRelativeLocation(Min * UU);
	C->SetSectionData(MoveTemp(Section));
	C->SetCustomPrimitiveDataVector3(0, Stellar::WrapPosition(Min));
	C->SetCustomPrimitiveDataFloat(3, float(FMath::Fmod(Min.Length() - RadiusMeters, 64.0)));
	C->SetCustomPrimitiveDataVector3(4, FVector(Min.GetSafeNormal()));
	C->SetMaterial(0, TerrainMaterial);
	StagedComponents.Add(C);
	return C;
}

void APlanetTerrainActor::StageUploads(bool bUnlimited)
{
	const double Deadline = FPlatformTime::Seconds() + 0.002;
	int32 Uploaded = 0;
	auto OutOfTime = [&]() { return !bUnlimited && (Uploaded >= 32 || FPlatformTime::Seconds() >= Deadline); };
	while (Pending.IsValid() && UploadAt < UploadKeys.Num())
	{
		const FNodeKey K = UploadKeys[UploadAt++];
		FBuilt B;
		B.Mask = Pending->Masks[K];
		B.EditVersion = Pending->Versions[K];
		FNodeResult& N = Pending->Nodes[K];
		if (N.Section.IsValid())
		{
			B.Triangles = N.Triangles;
			B.Component = StageSection(K, MoveTemp(N.Section));
			++Uploaded;
		}
		Staged.Add(K, B);
		if (OutOfTime())
			return;
	}
	while (Pending.IsValid() && GroupAt < GroupKeys.Num())
	{
		const FNodeKey G = GroupKeys[GroupAt++];
		FGroupResult& R = Pending->Groups[G];
		FGroup Group;
		if (R.Section.IsValid())
		{
			Group.Triangles = R.Triangles;
			Group.Members = MoveTemp(R.Members);
			Group.Component = StageSection(G, MoveTemp(R.Section));
			++Uploaded;
		}
		StagedGroups.Add(G, MoveTemp(Group));
		if (OutOfTime())
			return;
	}
	if (Pending.IsValid())
	{
		Apply(*Pending);
		Pending.Reset();
		UploadKeys.Reset();
		GroupKeys.Reset();
	}
}

int32 APlanetTerrainActor::NumSections() const
{
	int32 N = Groups.Num();
	for (const TPair<FNodeKey, FBuilt>& Pair : Built)
		N += Pair.Value.Component != nullptr ? 1 : 0;
	return N;
}

SIZE_T APlanetTerrainActor::KeptMeshBytes() const
{
	SIZE_T Bytes = Parts.GetAllocatedSize();
	for (const TPair<FNodeKey, FTerrainMeshPartPtr>& Pair : Parts)
		Bytes += sizeof(FTerrainMeshPart) + Pair.Value->GetAllocatedSize();
	return Bytes;
}

void APlanetTerrainActor::LogStats()
{
	const double Now = FPlatformTime::Seconds();
	if (Now - LastStatsLog < 10.0)
		return;
	LastStatsLog = Now;
	UE_LOG(LogStellar, Log, TEXT("Terrain cut: %d nodes, %d sections (%d merged groups), %.2f M triangles, %.1f MB kept meshes, %d known empty nodes"),
		NumNodes(), NumSections(), NumGroups(), Triangles / 1e6, KeptMeshBytes() / 1048576.0, Terrain->KnownEmptyNodes());
}

void APlanetTerrainActor::DrainReleased()
{
	const double Deadline = FPlatformTime::Seconds() + 0.001;
	while (Released.Num() > 0)
	{
		UTerrainSectionComponent* C = Released.Pop();
		C->SetSectionData(nullptr); // the buffers are released on the render thread
		Pool.Add(C);
		if (FPlatformTime::Seconds() >= Deadline)
			break;
	}
}

UTerrainSectionComponent* APlanetTerrainActor::AcquireComponent()
{
	if (Pool.Num() > 0)
		return Pool.Pop();
	if (Released.Num() > 0)
		return Released.Pop();
	UTerrainSectionComponent* C = NewObject<UTerrainSectionComponent>(this, NAME_None, RF_Transient);
	C->SetupAttachment(Root);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCollisionResponseToAllChannels(ECR_Ignore);
	C->SetCastShadow(true);
	C->SetVisibility(false); // registered without a proxy until its cut is shown
	C->RegisterComponent();
	return C;
}

void APlanetTerrainActor::ReleaseComponent(UTerrainSectionComponent* Component)
{
	Component->SetVisibility(false);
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
		BeginStaging(Job.Consume());
		Job.Reset();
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
