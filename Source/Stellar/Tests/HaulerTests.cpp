// Milestone 1, item 10: a hauler between two structures over the roads.

#include "Misc/AutomationTest.h"
#include "Stellar.h"
#include "Game/Factory.h"
#include "Game/Hauler.h"
#include "Game/Roads.h"
#include "Game/Structures.h"
#include "Game/WorldSave.h"
#include "Terrain/TerrainEdits.h"
#include "HAL/FileManager.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags HaulerTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext
		| EAutomationTestFlags::EngineFilter;

	/** A level frame on a 1000 km planet (no terrain needed: the simulation only reads positions). */
	struct FYard
	{
		FVector3d O, Up, Fwd, Right;
		FYard()
		{
			Up = FVector3d(0.3, 0.2, 1).GetSafeNormal();
			O = Up * 1000000.0;
			Fwd = Up.Cross(FVector3d(0, 0, 1)).GetSafeNormal();
			Right = Up.Cross(Fwd);
		}
		FVector3d At(double X, double Y = 0) const { return O + Fwd * X + Right * Y; }
	};

	FRoad RoadBetween(const FVector3d& A, const FVector3d& B)
	{
		FRoad R;
		R.Start = A;
		R.End = B;
		return R;
	}

	/** Depot A at 0, a target at 44 m, a 28 m road between their stops; A holds 100 iron ore. */
	struct FLoop
	{
		FYard Y;
		FStructureSet Set;
		FFactory Factory;
		FRoadSet Roads;
		FHaulerSet Haulers;
		uint32 A = 0, B = 0, Road = 0, Hauler = 0;

		explicit FLoop(EStructureType TargetType = EStructureType::Depot)
		{
			A = Set.Add(EStructureType::Depot, Y.At(0) + Y.Up * FStructureSet::Lift(EStructureType::Depot), Y.Up, Y.Fwd);
			B = Set.Add(TargetType, Y.At(44) + Y.Up * FStructureSet::Lift(TargetType), Y.Up, Y.Fwd);
			Factory.Sync(Set);
			Road = Roads.Add(RoadBetween(Y.At(8), Y.At(36)));
			const FStructure* Src = Set.Find(A);
			Hauler = Haulers.Add(A, B, FHaulerSet::StopFor(*Src, Y.At(8)));
		}
		void Stock(EItemType Item, int32 Count)
		{
			FInventory Carrier;
			Carrier.Add(Item, Count);
			Factory.Deliver(Carrier, A, Item, Count);
		}
		void Step(double Dt = 0.1)
		{
			Factory.Tick(Dt);
			Haulers.Tick(Dt, Factory, Set, Roads, Roads.GetRevision());
		}
		int32 At(uint32 Id, EItemType Item) const
		{
			const FFactoryNode* N = Factory.Find(Id);
			return N != nullptr ? N->Input.Count(Item) + N->Output.Count(Item) : 0;
		}
		int32 Total(EItemType Item) const { return Factory.Aggregate().Count(Item) + Haulers.Aggregate().Count(Item); }
		const FHauler& H() const { return *Haulers.Find(Hauler); }
	};

	/** Rewrite a save file without one section (a save written before that section existed). */
	bool StripSection(const FString& Path, uint32 Strip)
	{
		TArray<uint8> File;
		if (!FFileHelper::LoadFileToArray(File, *Path))
			return false;
		FMemoryReader Rd(File);
		uint32 Magic = 0;
		int32 Version = 0, Seed = 0;
		double Radius = 0;
		int64 RawSize = 0;
		int32 Packed = 0;
		Rd << Magic << Version << Radius << Seed << RawSize << Packed;
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(int32(RawSize));
		if (!FCompression::UncompressMemory(NAME_Oodle, Raw.GetData(), int32(RawSize), File.GetData() + Rd.Tell(), Packed))
			return false;
		FMemoryReader Body(Raw);
		FBufferArchive Kept;
		bool bFound = false;
		while (!Body.AtEnd() && !Body.IsError())
		{
			uint32 Id = 0;
			int64 Size = 0;
			Body << Id << Size;
			TArray<uint8> Payload;
			Payload.SetNumUninitialized(int32(Size));
			Body.Serialize(Payload.GetData(), Size);
			if (Id == Strip)
			{
				bFound = true;
				continue;
			}
			Kept << Id << Size;
			Kept.Serialize(Payload.GetData(), Size);
		}
		int64 NewRaw = Kept.Num();
		int32 Bound = FCompression::CompressMemoryBound(NAME_Oodle, int32(NewRaw));
		TArray<uint8> Packed2;
		Packed2.SetNumUninitialized(Bound);
		FCompression::CompressMemory(NAME_Oodle, Packed2.GetData(), Bound, Kept.GetData(), int32(NewRaw));
		FBufferArchive Old;
		Old << Magic << Version << Radius << Seed << NewRaw << Bound;
		Old.Serialize(Packed2.GetData(), Bound);
		return bFound && FFileHelper::SaveArrayToFile(Old, *Path);
	}

	constexpr uint32 TagOf(const char (&S)[5]) { return uint32(S[0]) | uint32(S[1]) << 8 | uint32(S[2]) << 16 | uint32(S[3]) << 24; }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarHaulerRouting, "Stellar.Haulers.Routing", HaulerTestFlags)
