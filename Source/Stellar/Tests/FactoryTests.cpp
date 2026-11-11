// Milestone 1 factory tests: machines only consume what reaches their own input port, docked
// chains produce, a disconnected route starves and reconnecting restores, counts are conserved
// through transfers and save/load. Run with the rest: Automation RunTests Stellar

#include "Misc/AutomationTest.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Game/Factory.h"
#include "Game/Structures.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags FactoryFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	const FVector3d FactoryUp(0, 0, 1), FactoryFwd(1, 0, 0);
	constexpr double FactoryGround = 1000.0;

	/** Ore depot -> refinery -> ingot depot, docked along +X exactly as the test site lays them out. */
	struct FFactoryChain
	{
		FStructureSet Set;
		FFactory Factory;
		uint32 Source = 0, Refinery = 0, Sink = 0;

		explicit FFactoryChain(bool bDocked = true)
		{
			Source = Set.Add(EStructureType::Depot, FVector3d(bDocked ? -7 : -60, 0, FactoryGround), FactoryUp, FactoryFwd);
			Refinery = Set.Add(EStructureType::Refinery, FVector3d(0, 0, FactoryGround), FactoryUp, FactoryFwd);
			Sink = Set.Add(EStructureType::Depot, FVector3d(7, 0, FactoryGround), FactoryUp, -FactoryFwd);
			Factory.Sync(Set);
		}
		void Run(double Seconds)
		{
			for (double T = 0; T < Seconds - 1e-9; T += 0.1)
				Factory.Tick(0.1);
		}
		/** Iron accounted for in ore units: ore anywhere, ingots anywhere (x3), and a run's consumed ore. */
		int32 IronInOre() const
		{
			int32 N = 0;
			for (const FFactoryNode& Node : Factory.Nodes())
			{
				N += Node.Input.Count(EItemType::IronOre) + Node.Output.Count(EItemType::IronOre);
				N += 3 * (Node.Input.Count(EItemType::IronIngot) + Node.Output.Count(EItemType::IronIngot));
				if (Recipes::All().IsValidIndex(Node.Running))
					N += 3;
			}
			return N;
		}
	};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarFactoryUnconnected, "Stellar.Factory.UnconnectedStorageIsNotConsumed", FactoryFlags)
bool FStellarFactoryUnconnected::RunTest(const FString&)
{
	FFactoryChain C(false);
	C.Factory.Find(C.Source)->Input.Add(EItemType::IronOre, 30);
	TestFalse(TEXT("a depot 60 m away is not linked"), C.Factory.HasSupply(C.Refinery));
	TestEqual(TEXT("no transfer without a link"), C.Factory.Transfer({C.Source, 0}, {C.Refinery, 0}, EItemType::IronOre, 3), 0);
	C.Run(30);
	const FFactoryNode* R = C.Factory.Find(C.Refinery);
	TestEqual(TEXT("the unconnected depot keeps all its ore"), C.Factory.Find(C.Source)->Input.Count(EItemType::IronOre), 30);
	TestEqual(TEXT("the refinery made nothing"), R->Output.Total() + C.Factory.Find(C.Sink)->Input.Total(), 0);
	TestEqual(TEXT("and says it has no supply"), uint8(R->Status), uint8(EMachineStatus::Disconnected));
	TestEqual(TEXT("the site stock still shows the ore (view only)"), C.Factory.Aggregate().Count(EItemType::IronOre), 30);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarFactoryChain, "Stellar.Factory.DockedChainProduces", FactoryFlags)
