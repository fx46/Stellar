// Milestone 1's gate, played in the game: -gate=<dir>. Mine iron ore with the sculpt tool, hand
// it to the pit-head depot, let the hauler take it to the refinery's depot, the refinery smelt it
// and a second hauler move the ingots onward to a far depot; then remove the pit-head road (the
// refinery starves), rebuild it (production resumes), and save, run on and load mid-trip. Iron is
// counted on every frame once mining is done (ore and crushed iron 1, ingots 3, a run's consumed
// inputs and haulers' cargo included) and must never change.
//
// The factory and haulers run at Gate.Speed times real time (AStructuresActor::SetSimulationSpeed,
// -gatespeed=, default 4) so the loop fits a short session; every rule is the same as in play.

#include "Game/StellarAutomation.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Game/Hauler.h"
#include "Game/TestSite.h"
#include "Player/AstronautPawn.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Stellar.h"

#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"

namespace
{
	int64 IronIn(const FInventory& I)
	{
		return int64(I.Count(EItemType::IronOre)) + I.Count(EItemType::CrushedIron) + 3 * int64(I.Count(EItemType::IronIngot));
	}

	/** Every unit of iron on site and in the pockets. */
	int64 IronTotal(const AStructuresActor* St, const AAstronautPawn* P)
	{
		int64 Sum = IronIn(P->GetInventory());
		for (const FFactoryNode& N : St->GetFactory().Nodes())
		{
			Sum += IronIn(N.Input) + IronIn(N.Output);
			if (N.Running >= 0 && N.Running < Recipes::All().Num())
				for (const TPair<EItemType, int32>& In : Recipes::All()[N.Running].In)
					if (In.Key == EItemType::IronOre || In.Key == EItemType::CrushedIron)
						Sum += In.Value;
		}
		for (const FHauler& H : St->GetHaulers().All())
			Sum += IronIn(H.Cargo);
		return Sum;
	}

	/** Ingots that exist anywhere on site (the refinery has made at least this many). */
	int32 IngotsOnSite(const AStructuresActor* St)
	{
		int32 Sum = 0;
		for (const FFactoryNode& N : St->GetFactory().Nodes())
			Sum += N.Input.Count(EItemType::IronIngot) + N.Output.Count(EItemType::IronIngot);
		for (const FHauler& H : St->GetHaulers().All())
			Sum += H.Cargo.Count(EItemType::IronIngot);
		return Sum;
	}

	int32 Stock(const AStructuresActor* St, uint32 Id, EItemType Item)
	{
		const FFactoryNode* N = St->GetFactory().Find(Id);
		return N != nullptr ? N->Input.Count(Item) + N->Output.Count(Item) : 0;
	}

	/** A comparable picture of the factory and haulers (what a save must bring back). */
	FString Snapshot(const AStructuresActor* St)
	{
		FString Out;
		auto Inv = [](const FInventory& I) {
			TArray<EItemType> Keys;
			I.Contents().GetKeys(Keys);
			Keys.Sort();
			FString S;
			for (EItemType K : Keys)
				S += FString::Printf(TEXT("%d:%d "), int32(K), I.Count(K));
			return S;
		};
		for (const FFactoryNode& N : St->GetFactory().Nodes())
			Out += FString::Printf(TEXT("node %u in[%s] out[%s] run %d %.2f\n"), N.Id, *Inv(N.Input), *Inv(N.Output), N.Running, N.Progress);
		for (const FHauler& H : St->GetHaulers().All())
			Out += FString::Printf(TEXT("hauler %u %u->%u task %d cargo[%s] at (%.2f, %.2f, %.2f)\n"), H.Id, H.Source, H.Target, int32(H.Task), *Inv(H.Cargo),
				H.Position.X, H.Position.Y, H.Position.Z);
		return Out;
	}
}

