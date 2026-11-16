// Milestone 1, item 9: paid construction and the straight road / ramp kit.

#include "Misc/AutomationTest.h"
#include "Stellar.h"
#include "Game/Construction.h"
#include "Game/Roads.h"
#include "Game/FoundationPanels.h"
#include "Game/Structures.h"
#include "Game/WorldSave.h"
#include "Terrain/PlanetTerrain.h"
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
	constexpr EAutomationTestFlags RoadTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext
		| EAutomationTestFlags::EngineFilter;

	/** A frame on the planet: a ground point, its up and a heading. */
	struct FSpot
	{
		FVector3d Ground, Up, Fwd, Right;
	};
	FSpot SpotOn(const FPlanetTerrain& T, const FVector3d& Dir)
	{
		FSpot S;
		S.Ground = T.SurfaceAt(Dir.GetSafeNormal());
		S.Up = S.Ground.GetSafeNormal();
		S.Fwd = S.Up.Cross(FVector3d(0, 0, 1)).GetSafeNormal();
		S.Right = S.Up.Cross(S.Fwd);
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarConstructionPayment, "Stellar.Construction.Payment", RoadTestFlags)
bool FStellarConstructionPayment::RunTest(const FString&)
{
	// Prices: what the pockets must hold, in whole items.
	TestEqual(TEXT("a pad costs 24 Stone"), Construction::Describe(Construction::CostOf(EStructureType::FoundationPad)), FString(TEXT("24 Stone")));
	TestEqual(TEXT("a refinery costs 20 Stone + 14 Iron Ingot"), Construction::Total(Construction::CostOf(EStructureType::Refinery)), 34);
	TestEqual(TEXT("a 24 m road costs 36 Stone"), Construction::Total(Construction::RoadCost(24, 6)), 36);
	TestEqual(TEXT("a 25 m road rounds up to 38 Stone"), Construction::Total(Construction::RoadCost(25, 6)), 38);
	TestEqual(TEXT("a refund is half, rounded down"), Construction::Total(Construction::RefundOf({{EItemType::Stone, 25}, {EItemType::IronIngot, 1}})), 12);

	FInventory Bag(400);
	Bag.Add(EItemType::Stone, 30);
	const FBuildCost Pad = Construction::CostOf(EStructureType::FoundationPad);
	TestTrue(TEXT("30 Stone pays for a pad"), Construction::Pay(Bag, Pad));
	TestEqual(TEXT("6 Stone are left"), Bag.Count(EItemType::Stone), 6);
	TestFalse(TEXT("6 Stone do not pay for another"), Construction::Pay(Bag, Pad));
	TestEqual(TEXT("a refused payment takes nothing"), Bag.Count(EItemType::Stone), 6);
	Bag.Add(EItemType::Stone, 40);
	TestFalse(TEXT("a depot also needs ingots"), Construction::Pay(Bag, Construction::CostOf(EStructureType::Depot)));
	TestEqual(TEXT("its Stone stays in the pockets"), Bag.Count(EItemType::Stone), 46);
	TestTrue(TEXT("the shortage is spelled out"),
		Construction::Describe(Construction::CostOf(EStructureType::Depot), &Bag).Contains(TEXT("4 Iron Ingot (have 0)")));
	TestTrue(TEXT("the refund goes back in"), Construction::Receive(Bag, Construction::RefundOf(Pad)));
	TestEqual(TEXT("46 + 12 Stone"), Bag.Count(EItemType::Stone), 58);

	// A refund that does not fit is refused whole: nothing is lost.
	FInventory Small(20);
	Small.Add(EItemType::Quartz, 15);
	TestFalse(TEXT("12 Stone do not fit in 5 free slots"), Construction::Receive(Small, Construction::RefundOf(Pad)));
	TestEqual(TEXT("the pockets are unchanged"), Small.Total(), 15);

	// Conservation over a long sequence of building and dismantling: Stone in the pockets plus
	// what the placed pads cost equals what was mined plus what refunds returned.
	FInventory Pockets(400);
	Pockets.Add(EItemType::Stone, 200);
	int32 Mined = 200, Refunded = 0, Spent = 0, Placed = 0;
	for (int32 I = 0; I < 40; I++)
	{
		if (I % 3 != 2)
		{
			if (Construction::Pay(Pockets, Pad))
			{
				Spent += 24;
				Placed++;
			}
		}
		else if (Placed > 0 && Construction::Receive(Pockets, Construction::RefundOf(Pad)))
		{
			Refunded += 12;
			Placed--;
		}
	}
	TestEqual(TEXT("Stone is conserved: pockets = mined - spent + refunded"), Pockets.Count(EItemType::Stone), Mined - Spent + Refunded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarRoadRules, "Stellar.Roads.Rules", RoadTestFlags)
bool FStellarRoadRules::RunTest(const FString&)
{
	const FPlanetTerrain T(1000000.0);
	const FSpot S = SpotOn(T, FVector3d(0.2, -0.4, 1));
	TSharedRef<const FTerrainEdits> Edits = MakeShared<FTerrainEdits>(T.LeafStride());
	auto Ground = [&](const FVector3d& P, const FVector3d& Up, double& OutRadius)
	{
		FVector3d Hit;
		if (!T.Trace(P + Up * 12.0, -Up, 30.0, &Edits.Get(), Hit))
			return false;
		OutRadius = Hit.Length();
		return true;
	};
	const FStructureSet NoStructures;
	// A road from the ground at A to a point Run metres along at a chosen height above A's level.
	auto Make = [&](double Run, double Rise)
	{
		FRoad R;
		R.Start = S.Ground;
		const FVector3d Flat = (S.Ground + S.Fwd * Run).GetSafeNormal();
		R.End = Flat * (S.Ground.Length() + Rise);
		return R;
	};

	const FRoad Level = Make(24, 0);
	TestTrue(FString::Printf(TEXT("run is 24 m (%.3f)"), Level.Run()), FMath::Abs(Level.Run() - 24) < 0.01);
	TestTrue(FString::Printf(TEXT("grade is 0 (%.4f)"), Level.Grade()), FMath::Abs(Level.Grade()) < 1e-3);
	const FRoad Ramp = Make(30, 3);
	TestTrue(FString::Printf(TEXT("a 3 m rise over 30 m is 10%% (%.4f)"), Ramp.Grade()), FMath::Abs(Ramp.Grade() - 0.1) < 1e-3);
	TestTrue(TEXT("the right vector is across the road"), FMath::Abs(Ramp.Right().Dot(Ramp.Axis())) < 1e-9 && FMath::Abs(Ramp.Right().Dot(Ramp.Up())) < 1e-9);

	// Where the plain is gentle enough for the relief limit: the test picks a level spot.
	const FRoadCheck LevelCheck = Roads::Evaluate(Level, Ground, NoStructures);
	TestTrue(FString::Printf(TEXT("a level 24 m road is valid: %s (cut %.1f, fill %.1f)"), *LevelCheck.Reason, LevelCheck.Cut, LevelCheck.Fill), LevelCheck.bValid);
	TestEqual(TEXT("and costs 36 Stone"), Construction::Total(LevelCheck.Cost), 36);
	TestTrue(TEXT("a 10% ramp is valid"), Roads::Evaluate(Ramp, Ground, NoStructures).bValid);
	const FRoadCheck Steep = Roads::Evaluate(Make(20, 3), Ground, NoStructures);
	TestFalse(TEXT("a 15% ramp is refused"), Steep.bValid);
	TestTrue(FString::Printf(TEXT("as too steep (%s)"), *Steep.Reason), Steep.Reason.Contains(TEXT("too steep")));
	TestTrue(TEXT("12% is the limit"), Roads::Evaluate(Make(25, 3), Ground, NoStructures).bValid);
	TestTrue(TEXT("a 3 m road is too short"), Roads::Evaluate(Make(3, 0), Ground, NoStructures).Reason.Contains(TEXT("too short")));
	TestTrue(TEXT("a 70 m road is too long"), Roads::Evaluate(Make(70, 0), Ground, NoStructures).Reason.Contains(TEXT("too long")));
	const FRoadCheck Buried = Roads::Evaluate(Make(24, -9), Ground, NoStructures);
	TestTrue(FString::Printf(TEXT("a road 9 m into the ground is refused for its cut (%s)"), *Buried.Reason), !Buried.bValid);

	// Structures in the way, and a road leaving a pad from its edge.
	FStructureSet Set;
	const uint32 Depot = Set.Add(EStructureType::Depot, (S.Ground + S.Fwd * 12).GetSafeNormal() * S.Ground.Length(), S.Up, S.Fwd);
	const FRoadCheck Blocked = Roads::Evaluate(Level, Ground, Set);
	TestTrue(FString::Printf(TEXT("a depot on the road blocks it (%s)"), *Blocked.Reason),
		!Blocked.bValid && Blocked.Reason.Contains(FString::Printf(TEXT("#%u"), Depot)));
	FStructureSet Pads;
	Pads.Add(EStructureType::FoundationPad, S.Ground - S.Fwd * 4.0, S.Up, S.Fwd);
	TestTrue(TEXT("a road may start at a pad's edge"), Roads::Evaluate(Level, Ground, Pads).bValid);

	// The graded bed follows the road's line.
	FEditResult R;
	const TSharedRef<const FTerrainEdits> Graded = Edits->Apply(Roads::GradeOp(Ramp), T.Field, R);
	double Worst = 0;
	for (int32 I = 1; I < 10; I++)
		for (const double Across : {-2.5, 0.0, 2.5})
		{
			const FVector3d Line = FMath::Lerp(Ramp.Start, Ramp.End, I / 10.0) + Ramp.Right() * Across;
			FVector3d Hit;
			if (T.Trace(Line + Ramp.Up() * 12.0, -Ramp.Up(), 30.0, &Graded.Get(), Hit))
				Worst = FMath::Max(Worst, FMath::Abs(Hit.Length() - Line.Length()));
			else
				Worst = 1e9;
		}
	TestTrue(FString::Printf(TEXT("the ramp's bed is within 0.15 m of its line (%.3f m)"), Worst), Worst < 0.15);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarRoadSetAndSave, "Stellar.Roads.SetAndSave", RoadTestFlags)
bool FStellarRoadSetAndSave::RunTest(const FString&)
{
	const FPlanetTerrain T(1000000.0);
	const FSpot S = SpotOn(T, FVector3d(-0.3, 0.1, 1));
	FRoadSet Set;
	FRoad A;
	A.Start = S.Ground;
	A.End = (S.Ground + S.Fwd * 20).GetSafeNormal() * S.Ground.Length();
	const uint32 IdA = Set.Add(A);
	FRoad B = A;
	B.Start = A.End;
	B.End = (A.End + S.Right * 16).GetSafeNormal() * (A.End.Length() + 1.5);
	B.bOneWay = true;
	B.Lanes = 1;
	const uint32 IdB = Set.Add(B);
	TestTrue(TEXT("IDs are distinct and stable"), IdA != 0 && IdB != 0 && IdA != IdB && Set.Find(IdB)->bOneWay);
	const FRoad* On = Set.At(FMath::Lerp(A.Start, A.End, 0.5) + S.Right * 2.0);
	TestTrue(TEXT("a point 2 m off the centre of road A is on it"), On != nullptr && On->Id == IdA);
	TestNull(TEXT("a point 5 m off is not"), Set.At(FMath::Lerp(A.Start, A.End, 0.5) + S.Right * 5.0));
	FVector3d End;
	uint32 Which = 0;
	TestTrue(TEXT("the nearest road end is found"), Set.NearestEnd(A.Start + S.Fwd * 1.0, 4.0, End, &Which) && Which == IdA && End == A.Start);

	// Round trip.
	TArray<uint8> Bytes;
	{
		FMemoryWriter W(Bytes);
		Set.Serialize(W);
	}
	FRoadSet Back;
	{
		FMemoryReader Rd(Bytes);
		Back.Serialize(Rd);
		TestFalse(TEXT("reads back"), Rd.IsError());
	}
	TestEqual(TEXT("two roads"), Back.All().Num(), 2);
	TestTrue(TEXT("road B comes back whole"), Back.Find(IdB) != nullptr && Back.Find(IdB)->End == B.End && Back.Find(IdB)->Lanes == 1 &&
		Back.Find(IdB)->bOneWay);
	TestTrue(TEXT("new IDs continue after the loaded ones"), Back.Add(A) > IdB);
	// Damaged data is refused.
	TArray<uint8> Cut = Bytes;
	Cut.SetNum(Bytes.Num() - 10);
	{
		FRoadSet Damaged;
		FMemoryReader Rd(Cut);
		Damaged.Serialize(Rd);
		TestTrue(TEXT("a truncated road set is refused"), Rd.IsError());
	}

	// Through the world save: roads survive, and a save without the ROAD section (written before
	// roads existed) still loads, with none.
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Tests"), TEXT("roads_test.sav"));
	const FWorldSaveContext Context(T.Field, 1337, T.LeafStride());
	auto Data = [&]()
	{
		FWorldSaveData D;
		D.Position = S.Ground + S.Up * 2.0;
		D.Heading = S.Fwd;
		D.Edits = MakeShared<FTerrainEdits>(T.LeafStride());
		D.Roads = Set;
		return D;
	};
	FString Error;
	TestTrue(TEXT("the save writes"), StellarSave::Write(Path, Context, Data(), false, Error));
	const FWorldSaveResult Loaded = StellarSave::Read(Path, Context);
	TestTrue(FString::Printf(TEXT("and reads (%s)"), *Loaded.Error), Loaded.bSuccess && Loaded.Data.IsValid());
	if (Loaded.Data.IsValid())
		TestEqual(TEXT("with its roads"), Loaded.Data->Roads.All().Num(), Set.All().Num());

	// Rewrite that file without its ROAD section.
	TArray<uint8> File;
	if (FFileHelper::LoadFileToArray(File, *Path))
	{
		FMemoryReader Rd(File);
		uint32 Magic = 0;
		int32 Version = 0, Seed = 0;
		double Radius = 0;
		int64 RawSize = 0;
		int32 Packed = 0;
		Rd << Magic << Version << Radius << Seed << RawSize << Packed;
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(int32(RawSize));
		const bool bUnpacked = FCompression::UncompressMemory(NAME_Oodle, Raw.GetData(), int32(RawSize), File.GetData() + Rd.Tell(), Packed);
		TestTrue(TEXT("the body unpacks"), bUnpacked);
		FMemoryReader Body(Raw);
		FBufferArchive Kept;
		bool bHadRoads = false;
		while (bUnpacked && !Body.AtEnd() && !Body.IsError())
		{
			uint32 Id = 0;
			int64 Size = 0;
			Body << Id << Size;
			TArray<uint8> Payload;
			Payload.SetNumUninitialized(int32(Size));
			Body.Serialize(Payload.GetData(), Size);
			if (Id == (uint32('R') | uint32('O') << 8 | uint32('A') << 16 | uint32('D') << 24))
			{
				bHadRoads = true;
				continue;
			}
			Kept << Id << Size;
			Kept.Serialize(Payload.GetData(), Size);
		}
		TestTrue(TEXT("the save had a ROAD section to strip"), bHadRoads);
		int64 NewRaw = Kept.Num();
		int32 Bound = FCompression::CompressMemoryBound(NAME_Oodle, int32(NewRaw));
		TArray<uint8> Packed2;
		Packed2.SetNumUninitialized(Bound);
		FCompression::CompressMemory(NAME_Oodle, Packed2.GetData(), Bound, Kept.GetData(), int32(NewRaw));
		FBufferArchive Old;
		Old << Magic << Version << Radius << Seed << NewRaw << Bound;
		Old.Serialize(Packed2.GetData(), Bound);
		FFileHelper::SaveArrayToFile(Old, *Path);
		const FWorldSaveResult OldLoaded = StellarSave::Read(Path, Context);
		TestTrue(FString::Printf(TEXT("a save without roads still loads (%s)"), *OldLoaded.Error), OldLoaded.bSuccess && OldLoaded.Data.IsValid());
		if (OldLoaded.Data.IsValid())
			TestEqual(TEXT("with no roads"), OldLoaded.Data->Roads.All().Num(), 0);
	}
	else
		AddError(TEXT("could not read the test save back"));
	IFileManager::Get().Delete(*Path);
	IFileManager::Get().Delete(*(Path + TEXT(".bak")));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFoundationPanelGrid,"Stellar.Roads.FoundationPanelGrid",RoadTestFlags)
bool FFoundationPanelGrid::RunTest(const FString&)
{
	const FVector3d Up=FVector3d(.3,.2,1).GetSafeNormal(),O=Up*1000000.;
	const auto X=Up.Cross(FVector3d(0,0,1)).GetSafeNormal(),Y=Up.Cross(X);
	const auto P=FoundationPanels::Snap(O+X*7.2+Y*11.1,O,X);
	TestTrue(TEXT("start uses a repeatable six metre lattice"),P.Equals(O+X*6+Y*12,1e-7));
	TestTrue(TEXT("aiming diagonally chooses a cardinal panel"),FoundationPanels::End(O,O+X*18+Y*9,X).Equals(O+X*6,1e-7));
	TestTrue(TEXT("an aim on the start does not create a panel"),FoundationPanels::End(O,O+X*.1,X).Equals(O,1e-7));
	FVector3d Walk=O;
	for(const auto& D:{X,Y,-X,-Y}) Walk=FoundationPanels::End(Walk,Walk+D*20,X);
	TestTrue(TEXT("a closed four-panel loop reconnects within graph tolerance"),Walk.Equals(O,.001));
	FRoadSet Roads;
	for(const auto& D:{X,Y,-X,-Y}) {FRoad R;R.Start=O;R.End=O+D*6;Roads.Add(R);}
	FLaneGraph G;G.Build(Roads);int32 Junctions=0;
	for(const auto& N:G.Nodes())Junctions+=N.Ends==4;
	TestEqual(TEXT("four panel ends automatically form one four-way junction"),Junctions,1);
	FRoute Route;FString Why;
	TestTrue(TEXT("the panel junction routes between opposite arms"),G.FindRoute(O-X*6,X,O+X*6,1.,0,0,Route,Why));
	FRoadSet Straight;
	for(int32 I=0;I<3;++I){FRoad R;R.Start=O+X*I*6;R.End=O+X*(I+1)*6;Straight.Add(R);}
	G.Build(Straight);int32 Seams=0,Short=0;
	for(const auto& N:G.Nodes())if(N.Ends==2){Seams+=N.Radius==0;TestFalse(TEXT("a straight seam cannot be used for an unprotected off-network merge"),N.IsAccessible());}
	for(const auto& L:G.Lanes())Short+=L.bShort;
	TestEqual(TEXT("aligned panel seams do not trim usable lane length"),Seams,2);
	TestEqual(TEXT("a straight panel corridor has proper waiting lanes"),Short,0);
	TestTrue(TEXT("the continuous corridor has an endpoint-to-endpoint route"),G.FindRoute(O,X,O+X*18,4.,0,0,Route,Why));
	TArray<FVector3d> Points;Route.Flatten(Points);
	for(int32 I=1;I<Points.Num();++I)TestTrue(TEXT("a zero-length seam never makes the route double back"),(Points[I]-Points[I-1]).Dot(X)>-.001);
	return true;
}

#endif