bool FStellarFactoryChain::RunTest(const FString&)
{
	FFactoryChain C;
	TestTrue(TEXT("depot docks to the hopper"), C.Factory.IsLinked({C.Source, 0}, {C.Refinery, 0}));
	TestTrue(TEXT("chute docks to the ingot depot"), C.Factory.IsLinked({C.Refinery, 1}, {C.Sink, 0}));
	TestEqual(TEXT("exactly two links"), C.Factory.Links().Num(), 2);

	C.Factory.Find(C.Source)->Input.Add(EItemType::IronOre, 30);
	const int32 Before = C.IronInOre();
	bool bConserved = true;
	for (int32 I = 0; I < 600; I++)
	{
		C.Factory.Tick(0.1);
		bConserved &= C.IronInOre() == Before;
	}
	TestTrue(TEXT("iron is conserved through every pull, run and push"), bConserved);
	TestEqual(TEXT("30 ore became 10 ingots in the far depot"), C.Factory.Find(C.Sink)->Input.Count(EItemType::IronIngot), 10);
	TestEqual(TEXT("nothing left behind"), C.Factory.Find(C.Source)->Input.Total() + C.Factory.Find(C.Refinery)->Holds(), 0);
	TestEqual(TEXT("then it starves (supply linked, empty)"), uint8(C.Factory.Find(C.Refinery)->Status), uint8(EMachineStatus::Starved));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarFactoryReconnect, "Stellar.Factory.DisconnectStarvesReconnectRestores", FactoryFlags)
bool FStellarFactoryReconnect::RunTest(const FString&)
{
	FFactoryChain C;
	C.Factory.Find(C.Source)->Input.Add(EItemType::IronOre, 60);
	C.Run(10);
	const int32 Early = C.Factory.Find(C.Sink)->Input.Count(EItemType::IronIngot);
	TestTrue(TEXT("producing while docked"), Early > 0);

	// Pull the supply depot away: the route is cut.
	C.Set.Relocate(C.Source, FVector3d(-30, 0, FactoryGround), FactoryUp, FactoryFwd);
	C.Factory.Relink(C.Set);
	C.Run(20); // long enough to finish what was already in its buffer
	const int32 Cut = C.Factory.Find(C.Sink)->Input.Count(EItemType::IronIngot);
	const int32 Waiting = C.Factory.Find(C.Source)->Input.Count(EItemType::IronOre);
	C.Run(20);
	TestEqual(TEXT("no output while disconnected"), C.Factory.Find(C.Sink)->Input.Count(EItemType::IronIngot), Cut);
	TestEqual(TEXT("the cut-off depot keeps its ore"), C.Factory.Find(C.Source)->Input.Count(EItemType::IronOre), Waiting);
	TestTrue(TEXT("ore is waiting there"), Waiting > 0);
	TestEqual(TEXT("visibly starved: no supply"), uint8(C.Factory.Find(C.Refinery)->Status), uint8(EMachineStatus::Disconnected));

	// Dock it again.
	C.Set.Relocate(C.Source, FVector3d(-7, 0, FactoryGround), FactoryUp, FactoryFwd);
	C.Factory.Relink(C.Set);
	C.Run(10);
	TestTrue(TEXT("reconnecting restores production"), C.Factory.Find(C.Sink)->Input.Count(EItemType::IronIngot) > Cut);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarFactoryHands, "Stellar.Factory.HandDeliveryAndPorts", FactoryFlags)
bool FStellarFactoryHands::RunTest(const FString&)
{
	FFactoryChain C(false);
	C.Set.Relocate(C.Sink, FVector3d(60, 0, FactoryGround), FactoryUp, -FactoryFwd);
	C.Factory.Relink(C.Set);
	TestEqual(TEXT("nothing docked"), C.Factory.Links().Num(), 0);
	FInventory Pockets(400);
	Pockets.Add(EItemType::IronOre, 7);
	Pockets.Add(EItemType::Stone, 5);
	TestEqual(TEXT("a refinery takes no stone"), C.Factory.Deliver(Pockets, C.Refinery, EItemType::Stone, 5), 0);
	TestEqual(TEXT("it takes ore carried to it"), C.Factory.Deliver(Pockets, C.Refinery, EItemType::IronOre, 100), 7);
	TestEqual(TEXT("the pockets hand it over"), Pockets.Count(EItemType::IronOre), 0);
	C.Run(10);
	TestEqual(TEXT("hand-fed: two runs done"), C.Factory.Find(C.Refinery)->Output.Count(EItemType::IronIngot), 2);
	TestEqual(TEXT("the ingots are collected"), C.Factory.Collect(C.Refinery, Pockets, EItemType::IronIngot, 100), 2);
	TestEqual(TEXT("ore cannot be taken back out of the output port"), C.Factory.Collect(C.Refinery, Pockets, EItemType::IronOre, 100), 0);
	TestEqual(TEXT("a depot takes stone"), C.Factory.Deliver(Pockets, C.Source, EItemType::Stone, 5), 5);
	TestEqual(TEXT("a machine holding a part-loaded buffer reports it"), C.Factory.Find(C.Refinery)->Holds(), 1);

	// A full depot refuses the rest, without losing any.
	FInventory Heap;
	Heap.Add(EItemType::Stone, 500);
	const int32 In = C.Factory.Deliver(Heap, C.Source, EItemType::Stone, 500);
	TestEqual(TEXT("depot capacity is respected and nothing is lost"), In + Heap.Count(EItemType::Stone), 500);
	TestEqual(TEXT("filled to capacity"), C.Factory.Find(C.Source)->Input.Total(), FFactory::DepotCapacity);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarFactorySave, "Stellar.Factory.SaveRoundTrip", FactoryFlags)