void AStellarAutomation::BuildGate()
{
	AAstronautPawn* P = Pawn();
	AStellarWorld* W = P->GetPlanet();
	AStructuresActor* St = W->GetStructures();
	const FTestSitePlan S = W->GetTestSite();
	FParse::Value(FCommandLine::Get(), TEXT("-gatespeed="), Gate.Speed);
	Gate.Speed = FMath::Clamp(Gate.Speed, 1.0, 20.0);
	St->SetSimulationSpeed(Gate.Speed);

	auto IdAt = [St](const FVector3d& Where) {
		const FStructure* X = St->GetSet().At(Where);
		return X != nullptr ? X->Id : 0u;
	};
	Gate.Pit = IdAt(S.HaulerSource);
	Gate.Ore = IdAt(S.OreDepot);
	Gate.Refinery = IdAt(S.Refinery);
	Gate.Ingot = IdAt(S.IngotDepot);
	Gate.Far = IdAt(S.FarDepot);
	for (const FHauler& H : St->GetHaulers().All())
	{
		if (H.Source == Gate.Pit)
			Gate.OreHauler = H.Id;
		if (H.Source == Gate.Ingot)
			Gate.IngotHauler = H.Id;
	}
	Gate.Notes.Add(FString::Printf(TEXT("Factory and haulers at %.0fx real time (-gatespeed=)."), Gate.Speed));
	Check(Gate.Pit && Gate.Ore && Gate.Refinery && Gate.Ingot && Gate.Far, TEXT("the chain stands: pit-head depot, ore depot, refinery, ingot depot, far depot"));
	Check(Gate.OreHauler && Gate.IngotHauler, TEXT("two haulers: pit-head to ore depot, ingot depot to far depot"));

	// Waits on a condition, giving up (and noting it) after Timeout seconds of real time.
	auto Until = [this](const TCHAR* What, double Timeout, TFunction<bool()> Done) {
		Steps.Add([this, What, Timeout, Done](double) {
			if (Done())
				return true;
			if (StepTime > Timeout)
			{
				Gate.Notes.Add(FString::Printf(TEXT("Timed out after %.0f s waiting for: %s"), Timeout, What));
				return true;
			}
			return false;
		});
	};
	auto Wait = [this](double Seconds) { Steps.Add([this, Seconds](double) { return StepTime >= Seconds; }); };

	// 1. Mine iron by hand: stand on the ramp facing deposit A in its right wall, aim at the
	// deposit's centre, and bite (the sculpt brush's edit, paid out to the pockets).
	const FDeposit Iron = S.Deposits.Num() > 0 ? S.Deposits[0] : FDeposit();
	const double DepositY = (Iron.Center - S.Centre).Dot(S.Right);
	const double RampZ = (S.RampBottom - S.Centre).Dot(S.Up) * FMath::Clamp((-DepositY - 22.0) / 70.0, 0.0, 1.0);
	const FVector3d Stand = S.At(2.5, DepositY, RampZ);
	Steps.Add(Do([P, Stand, S]() { P->DirectWalk(Stand, S.Forward, 0); }));
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([P, Stand, Iron]() {
		const FVector3d Eye = P->EyePosition();
		const FVector3d Up = Eye.GetSafeNormal();
		const FVector3d Dir = (Iron.Center - Eye).GetSafeNormal();
		const FVector3d Flat = (Dir - Up * Dir.Dot(Up)).GetSafeNormal();
		P->DirectWalk(Stand, Flat, FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Dir.Dot(Up), -1.0, 1.0))));
	}));
	Steps.Add(Shot(TEXT("gate_0_mining")));
	Steps.Add([this, P](double) {
		const int32 Ore = P->GetInventory().Count(EItemType::IronOre);
		if (Ore >= 36 || Gate.Bites >= 90 || StepTime > 50)
			return !P->GetTerrain()->IsEditPending();
		if (!P->GetTerrain()->IsEditPending() && P->DirectBite(2.5, 1.2))
			Gate.Bites++;
		return false;
	});
	Steps.Add(WaitIdle(0.5));
	Steps.Add(Do([this, P, St]() {
		Gate.Mined = P->GetInventory().Count(EItemType::IronOre);
		Check(Gate.Mined >= 12, FString::Printf(TEXT("mined iron ore with the sculpt tool: %d ore in %d bites"), Gate.Mined, Gate.Bites));
		Gate.Baseline = IronTotal(St, P);
		Gate.bTrack = true;
	}));

	// 2. Carry it to the pit-head depot and hand in the first half.
	const FStructure* PitS = St->GetSet().Find(Gate.Pit);
	const FVector3d PitStand = PitS != nullptr ? FHaulerSet::StopFor(*PitS, PitS->Position - S.Forward * 10) : S.HaulerSource;
	Steps.Add(Do([this, P, PitStand, PitS, St]() {
		if (PitS != nullptr)
			P->DirectWalk(PitStand, (PitS->Position - PitStand).GetSafeNormal(), 0);
		const int32 Half = (Gate.Mined + 1) / 2;
		const int32 Before = Stock(St, Gate.Pit, EItemType::IronOre);
		Gate.Delivered = P->DirectDeliver(Gate.Pit, EItemType::IronOre, Half);
		Check(Gate.Delivered == Half && Stock(St, Gate.Pit, EItemType::IronOre) == Before + Half,
			FString::Printf(TEXT("handed %d ore to the pit-head depot (E at the depot)"), Gate.Delivered));
	}));

	// 3. The chain: hauler to the ore depot, refinery, ingot depot, hauler onward.
	Until(TEXT("ingots at the far depot"), 60, [this, St]() { return Stock(St, Gate.Far, EItemType::IronIngot) > 0; });
	Steps.Add(Do([this, St, P, S]() {
		const FHauler* H1 = St->GetHaulers().Find(Gate.OreHauler);
		Check(H1 != nullptr && H1->Trips > 0, FString::Printf(TEXT("the ore hauler delivered to the ore depot (trips: %d)"), H1 ? H1->Trips : 0));
		Check(IngotsOnSite(St) > 0, FString::Printf(TEXT("the refinery smelted the hauled ore (%d ingots so far)"), IngotsOnSite(St)));
		Check(Stock(St, Gate.Far, EItemType::IronIngot) > 0,
			FString::Printf(TEXT("the ingot hauler moved output onward: %d ingots at the far depot"), Stock(St, Gate.Far, EItemType::IronIngot)));
		P->DirectFreeCam(S.At(-4, -26, 22), S.At(14, 6, 0));
	}));
	Steps.Add(Shot(TEXT("gate_1_chain_running")));
	// Let the first batch run out: no ore left anywhere upstream of the refinery's smelting.
	Until(TEXT("the first batch smelted"), 60, [this, St]() {
		const FHauler* H1 = St->GetHaulers().Find(Gate.OreHauler);
		const FFactoryNode* R = St->GetFactory().Find(Gate.Refinery);
		return Stock(St, Gate.Pit, EItemType::IronOre) == 0 && Stock(St, Gate.Ore, EItemType::IronOre) == 0 && H1 != nullptr &&
			   H1->Cargo.Count(EItemType::IronOre) == 0 && R != nullptr && R->Running < 0 && R->Input.Count(EItemType::IronOre) < 3;
	});

	// Clear the road deliberately before dismantling it; occupied slabs cannot be removed.
	Steps.Add(Do([this,St](){FString Why;Check(St->ReassignHauler(Gate.OreHauler,Gate.Ore,Gate.Pit,Why),TEXT("send hauler clear before road removal: ")+Why); }));
	Until(TEXT("hauler clear of the road to dismantle"),30,[this,St,S](){
		const auto* H=St->GetHaulers().Find(Gate.OreHauler);
		return H && FVector3d::Dist(H->Position,(S.GateRoadA+S.GateRoadB)*.5)>18.;
	});
	Steps.Add(Do([this,St](){FString Why;Check(St->ReassignHauler(Gate.OreHauler,Gate.Pit,Gate.Ore,Why),TEXT("restore ore hauling assignment: ")+Why); }));
	// 4. Disconnect: remove the pit-head road, hand in the rest. The ore piles up at the pit-head,
	// the hauler reports no route, the refinery starves and makes nothing.
	Steps.Add(Do([this, St, P, PitStand, PitS, S]() {
		uint32 Road = 0;
		double Best = 3.0;
		for (const FRoad& R : St->GetRoads().All())
		{
			const double D = FMath::Min(FVector3d::Dist(R.Start, S.GateRoadA), FVector3d::Dist(R.End, S.GateRoadA));
			if (D < Best)
			{
				Best = D;
				Road = R.Id;
			}
		}
		Check(Road != 0 && St->RemoveRoad(Road), TEXT("removed the pit-head road"));
		Gate.IngotsMark = IngotsOnSite(St);
		if (PitS != nullptr)
			P->DirectWalk(PitStand, (PitS->Position - PitStand).GetSafeNormal(), 0);
		const int32 Rest = P->GetInventory().Count(EItemType::IronOre);
		Gate.Delivered += P->DirectDeliver(Gate.Pit, EItemType::IronOre, Rest);
		Gate.StepStart = Stock(St, Gate.Ore, EItemType::IronOre);
	}));
	Wait(8);
	Steps.Add(Do([this, St, P, S]() {
		const FHauler* H1 = St->GetHaulers().Find(Gate.OreHauler);
		const FFactoryNode* R = St->GetFactory().Find(Gate.Refinery);
		Check(H1 != nullptr && H1->Blocked.Contains(TEXT("no route")),
			FString::Printf(TEXT("disconnected: the ore hauler reports \"%s\""), H1 ? *H1->Blocked : TEXT("(no hauler)")));
		// The hauler stands at its source, so it may load the ore and then sit with it: either way it
		// stays at the pit-head.
		const int32 AtPit = Stock(St, Gate.Pit, EItemType::IronOre) + (H1 != nullptr ? H1->Cargo.Count(EItemType::IronOre) : 0);
		Check(Stock(St, Gate.Ore, EItemType::IronOre) == 0 && AtPit > 0,
			FString::Printf(TEXT("the ore stays at the pit-head (%d in the depot, %d aboard the stuck hauler) and none reaches the ore depot"),
				Stock(St, Gate.Pit, EItemType::IronOre), H1 != nullptr ? H1->Cargo.Count(EItemType::IronOre) : 0));
		Check(R != nullptr && R->Status == EMachineStatus::Starved,
			FString::Printf(TEXT("the refinery starves: %s"), R ? FFactory::StatusName(R->Status) : TEXT("(none)")));
		Check(IngotsOnSite(St) == Gate.IngotsMark, FString::Printf(TEXT("no new ingots while disconnected (%d before, %d after %.0f s)"), Gate.IngotsMark,
													  IngotsOnSite(St), 8 * Gate.Speed));
		P->DirectFreeCam(S.At(30, -24, 16), S.At(10, -4, 0));
	}));
	Steps.Add(Shot(TEXT("gate_2_disconnected")));

	// 5. Reconnect: rebuild the road where it was; the hauler replans and production resumes.
	Steps.Add(Do([this, St, S]() {
		const FRoadCheck C = St->CheckRoad(S.GateRoadA, S.GateRoadB, false);
		Gate.Road = C.bValid ? St->PlaceRoad(C) : 0;
		Check(Gate.Road != 0, FString::Printf(TEXT("rebuilt the pit-head road (%s)"), *C.Reason));
	}));
	Until(TEXT("production to resume"), 60, [this, St]() { return IngotsOnSite(St) > Gate.IngotsMark; });
	Steps.Add(Do([this, St]() {
		const FHauler* H1 = St->GetHaulers().Find(Gate.OreHauler);
		Check(IngotsOnSite(St) > Gate.IngotsMark && H1 != nullptr && !H1->Blocked.Contains(TEXT("no route")),
			FString::Printf(TEXT("reconnected: production resumed (%d ingots, was %d)"), IngotsOnSite(St), Gate.IngotsMark));
	}));

	// 6. Save mid-trip, run on, load: the factory and haulers come back exactly as saved.
	Until(TEXT("a hauler mid-trip with cargo, grading done"), 60, [this, St, P]() {
		bool bMid = false;
		for (const FHauler& H : St->GetHaulers().All())
			bMid |= H.Task == EHaulerTask::ToTarget && H.Cargo.Total() > 0 && H.Route.Legs.Num() > 0 && H.Along > 1.0;
		return bMid && !St->IsGradingPending() && P->GetTerrain()->IsUpToDate();
	});
	const FString SavePath = Folder / TEXT("gate.sav");
	TSharedRef<FString> Saved = MakeShared<FString>();
	Steps.Add(Do([this, P, St, SavePath, Saved]() {
		*Saved = Snapshot(St);
		FString Error;
		Check(P->SaveTo(SavePath, Error), TEXT("saved mid-trip ") + Error);
		Gate.Notes.Add(TEXT("Saved state:\n```\n") + *Saved + TEXT("```"));
	}));
	Wait(3);
	Steps.Add(Do([this, P, St, SavePath, Saved]() {
		const FString Moved = Snapshot(St);
		FString Error;
		const bool bLoaded = P->LoadFrom(SavePath, Error);
		Check(bLoaded, TEXT("loaded the save ") + Error);
		const FString Back = Snapshot(St);
		Check(Moved != *Saved, TEXT("the world moved on between save and load (so the load is a real restore)"));
		Check(Back == *Saved, TEXT("after loading, buffers, runs, hauler cargo, tasks and positions match the save exactly"));
		if (Back != *Saved)
			Gate.Notes.Add(TEXT("Loaded state:\n```\n") + Back + TEXT("```"));
		Gate.IngotsMark = IngotsOnSite(St);
	}));
	Until(TEXT("production after loading"), 40, [this, St]() { return IngotsOnSite(St) > Gate.IngotsMark || Stock(St, Gate.Far, EItemType::IronIngot) > 0; });
	Wait(4);
	Steps.Add(Do([this, St, P, S]() {
		Check(IngotsOnSite(St) >= Gate.IngotsMark, FString::Printf(TEXT("the loaded chain keeps running (%d ingots on site, %d at the far depot)"),
													  IngotsOnSite(St), Stock(St, Gate.Far, EItemType::IronIngot)));
		P->DirectFreeCam(S.At(-20, 20, 18), S.At(8, 4, 0));
	}));
	Steps.Add(Shot(TEXT("gate_3_after_load")));
	Steps.Add(Do([this, St]() {
		Check(Gate.TrackedFrames > 0 && Gate.WorstDrift == 0,
			FString::Printf(TEXT("iron conserved on every frame (%d frames, worst drift %lld units, %lld units in all)"), Gate.TrackedFrames,
				Gate.WorstDrift, Gate.Baseline));
		St->SetSimulationSpeed(1.0);
	}));
}

