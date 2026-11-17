#include "Misc/AutomationTest.h"
#include "Game/Hauler.h"
#include "Game/Factory.h"
#include "Game/Structures.h"
#include "Game/WorldSave.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
constexpr auto RobotProgramFlags=EAutomationTestFlags::EditorContext|EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter;
struct FProgramYard
{
	FStructureSet Structures; FFactory Factory; FRoadSet Roads; FHaulerSet Fleet;
	uint32 Source,Target,Bot;
	FProgramYard()
	{
		Source=Structures.Add(EStructureType::Depot,At(0)+FVector3d(0,0,.7),FVector3d(0,0,1),FVector3d(1,0,0));
		Target=Structures.Add(EStructureType::Depot,At(44)+FVector3d(0,0,.7),FVector3d(0,0,1),FVector3d(1,0,0));
		Factory.Sync(Structures);
		FRoad R; R.Start=At(8); R.End=At(36); Roads.Add(R);
		Bot=Fleet.Add(Source,Target,FHaulerSet::StopFor(*Structures.Find(Source),At(8)));
	}
	static FVector3d At(double X) { return FVector3d(X,0,1000000); }
	void Stock(EItemType Item,int32 Amount) { FInventory Bag; Bag.Add(Item,Amount); Factory.Deliver(Bag,Source,Item,Amount); }
	void Step(int32 N=1) { for(int32 I=0;I<N;++I) { Factory.Tick(.1); Fleet.Tick(.1,Factory,Structures,Roads,Roads.GetRevision()); } }
	int32 Count(uint32 Stop,EItemType Item) const { return Factory.Find(Stop)->Input.Count(Item); }
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProgramBatch,"Stellar.Robots.FilterAndWait",RobotProgramFlags)
bool FProgramBatch::RunTest(const FString&)
{
	FProgramYard Y; Y.Stock(EItemType::Stone,20); Y.Stock(EItemType::IronOre,4);
	auto* H=Y.Fleet.Find(Y.Bot); H->Program.Item=uint8(EItemType::IronOre); H->Program.Batch=7; H->Program.bWaitForBatch=true;
	Y.Step(180);
	TestTrue(TEXT("partial selected batch waits at source"),H->Task==EHaulerTask::Loading && H->Cargo.Count(EItemType::IronOre)==4);
	TestEqual(TEXT("unselected stone remains in depot"),Y.Count(Y.Source,EItemType::Stone),20);
	TestEqual(TEXT("partial batch not delivered"),Y.Count(Y.Target,EItemType::IronOre),0);
	Y.Stock(EItemType::IronOre,10);
	for(int32 I=0;I<300 && H->Trips==0;++I)Y.Step();
	TestEqual(TEXT("exact seven unit batch delivered"),Y.Count(Y.Target,EItemType::IronOre),7);
	TestEqual(TEXT("all selected material conserved"),Y.Factory.Aggregate().Count(EItemType::IronOre)+H->Cargo.Count(EItemType::IronOre),14);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProgramOnce,"Stellar.Robots.OneDeliveryAndPause",RobotProgramFlags)
bool FProgramOnce::RunTest(const FString&)
{
	FProgramYard Y; Y.Stock(EItemType::Stone,24);
	auto* H=Y.Fleet.Find(Y.Bot); H->Program.Batch=8; H->Program.bRepeat=false;
	Y.Step(600);
	TestEqual(TEXT("one delivery only"),Y.Count(Y.Target,EItemType::Stone),8);
	TestTrue(TEXT("returns home and pauses outside the lane"),H->Task==EHaulerTask::Loading && !H->Program.bRunning && H->Cargo.Total()==0);
	H->Program.bRunning=true; H->Program.bRepeat=true; H->Program.bWaitForBatch=true;
	for(int32 I=0;I<100 && H->Cargo.Total()<3;++I)Y.Step();
	const int32 Carried=H->Cargo.Total(); H->Program.bRunning=false;
	Y.Step(500);
	TestTrue(TEXT("pause requested during loading completes carried delivery"),Y.Count(Y.Target,EItemType::Stone)>=8+Carried && Carried>0);
	TestTrue(TEXT("then returns to a bay, not a junction"),H->Task==EHaulerTask::Loading && H->Cargo.Total()==0);
	TestEqual(TEXT("pause never destroys freight"),Y.Factory.Aggregate().Count(EItemType::Stone)+H->Cargo.Total(),24);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProgramAvailable,"Stellar.Robots.AvailableLoad",RobotProgramFlags)
