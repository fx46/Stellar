#include "Misc/AutomationTest.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Compression.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Engine/World.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Player/AstronautPawn.h"
#include "Player/CharacterMotion.h"
#include "Terrain/PlanetTerrainActor.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
	constexpr EAutomationTestFlags ReviewFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
	constexpr uint32 SaveTag(const char (&S)[5])
	{
		return uint32(S[0]) | uint32(S[1]) << 8 | uint32(S[2]) << 16 | uint32(S[3]) << 24;
	}
	bool MutateSave(const FString& Source, const FString& Target, uint32 TargetTag, bool bRemove)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Source))
			return false;
		FMemoryReader A(Bytes);
		uint32 Magic;
		int32 Version, Seed;
		double Radius;
		int64 RawSize;
		int32 Packed;
		A << Magic << Version << Radius << Seed << RawSize << Packed;
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(int32(RawSize));
		if (!FCompression::UncompressMemory(NAME_Oodle, Raw.GetData(), int32(RawSize), Bytes.GetData() + A.Tell(), Packed))
			return false;
		FMemoryReader Body(Raw);
		FBufferArchive Replacement;
		while (!Body.AtEnd())
		{
			uint32 Id;
			int64 Size;
			Body << Id << Size;
			TArray<uint8> Payload;
			Payload.SetNumUninitialized(int32(Size));
			Body.Serialize(Payload.GetData(), Size);
			if (Id == TargetTag)
			{
				if (bRemove)
					continue;
				// Trailing bytes the section's reader does not consume: a damaged section.
				Payload.AddZeroed(4);
				Size = Payload.Num();
			}
			Replacement << Id << Size;
			Replacement.Serialize(Payload.GetData(), Size);
		}
		RawSize = Replacement.Num();
		Packed = FCompression::CompressMemoryBound(NAME_Oodle, int32(RawSize));
		TArray<uint8> Compressed;
		Compressed.SetNumUninitialized(Packed);
		if (!FCompression::CompressMemory(NAME_Oodle, Compressed.GetData(), Packed, Replacement.GetData(), int32(RawSize)))
			return false;
		FBufferArchive Out;
		Out << Magic << Version << Radius << Seed << RawSize << Packed;
		Out.Serialize(Compressed.GetData(), Packed);
		return FFileHelper::SaveArrayToFile(Out, *Target);
	}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarConstructionCollision, "Stellar.Review.ConstructionCollision", ReviewFlags)