bool FStellarHaulerRouting::RunTest(const FString&)
{
	const FYard Y;
	FRoadSet Roads;
	const uint32 A = Roads.Add(RoadBetween(Y.At(0), Y.At(20)));
	const uint32 B = Roads.Add(RoadBetween(Y.At(20.4, 0.3), Y.At(40))); // ends within a metre join
	TArray<FVector3d> Path;
	FString Why;
	TestTrue(TEXT("connected roads route end to end"), FHaulerSet::FindPath(Roads, Y.At(-5, 4), Y.At(45, -3), Path, Why));
	double Length = 0;
	for (int32 I = 1; I < Path.Num(); I++)
		Length += FVector3d::Dist(Path[I - 1], Path[I]);
	TestTrue(FString::Printf(TEXT("along the roads (%.1f m over %d points)"), Length, Path.Num()), Length > 49 && Length < 56 && Path.Num() >= 4);
	TestTrue(TEXT("from the middle of a road"), FHaulerSet::FindPath(Roads, Y.At(10), Y.At(45), Path, Why));
	TestTrue(TEXT("short hops need no road"), FHaulerSet::FindPath(FRoadSet(), Y.At(0), Y.At(12), Path, Why));

	const FRoad Removed = *Roads.Find(B);
	const uint32 Before = Roads.GetRevision();
	Roads.Remove(B);
	TestNotEqual(TEXT("removing a road changes the revision"), Roads.GetRevision(), Before);
	TestFalse(TEXT("a gap in the road: no route"), FHaulerSet::FindPath(Roads, Y.At(-5, 4), Y.At(45, -3), Path, Why));
	TestEqual(TEXT("and says why"), Why, FString(TEXT("no road connects it")));
	Roads.Add(Removed);
	TestTrue(TEXT("rebuilt: routes again"), FHaulerSet::FindPath(Roads, Y.At(-5, 4), Y.At(45, -3), Path, Why));

	// A one-way road only carries traffic from its start to its end.
	FRoadSet OneWay;
	FRoad R = RoadBetween(Y.At(40), Y.At(0));
	R.bOneWay = true;
	OneWay.Add(R);
	TestFalse(TEXT("not against a one-way road"), FHaulerSet::FindPath(OneWay, Y.At(-5), Y.At(45), Path, Why));
	TestTrue(TEXT("but along it"), FHaulerSet::FindPath(OneWay, Y.At(45), Y.At(-5), Path, Why));
	(void)A;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarHaulerLoop, "Stellar.Haulers.Loop", HaulerTestFlags)
