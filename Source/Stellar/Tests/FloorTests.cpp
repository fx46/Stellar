#include "Misc/AutomationTest.h"
#include "Game/Roads.h"
#include "Game/FoundationPanels.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFloorPersistence,"Stellar.Roads.FloorPersistence",EAutomationTestFlags::EditorContext|EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FFloorPersistence::RunTest(const FString&)
{
	FFoundationFloor F;F.Center=FVector3d(0,0,1000000);F.Forward=FVector3d(1,0,0);
	FRoadSet R;const auto Id=R.AddFloor(F);TestTrue(TEXT("first floor has a stable ID"),Id>0);
	FString Why;TestFalse(TEXT("duplicate/overlapping area is rejected"),R.CanAddFloor(F,Why));
	auto Bad=F;Bad.CellsX=2;TestEqual(TEXT("invalid dimensions cannot enter the set"),R.AddFloor(Bad),uint32(0));
	Bad=F;Bad.Center+=FVector3d(18,6,0);TestFalse(TEXT("offset adjoining ports are rejected clearly"),R.CanAddFloor(Bad,Why));
	auto Neighbor=F;Neighbor.Center+=FVector3d(18,0,0);TestTrue(TEXT("matching floor edges connect"),R.AddFloor(Neighbor)>0);
	FLaneGraph G;G.Build(R);FRoute Route;
	TestTrue(TEXT("adjoining floor areas route across the shared edge"),G.FindRoute(F.Center-FVector3d(9,0,0),F.Forward,Neighbor.Center+FVector3d(9,0,0),4,0,0,Route,Why));
	FVector3d Hit;TestTrue(TEXT("the corner away from navigation corridors is physically solid"),R.TraceFloors(F.Center+FVector3d(7,7,4),FVector3d(0,0,-1),8,Hit));
	TestTrue(TEXT("footing meets the visible floor top"),FMath::Abs(Hit.Z-F.Center.Z-.05)<1e-6);
	TestTrue(TEXT("density includes the whole floor area"),R.FloorDistance(F.Center+FVector3d(7,7,0),10)<0);
	FRoad Span;Span.Start=F.Center+FVector3d(-12,10,0);Span.End=F.Center+FVector3d(12,10,0);
	TestTrue(TEXT("span width cannot overlap a floor while its centre line misses it"),F.OverlapsSpan(Span));
	Span.Start=F.Center+FVector3d(9,0,0);Span.End=F.Center+FVector3d(15,0,0);
	TestFalse(TEXT("a span can meet the floor edge without overlapping the slab"),F.OverlapsSpan(Span));
	const auto Corner=FoundationPanels::Snap(F.Center+FVector3d(-9,-30,0),F.Center,F.Forward,3);
	FFoundationFloor Odd;Odd.Center=Corner+FVector3d(9,9,0);Odd.Forward=F.Forward;
	FRoadSet Joined;Joined.AddFloor(Odd);FRoad Link;Link.Start=F.Center+FVector3d(0,-12,0);Link.End=F.Center+FVector3d(0,-6,0);Joined.Add(Link);
	FLaneGraph JoinedGraph;JoinedGraph.Build(Joined);FRoute JoinedRoute;
	TestTrue(TEXT("odd-width floor ports align with the six-metre span grid"),JoinedGraph.FindRoute(F.Center+FVector3d(0,-30,0),FVector3d(0,1,0),Link.End,4,0,0,JoinedRoute,Why));
	FBufferArchive Bytes;R.Serialize(Bytes);FMemoryReader Reader(Bytes);FRoadSet Loaded;Loaded.Serialize(Reader);
	TestFalse(TEXT("floor save reads"),Reader.IsError());TestEqual(TEXT("both saved rectangles restore"),Loaded.AllFloors().Num(),2);
	TestEqual(TEXT("derived corridors rebuild once, without becoming saved duplicate spans"),Loaded.All().Num(),8);
	TestEqual(TEXT("saved floor identity is retained"),Loaded.AllFloors()[0].Id,Id);
	const auto Revision=Loaded.GetRevision();TestTrue(TEXT("floor dismantling updates connectivity"),Loaded.RemoveFloor(Id));
	TestTrue(TEXT("floor edit invalidates routes"),Loaded.GetRevision()!=Revision);TestEqual(TEXT("only the other floor's four corridors remain"),Loaded.All().Num(),4);
	// Actual pre-floor road payload, including stable IDs and lane settings.
	FBufferArchive Old;int32 Version=1,Count=1;uint32 Next=2,RoadId=1;int32 Body=0;FVector3d A=F.Center,B=A+FVector3d(24,0,0);double Width=6;uint8 Lanes=2,OneWay=0;
	Old<<Version<<Next<<Count<<RoadId<<Body<<A<<B<<Width<<Lanes<<OneWay;
	FMemoryReader LegacyReader(Old);FRoadSet Legacy;Legacy.Serialize(LegacyReader);
	TestFalse(TEXT("real version-one roads migrate"),LegacyReader.IsError());TestEqual(TEXT("migration invents no floor areas"),Legacy.AllFloors().Num(),0);
	TestEqual(TEXT("legacy road geometry is retained"),Legacy.All().Num(),1);
	return true;
}
#endif