bool FStellarFactorySave::RunTest(const FString&)
{
	FFactoryChain C;
	C.Factory.Find(C.Source)->Input.Add(EItemType::IronOre, 20);
	C.Factory.Find(C.Source)->Input.Add(EItemType::CopperOre, 9);
	C.Run(5.05); // mid-run
	FBufferArchive Out;
	C.Set.Serialize(Out);
	C.Factory.Serialize(Out);
	FMemoryReader In(Out);
	FStructureSet Set;
	FFactory Loaded;
	Set.Serialize(In);
	Loaded.Serialize(In);
	TestFalse(TEXT("reads back"), In.IsError());
	TestTrue(TEXT("matches its structures"), Loaded.MatchesStructures(Set));
	Loaded.Relink(Set);
	TestEqual(TEXT("links rebuilt from where things stand"), Loaded.Links().Num(), 2);
	for (const FFactoryNode& A : C.Factory.Nodes())
	{
		const FFactoryNode* B = Loaded.Find(A.Id);
		TestTrue(FString::Printf(TEXT("node %u survives"), A.Id), B != nullptr);
		if (B == nullptr)
			continue;
		TestTrue(TEXT("same buffers"), A.Input.Contents().OrderIndependentCompareEqual(B->Input.Contents()) &&
										   A.Output.Contents().OrderIndependentCompareEqual(B->Output.Contents()));
		TestTrue(TEXT("same run and progress"), A.Running == B->Running && A.Progress == B->Progress);
	}
	TestTrue(TEXT("a run was in progress when saved"), C.Factory.Find(C.Refinery)->Running >= 0);

	// Both continue identically.
	C.Run(30);
	FFactoryChain Copy;
	Copy.Set = Set;
	Copy.Factory = Loaded;
	Copy.Run(30);
	TestEqual(TEXT("the reloaded factory produces the same"), Copy.Factory.Find(C.Sink)->Input.Count(EItemType::IronIngot),
			  C.Factory.Find(C.Sink)->Input.Count(EItemType::IronIngot));

	// A factory whose node no longer matches its structure is rejected.
	FStructureSet Other;
	Other.Add(EStructureType::Beacon, FVector3d(0, 0, FactoryGround), FactoryUp, FactoryFwd);
	TestFalse(TEXT("a node on a beacon's ID is rejected"), Loaded.MatchesStructures(Other));

	// Damaged data is refused, not half-applied.
	FBufferArchive Bad;
	int32 Version = 1, Num = 1;
	uint32 Id = 5;
	uint8 Type = uint8(EStructureType::Beacon), Length = 0;
	Bad << Version << Num << Id << Type << Length;
	for (int32 I = 0; I < 40; I++)
		Bad << Length;
	FMemoryReader BadIn(Bad);
	FFactory Refused;
	Refused.Serialize(BadIn);
	TestTrue(TEXT("a node on a structure type without ports is refused"), BadIn.IsError());
	return true;
}

#endif
