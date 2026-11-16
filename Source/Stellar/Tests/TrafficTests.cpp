// Milestone 2, first slice: directed lanes, junctions, following, reservations and deadlock reports.

#include "Misc/AutomationTest.h"
#include "Stellar.h"
#include "Game/Factory.h"
#include "Game/Hauler.h"
#include "Game/Roads.h"
#include "Game/Structures.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags TrafficTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext
		| EAutomationTestFlags::EngineFilter;

	/** A level frame on a 1000 km planet with structures, roads and haulers (no terrain needed). */
	struct FTown
	{
		FVector3d O, Up, Fwd, Right;
		FStructureSet Set;
		FFactory Factory;
		FRoadSet Roads;
		FHaulerSet Haulers;

		FTown()
		{
			Up = FVector3d(0.3, 0.2, 1).GetSafeNormal();
			O = Up * 1000000.0;
			Fwd = Up.Cross(FVector3d(0, 0, 1)).GetSafeNormal();
			Right = Up.Cross(Fwd);
		}
		FVector3d At(double X, double Y = 0) const { return O + Fwd * X + Right * Y; }
		uint32 Road(double X0, double Y0, double X1, double Y1, bool bOneWay = false, uint8 Lanes = 2)
		{
			FRoad R;
			R.Start = At(X0, Y0);
			R.End = At(X1, Y1);
			R.bOneWay = bOneWay;
			R.Lanes = Lanes;
			return Roads.Add(R);
		}
		uint32 Depot(double X, double Y)
		{
			const uint32 Id = Set.Add(EStructureType::Depot, At(X, Y) + Up * FStructureSet::Lift(EStructureType::Depot), Up, Fwd);
			Factory.Sync(Set);
			return Id;
		}
		/** A hauler waiting at its source's stop on the side facing the nearest road end. */
		uint32 Hauler(uint32 From, uint32 To)
		{
			const FStructure* S = Set.Find(From);
			FVector3d End = S->Position;
			Roads.NearestEnd(S->Position, 30.0, End);
			return Haulers.Add(From, To, FHaulerSet::StopFor(*S, End));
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

	/** Nodes whose connectors a hauler's body overlaps. */
	TArray<int32> JunctionsUnder(const FHauler& H)
	{
		TArray<int32> Nodes;
		const double Rear = H.Along - FHaulerSet::Length * 0.5, Front = H.Along + FHaulerSet::Length * 0.5;
		for (const FRouteLeg& Leg : H.Route.Legs)
			if (Leg.Kind == ERouteLeg::Connector && Leg.EndS() > Rear + 1e-6 && Leg.StartS < Front - 1e-6)
				Nodes.AddUnique(Leg.Node);
		return Nodes;
	}

	bool Driving(const FHauler& H) { return H.Task == EHaulerTask::ToSource || H.Task == EHaulerTask::ToTarget; }

	/** Whether two haulers' footprints (Length x 2.5 m, along their headings) intersect: separating axes in the local level plane. */
	bool Touch(const FHauler& A, const FHauler& B)
	{
		const FVector3d Up = A.Position.GetSafeNormal();
		auto Axes = [&Up](const FHauler& H, FVector3d& F, FVector3d& R)
		{
			F = (H.Heading - Up * H.Heading.Dot(Up)).GetSafeNormal();
			R = Up.Cross(F);
		};
		FVector3d FA, RA, FB, RB;
		Axes(A, FA, RA);
		Axes(B, FB, RB);
		const double HL = 2.6 * 0.5, HW = 1.5 * .5; // rendered cargo robot bounds
		const FVector3d D = B.Position - A.Position;
		for (const FVector3d& Axis : {FA, RA, FB, RB})
		{
			const double RAx = HL * FMath::Abs(FA.Dot(Axis)) + HW * FMath::Abs(RA.Dot(Axis));
			const double RBx = HL * FMath::Abs(FB.Dot(Axis)) + HW * FMath::Abs(RB.Dot(Axis));
			if (FMath::Abs(D.Dot(Axis)) > RAx + RBx)
				return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarTrafficLanes, "Stellar.Traffic.LaneGeometry", TrafficTestFlags)
bool FStellarTrafficLanes::RunTest(const FString&)
{
	FTown T;
	const uint32 TwoWay = T.Road(0, 0, 20, 0);
	const uint32 OneWay2 = T.Road(0, 40, 20, 40, true, 2);
	const uint32 OneWay1 = T.Road(0, 80, 20, 80, true, 1);
	FLaneGraph G;
	G.Build(T.Roads);
	auto Across = [&T](const FVector3d& P, double Y) { return (P - T.At(0, Y)).Dot(T.Right); };
	{
		const TArray<int32> L = G.LanesOf(TwoWay);
		TestEqual(TEXT("a two-lane road carries two lanes"), L.Num(), 2);
		if (L.Num() == 2)
		{
			const FLane& A = G.Lanes()[L[0]];
			const FLane& B = G.Lanes()[L[1]];
			TestTrue(TEXT("one runs start to end"), A.Dir().Dot(T.Fwd) > 0.999);
			TestTrue(TEXT("the other end to start"), B.Dir().Dot(T.Fwd) < -0.999);
			TestTrue(FString::Printf(TEXT("each keeps right, a quarter width from the centre (%.2f, %.2f)"), Across(A.Start, 0), Across(B.Start, 0)),
				FMath::Abs(Across(A.Start, 0) - 1.5) < 0.01 && FMath::Abs(Across(B.Start, 0) + 1.5) < 0.01);
			TestTrue(TEXT("dead ends do not trim lanes"), FMath::Abs(A.Length - 20.0) < 1e-3 && !A.bShort);
		}
	}
	{
		const TArray<int32> L = G.LanesOf(OneWay2);
		TestEqual(TEXT("a one-way two-lane road: two lanes"), L.Num(), 2);
		bool bAllForward = true;
		double Spread = 0;
		for (const int32 I : L)
		{
			bAllForward &= G.Lanes()[I].Dir().Dot(T.Fwd) > 0.999;
			Spread += FMath::Abs(Across(G.Lanes()[I].Start, 40));
		}
		TestTrue(TEXT("both run one way, either side of the centre"), bAllForward && FMath::Abs(Spread - 3.0) < 0.01);
	}
	{
		const TArray<int32> L = G.LanesOf(OneWay1);
		TestTrue(TEXT("a one-lane road: one centred lane"), L.Num() == 1 && FMath::Abs(Across(G.Lanes()[L[0]].Start, 80)) < 0.01);
	}

	// Trimming at joints and junctions: lanes stop short of the node so the turn fits.
	FTown J;
	const uint32 Arm = J.Road(0, 0, 20, 0);
	J.Road(20, 0, 40, 0);
	FLaneGraph GJ;
	GJ.Build(J.Roads);
	const int32 Joint = GJ.NodeAt(J.At(20, 0));
	TestTrue(TEXT("two road ends make a joint, not a junction"), Joint != INDEX_NONE && GJ.Nodes()[Joint].Ends == 2 && !GJ.Nodes()[Joint].IsJunction());
	TestTrue(TEXT("a joint is joinable from a stop"), Joint != INDEX_NONE && GJ.Nodes()[Joint].IsAccessible());
	for (const int32 I : GJ.LanesOf(Arm))
		TestTrue(FString::Printf(TEXT("lanes stop the joint radius short of it (%.2f m)"), GJ.Lanes()[I].Length),
			FMath::Abs(GJ.Lanes()[I].Length - (20.0 - FLaneGraph::JointRadius)) < 1e-3);
	J.Road(20, 0, 20, 20);
	GJ.Build(J.Roads);
	const int32 Junction = GJ.NodeAt(J.At(20, 0));
	TestTrue(TEXT("three road ends make a junction"), Junction != INDEX_NONE && GJ.Nodes()[Junction].IsJunction() && !GJ.Nodes()[Junction].IsAccessible());
	const double Radius = Junction != INDEX_NONE ? GJ.Nodes()[Junction].Radius : 0.0;
	TestTrue(FString::Printf(TEXT("a right-angled junction's radius keeps a waiting hauler clear of the turn (%.2f m)"), Radius),
		FMath::Abs(Radius - (FLaneGraph::VehicleReach + 1.5)) < 1e-3);
	for (const int32 I : GJ.LanesOf(Arm))
		TestTrue(TEXT("lanes stop the junction radius short of it"), FMath::Abs(GJ.Lanes()[I].Length - (20.0 - Radius)) < 1e-3);
	// Sharper arms push the stop lines further out.
	FTown Y;
	Y.Road(0, 0, 30, 0);
	Y.Road(0, 0, 30, 12);
	Y.Road(0, 0, -30, 0);
	FLaneGraph GY;
	GY.Build(Y.Roads);
	const int32 Sharp = GY.NodeAt(Y.At(0, 0));
	TestTrue(FString::Printf(TEXT("arms 22 degrees apart: a wider junction (%.2f m)"), Sharp != INDEX_NONE ? GY.Nodes()[Sharp].Radius : 0.0),
		Sharp != INDEX_NONE && GY.Nodes()[Sharp].Radius > 7.0 && GY.Nodes()[Sharp].Radius <= FLaneGraph::MaxJunctionRadius);
	FTown S;
	S.Road(0, 0, 10, 0);
	S.Road(10, 0, 10, 20);
	S.Road(10, 0, 30, 0);
	FLaneGraph GS;
	GS.Build(S.Roads);
	int32 Short = 0;
	for (const FLane& L : GS.Lanes())
		Short += L.bShort ? 1 : 0;
	TestEqual(TEXT("a 10 m arm has room for the compact robot and its waiting clearance"), Short, 0);
    FTown Tiny;Tiny.Road(0,0,6,0);Tiny.Road(6,0,6,20);Tiny.Road(6,0,26,0);
    FLaneGraph GT;GT.Build(Tiny.Roads);int32 TinyShort=0;for(const auto& L:GT.Lanes())TinyShort+=L.bShort?1:0;
    TestEqual(TEXT("a six metre arm still reserves through, rather than parking in the junction"),TinyShort,2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarTrafficJunction, "Stellar.Traffic.JunctionConnectivity", TrafficTestFlags)
bool FStellarTrafficJunction::RunTest(const FString&)
{
	// A four-arm crossing, 20 m arms.
	FTown T;
	T.Road(-20, 0, 0, 0);
	T.Road(0, 0, 20, 0);
	T.Road(0, -20, 0, 0);
	T.Road(0, 0, 0, 20);
	FLaneGraph G;
	G.Build(T.Roads);
	TestEqual(TEXT("five nodes: the crossing and four dead ends"), G.Nodes().Num(), 5);
	const int32 X = G.NodeAt(T.At(0, 0));
	TestTrue(TEXT("the crossing is a junction of four ends"), X != INDEX_NONE && G.Nodes()[X].Ends == 4 && G.Nodes()[X].IsJunction());
	int32 Through = 0, UTurns = 0, Joined = 0;
	for (const FLaneConnector& C : G.Connectors())
	{
		const FLane& From = G.Lanes()[C.From];
		const FLane& To = G.Lanes()[C.To];
		(C.Node == X ? Through : UTurns)++;
		Joined += FVector3d::Dist(C.Points[0], From.End) < 1e-6 && FVector3d::Dist(C.Points.Last(), To.Start) < 1e-6 && From.To == C.Node && To.From == C.Node
			? 1 : 0;
		if (C.Node == X)
			TestNotEqual(TEXT("no U-turns at the crossing"), From.Road, To.Road);
	}
	TestEqual(TEXT("each of four lanes in turns onto each of three other roads"), Through, 12);
	TestEqual(TEXT("each dead end has a U-turn"), UTurns, 4);
	TestEqual(TEXT("every connector joins the end of one lane to the start of the next"), Joined, G.Connectors().Num());

	FRoute R;
	FString Why;
	TestTrue(TEXT("routes from the west arm to the north arm"), G.FindRoute(T.At(-24, 0), FVector3d::ZeroVector, T.At(0, 24), 16.0, 7, 9, R, Why));
	bool bContinuous = true, bCrosses = false;
	for (int32 I = 0; I < R.Legs.Num(); I++)
	{
		if (I > 0)
			bContinuous &= FVector3d::Dist(R.Legs[I - 1].Points.Last(), R.Legs[I].Points[0]) < 1e-6;
		bCrosses |= R.Legs[I].Kind == ERouteLeg::Connector && R.Legs[I].Zones.Contains(LaneZones::Make(LaneZones::Node, uint32(X)));
	}
	TestTrue(TEXT("its legs join end to end"), bContinuous);
	TestTrue(TEXT("through the crossing, reserving it"), bCrosses);
	TestTrue(TEXT("the first leg reserves the bay it leaves, the last the bay it reaches"),
		R.Legs.Num() > 2 && R.Legs[0].Zones.Contains(LaneZones::Make(LaneZones::Bay, 7)) && R.Legs.Last().Zones.Contains(LaneZones::Make(LaneZones::Bay, 9)));
	// The north arm runs along +Y (T.Right); its right-hand side is -X.
	TestTrue(TEXT("it drives on the right: into the north arm on its right-hand side"),
		R.Legs.Num() > 2 && (R.Legs[R.Legs.Num() - 2].Points[0] - T.At(0, 0)).Dot(T.Fwd) < -1.0);
	// Off-road legs may not join at a junction: a stop beside the crossing, far from the dead ends, has no route.
	TestFalse(TEXT("no off-road leg into a junction"), G.FindRoute(T.At(4, 4), FVector3d::ZeroVector, T.At(-24, 0), 8.0, 0, 0, R, Why));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarTrafficHeadOn, "Stellar.Traffic.HeadOn", TrafficTestFlags)
bool FStellarTrafficHeadOn::RunTest(const FString&)
{
	// Two haulers leave opposite ends of one two-lane road together and pass in their own lanes.
	FTown T;
	const uint32 A = T.Depot(0, 0);
	const uint32 B = T.Depot(44, 0);
	T.Road(8, 0, 36, 0);
	T.Stock(A, EItemType::IronOre, 40);
	T.Stock(B, EItemType::Stone, 40);
	const uint32 H1 = T.Hauler(A, B);
	const uint32 H2 = T.Hauler(B, A);
	double Closest = 1e9;
	int32 StoppedOnLane = 0, SameLane = 0;
	for (int32 I = 0; I < 600 && (T.In(B, EItemType::IronOre) < 40 || T.In(A, EItemType::Stone) < 40); I++)
	{
		T.Step();
		const FHauler& X = *T.Haulers.Find(H1);
		const FHauler& Y = *T.Haulers.Find(H2);
		if (X.Lane != INDEX_NONE && Y.Lane != INDEX_NONE)
		{
			Closest = FMath::Min(Closest, FVector3d::Dist(X.Position, Y.Position));
			SameLane += X.Lane == Y.Lane ? 1 : 0;
		}
		for (const FHauler* H : {&X, &Y})
			StoppedOnLane += H->Lane != INDEX_NONE && H->Velocity < 0.5 && H->LaneS > 1.0 && H->LaneS < 20.0 ? 1 : 0;
	}
	UE_LOG(LogStellar, Display, TEXT("Head-on: closest %.2f m while both on lanes"), Closest);
	TestEqual(TEXT("never in the same lane"), SameLane, 0);
	TestTrue(FString::Printf(TEXT("they pass a lane apart (%.2f m)"), Closest), Closest > 2.5 && Closest < 4.0);
	TestEqual(TEXT("neither stops or crawls mid-road"), StoppedOnLane, 0);
	TestEqual(TEXT("A's ore reached B"), T.In(B, EItemType::IronOre), 40);
	TestEqual(TEXT("B's stone reached A"), T.In(A, EItemType::Stone), 40);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarTrafficCrossing, "Stellar.Traffic.Crossing", TrafficTestFlags)
bool FStellarTrafficCrossing::RunTest(const FString&)
{
	// The test site's crossing: two loops of two haulers each share one junction. Over ten
	// minutes no hauler closes inside the standing gap of the one ahead in its lane, no two are in
	// the junction together, none stops in it, and nothing is lost.
	FTown T;
	const uint32 Pit = T.Depot(6, -14), Ore = T.Depot(28, 15), Ingot = T.Depot(14, 15), Far = T.Depot(-12, 1);
	T.Road(6, -7, 6, 7);
	T.Road(6, 7, 21, 7);
	T.Road(6, 7, 6, 21);
	T.Road(6, 7, -8, 8);
	T.Stock(Pit, EItemType::IronOre, 400);
	T.Stock(Ingot, EItemType::IronIngot, 400);
	TArray<uint32> Ids = {T.Hauler(Pit, Ore), T.Hauler(Pit, Ore), T.Hauler(Ingot, Far), T.Hauler(Ingot, Far)};
	int32 TooClose = 0, Shared = 0, StoppedInside = 0, Broken = 0, JunctionWaits = 0, Following = 0, Touching = 0;
	double Tightest = 1e9;
	for (int32 Step = 0; Step < 6000; Step++)
	{
		T.Step();
		const TArray<FHauler>& All = T.Haulers.All();
		for (int32 I = 0; I < All.Num(); I++)
		{
			const FHauler& H = All[I];
			JunctionWaits += H.Blocked.StartsWith(TEXT("waiting for junction")) ? 1 : 0;
			Following += H.Blocked.StartsWith(TEXT("following")) ? 1 : 0;
			const TArray<int32> Under = JunctionsUnder(H);
			StoppedInside += Driving(H) && Under.Num() > 0 && H.Velocity < 1e-3 ? 1 : 0;
			for (int32 J = I + 1; J < All.Num(); J++)
			{
				const FHauler& K = All[J];
				if (H.Lane != INDEX_NONE && H.Lane == K.Lane)
				{
					const double Gap = FMath::Abs(H.LaneS - K.LaneS);
					Tightest = FMath::Min(Tightest, Gap);
					TooClose += Gap < FHaulerSet::Length + FHaulerSet::StandGap - 0.05 ? 1 : 0;
				}
				for (const int32 N : JunctionsUnder(K))
					Shared += Under.Contains(N) ? 1 : 0;
				// Bodies never meet, parked or driving - once the two haulers built at each stop
				// have pulled apart (they start on the same spot), so from 30 s in.
				const bool bAtStop = Step < 300;
				if (!bAtStop && Touch(H, K) && ++Touching <= 6)
				{
					auto Say = [&T](const FHauler& X) {
						const int32 Leg = X.Route.LegAt(X.Along);
						return FString::Printf(TEXT("#%u (%.1f, %.1f) task %d leg %d/%d kind %d along %.1f/%.1f v %.1f \"%s\""), X.Id, (X.Position - T.O).Dot(T.Fwd),
							(X.Position - T.O).Dot(T.Right), int32(X.Task), Leg, X.Route.Legs.Num(), Leg >= 0 ? int32(X.Route.Legs[Leg].Kind) : -1, X.Along,
							X.Route.Length(), X.Velocity, *X.Blocked);
					};
					UE_LOG(LogStellar, Display, TEXT("Touch at step %d: %s | %s"), Step, *Say(H), *Say(K));
				}
			}
		}
		Broken += T.Total(EItemType::IronOre) != 400 || T.Total(EItemType::IronIngot) != 400 ? 1 : 0;
	}
	int32 OreTrips = 0, IngotTrips = 0;
	for (const uint32 Id : Ids)
		(T.Haulers.Find(Id)->Source == Pit ? OreTrips : IngotTrips) += T.Haulers.Find(Id)->Trips;
	UE_LOG(LogStellar, Display, TEXT("Crossing: %d ore trips, %d ingot trips, tightest same-lane centre gap %.2f m, %d junction-wait and %d following ticks"),
		OreTrips, IngotTrips, Tightest, JunctionWaits, Following);
	TestEqual(TEXT("never inside the standing gap of the hauler ahead"), TooClose, 0);
	TestEqual(TEXT("never two haulers in the junction"), Shared, 0);
	TestEqual(TEXT("never stopped inside the junction (reserve-through)"), StoppedInside, 0);
	TestEqual(TEXT("no two haulers' bodies ever touch on the road"), Touching, 0);
	TestEqual(TEXT("ore and ingots conserved on every tick"), Broken, 0);
	TestTrue(TEXT("haulers waited for the junction, saying so"), JunctionWaits > 0);
	TestTrue(TEXT("both loops kept moving"), OreTrips >= 6 && IngotTrips >= 6);
	TestEqual(TEXT("no deadlock"), T.Haulers.GetDeadlocks().Num(), 0);
	TestEqual(TEXT("all the ore that left the pit reached the ore depot or is aboard"), T.In(Ore, EItemType::IronOre) + T.In(Pit, EItemType::IronOre) +
		T.Haulers.Aggregate().Count(EItemType::IronOre), 400);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarTrafficFollowing, "Stellar.Traffic.Following", TrafficTestFlags)
bool FStellarTrafficFollowing::RunTest(const FString&)
{
	// Five haulers on one loop along a 48 m road: they string out and queue nose to tail behind the
	// one working each stop. Over ten minutes none closes inside the standing gap of the one ahead.
	FTown T;
	const uint32 A = T.Depot(0, 0);
	const uint32 B = T.Depot(64, 0);
	T.Road(8, 0, 56, 0);
	T.Stock(A, EItemType::IronOre, 400);
	for (int32 I = 0; I < 5; I++)
		T.Hauler(A, B);
	int32 TooClose = 0, Overlap = 0, FollowingSeen = 0, Broken = 0, MostInLane = 0;
	double Tightest = 1e9;
	for (int32 Step = 0; Step < 6000 && T.In(B, EItemType::IronOre) < 400; Step++)
	{
		T.Step();
		const TArray<FHauler>& All = T.Haulers.All();
		TMap<int32, int32> PerLane;
		for (int32 I = 0; I < All.Num(); I++)
		{
			FollowingSeen += All[I].Blocked.StartsWith(TEXT("following")) ? 1 : 0;
			if (All[I].Lane != INDEX_NONE)
				MostInLane = FMath::Max(MostInLane, ++PerLane.FindOrAdd(All[I].Lane));
			for (int32 J = I + 1; J < All.Num(); J++)
			{
				if (All[I].Lane != INDEX_NONE && All[I].Lane == All[J].Lane)
				{
					const double Gap = FMath::Abs(All[I].LaneS - All[J].LaneS);
					Tightest = FMath::Min(Tightest, Gap);
					TooClose += Gap < FHaulerSet::Length + FHaulerSet::StandGap - 0.05 ? 1 : 0;
				}
				// Bodies never touch anywhere, once the five built at A have pulled apart (60 s).
				Overlap += Step >= 600 && Touch(All[I], All[J]) ? 1 : 0;
			}
		}
		Broken += T.Total(EItemType::IronOre) != 400 ? 1 : 0;
	}
	UE_LOG(LogStellar, Display, TEXT("Following: tightest same-lane centre gap %.2f m, up to %d haulers in one lane, %d following ticks, B has %d"), Tightest,
		MostInLane, FollowingSeen, T.In(B, EItemType::IronOre));
	TestEqual(TEXT("never inside the standing gap of the hauler ahead"), TooClose, 0);
	TestEqual(TEXT("no two haulers' bodies ever touch"), Overlap, 0);
	TestTrue(TEXT("haulers queued in a lane behind one another, saying so"), MostInLane >= 3 && FollowingSeen > 0);
	TestEqual(TEXT("ore conserved on every tick"), Broken, 0);
	TestEqual(TEXT("everything delivered"), T.In(B, EItemType::IronOre), 400);
	TestEqual(TEXT("no deadlock"), T.Haulers.GetDeadlocks().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarTrafficDeadlock, "Stellar.Traffic.Deadlock", TrafficTestFlags)
bool FStellarTrafficDeadlock::RunTest(const FString&)
{
	// A one-way triangle of single-lane roads, a hauler on each side bound past the next corner:
	// each needs room on the lane the next one stands on. Reported, not prevented; removing one
	// breaks it.
	FTown T;
	const double S = 12.0, H = S * 0.866; // Shorter triangle still congests compact robots.
	T.Road(0, 0, S, 0, true, 1);
	T.Road(S, 0, S * 0.5, H, true, 1);
	T.Road(S * 0.5, H, 0, 0, true, 1);
	const uint32 DA = T.Depot(-13., -7.5), DB = T.Depot(S + 13., -7.5), DC = T.Depot(S * 0.5, H + 15.0);
	const uint32 X = T.Haulers.Add(DC, DA, T.At(S * 0.5, 0));
	const uint32 Y = T.Haulers.Add(DA, DB, T.At(S * 0.75, H * 0.5));
	const uint32 Z = T.Haulers.Add(DB, DC, T.At(S * 0.25, H * 0.5));
	T.Haulers.Find(X)->Heading = T.Fwd;
	T.Haulers.Find(Y)->Heading = (T.At(S * 0.5, H) - T.At(S, 0)).GetSafeNormal();
	T.Haulers.Find(Z)->Heading = (T.At(0, 0) - T.At(S * 0.5, H)).GetSafeNormal();
	for (int32 I = 0; I < 200; I++)
		T.Step();
	const TArray<TArray<uint32>>& D = T.Haulers.GetDeadlocks();
	TestEqual(TEXT("one deadlock reported"), D.Num(), 1);
	if (D.Num() == 1)
		TestEqual(TEXT("of all three haulers"), D[0], TArray<uint32>({X, Y, Z}));
	for (const uint32 Id : {X, Y, Z})
	{
		const FHauler& Hl = *T.Haulers.Find(Id);
		TestTrue(FString::Printf(TEXT("#%u says so: \"%s\""), Id, *Hl.Blocked), Hl.Blocked.StartsWith(TEXT("deadlocked")));
		TestTrue(TEXT("and stands at the end of its lane, short of the corner"), Hl.Lane != INDEX_NONE && Hl.Velocity == 0.0 && JunctionsUnder(Hl).Num() == 0);
	}
	// Manual recovery: remove one hauler; the other two drive on.
	const double XBefore = T.Haulers.Find(X)->Along;
	T.Haulers.Remove(Y);
	for (int32 I = 0; I < 100; I++)
		T.Step();
	TestEqual(TEXT("removing one clears the deadlock"), T.Haulers.GetDeadlocks().Num(), 0);
	const FHauler& XAfter = *T.Haulers.Find(X);
	TestTrue(FString::Printf(TEXT("and the hauler waiting on it drives on (%s)"), *XAfter.Blocked),
		XAfter.Task != EHaulerTask::ToSource || XAfter.Along > XBefore + 5.0);
	TestFalse(TEXT("no longer reported deadlocked"), XAfter.Blocked.StartsWith(TEXT("deadlocked")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarTrafficRestoreCrossing,"Stellar.Traffic.RestoreCrossing",TrafficTestFlags)
bool FStellarTrafficRestoreCrossing::RunTest(const FString&)
{
	FTown T;const auto A=T.Depot(-40,0),B=T.Depot(40,0),C=T.Depot(0,-40),D=T.Depot(0,40);
	T.Road(-32,0,0,0);T.Road(0,0,32,0);T.Road(0,-32,0,0);T.Road(0,0,0,32);
	T.Stock(A,EItemType::IronOre,80);T.Stock(C,EItemType::Stone,80);
	T.Hauler(A,B);T.Hauler(C,D);
	uint32 Occupant=0;int32 Node=INDEX_NONE;
	for(int32 I=0;I<1500 && !Occupant;++I)
	{
		T.Step();for(const auto& H:T.Haulers.All())
			if(FVector3d::Dist(H.Position,T.At(0,0))<2.5)
			{ const auto Nodes=JunctionsUnder(H);if(Nodes.Num()){Occupant=H.Id;Node=Nodes[0];break;} }
	}
	if(!TestTrue(TEXT("save taken with a hauler in the crossing"),Occupant!=0))return false;
	FBufferArchive Bytes;T.Haulers.Serialize(Bytes);FMemoryReader Reader(Bytes);FHaulerSet Restored;Restored.Serialize(Reader);
	TestFalse(TEXT("mid-junction save loads"),Reader.IsError());T.Haulers=MoveTemp(Restored);
	T.Step(.05);
	TestEqual(TEXT("physical crossing occupant claims its zone before approaching traffic"),T.Haulers.HolderOf(LaneZones::Make(LaneZones::Node,Node)),Occupant);
	T.Road(200,200,220,200);T.Step(.05); // unrelated edit invalidates routes mid-crossing too
	TestEqual(TEXT("replanning retains physical crossing occupancy"),T.Haulers.HolderOf(LaneZones::Make(LaneZones::Node,Node)),Occupant);
	int32 Contacts=0;
	for(int32 I=0;I<3000;++I) { T.Step();Contacts+=Touch(T.Haulers.All()[0],T.Haulers.All()[1])?1:0; }
	TestEqual(TEXT("restored crossing traffic never overlaps"),Contacts,0);
	TestEqual(TEXT("ore reaches its target"),T.In(B,EItemType::IronOre),80);
	TestEqual(TEXT("stone reaches its target"),T.In(D,EItemType::Stone),80);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmallRobotLegacyQueue,"Stellar.Traffic.LegacyQueueMigration",TrafficTestFlags)
bool FSmallRobotLegacyQueue::RunTest(const FString&)
{
	FTown T;const auto A=T.Depot(0,0),B=T.Depot(64,0);const auto Road=T.Road(8,0,56,0);
	T.Stock(A,EItemType::IronOre,400);
	FLaneGraph OldGraph;OldGraph.Build(T.Roads);
	const FLane* Lane=nullptr;
	for(const auto& L:OldGraph.Lanes()) if(L.Road==Road && L.Dir().Dot(T.Fwd)>.9) {Lane=&L;break;}
	if(!TestNotNull(TEXT("forward lane exists"),Lane))return false;
	TArray<FVector3d> SavedPositions;
	for(int32 I=0;I<4;++I)
	{
		const auto Id=T.Haulers.Add(A,B,Lane->Start+Lane->Dir()*(6+I*8));
		auto* H=T.Haulers.Find(Id);H->Heading=T.Fwd;H->Task=EHaulerTask::ToTarget;
		T.Factory.Collect(A,H->Cargo,EItemType::IronOre,2);SavedPositions.Add(H->Position);
	}
	// Actual v1 record layout, with old eight-metre queue spacing and cargo aboard.
	FBufferArchive Bytes;int32 Version=1,Count=4;uint32 Next=5;Bytes<<Version<<Next<<Count;
	for(const auto& Item:T.Haulers.All())
	{
		FHauler H=Item;uint8 Task=uint8(H.Task);
		Bytes<<H.Id<<H.BodyId<<H.Source<<H.Target<<Task<<H.Position<<H.Heading<<H.Transfer;H.Cargo.Serialize(Bytes);
	}
	FMemoryReader Reader(Bytes);FHaulerSet Loaded;Loaded.Serialize(Reader);
	TestFalse(TEXT("legacy queue reads under the compact profile"),Reader.IsError());T.Haulers=MoveTemp(Loaded);
	for(int32 I=0;I<4;++I)
	{
		auto* H=T.Haulers.Find(I+1);
		TestTrue(TEXT("loading preserves each queued position exactly"),H->Position==SavedPositions[I]);
		TestEqual(TEXT("loading preserves boarded cargo"),H->Cargo.Count(EItemType::IronOre),2);
		H->Program.bRepeat=false;
	}
	int32 Contacts=0,Drift=0;
	for(int32 Step=0;Step<600;++Step)
	{
		T.Step();Drift+=T.Total(EItemType::IronOre)!=400;
		const auto& All=T.Haulers.All();
		for(int32 I=0;I<All.Num();++I)for(int32 J=I+1;J<All.Num();++J)Contacts+=Touch(All[I],All[J]);
	}
	TestEqual(TEXT("migrated queued bodies never overlap"),Contacts,0);
	TestEqual(TEXT("queued freight is conserved on every tick"),Drift,0);
	TestEqual(TEXT("all queued cargo is delivered"),T.In(B,EItemType::IronOre),8);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBusyRobotJunction,"Stellar.Traffic.BusyCompactJunction",TrafficTestFlags)
bool FBusyRobotJunction::RunTest(const FString&)
{
	FTown T;
	const TArray<FVector2D> Bays={{-44,0},{-44,10},{44,0},{44,10},{0,44},{10,44},{0,-44},{10,-44}};
	TArray<uint32> Stops,Ids;
	for(const auto& B:Bays) {Stops.Add(T.Depot(B.X,B.Y));T.Stock(Stops.Last(),EItemType::IronOre,400);}
	uint32 West=0;
	for(const auto& D:{FVector2D(-1,0),FVector2D(1,0),FVector2D(0,1),FVector2D(0,-1)})
		for(int32 I=0;I<6;++I){const auto R=T.Road(D.X*I*6,D.Y*I*6,D.X*(I+1)*6,D.Y*(I+1)*6);if(D.X<0&&I==0)West=R;}
	const int32 Targets[]={2,5,0,7,6,3,4,1}; // straight pairs plus a turning cycle
	for(int32 I=0;I<Stops.Num();++I)
	{
		Ids.Add(T.Hauler(Stops[I],Stops[Targets[I]]));auto* H=T.Haulers.Find(Ids.Last());
		H->Program.Batch=8;H->Program.bWaitForBatch=true;
		FVector3d End;T.Roads.NearestEnd(H->Position,20,End);H->Heading=(End-H->Position).GetSafeNormal();
	}
	int32 Contacts=0,Shared=0,Drift=0,Waits=0,Tick=0;
	FLaneGraph CheckGraph;uint32 CheckedRevision=MAX_uint32;
	auto Sample=[&]()
	{
		++Tick;
		if(CheckedRevision!=T.Roads.GetRevision()){CheckGraph.Build(T.Roads);CheckedRevision=T.Roads.GetRevision();}
		const auto& All=T.Haulers.All();Drift+=T.Total(EItemType::IronOre)!=3200;
		for(int32 I=0;I<All.Num();++I)
		{
			Waits+=!All[I].WaitingFor.IsEmpty();const auto Under=JunctionsUnder(All[I]);
			for(int32 J=I+1;J<All.Num();++J)
			{
				if(Touch(All[I],All[J]))
				{
					++Contacts;
					if(Contacts<=6)UE_LOG(LogStellar,Display,TEXT("Busy touch tick %d: #%u (%.2f,%.2f) task %d %s / #%u (%.2f,%.2f) task %d %s"),Tick,
						All[I].Id,(All[I].Position-T.O).Dot(T.Fwd),(All[I].Position-T.O).Dot(T.Right),int32(All[I].Task),*All[I].Blocked,
						All[J].Id,(All[J].Position-T.O).Dot(T.Fwd),(All[J].Position-T.O).Dot(T.Right),int32(All[J].Task),*All[J].Blocked);
				}
				for(const auto Node:JunctionsUnder(All[J]))
					Shared+=CheckGraph.Nodes().IsValidIndex(Node)&&CheckGraph.Nodes()[Node].IsJunction()&&Under.Contains(Node);
			}
		}
	};
	for(int32 I=0;I<6000;++I){T.Step();Sample();}
	for(auto Id:Ids)TestTrue(TEXT("every competing robot completes several deliveries"),T.Haulers.Find(Id)->Trips>=3);
	TestTrue(TEXT("the shared network actually produces reservation waits"),Waits>0);
	// Park before dismantling so the edit is equivalent to the player's occupied-link guard.
	for(auto Id:Ids)T.Haulers.Find(Id)->Program.bRunning=false;
	for(int32 I=0;I<800;++I){T.Step();Sample();}
	for(auto Id:Ids)TestTrue(TEXT("pause returns all robots to their own bays"),T.Haulers.Find(Id)->Task==EHaulerTask::Loading);
	const FRoad Link=*T.Roads.Find(West);T.Roads.Remove(West);
	for(auto Id:Ids)T.Haulers.Find(Id)->Program.bRunning=true;
	for(int32 I=0;I<300;++I){T.Step();Sample();}
	bool NoRoute=false;for(auto Id:Ids)NoRoute|=T.Haulers.Find(Id)->Blocked.Contains(TEXT("no route"));
	TestTrue(TEXT("severing the west arm reports a missing route"),NoRoute);
	TArray<int32> Before;for(auto Id:Ids)Before.Add(T.Haulers.Find(Id)->Trips);
	T.Roads.Add(Link);
	for(int32 I=0;I<1600;++I){T.Step();Sample();}
	for(int32 I=0;I<Ids.Num();++I)TestTrue(TEXT("every robot recovers after reconnecting"),T.Haulers.Find(Ids[I])->Trips>Before[I]);
	TestEqual(TEXT("robot bodies never overlap, including initial and edited states"),Contacts,0);
	TestEqual(TEXT("no two bodies occupy the same junction"),Shared,0);
	TestEqual(TEXT("all 3200 freight units are conserved on every tick"),Drift,0);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFloorTraffic20,"Stellar.Traffic.FloorWorksite20",TrafficTestFlags)
bool FFloorTraffic20::RunTest(const FString&)
{
	FTown T;FFoundationFloor Floor;Floor.Center=T.O;Floor.Forward=T.Fwd;Floor.CellsX=Floor.CellsY=8;
	auto Prefix=Floor;Prefix.Center+=T.Fwd*120+T.Right*120;uint32 Extra=T.Roads.AddFloor(Prefix);
	const auto Main=T.Roads.AddFloor(Floor);TArray<uint32> Stops,Ids;
	const TArray<FVector3d> Arms={-T.Fwd,T.Fwd,-T.Right,T.Right};
	for(const auto& D:Arms)for(int32 J=0;J<5;++J)
	{
		const auto P=T.O+D*33.5+T.Up.Cross(D)*(J-2)*10;
		Stops.Add(T.Set.Add(EStructureType::Depot,P+T.Up*.7,T.Up,T.Fwd));
	}
	T.Factory.Sync(T.Set);
	for(int32 I=0;I<20;++I)
	{
		T.Stock(Stops[I],EItemType::IronOre,80);const int32 Target=((I/5+1)%4)*5+I%5;
		Ids.Add(T.Hauler(Stops[I],Stops[Target]));auto* H=T.Haulers.Find(Ids.Last());H->Program.Batch=8;H->Program.bWaitForBatch=true;
		FVector3d End;T.Roads.NearestEnd(H->Position,20,End);H->Heading=(End-H->Position).GetSafeNormal();
	}
	int32 Contacts=0,Drift=0,Waits=0,SampleTick=0;
	auto Sample=[&]()
	{
		++SampleTick;Drift+=T.Total(EItemType::IronOre)!=1600;const auto& All=T.Haulers.All();
		for(int32 I=0;I<All.Num();++I)
		{
			Waits+=!All[I].WaitingFor.IsEmpty();
			for(int32 J=I+1;J<All.Num();++J)if(Touch(All[I],All[J]))
			{
				++Contacts;if(Contacts<=6)UE_LOG(LogStellar,Display,TEXT("Floor touch %d: #%u (%.2f,%.2f) %s / #%u (%.2f,%.2f) %s"),SampleTick,
					All[I].Id,(All[I].Position-T.O).Dot(T.Fwd),(All[I].Position-T.O).Dot(T.Right),*All[I].Blocked,
					All[J].Id,(All[J].Position-T.O).Dot(T.Fwd),(All[J].Position-T.O).Dot(T.Right),*All[J].Blocked);
			}
		}
	};
	// All bays are clear of the slab initially. Test dismantling before dispatch, rather than
	// parking in shared source/target bays and preventing other robots from finishing deliveries.
	for(auto Id:Ids)T.Haulers.Find(Id)->Program.bRunning=false;
	for(int32 I=0;I<3;++I){T.Step();Sample();}
	for(auto Id:Ids)TestTrue(TEXT("programs initially park at their own source bays"),T.Haulers.Find(Id)->Task==EHaulerTask::Loading);
	TestTrue(TEXT("the cleared floor can be removed"),T.Roads.RemoveFloor(Main));
	for(auto Id:Ids)T.Haulers.Find(Id)->Program.bRunning=true;
	for(int32 I=0;I<200;++I){T.Step();Sample();}
	int32 Missing=0;for(auto Id:Ids)Missing+=T.Haulers.Find(Id)->Blocked.Contains(TEXT("no route"));
	TestEqual(TEXT("all disconnected programs report no route"),Missing,20);
	TestTrue(TEXT("rebuilding the floor reconnects the worksite"),T.Roads.AddFloor(Floor)>0);
	T.Step();Sample(); // Plan with the prefix present, then remove it to exercise graph-index remapping.
	for(int32 Tick=0;Tick<12000;++Tick)
	{
		TArray<FVector3d> Before;for(const auto& H:T.Haulers.All())Before.Add(H.Position);
		if(Tick%1000==0)
		{
			if(Extra){T.Roads.RemoveFloor(Extra);Extra=0;}else{auto Other=Floor;Other.Center+=T.Fwd*120+T.Right*120;Extra=T.Roads.AddFloor(Other);}
		}
		T.Step();Sample();
		if(Tick%1000==0)for(int32 I=0;I<20;++I)TestTrue(TEXT("construction revisions preserve continuous movement"),FVector3d::Dist(T.Haulers.All()[I].Position,Before[I])<=FHaulerSet::Speed*.1+.02);
	}
	for(auto Id:Ids)TestTrue(TEXT("each of twenty competing robots resumes and completes useful deliveries"),T.Haulers.Find(Id)->Trips>=3);
	TestTrue(TEXT("the worksite creates real traffic waits"),Waits>0);
	FBufferArchive Snapshot;T.Haulers.Serialize(Snapshot);FMemoryReader Reader(Snapshot);FHaulerSet Reloaded;Reloaded.Serialize(Reader);
	TestFalse(TEXT("busy floor fleet snapshot restores"),Reader.IsError());
	T.Haulers=MoveTemp(Reloaded);
	for(int32 I=0;I<4000;++I){T.Step();Sample();}
	for(auto Id:Ids)TestTrue(TEXT("each of twenty restored robots resumes useful deliveries"),T.Haulers.Find(Id)->Trips>=1);

	TestEqual(TEXT("twenty-robot bodies never overlap through work and edits"),Contacts,0);
	TestEqual(TEXT("all 1600 physical freight units are conserved every tick"),Drift,0);
	return true;
}

#endif