bool FStellarConstructionCollision::RunTest(const FString&)
{
	FStructureSet Set;
	const FVector3d Up(0, 0, 1), Forward(1, 0, 0);
	Set.Add(EStructureType::FoundationPad, FVector3d(0, 0, 100), Up, Forward);
	TestFalse(TEXT("foundations may share an edge"), Set.Overlaps(EStructureType::FoundationPad, FVector3d(8, 0, 100), Forward));
	TestTrue(TEXT("interpenetrating foundations rejected"), Set.Overlaps(EStructureType::FoundationPad, FVector3d(7, 0, 100), Forward));
	TestTrue(TEXT("slab has solid interior"), Set.Distance(FVector3d(0, 0, 100)) < 0);
	TestTrue(TEXT("actual slab top is 0.6 m high"), FMath::Abs(Set.Distance(FVector3d(0, 0, 100.6))) < 1e-9);
	auto Density = [&Set](const FVector3d& P) { return Set.Distance(P, P.Z - 100); };
	auto Normal = [&Density](const FVector3d& P)
	{
		constexpr double H = 0.01;
		return FVector3d(Density(P + FVector3d(H, 0, 0)) - Density(P - FVector3d(H, 0, 0)),
						 Density(P + FVector3d(0, H, 0)) - Density(P - FVector3d(0, H, 0)),
						 Density(P + FVector3d(0, 0, H)) - Density(P - FVector3d(0, 0, H)))
			.GetSafeNormal();
	};
	auto Gravity = [Up](const FVector3d&) { return Up; };
	FCharacterState State;
	State.Position = FVector3d(0, 0, 110);
	for (int32 I = 0; I < 600; ++I)
		State = CharacterMotion::Step(State, Density, Gravity, Normal, FVector3d::ZeroVector, false, false, false, 1.0 / 120, 1, nullptr);
	TestTrue(TEXT("astronaut lands on foundation"), State.bGrounded && FMath::Abs(State.Position.Z - 101.5) < 0.02);
	Set.Add(EStructureType::Depot, FVector3d(20, 0, 100), Up, Forward);
	State = FCharacterState();
	State.Position = FVector3d(10, 0, 100.9);
	State.bGrounded = true;
	for (int32 I = 0; I < 600; ++I)
		State = CharacterMotion::Step(State, Density, Gravity, Normal, Forward, false, false, false, 1.0 / 120, 1, nullptr);
	TestTrue(TEXT("walking into depot is blocked"), State.Position.X < 16.2);
	FVector3d Hit;
	TestTrue(TEXT("structure ray hits roof before terrain"), Set.Trace(FVector3d(20, 0, 110), -Up, 20, Hit) && FMath::Abs(Hit.Z - 104.4) < 1e-8);
	const uint32 Beacon = Set.Add(EStructureType::Beacon, FVector3d(0, 20, 100), Up, Forward);
	TestTrue(TEXT("beacon renamed"), Set.RenameBeacon(Beacon, TEXT("Copper cavern")));
	FBufferArchive Out;
	Set.Serialize(Out);
	FMemoryReader In(Out);
	FStructureSet Loaded;
	Loaded.Serialize(In);
	TestFalse(TEXT("structure state valid"), In.IsError());
	TestEqual(TEXT("beacon name survives reload"), Loaded.Find(Beacon)->Name, FString(TEXT("Copper cavern")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarSaveTransaction, "Stellar.Review.SaveTransaction", ReviewFlags)
bool FStellarSaveTransaction::RunTest(const FString&)
{
	const UWorld::InitializationValues Init = UWorld::InitializationValues()
												  .AllowAudioPlayback(false)
												  .CreatePhysicsScene(true)
												  .CreateNavigation(false)
												  .CreateAISystem(false)
												  .ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	if (!TestNotNull(TEXT("test world"), World))
		return false;
	AStellarWorld* Planet = AStellarWorld::Get(World);
	AAstronautPawn* Pawn = World->SpawnActor<AAstronautPawn>();
	Pawn->DispatchBeginPlay();
	APlanetTerrainActor* Terrain = Planet->GetTerrain();
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Tests") / FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Good = Dir / TEXT("good.bin"), Bad = Dir / TEXT("bad.bin");
	FString Error;
	const FVector3d Ground = Terrain->GetTerrain().SurfaceAt(Planet->SiteSurface + Planet->SiteForward * 150);
	const FVector3d Up = Ground.GetSafeNormal();
	const FVector3d Fwd = (Planet->SiteForward - Up * Planet->SiteForward.Dot(Up)).GetSafeNormal();
	FEditOp Grade = FEditOp::Flatten(Ground, Up, Fwd, 20, 20, 4, 0, 1);
	Terrain->ApplyNow(MakeArrayView(&Grade, 1));
	AStructuresActor* StructuresActor = Planet->GetStructures();
	const FPlacementCheck First = StructuresActor->Check(EStructureType::FoundationPad, Ground, Fwd, true);
	TestTrue(TEXT("first foundation fits graded ground"), First.bValid);
	StructuresActor->Place(First, EStructureType::FoundationPad);
	FVector3d SnappedForward = Fwd;
	const FVector3d SnappedPoint = StructuresActor->Snap(EStructureType::FoundationPad, Ground + Fwd * 8.2, SnappedForward);
	const FPlacementCheck Adjacent = StructuresActor->Check(EStructureType::FoundationPad, SnappedPoint, SnappedForward, true);
	TestTrue(TEXT("adjacent snapped pad is valid"), Adjacent.bValid);
	TestTrue(TEXT("adjacent snapped pad shares height"), FMath::Abs((Adjacent.Position - First.Position).Dot(Up)) < 0.001);
	TestTrue(TEXT("adjacent snapped pad is 8 m away"), FMath::Abs(FVector3d::Dist(Adjacent.Position, First.Position) - 8) < 0.001);
	const FPlacementCheck Depot = StructuresActor->Check(EStructureType::Depot, First.Position + Up * 0.6, Fwd);
	TestTrue(TEXT("depot can be placed on a foundation"), Depot.bValid);
	Pawn->DirectWalk(Ground + Fwd * 15, Fwd, -60);
	const auto Before = Terrain->GetEditsSnapshot();
	TestTrue(TEXT("dig begins asynchronously"), Pawn->DirectBite(1.5, 0.3));
	TestTrue(TEXT("save commits pending bite"), Pawn->SaveTo(Good, Error));
	TestFalse(TEXT("no edit left pending after save"), Terrain->IsEditPending());
	TestTrue(TEXT("saved snapshot contains completed bite"), Terrain->GetEditsSnapshot()->GetVersion() > Before->GetVersion());
	TestTrue(TEXT("good save reloads"), Pawn->LoadFrom(Good, Error));
	const auto Committed = Terrain->GetEditsSnapshot();
	const int32 Structures = Planet->GetStructures()->GetSet().All().Num();
	TestTrue(TEXT("construct corrupt structures save"), MutateSave(Good, Bad, SaveTag("STRC"), false));
	TestFalse(TEXT("corrupt structures save fails"), Pawn->LoadFrom(Bad, Error));
	TestTrue(TEXT("failed load preserves terrain"), Terrain->GetEditsSnapshot() == Committed);
	TestEqual(TEXT("failed load preserves structures"), Planet->GetStructures()->GetSet().All().Num(), Structures);
	TestTrue(TEXT("construct missing-player save"), MutateSave(Good, Bad, SaveTag("PLYR"), true));
	TestFalse(TEXT("missing player is rejected"), Pawn->LoadFrom(Bad, Error));
	TestTrue(TEXT("missing-player rejection preserves world"), Terrain->GetEditsSnapshot() == Committed);
	// Second save creates a backup; corrupt the primary and recover it.
	TestTrue(TEXT("second save makes backup"), Pawn->SaveTo(Good, Error));
	FFileHelper::SaveStringToFile(TEXT("broken"), *Good);
	TestTrue(TEXT("damaged primary recovers backup"), Pawn->LoadFrom(Good, Error));
	const FString Blocked = Dir / TEXT("directory.bin");
	IFileManager::Get().MakeDirectory(*Blocked);
	AddExpectedError(TEXT("Error moving file"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("failed final replacement reports failure"), Pawn->SaveTo(Blocked, Error));
	TestTrue(TEXT("replacement failure has an explanation"), !Error.IsEmpty());
 const FString AsyncPath=Dir/TEXT("async.bin");
 TestTrue(TEXT("async save request accepted"),Pawn->BeginSaveTo(AsyncPath));
 TestFalse(TEXT("concurrent load rejected while saving"),Pawn->BeginLoadFrom(Good));
 auto Pump=[&]()
 {
  const double Deadline=FPlatformTime::Seconds()+20;
  while(Pawn->IsSaveLoadPending() && FPlatformTime::Seconds()<Deadline)
  { Terrain->Tick(0);Pawn->Tick(0);FPlatformProcess::SleepNoStats(.001f); }
  return !Pawn->IsSaveLoadPending();
 };
 TestTrue(TEXT("async save completes"),Pump());
 TestTrue(TEXT("async save wrote a file"),IFileManager::Get().FileExists(*AsyncPath));
 const auto BeforeAsyncLoad=Terrain->GetEditsSnapshot();
 TestTrue(TEXT("async load request accepted"),Pawn->BeginLoadFrom(AsyncPath));
 TestTrue(TEXT("async load keeps world unchanged while preparing"),Terrain->GetEditsSnapshot()==BeforeAsyncLoad);
 TestTrue(TEXT("async load completes"),Pump());
 TestTrue(TEXT("async load restores the saved edits"),Terrain->GetEdits()->GetVersion()==BeforeAsyncLoad->GetVersion());
	World->DestroyWorld(false);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}
#endif