bool FStellarHaulerLoop::RunTest(const FString&)
{
	// 100 ore move from A to B in trips of at most 40, every item accounted for on every tick.
	{
		FLoop L;
		L.Stock(EItemType::IronOre, 100);
		int32 Broken = 0, Steps = 0;
		for (; Steps < 3000 && L.At(L.B, EItemType::IronOre) < 100; Steps++)
		{
			L.Step();
			Broken += L.Total(EItemType::IronOre) != 100 ? 1 : 0;
		}
		UE_LOG(LogStellar, Display, TEXT("Hauler loop: 100 ore delivered in %.1f s over %d trips"), Steps * 0.1, L.H().Trips);
		TestEqual(TEXT("iron ore is conserved on every tick"), Broken, 0);
		TestEqual(TEXT("B received all 100"), L.At(L.B, EItemType::IronOre), 100);
		TestEqual(TEXT("A is empty"), L.At(L.A, EItemType::IronOre), 0);
		TestEqual(TEXT("in three trips (40 + 40 + 20)"), L.H().Trips, 3);
		TestTrue(TEXT("in a plausible time"), Steps * 0.1 > 40 && Steps * 0.1 < 120);
		for (int32 I = 0; I < 200; I++)
			L.Step();
		TestTrue(TEXT("then waits at A for more, saying so"), L.H().Task == EHaulerTask::Loading && L.H().Blocked.StartsWith(TEXT("waiting")));
	}

	// The gate's broken route: removing the road stops deliveries; rebuilding it resumes them.
	{
		FLoop L;
		L.Stock(EItemType::IronOre, 100);
		for (int32 I = 0; I < 250; I++) // one trip done, the second under way
			L.Step();
		const FRoad Road = *L.Roads.Find(L.Road);
		L.Roads.Remove(L.Road);
		for (int32 I = 0; I < 100; I++) // let an unload in progress finish
			L.Step();
		const int32 Stalled = L.At(L.B, EItemType::IronOre);
		for (int32 I = 0; I < 600; I++)
			L.Step();
		TestEqual(TEXT("no road: nothing more arrives"), L.At(L.B, EItemType::IronOre), Stalled);
		TestTrue(FString::Printf(TEXT("the hauler reports no route (%s)"), *L.H().Blocked), L.H().Blocked.StartsWith(TEXT("no route")));
		TestTrue(TEXT("B has not received everything"), Stalled < 100);
		TestEqual(TEXT("still conserved"), L.Total(EItemType::IronOre), 100);
		L.Roads.Add(Road);
		for (int32 I = 0; I < 2000 && L.At(L.B, EItemType::IronOre) < 100; I++)
			L.Step();
		TestEqual(TEXT("road rebuilt: the rest arrives"), L.At(L.B, EItemType::IronOre), 100);
		TestTrue(TEXT("and the hauler is no longer blocked by the route"), !L.H().Blocked.StartsWith(TEXT("no route")));
	}

	// A machine target takes only what its recipes use: the hauler leaves stone at the source.
	{
		FLoop L(EStructureType::Refinery);
		L.Stock(EItemType::Stone, 30);
		L.Stock(EItemType::IronOre, 30);
		int32 MostStone = 0;
		for (int32 I = 0; I < 3000; I++)
		{
			L.Step();
			MostStone = FMath::Max(MostStone, L.H().Cargo.Count(EItemType::Stone));
		}
		TestEqual(TEXT("never carries stone to a refinery"), MostStone, 0);
		TestEqual(TEXT("the stone stays at A"), L.At(L.A, EItemType::Stone), 30);
		TestEqual(TEXT("all the ore left A"), L.At(L.A, EItemType::IronOre), 0);
		TestTrue(TEXT("and the refinery made ingots from it"), L.At(L.B, EItemType::IronIngot) > 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarHaulerSave, "Stellar.Haulers.Save", HaulerTestFlags)
bool FStellarHaulerSave::RunTest(const FString&)
{
	FLoop L;
	L.Stock(EItemType::IronOre, 100);
	for (int32 I = 0; I < 75; I++) // mid-trip: loaded, on the road
		L.Step();
	TestTrue(TEXT("mid-trip with cargo"), L.H().Task == EHaulerTask::ToTarget && L.H().Cargo.Total() == 40);

	FBufferArchive Bytes;
	L.Haulers.Serialize(Bytes);
	FHaulerSet Copy;
	{
		FMemoryReader Rd(Bytes);
		Copy.Serialize(Rd);
		TestFalse(TEXT("reads back"), Rd.IsError());
	}
	const FHauler* C = Copy.Find(L.Hauler);
	if (TestNotNull(TEXT("same hauler"), C))
	{
		TestEqual(TEXT("same task"), int32(C->Task), int32(L.H().Task));
		TestEqual(TEXT("same cargo"), C->Cargo.Count(EItemType::IronOre), 40);
		TestTrue(TEXT("same position"), FVector3d::Dist(C->Position, L.H().Position) < 1e-6);
		TestEqual(TEXT("same loop"), C->Source * 1000 + C->Target, L.A * 1000 + L.B);
	}
	// The reloaded hauler replans and finishes the job the same way.
	FFactory Factory2 = L.Factory;
	for (int32 I = 0; I < 2000; I++)
	{
		L.Step();
		Factory2.Tick(0.1);
		Copy.Tick(0.1, Factory2, L.Set, L.Roads, L.Roads.GetRevision());
	}
	TestEqual(TEXT("the original delivered everything"), L.At(L.B, EItemType::IronOre), 100);
	const FFactoryNode* B2 = Factory2.Find(L.B);
	TestEqual(TEXT("so did the reloaded one"), B2 != nullptr ? B2->Input.Count(EItemType::IronOre) : -1, 100);

	{
		TArray<uint8> Cut(Bytes.GetData(), Bytes.Num() - 5);
		FHaulerSet Damaged;
		FMemoryReader Rd(Cut);
		Damaged.Serialize(Rd);
		TestTrue(TEXT("a truncated hauler set is refused"), Rd.IsError());
	}

	// Through the world save, and a save from before haulers (no HAUL section) still loads.
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Tests"), TEXT("haulers_test.sav"));
	const FWorldSaveContext Context(FPlanetField(1000000.0, 1337), 1337, 0.25);
	FWorldSaveData D;
	D.Position = L.Y.O + L.Y.Up * 2.0;
	D.Heading = L.Y.Fwd;
	D.Edits = MakeShared<FTerrainEdits>(0.25);
	D.Haulers = Copy;
	FString Error;
	TestTrue(TEXT("the save writes"), StellarSave::Write(Path, Context, MoveTemp(D), false, Error));
	const FWorldSaveResult Loaded = StellarSave::Read(Path, Context);
	TestTrue(FString::Printf(TEXT("and reads (%s)"), *Loaded.Error), Loaded.bSuccess && Loaded.Data.IsValid());
	if (Loaded.Data.IsValid())
		TestEqual(TEXT("with its hauler"), Loaded.Data->Haulers.All().Num(), 1);
	if (TestTrue(TEXT("the save had a HAUL section to strip"), StripSection(Path, TagOf("HAUL"))))
	{
		const FWorldSaveResult Old = StellarSave::Read(Path, Context);
		TestTrue(FString::Printf(TEXT("a save without haulers still loads (%s)"), *Old.Error), Old.bSuccess && Old.Data.IsValid());
		if (Old.Data.IsValid())
			TestEqual(TEXT("with none"), Old.Data->Haulers.All().Num(), 0);
	}
	IFileManager::Get().Delete(*Path);
	IFileManager::Get().Delete(*(Path + TEXT(".bak")));
	return true;
}

#endif
