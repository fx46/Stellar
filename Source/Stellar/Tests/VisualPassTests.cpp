#include "Misc/AutomationTest.h"
#include "Terrain/TransvoxelMesher.h"
#include "Terrain/RockScatter.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace
{
	constexpr EAutomationTestFlags VisualFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarRockInstances, "Stellar.Visual.RockInstances", VisualFlags)
bool FStellarRockInstances::RunTest(const FString &)
{
	UWorld *World = UWorld::CreateWorld(EWorldType::Game, false);
	APlanetTerrainActor *Terrain = World->SpawnActor<APlanetTerrainActor>();
	Terrain->Initialize();
	ARockScatter *Scatter = World->SpawnActor<ARockScatter>();
	Scatter->Setup(Terrain, Terrain->TerrainMaterial);
	const FIntVector A(0, 0, 0), B(1, 0, 0);
	Scatter->Wanted = {A, B};
	ARockScatter::FTileResult R;
	R.Key = A;
	ARockScatter::FPlacement P;
	P.Position = FVector3d(300000.123, 2.7, 900000.456);
	P.Rotation = FQuat::Identity;
	P.Scale = FVector(1);
	P.Color = FLinearColor(.2f, .3f, .4f);
	R.Placements.Add(P);
	Scatter->Apply(R);
	R.Key = B;
	P.Position += FVector3d(2, 0, 0);
	R.Placements[0] = P;
	Scatter->Apply(R);
	TestEqual(TEXT("rocks share one region-local mesh batch"), Scatter->NumBatches(), 1);
	TestEqual(TEXT("two rocks instanced"), Scatter->NumRocks(), 2);
	const auto Remaining = Scatter->Tiles[B].Instances[0];
	Scatter->ReleaseTile(A);
	TestEqual(TEXT("removing one tile keeps the other rock"), Remaining.Component->GetInstanceCount(), 1);
	FTransform Instance;
	const int32 Index = Remaining.Component->GetInstanceIndexForId(Remaining.Id);
	TestTrue(TEXT("stable instance id survives removal and swap"),
			 Index != INDEX_NONE && Remaining.Component->GetInstanceTransform(Index, Instance, false));
	const FVector3d Named = Remaining.Component->GetRelativeLocation() + Instance.GetTranslation();
	TestTrue(TEXT("region-local transforms retain submillimetre precision far from origin"), (Named - P.Position * 100).Length() < .03);
	FEditResult Edit;
	Edit.bChanged = true;
	Edit.Changed = FBox3d(FVector3d(24, 0, 0), FVector3d(48, 24, 24));
	Scatter->OnTerrainEdited(Edit);
	TestTrue(TEXT("edited tile is invalidated"), Scatter->Dirty.Contains(B));
	const int32 Count = Scatter->NumRocks();
	Scatter->Apply(R);
	TestEqual(TEXT("stale placement result is rejected after an edit"), Scatter->NumRocks(), Count);
	World->DestroyWorld(false);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarVisualAssets, "Stellar.Visual.Assets", VisualFlags)
bool FStellarVisualAssets::RunTest(const FString &)
{
	for (int32 I = 0; I < 8; ++I)
	{
		UStaticMesh *Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Visual/Meshes/SM_Rock_%d.SM_Rock_%d"), I, I));
		TestNotNull(TEXT("baked rock asset exists"), Mesh);
#if WITH_EDITOR
        if (Mesh)
            TestTrue(TEXT("rock asset enables Nanite"), Mesh->GetNaniteSettings().bEnabled);
#endif
	}
	for (const TCHAR *Name : {TEXT("M_TerrainHQ"), TEXT("M_Rock"), TEXT("M_IndustrialHQ"), TEXT("M_DustHQ"), TEXT("M_SmokeHQ")})
	{
		UMaterial *M = LoadObject<UMaterial>(nullptr, *FString::Printf(TEXT("/Game/Visual/Materials/%s.%s"), Name, Name));
		TestNotNull(TEXT("HQ material exists"), M);
		if (M && (FString(Name) == TEXT("M_Rock") || FString(Name) == TEXT("M_IndustrialHQ") || FString(Name) == TEXT("M_DustHQ") || FString(Name) == TEXT("M_SmokeHQ")))
			TestTrue(TEXT("material supports instances"), M->GetUsageByFlag(MATUSAGE_InstancedStaticMeshes));
	}
	return true;
}
#endif