bool FProgramAvailable::RunTest(const FString&)
{
	FProgramYard Y; Y.Stock(EItemType::Stone,3);
	auto* H=Y.Fleet.Find(Y.Bot); H->Program.Batch=8; H->Program.bWaitForBatch=false;
	Y.Step(400);
	TestEqual(TEXT("available load departs below its batch ceiling"),Y.Count(Y.Target,EItemType::Stone),3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProgramPersistence,"Stellar.Robots.PersistenceAndLegacy",RobotProgramFlags)
bool FProgramPersistence::RunTest(const FString&)
{
	FProgramYard Y; auto* H=Y.Fleet.Find(Y.Bot);
	H->Program.Item=uint8(EItemType::IronOre);H->Program.Batch=7;H->Program.bWaitForBatch=true;H->Program.bRepeat=false;H->Program.bRunning=false;
	H->Cargo.Add(EItemType::IronOre,3);
	FBufferArchive Bytes; Y.Fleet.Serialize(Bytes); FMemoryReader Reader(Bytes);FHaulerSet Loaded;Loaded.Serialize(Reader);
	TestFalse(TEXT("new program payload reads"),Reader.IsError());
	const auto* Copy=Loaded.Find(Y.Bot);
	TestTrue(TEXT("program and carried freight survive"),Copy && Copy->Program.Item==1 && Copy->Program.Batch==7 && !Copy->Program.bRunning && !Copy->Program.bRepeat && Copy->Program.bWaitForBatch && Copy->Cargo.Total()==3);
	FBufferArchive Legacy;int32 Version=1,Num=1;uint32 Next=2;Legacy<<Version<<Next<<Num;
	uint8 Task=uint8(H->Task);Legacy<<H->Id<<H->BodyId<<H->Source<<H->Target<<Task<<H->Position<<H->Heading<<H->Transfer;H->Cargo.Serialize(Legacy);
	FMemoryReader Old(Legacy);FHaulerSet Migrated;Migrated.Serialize(Old);
	const auto* M=Migrated.Find(1);
	TestTrue(TEXT("real HAUL v1 migrates to original available/repeat program"),!Old.IsError() && M && M->Program.Item==255 && M->Program.Batch==40 && !M->Program.bWaitForBatch && M->Program.bRepeat && M->Program.bRunning && M->Cargo.Total()==3);
	for(int32 Bad=0;Bad<3;++Bad)
	{
		FCargoProgram P;if(Bad==0)P.Item=9;if(Bad==1)P.Batch=0;if(Bad==2)P.Batch=41;
		FBufferArchive A;P.Serialize(A);FMemoryReader B(A);FCargoProgram Read;Read.Serialize(B);
		TestTrue(TEXT("invalid item and batch payloads rejected"),B.IsError());
	}
	FWorldSaveData D;D.Position=FProgramYard::At(0)+FVector3d(0,0,2);D.Heading=FVector3d(1,0,0);D.bStarterYard=true;
	D.Edits=MakeShared<FTerrainEdits>(.25);D.Structures=Y.Structures;D.Factory=Y.Factory;D.Haulers=Y.Fleet;D.Roads=Y.Roads;
	const FWorldSaveContext C(FPlanetField(1000000.,1337),1337,.25);
	const FString Path=FPaths::ProjectSavedDir()/TEXT("Tests/robot_program.sav");FString Why;
	TestTrue(TEXT("world program save writes"),StellarSave::Write(Path,C,MoveTemp(D),false,Why));
	const auto Read=StellarSave::Read(Path,C);
	TestTrue(TEXT("world program and scenario read together"),Read.bSuccess && Read.Data->bStarterYard && Read.Data->Haulers.Find(1) && Read.Data->Haulers.Find(1)->Program.Batch==7);
	IFileManager::Get().Delete(*Path);IFileManager::Get().Delete(*(Path+TEXT(".bak")));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProgramKnownItems, "Stellar.Robots.KnownItems", RobotProgramFlags)
bool FProgramKnownItems::RunTest(const FString&)
{
	// Programs and saves accept exactly the items that have names, so a new item needs no second list.
	int32 Known = 0;
	for (int32 V = 0; V < 255; ++V)
	{
		FCargoProgram P;
		P.Item = uint8(V);
		TestEqual(FString::Printf(TEXT("item %d valid in a program iff known"), V), P.IsValid(), Items::IsKnown(uint8(V)));
		Known += Items::IsKnown(uint8(V)) ? 1 : 0;
	}
	TestEqual(TEXT("21 items are known"), Known, 21);
	FCargoProgram Any;
	TestTrue(TEXT("any item is valid"), Any.IsValid());
	return true;
}

#endif
