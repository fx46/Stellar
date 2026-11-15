#include "Misc/AutomationTest.h"
#include "Terrain/TerrainEdits.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuarryBoxCuts, "Stellar.Quarry.CutBox", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FQuarryBoxCuts::RunTest(const FString&)
{
	const FVector3d C(32,-17,100), Up=FVector3d(1,2,3).GetSafeNormal();
	const FVector3d Axis=Up.Cross(FVector3d(0,1,0)).GetSafeNormal(), Side=Up.Cross(Axis);
	FEditOp Cut=FEditOp::CarveBox(C,Up,Axis,5,3,4);
	TestTrue(TEXT("box cut creates an empty interior"),Cut.Apply(-100,C)>0);
	TestEqual(TEXT("box cut never fills existing air"),Cut.Apply(30,C),30.);
	TestEqual(TEXT("a bench leaves its lower floor untouched"),Cut.Apply(-1,C-Up*7),-1.);
	TestEqual(TEXT("cut has no effect outside its narrow band"),Cut.Apply(-1,C+Axis*10),-1.);
	const auto Bounds=Cut.Bounds();
	for(int32 A=-1;A<=1;A+=2)for(int32 B=-1;B<=1;B+=2)for(int32 D=-1;D<=1;D+=2)
		TestTrue(TEXT("rotated cut corners stay inside update bounds"),Bounds.IsInsideOrOn(C+Axis*(5*A)+Side*(3*B)+Up*(4*D)));
	FBufferArchive Bytes;Cut.Serialize(Bytes);
	FMemoryReader Reader(Bytes);FEditOp Restored;Restored.Serialize(Reader);
	TestFalse(TEXT("cut parameters round-trip"),Reader.IsError());
	TestEqual(TEXT("round-tripped rotated face has same density"),Restored.Apply(-10,C+Side*2.5),Cut.Apply(-10,C+Side*2.5));
	return true;
}
#endif
