#include "Misc/AutomationTest.h"
#include "Game/Hauler.h"
#include "Game/Factory.h"
#include "Game/Structures.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "HAL/PlatformTime.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
constexpr auto FleetScaleFlags=EAutomationTestFlags::EditorContext|EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter;
struct FScaleFixture
{
	FStructureSet Structures; FFactory Factory; FRoadSet Roads; FHaulerSet Fleet;
	FVector3d Origin=FVector3d(0,0,1000000);
	explicit FScaleFixture(int32 Count)
	{
		TArray<TPair<uint32,uint32>> Stops;
		for(int32 I=0;I<Count;++I)
		{
			const FVector3d O=Origin+FVector3d((I%25)*64,(I/25)*24,0);
			const auto Up=O.GetSafeNormal();const auto Forward=(FVector3d(1,0,0)-Up*Up.X).GetSafeNormal();
			const uint32 A=Structures.Add(EStructureType::Depot,O+Up*.7,Up,Forward);
			const uint32 B=Structures.Add(EStructureType::Depot,O+Forward*44+Up*.7,Up,Forward);
			Stops.Add({A,B});
			FRoad R;R.Start=O+Forward*8;R.End=O+Forward*36;Roads.Add(R);
		}
		Factory.Sync(Structures);
		for(const auto& Pair:Stops)
		{
			const auto* A=Structures.Find(Pair.Key);
			const auto Position=FHaulerSet::StopFor(*A,A->Position+A->Forward*8);
			const auto Id=Fleet.Add(Pair.Key,Pair.Value,Position);
			auto* H=Fleet.Find(Id);H->Program.Item=uint8(EItemType::IronOre);H->Program.Batch=8;H->Program.bWaitForBatch=true;
			FInventory Bag;Bag.Add(EItemType::IronOre,400);Factory.Deliver(Bag,Pair.Key,EItemType::IronOre,400);
		}
	}
	void Step() { Factory.Tick(.1);Fleet.Tick(.1,Factory,Structures,Roads,Roads.GetRevision()); }
	int32 Total() const { return Factory.Aggregate().Count(EItemType::IronOre)+Fleet.Aggregate().Count(EItemType::IronOre); }
};
double ScalePercentile(TArray<double> Values,double Q)
{
	Values.Sort();return Values.IsEmpty()?0:Values[FMath::Min(Values.Num()-1,int32(Values.Num()*Q))];
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFleetScaling,"Stellar.Benchmark.FleetScaling",FleetScaleFlags)
bool FFleetScaling::RunTest(const FString&)
{
	FString Label=TEXT("current");FParse::Value(FCommandLine::Get(),TEXT("-fleetlabel="),Label);
	Label=FPaths::MakeValidFileName(Label);
	TArray<FString> Csv={TEXT("run,count,phase,p50_ms,p95_ms,max_ms,completed_trips,freight")};
	for(int32 Run=1; Run<=3; ++Run)
	for(int32 Count : {100,500})
	{
		FScaleFixture Y(Count);
		auto TimedStep=[&]() { const double Start=FPlatformTime::Seconds();Y.Step();return (FPlatformTime::Seconds()-Start)*1000.; };
		auto Record=[&](const TCHAR* Phase,const TArray<double>& Samples)
		{
			int32 Trips=0;for(const auto& H:Y.Fleet.All())Trips+=H.Trips;
			const double P50=ScalePercentile(Samples,.5),P95=ScalePercentile(Samples,.95),Max=ScalePercentile(Samples,1.);
			Csv.Add(FString::Printf(TEXT("%d,%d,%s,%.6f,%.6f,%.6f,%d,%d"),Run,Count,Phase,P50,P95,Max,Trips,Y.Total()));
			UE_LOG(LogTemp,Display,TEXT("Fleet CPU %d %s: p50 %.3f p95 %.3f max %.3f ms"),Count,Phase,P50,P95,Max);
		};
		Record(TEXT("cold_graph_routes"),{TimedStep()});
		TArray<double> Steady;
		for(int32 I=0;I<600;++I)Steady.Add(TimedStep());
		Record(TEXT("steady"),Steady);
		TestEqual(TEXT("all physical freight conserved during 60 seconds of work"),Y.Total(),Count*400);
		for(const auto& H:Y.Fleet.All())
			TestTrue(FString::Printf(TEXT("isolated robot %u completes useful deliveries"),H.Id),H.Trips>0);
		// An unrelated new link forces a real graph revision and all route refreshes.
		FRoad Extra;Extra.Start=Y.Origin+FVector3d(-100,-100,0);Extra.End=Extra.Start+FVector3d(24,0,0);Y.Roads.Add(Extra);
		Record(TEXT("network_revision"),{TimedStep()});
		FBufferArchive Bytes;Y.Fleet.Serialize(Bytes);FMemoryReader Reader(Bytes);FHaulerSet Loaded;Loaded.Serialize(Reader);
		TestFalse(TEXT("large saved fleet reads"),Reader.IsError());Y.Fleet=MoveTemp(Loaded);
		TestEqual(TEXT("restoration preserves fleet size"),Y.Fleet.All().Num(),Count);
		Record(TEXT("restore_routes"),{TimedStep()});
		TestEqual(TEXT("restoration preserves all freight"),Y.Total(),Count*400);
	}
	const FString Path=FPaths::ProjectSavedDir()/TEXT("FleetScaling")/(Label+TEXT("_cpu.csv"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path),true);
	TestTrue(TEXT("scaling CSV written"),FFileHelper::SaveStringArrayToFile(Csv,*Path));
	return true;
}
#endif
