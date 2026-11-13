// Milestone 1, items 11-12: more than one hauler, new loops for old haulers, and structures
// removed under a loop.

#include "Misc/AutomationTest.h"
#include "Stellar.h"
#include "Game/Factory.h"
#include "Game/Hauler.h"
#include "Game/Roads.h"
#include "Game/Structures.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags FleetTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext
		| EAutomationTestFlags::EngineFilter;

	/** A level frame on a 1000 km planet; depot A at 0, depot B at 44 m, a 28 m road between, and depot C at 44 m to the side. */
	struct FFleet
	{
		FVector3d O, Up, Fwd, Right;
		FStructureSet Set;
		FFactory Factory;
		FRoadSet Roads;
		FHaulerSet Haulers;
		uint32 A = 0, B = 0, C = 0;

		FFleet()
		{
			Up = FVector3d(0.3, 0.2, 1).GetSafeNormal();
			O = Up * 1000000.0;
			Fwd = Up.Cross(FVector3d(0, 0, 1)).GetSafeNormal();
			Right = Up.Cross(Fwd);
			const double Lift = FStructureSet::Lift(EStructureType::Depot);
			A = Set.Add(EStructureType::Depot, At(0) + Up * Lift, Up, Fwd);
			B = Set.Add(EStructureType::Depot, At(44) + Up * Lift, Up, Fwd);
			C = Set.Add(EStructureType::Depot, At(0, 44) + Up * Lift, Up, Fwd);
			Factory.Sync(Set);
			Road(At(8), At(36));
			Road(At(8), At(0, 8)); // joins the two roads at their near ends
			Road(At(0, 8), At(0, 36));
		}
		FVector3d At(double X, double Y = 0) const { return O + Fwd * X + Right * Y; }
		void Road(const FVector3d& S, const FVector3d& E)
		{
			FRoad R;
			R.Start = S;
			R.End = E;
			Roads.Add(R);
		}
		uint32 AddHauler(uint32 From, uint32 To, const FVector3d& Toward)
		{
			return Haulers.Add(From, To, FHaulerSet::StopFor(*Set.Find(From), Toward));
		}
		void Stock(uint32 Id, EItemType Item, int32 Count)
		{
			FInventory Carrier;
			Carrier.Add(Item, Count);
			Factory.Deliver(Carrier, Id, Item, Count);
		}
		void Step(double Dt = 0.1)
		{
			Factory.Tick(Dt);
			Haulers.Tick(Dt, Factory, Set, Roads, Roads.GetRevision());
		}
		int32 In(uint32 Id, EItemType Item) const
		{
			const FFactoryNode* N = Factory.Find(Id);
			return N != nullptr ? N->Input.Count(Item) : 0;
		}
		int32 Total(EItemType Item) const { return Factory.Aggregate().Count(Item) + Haulers.Aggregate().Count(Item); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarHaulerReassign, "Stellar.Haulers.Reassign", FleetTestFlags)
bool FStellarHaulerReassign::RunTest(const FString&)
{
	FFleet F;
	F.Stock(F.A, EItemType::IronOre, 30);
	const uint32 H = F.AddHauler(F.A, F.B, F.At(8));
	// Run until it is on its way to B with a load, then send it to C instead: the cargo goes to C.
	int32 Steps = 0;
	for (; Steps < 600 && !(F.Haulers.Find(H)->Task == EHaulerTask::ToTarget && F.Haulers.Find(H)->Cargo.Total() > 0); Steps++)
		F.Step();
	const int32 Carried = F.Haulers.Find(H)->Cargo.Count(EItemType::IronOre);
	TestTrue(FString::Printf(TEXT("loaded and driving to B (%d ore)"), Carried), Carried > 0);
	TestTrue(TEXT("reassigned"), F.Haulers.Reassign(H, F.A, F.C));
	TestEqual(TEXT("keeps its cargo"), F.Haulers.Find(H)->Cargo.Count(EItemType::IronOre), Carried);
	TestTrue(TEXT("drives on to unload at the new target"), F.Haulers.Find(H)->Task == EHaulerTask::ToTarget);
	int32 Broken = 0;
	for (Steps = 0; Steps < 3000 && F.In(F.C, EItemType::IronOre) < 30; Steps++)
	{
		F.Step();
		Broken += F.Total(EItemType::IronOre) != 30 ? 1 : 0;
	}
	TestEqual(TEXT("ore conserved on every tick across the reassignment"), Broken, 0);
	TestEqual(TEXT("everything reached C"), F.In(F.C, EItemType::IronOre), 30);
	TestEqual(TEXT("nothing went to B"), F.In(F.B, EItemType::IronOre), 0);
	TestFalse(TEXT("an unknown hauler cannot be reassigned"), F.Haulers.Reassign(999, F.A, F.C));

	// Empty, it goes to load at the new source first.
	TestTrue(TEXT("reassigned empty"), F.Haulers.Reassign(H, F.C, F.B));
	TestTrue(TEXT("empty: drives to load"), F.Haulers.Find(H)->Task == EHaulerTask::ToSource);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarHaulerQueue, "Stellar.Haulers.Queue", FleetTestFlags)
bool FStellarHaulerQueue::RunTest(const FString&)
{
	// Two haulers on the same loop, side by side at A: they must never load or unload at the same
	// stop together, and the second waits in a queue back along its path, saying so.
	FFleet F;
	F.Stock(F.A, EItemType::IronOre, 160);
	const uint32 H1 = F.AddHauler(F.A, F.B, F.At(8));
	// The second starts in its lane, heading back to A (milestone 2: haulers drive in lanes; one
	// left standing on the centre line is not seen by traffic until it reaches its lane).
	const uint32 H2 = F.Haulers.Add(F.A, F.B, F.At(14, -1.5));
	F.Haulers.Find(H2)->Heading = -F.Fwd;
	int32 Together = 0, QueuedSeen = 0, Broken = 0;
	double Closest = 1e9;
	for (int32 Steps = 0; Steps < 4000 && F.In(F.B, EItemType::IronOre) < 160; Steps++)
	{
		F.Step();
		const FHauler& X = *F.Haulers.Find(H1);
		const FHauler& Y = *F.Haulers.Find(H2);
		const bool bXWork = X.Task == EHaulerTask::Loading || X.Task == EHaulerTask::Unloading;
		const bool bYWork = Y.Task == EHaulerTask::Loading || Y.Task == EHaulerTask::Unloading;
		if (bXWork && bYWork && FHaulerSet::StopOf(X) == FHaulerSet::StopOf(Y))
			Together++;
		if (X.Blocked.StartsWith(TEXT("queued")) || Y.Blocked.StartsWith(TEXT("queued")))
		{
			QueuedSeen++;
			Closest = FMath::Min(Closest, FVector3d::Dist(X.Position, Y.Position));
		}
		Broken += F.Total(EItemType::IronOre) != 160 ? 1 : 0;
	}
	UE_LOG(LogStellar, Display, TEXT("Hauler queue: %d queued ticks, closest %.1f m while queued, B has %d"), QueuedSeen, Closest,
		F.In(F.B, EItemType::IronOre));
	TestEqual(TEXT("never two haulers working one stop"), Together, 0);
	TestTrue(TEXT("the second queued, saying so"), QueuedSeen > 0);
	TestTrue(FString::Printf(TEXT("queued clear of the other hauler, never overlapping it (%.1f m; a lane apart is 3 m)"), Closest), Closest >= 2.5);
	TestEqual(TEXT("ore conserved"), Broken, 0);
	TestEqual(TEXT("both haulers delivered everything"), F.In(F.B, EItemType::IronOre), 160);
	TestTrue(TEXT("both made trips"), F.Haulers.Find(H1)->Trips > 0 && F.Haulers.Find(H2)->Trips > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarHaulerRemovedStop, "Stellar.Haulers.RemovedStop", FleetTestFlags)
bool FStellarHaulerRemovedStop::RunTest(const FString&)
{
	// The target is dismantled while the hauler drives to it loaded: it stops cleanly, keeps its
	// cargo, says why, and a new loop sends the cargo elsewhere. Same for a removed source.
	FFleet F;
	F.Stock(F.A, EItemType::IronOre, 20);
	const uint32 H = F.AddHauler(F.A, F.B, F.At(8));
	for (int32 Steps = 0; Steps < 600 && !(F.Haulers.Find(H)->Task == EHaulerTask::ToTarget && F.Haulers.Find(H)->Cargo.Total() == 20); Steps++)
		F.Step();
	TestEqual(TEXT("loaded all 20"), F.Haulers.Find(H)->Cargo.Count(EItemType::IronOre), 20);
	TestTrue(TEXT("B (empty) can be removed"), F.Set.Remove(F.B));
	F.Factory.Sync(F.Set);
	const FVector3d Before = F.Haulers.Find(H)->Position;
	for (int32 I = 0; I < 100; I++)
		F.Step();
	const FHauler& X = *F.Haulers.Find(H);
	TestEqual(TEXT("target gone: it says so"), X.Blocked, FString(TEXT("its target is gone")));
	TestTrue(TEXT("and stands still"), FVector3d::Dist(X.Position, Before) < 1e-6);
	TestEqual(TEXT("keeping its cargo"), X.Cargo.Count(EItemType::IronOre), 20);
	TestEqual(TEXT("nothing lost"), F.Total(EItemType::IronOre), 20);
	TestTrue(TEXT("a new loop"), F.Haulers.Reassign(H, F.A, F.C));
	for (int32 Steps = 0; Steps < 3000 && F.In(F.C, EItemType::IronOre) < 20; Steps++)
		F.Step();
	TestEqual(TEXT("the cargo reached the new target"), F.In(F.C, EItemType::IronOre), 20);

	// The source is removed while it is driving back to it.
	TestTrue(TEXT("A (now empty) can be removed"), F.Set.Remove(F.A));
	F.Factory.Sync(F.Set);
	for (int32 I = 0; I < 50; I++)
		F.Step();
	TestEqual(TEXT("source gone: it says so"), F.Haulers.Find(H)->Blocked, FString(TEXT("its source is gone")));
	return true;
}

#endif