void AStellarAutomation::GateTick()
{
	if (!Gate.bTrack)
		return;
	const AAstronautPawn* P = Pawn();
	const AStructuresActor* St = P != nullptr && P->GetPlanet() != nullptr ? P->GetPlanet()->GetStructures() : nullptr;
	if (St == nullptr)
		return;
	Gate.WorstDrift = FMath::Max(Gate.WorstDrift, FMath::Abs(IronTotal(St, P) - Gate.Baseline));
	Gate.TrackedFrames++;
}

void AStellarAutomation::WriteGateReport()
{
	FString Out = TEXT("# Milestone 1 gate run\n\n");
	Out += FString::Printf(TEXT("%s, in %.0f s of real time.\n\n"), bAllPass ? TEXT("**ALL PASS**") : TEXT("**FAILURES** - see the unchecked items"),
		FPlatformTime::Seconds() - Started);
	Out += TEXT("Mine ore, hand it to the pit-head depot, haul it to the refinery's depot, smelt it, haul the ingots onward; remove the road "
				"(the refinery starves), rebuild it (production resumes); save mid-trip, run on, load. Iron counted on every frame.\n\n");
	for (const FString& C : Checks)
		Out += C + TEXT("\n");
	Out += TEXT("\n## Notes\n\n");
	for (const FString& N : Gate.Notes)
		Out += TEXT("- ") + N + TEXT("\n");
	FFileHelper::SaveStringToFile(Out, *(Folder / TEXT("report.md")));
	UE_LOG(LogStellar, Display, TEXT("Gate run %s, report in %s"), bAllPass ? TEXT("ALL PASS") : TEXT("FAILED"), *Folder);
}
