#include "Misc/AutomationTest.h"
#include "Game/Roads.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBranchSplitting,"Stellar.Roads.BranchSplitting",EAutomationTestFlags::EditorContext|EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FBranchSplitting::RunTest(const FString&)
{
	const FVector3d O(0,0,1000000),X(1,0,0),Y(0,1,0);
	FRoadSet Roads;FRoad Main;Main.Start=O-X*12;Main.End=O+X*12;const auto Original=Roads.Add(Main);
	FVector3d Socket;TestTrue(TEXT("old span exposes snapped interior sockets"),Roads.NearestSocket(O+X*.1,1,Socket)&&Socket.Equals(O,.001));
	FRoad Branch;Branch.Start=Socket;Branch.End=Socket+Y*6;TArray<uint32> Changed;FString Why;
	const auto Revision=Roads.GetRevision(),Id=Roads.AddConnected(Branch,Changed,Why);
	TestTrue(TEXT("branch atomically splits the existing span"),Id>0&&Roads.All().Num()==3&&Changed.Num()==3);
	TestTrue(TEXT("first half preserves its stable identity and start"),Roads.Find(Original)&&Roads.Find(Original)->Start==Main.Start&&Roads.Find(Original)->End==O);
	TestTrue(TEXT("the complete original span remains covered"),Roads.At(O-X*8)&&Roads.At(O+X*8));
	TestTrue(TEXT("one committed edit invalidates old routes"),Roads.GetRevision()!=Revision);
	FLaneGraph Graph;Graph.Build(Roads);bool Junction=false;for(const auto& N:Graph.Nodes())Junction|=N.Ends==3&&N.Position.Equals(O,.001);
	TestTrue(TEXT("split endpoints form a real three-way junction"),Junction);
	FRoute Route;TestTrue(TEXT("traffic can turn from the legacy span into the branch"),Graph.FindRoute(Main.Start-X*4,X,Branch.End+Y*4,8,0,0,Route,Why));
	const auto Count=Roads.All().Num();const auto Stable=Roads.GetRevision();
	TestEqual(TEXT("duplicate branch is refused"),Roads.AddConnected(Branch,Changed,Why),uint32(0));
	TestTrue(TEXT("refusal preserves geometry and revision"),Roads.All().Num()==Count&&Roads.GetRevision()==Stable&&Changed.IsEmpty());
	FRoad Short;Short.Start=Main.Start+X*2;Short.End=Short.Start-Y*6;
	TestEqual(TEXT("cuts cannot leave short scraps"),Roads.AddConnected(Short,Changed,Why),uint32(0));
	FRoad Cross;Cross.Start=O+X*6-Y*6;Cross.End=Cross.Start+Y*12;
	TestEqual(TEXT("an interior crossing is not falsely advertised as connected"),Roads.AddConnected(Cross,Changed,Why),uint32(0));
	FRoadSet Overlap;Overlap.Add(Main);auto Raised=Main;Raised.End.Z+=.5;
	TestEqual(TEXT("raising a duplicate span cannot hide its horizontal overlap"),Overlap.AddConnected(Raised,Changed,Why),uint32(0));
	auto Offset=Main;Offset.Start+=Y*.2;Offset.End+=Y*.2;
	TestEqual(TEXT("parallel slab widths cannot overlap"),Overlap.AddConnected(Offset,Changed,Why),uint32(0));
	auto WrongHeight=Branch;WrongHeight.Start=Branch.End+FVector3d(0,0,.25);WrongHeight.End=O+FVector3d(0,0,.25);
	TestEqual(TEXT("a low crossing endpoint must match its socket height"),Overlap.AddConnected(WrongHeight,Changed,Why),uint32(0));
	FBufferArchive Bytes;Roads.Serialize(Bytes);FMemoryReader Reader(Bytes);FRoadSet Loaded;Loaded.Serialize(Reader);
	TestFalse(TEXT("split layout saves and loads"),Reader.IsError());TestEqual(TEXT("all three segments persist"),Loaded.All().Num(),3);
	FRoadSet Incoming;Incoming.Add(Main);auto Inbound=Branch;Inbound.Start=Branch.End;Inbound.End=Branch.Start;
	TestTrue(TEXT("a new span can end at an existing interior socket"),Incoming.AddConnected(Inbound,Changed,Why)>0&&Incoming.All().Num()==3);
	FRoadSet OneWay;auto Special=Main;Special.Width=4;Special.Lanes=1;Special.bOneWay=true;OneWay.Add(Special);
	TestTrue(TEXT("one-way branch split succeeds"),OneWay.AddConnected(Branch,Changed,Why)>0);
	int32 Preserved=0;for(const auto& R:OneWay.All())Preserved+=R.Width==4&&R.Lanes==1&&R.bOneWay;
	TestEqual(TEXT("both inherited halves keep width, lanes and direction"),Preserved,2);
	return true;
}
#endif
