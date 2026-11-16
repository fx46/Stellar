#include "Game/StellarAutomation.h"
#include "Engine/World.h"
#include "Game/StellarWorld.h"
#include "Game/ExcavationFrontier.h"
#include "Game/QuarryDressing.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Player/AstronautPawn.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "GameFramework/PlayerController.h"

void AStellarAutomation::BuildFrontierGate()
{
	AStellarWorld *W = Pawn()->GetPlanet();
	if (FCString::Strifind(FCommandLine::Get(),TEXT("-fleetbench="))) { BuildFleetBench(); return; }
	if (FCString::Strifind(FCommandLine::Get(),TEXT("-workshop="))) { BuildWorkshopGate(); return; }
	if (FCString::Strifind(FCommandLine::Get(),TEXT("-floorarea="))) { BuildFloorGate(); return; }
	if (FCString::Strifind(FCommandLine::Get(),TEXT("-networkedit="))) { BuildNetworkGate(); return; }
	if (W->IsStarterYard()) { BuildStarterGate(); return; }
	auto *F = W->GetFrontier();
	auto *St = W->GetStructures();
	if (!F)
	{
		Check(false, TEXT("frontier exists"));
		return;
	}
	AAstronautPawn *P = Pawn();
	auto *T = P->GetTerrain();
	P->SetCleanCapture(true);
	P->GetWorld()->GetFirstPlayerController()->ConsoleCommand(TEXT("showhud 0"));
	F->SetEnabled(false);
	auto View = [&](const TCHAR *Name, TFunction<void()> Move)
	{
		Steps.Add(Do(Move));
		Steps.Add(WaitIdle(3));
		Steps.Add(Do(
			[this, Name]()
			{
				VisualAt = VisualSamples.AddDefaulted();
				VisualSamples.Last().Name = Name;
			}));
		Steps.Add([this](double) { return StepTime >= 4.; });
		Steps.Add(Do([this]() { VisualAt = INDEX_NONE; }));
		Steps.Add(Shot(Name));
	};
	FString Only;
	FParse::Value(FCommandLine::Get(), TEXT("-frontierview="), Only);
	auto CheckLayoutChanges = [this,F,St]()
	{
		if (auto* D = F->GetDressing())
		{
			D->RefreshPresentation();
			const int32 Visible = D->VisibleFragments(), Count = St->GetSet().All().Num();
			for (const auto& S : St->GetSet().All())
				if (S.Type == EStructureType::Beacon)
				{
					const FStructure Original = S;
					const FVector3d Anchor = D->SampleAnchor();
					const bool Moved = St->GetSet().Relocate(Original.Id,Anchor,Anchor.GetSafeNormal(),Original.Forward);
					D->RefreshPresentation();
					Check(Moved && St->GetSet().All().Num()==Count && D->VisibleFragments()<Visible,
						TEXT("moving a structure over rubble refreshes dressing without changing structure count"));
					St->GetSet().Relocate(Original.Id,Original.Position,Original.Up,Original.Forward);
					D->RefreshPresentation();
					Check(St->GetSet().All().Num()==Count && D->VisibleFragments()==Visible,
						TEXT("moving the structure away restores the covered dressing"));
					FStructureSet SavedLayout = St->GetSet();
					St->GetSet().Remove(Original.Id);
					St->GetSet().Add(EStructureType::Beacon,Anchor,Anchor.GetSafeNormal(),Original.Forward);
					D->RefreshPresentation();
					Check(St->GetSet().All().Num()==Count && D->VisibleFragments()<Visible,
						TEXT("same-count structure replacement refreshes covered rubble"));
					St->GetSet() = MoveTemp(SavedLayout);
					D->RefreshPresentation();
					Check(St->GetSet().All().Num()==Count && D->VisibleFragments()==Visible,
						TEXT("restoring the original layout restores dressing after replacement"));
					break;
				}
		}
	};
	if (Only == TEXT("bots"))
	{
		const auto Spot=MakeShared<FVector3d>(F->At(-18,17,0));
		const auto Heading=MakeShared<FVector3d>(W->SiteForward);
		Steps.Add(WaitIdle(1));
		Steps.Add(Do([this,St,F,W,Spot,Heading]()
		{
			for (const auto& H : St->GetHaulers().All())
				if (H.Source==F->GetState().OreDepot) { *Spot=H.Position; *Heading=H.Heading; break; }
			St->SetSimulationSpeed(0); // Art inspection on a real deck; delivery is verified separately.
            for (const auto& R : St->GetRoads().All())
                if (FMath::Abs(R.Grade())<.01 && FVector3d::Dist((R.Start+R.End)*.5,W->GetTestSite().Centre)<80)
                {
                    *Spot=(R.Start+R.End)*.5+R.Right()*R.Width*.25; *Heading=R.Axis();
                    if (auto* H=St->GetHaulers().Find(St->GetHaulers().All()[0].Id)) { H->Position=*Spot; H->Heading=*Heading; }
                    break;
                }
            UE_LOG(LogTemp,Display,TEXT("Small robots: %d components for %d units; %d deck instances"),St->NumHaulerComponents(),St->GetHaulers().All().Num(),St->NumRoadInstances());
            Check(St->NumHaulerComponents()<=St->GetHaulers().All().Num()*12,TEXT("compact robots remain within twelve components each"));
			Check(St->NumRoadInstances()<=St->GetRoads().All().Num()*64,TEXT("navigation deck geometry stays within sixty-four instances per segment"));
		}));
		View(TEXT("bot_01_daylight"),[P,W,Spot,Heading]()
		{
			W->SetSun(36,300);
			const auto Up=Spot->GetSafeNormal(), Side=Up.Cross(*Heading).GetSafeNormal();
			P->DirectFreeCam(*Spot+*Heading*3.8+Side*3.4+Up*1.65,*Spot+Up*.65);
		});
		View(TEXT("bot_02_foundations"),[P,W]()
		{
			const auto& S=W->GetTestSite();
			P->DirectFreeCam(S.At(-8,8,2.2),S.At(-12,35,.2));
		});
		View(TEXT("bot_03_planning"),[P,W]()
		{
			P->DirectPlanning(W->GetTestSite().At(-8,-30,0),155,-53,W->SiteForward);
		});
		return;
	}
	if (Only == TEXT("cutplan"))
	{
		P->SetCleanCapture(false);
		P->GetWorld()->GetFirstPlayerController()->ConsoleCommand(TEXT("showhud 1"));
		auto* Tool = P->FindComponentByClass<UAstronautExcavationTool>();
		const auto Before = MakeShared<FExcavationState>();
		const auto EditsBefore = MakeShared<uint32>(0);
		const auto StructuresBefore = MakeShared<int32>(0);
		const FString Save = Folder / TEXT("cutplan_scratch.bin");
		Steps.Add(WaitIdle(1));
		Steps.Add(Do([this,P,F,T,St,Tool,Before,EditsBefore,StructuresBefore]()
		{
			*Before = F->GetState(); *EditsBefore=T->GetEdits()->GetVersion(); *StructuresBefore=St->GetSet().All().Num();
			Check(Tool && Tool->Begin(),TEXT("player can open a cut survey on the installed rig"));
			Tool->Scroll(-24); // 14 -> 2 m; not divisible by the .35 m feed step
			Check(Tool->GetDraft().EndMetres==2.,TEXT("wheel changes the draft endpoint"));
			Check(F->GetState().Plan.EndMetres==Before->Plan.EndMetres,TEXT("draft does not change the committed plan"));
			Check(T->GetEdits()->GetVersion()==*EditsBefore,TEXT("preview makes no terrain edits"));
			Tool->Cancel();
			Check(!Tool->IsEditing() && F->GetState().Plan.EndMetres==Before->Plan.EndMetres,TEXT("cancel preserves the committed plan"));
			Tool->Begin(); Tool->Scroll(-12); // show a longer envelope before exercising the two metre stop
		}));
		View(TEXT("cutplan_01_draft"),[P,F,W]()
		{
			W->SetSun(36,300);
			P->DirectPlanning(F->At(25,0,5),85,-42,(F->At(1,.7,0)-F->At(0,0,0)).GetSafeNormal());
		});
		Steps.Add(Do([this,F,T,St,Tool,EditsBefore,StructuresBefore]()
		{
			Tool->Scroll(-12);
			Check(Tool->Confirm(),TEXT("player confirms the draft"));
			Check(F->GetState().Plan.EndMetres==2. && !F->GetState().bEnabled,TEXT("confirmed plan stays paused until explicitly run"));
			Check(T->GetEdits()->GetVersion()==*EditsBefore && St->GetSet().All().Num()==*StructuresBefore,
				TEXT("confirm does not reauthor terrain, roads, bins or deposits"));
			Tool->Begin(); Tool->Scroll(1);
			const bool Queued = T->RequestEdit(FEditOp::Carve(F->At(-5,0,4),.25),[](const FEditResult&) {});
			Check(Queued && !Tool->Confirm() && Tool->IsEditing(),TEXT("pending terrain transaction defers confirmation and keeps the draft open"));
			Tool->Cancel();
		}));
		Steps.Add(WaitIdle(1));
		Steps.Add(Do([F]() { F->SetEnabled(true); }));
		Steps.Add([this,F](double) { return F->GetState().Advance>=2. || StepTime>45; });
		Steps.Add(WaitIdle(1));
		Steps.Add(Do([this,P,F,T,Tool,Save]()
		{
			Check(F->GetState().Advance==2. && !F->GetState().CanCut(),TEXT("live drill stops exactly at the chosen two metre endpoint"));
			Check(F->GetState().Produced>0 && F->GetState().RemovedVolume>0,TEXT("chosen cut produces actual removed-volume freight"));
			Check(T->Density(F->At(29,0,5))>0,TEXT("chosen cut removes real rock"));
			Check(Tool->Begin(),TEXT("completed short plan can be extended"));
			const FExcavationState Completed = F->GetState();
			Tool->Scroll(2);
			FString Error;
			Check(P->SaveTo(Save,Error),TEXT("save during survey succeeds"));
			Check(!Tool->IsEditing() && F->GetState().Plan.EndMetres==2.,TEXT("save cancels the transient draft and preserves the committed endpoint"));
			Tool->Begin(); Tool->Scroll(2); Tool->Confirm();
			Check(F->GetState().Plan.EndMetres==3.,TEXT("extension changes target without resetting progress"));
			Check(P->LoadFrom(Save,Error),TEXT("short plan save reloads"));
			Check(F->GetState().Advance==2. && F->GetState().Plan.EndMetres==2.,TEXT("load restores exact progress and short endpoint"));
			Check(F->GetState().Produced==Completed.Produced && F->GetState().Buffer.Total()==Completed.Buffer.Total() &&
				F->GetState().RemovedVolume==Completed.RemovedVolume,TEXT("draft, extension and reload preserve excavated volume and stored freight"));
			Tool->Begin(); Tool->Scroll(2);
		}));
		View(TEXT("cutplan_02_extension"),[P,F]()
		{
			P->DirectPlanning(F->At(25,0,5),85,-42,(F->At(1,.7,0)-F->At(0,0,0)).GetSafeNormal());
		});
		Steps.Add(Do([this,F,Tool]()
		{
			Tool->Cancel();
			FString Why; FExcavationPlan Bad; Bad.EndMetres=1.;
			Check(!F->SetCutPlan(Bad,Why),TEXT("live actor rejects a plan behind completed work"));
			Check(F->GetState().Advance==2. && F->GetState().Plan.EndMetres==2.,TEXT("rejected plan preserves committed progress"));
		}));
		return;
	}
	if (Only == TEXT("layoutcheck"))
	{
		Steps.Add(WaitIdle(1));
		Steps.Add(Do(CheckLayoutChanges));
		return;
	}
	if (Only == TEXT("interface"))
	{
		// Normal gameplay overlays, kept separate from the clean art/performance captures.
		P->SetCleanCapture(false);
		P->GetWorld()->GetFirstPlayerController()->ConsoleCommand(TEXT("showhud 1"));
		Steps.Add(Do([F, St]() { F->SetEnabled(true); St->SetSimulationSpeed(6); }));
		Steps.Add([this, F](double) { return F->GetState().Advance >= 1.75 || StepTime > 30; });
		Steps.Add(Do([St]() { St->SetSimulationSpeed(1); }));
		View(TEXT("hud_01_walking"), [P, F, W]()
		{
			W->SetSun(36, 300);
			const FVector3d Ground = F->At(-14, -17, 0);
			P->DirectWalk(Ground, (F->At(7, 0, 6) - Ground).GetSafeNormal(), 9);
		});
		View(TEXT("hud_02_planning"), [P, W]()
		{
			P->DirectPlanning(W->GetTestSite().At(-8, -45, 0), 210, -53, W->SiteForward);
			if (auto* Build = P->FindComponentByClass<UAstronautBuildTool>())
				for (const auto& S : W->GetStructures()->GetSet().All())
					if (S.Type == EStructureType::Refinery) { Build->Selected = S.Id; break; }
		});
		View(TEXT("hud_03_construction"), [P]()
		{
			if (auto* Build = P->FindComponentByClass<UAstronautBuildTool>())
			{
				Build->Selected = 0;
				Build->bBuildMode = true;
				Build->BuildType = EStructureType::Refinery;
			}
		});
		return;
	}
	if (!Only.IsEmpty())
	{
		if (Only == TEXT("compare"))
		{
			View(TEXT("01_daylight"), [P,F,W]() { W->SetSun(36,300); P->DirectFreeCam(F->At(-14,-17,2),F->At(7,0,6)); });
			View(TEXT("08_rock_contact"), [P,F,W]() { W->SetSun(36,300); P->DirectFreeCam(F->At(17,10,4.75),F->At(31,13,6)); });
		}
		else if (Only == TEXT("stockpile"))
		{
			Steps.Add(Do([F,St]() { F->SetEnabled(true); St->SetSimulationSpeed(6); }));
			Steps.Add([this,F](double) { return F->GetState().Advance>=1.75 || StepTime>30; });
			Steps.Add(Do([F,St]() { F->SetEnabled(false); St->SetSimulationSpeed(0); }));
			View(TEXT("09_spoil_storage"), [this,P,F,W,T]()
			{
				W->SetSun(36,300); P->DirectFreeCam(F->At(-21.5,-17,2),F->At(-18,-15,1));
				Check(T->Density(P->EyePosition())>.1,TEXT("spoil inspection camera is in open air"));
			});
		}
		else if (Only == TEXT("contact"))
			View(TEXT("08_rock_contact"), [P,F,W]() { W->SetSun(36,300); P->DirectFreeCam(F->At(17,10,4.75),F->At(31,13,6)); });
		else if (Only == TEXT("overview"))
			View(TEXT("00_overview"),
				 [P, F, W]()
				 {
					 W->SetSun(40, 105);
					 P->DirectFreeCam(F->At(-45, 40, 35), F->At(5, 0, 6));
				 });
		else if (Only == TEXT("landscape"))
			View(TEXT("06_valley"),
				 [P, F, W, T]()
				 {
					 W->SetSun(32, 300);
					 const auto Rim = T->GetTerrain().SurfaceAt(F->At(-18, -22, 0));
					 P->DirectWalk(Rim, (F->At(8, 0, 5) - Rim).GetSafeNormal(), -18);
				 });
		else if (Only == TEXT("planning"))
			View(TEXT("04_planning"), [P, F, W]() { P->DirectPlanning(W->GetTestSite().At(-8, -45, 0), 210, -53, W->SiteForward); });
		else if (Only == TEXT("cavern"))
			View(TEXT("05_cavern"),
				 [P, W]()
				 {
					 const auto &S = W->GetTestSite();
					 P->DirectFreeCam(S.Chamber - S.Forward * 3 - S.Right * 2 + S.Up * 1.75, S.Chamber + S.Forward * 2 + S.Up * 2);
				 });
		else if (Only == TEXT("deck"))
			View(TEXT("03_service_deck"), [P, F]() { P->DirectFreeCam(F->At(-15, 10, 4.75), F->At(23, 0, 6)); });
		else
			View(TEXT("01_daylight"),
				 [P, F, W]()
				 {
					 W->SetSun(36, 300);
					 P->DirectFreeCam(F->At(-14, -17, 2.0), F->At(7, 0, 6));
				 });
		return;
	}
	View(TEXT("01_daylight"),
		 [P, F, W]()
		 {
			 W->SetSun(36, 300);
			 P->DirectFreeCam(F->At(-14, -17, 2.0), F->At(7, 0, 6));
		 });
	Steps.Add(Do(
		[this, F, St]()
		{
			Check(FVector3d::Dist(Pawn()->EyePosition(), F->At(-14, -17, 2.0)) < .02,
				  TEXT("walking-height camera remains in the excavated forecourt"));
			Check(F->NumBatches() < 60, TEXT("detailed frontier stays below 60 instanced batches"));
			Check(St->NumHaulerComponents() <= St->GetHaulers().All().Num() * 12, TEXT("detailed haulers stay within 12 components each"));
			UE_LOG(LogTemp, Display, TEXT("Frontier presentation: %d haulers, %d components"), St->GetHaulers().All().Num(),
				   St->NumHaulerComponents());
			const auto &S = F->GetState();
			Check(St->GetFactory().Find(S.OreDepot) != nullptr && St->GetFactory().Find(S.SpoilDepot) != nullptr,
				  TEXT("physical loading bins exist"));
			bool Route = false, SpoilRoute = false;
			for (const auto &H : St->GetHaulers().All())
				if (H.Source == S.OreDepot)
				{
					Route = H.Route.Legs.Num() > 0 || H.Task == EHaulerTask::Loading;
				}
			for (const auto &H : St->GetHaulers().All())
				if (H.Source == S.SpoilDepot)
					SpoilRoute = H.Route.Legs.Num() > 0 || H.Task == EHaulerTask::Loading;
			Check(Route, TEXT("frontier hauler can reach its source over the graded roads"));
			Check(SpoilRoute, TEXT("spoil hauler has a separate loading bay and a surface route"));
			St->SetSimulationSpeed(6);
			F->SetEnabled(true);
		}));
	Steps.Add([this, F](double) { return F->GetState().Advance >= 1.75 || StepTime > 30; });
	Steps.Add(Do(
		[this, F, T]()
		{
			Check(F->GetState().Advance >= 1.75, TEXT("drill advances through committed live terrain edits"));
			Check(F->GetState().Produced > 0 && F->GetState().RemovedVolume > 0, TEXT("excavation produces real removed-volume freight"));
			Check(T->Density(F->At(28, 0, 5)) > 0, TEXT("the planned tunnel changes the planet density"));
		}));
	Steps.Add(
		[this, St](double)
		{
			int32 Ingots = 0;
			for (const auto &N : St->GetFactory().Nodes())
				Ingots += N.Input.Count(EItemType::IronIngot) + N.Output.Count(EItemType::IronIngot);
			for (const auto &H : St->GetHaulers().All())
				Ingots += H.Cargo.Count(EItemType::IronIngot);
			return Ingots > 0 || StepTime > 75;
		});
	Steps.Add(Do(
		[this, F, St]()
		{
			int32 Ingots = 0;
			for (const auto &N : St->GetFactory().Nodes())
				Ingots += N.Input.Count(EItemType::IronIngot) + N.Output.Count(EItemType::IronIngot);
			for (const auto &H : St->GetHaulers().All())
				Ingots += H.Cargo.Count(EItemType::IronIngot);
			Check(Ingots > 0, TEXT("mined freight travels by hauler and is refined into ingots"));
			auto RawUnits = [](const FInventory &I)
			{
				return int64(I.Count(EItemType::Stone)) + I.Count(EItemType::IronOre) + I.Count(EItemType::CopperOre) +
					   I.Count(EItemType::Quartz) + I.Count(EItemType::CrushedIron) + I.Count(EItemType::CrushedCopper) +
					   3LL * (I.Count(EItemType::IronIngot) + I.Count(EItemType::CopperIngot)) + 2LL * I.Count(EItemType::Silicon);
			};
			int64 Accounted = RawUnits(F->GetState().Buffer);
			for (const auto &N : St->GetFactory().Nodes())
			{
				Accounted += RawUnits(N.Input) + RawUnits(N.Output);
				if (Recipes::All().IsValidIndex(N.Running))
					for (const auto &Input : Recipes::All()[N.Running].In)
						Accounted += Input.Value;
			}
			for (const auto &H : St->GetHaulers().All())
				Accounted += RawUnits(H.Cargo);
			Check(Accounted == F->GetState().Produced,
				  FString::Printf(TEXT("all drill freight accounted for through processing (%lld / %lld raw units)"), Accounted,
								  F->GetState().Produced));

			St->SetSimulationSpeed(1);
			F->SetEnabled(false);
		}));
	Steps.Add(WaitIdle(1));
	const auto Saved = MakeShared<FExcavationState>();
	const FString Save = Folder / TEXT("frontier_scratch.bin");
	Steps.Add(Do(
		[this, P, F, Saved, Save]()
		{
			FString Error;
			Check(P->SaveTo(Save, Error), TEXT("save committed terrain and frontier state: ") + Error);
			*Saved = F->GetState();
			F->SetEnabled(true);
		}));
	Steps.Add([this](double) { return StepTime > 4; });
	Steps.Add(Do(
		[this, P, F, Saved, Save]()
		{
			FString Error;
			Check(P->LoadFrom(Save, Error), TEXT("restore the frontier save: ") + Error);
			const auto &S = F->GetState();
			bool Same = S.Advance == Saved->Advance && S.Produced == Saved->Produced && S.RemovedVolume == Saved->RemovedVolume;
			for (int32 I = 0; I <= 42; ++I)
				Same &= S.Buffer.Count(EItemType(I)) == Saved->Buffer.Count(EItemType(I));
			Check(Same, TEXT("cut progress and every buffered freight item restore exactly"));
			F->SetEnabled(false);
		}));
	Steps.Add(Do([this,F,St,T]()
	{
		if (auto* D = F->GetDressing())
		{
			St->SetSimulationSpeed(0);
			D->RefreshPresentation();
			Check(D->NumBatches() <= 9 && D->NumFragments() <= 600, TEXT("quarry dressing stays within 9 batches / 600 ground fragments"));
			const int32 Visible = D->VisibleFragments();
			Check(Visible > 100, TEXT("edited quarry ground has visible, grounded dressing"));
			const auto Before = T->GetEditsSnapshot();
			const FEditOp Remove = FEditOp::Carve(D->SampleAnchor(), 1.2);
			T->ApplyNow(MakeArrayView(&Remove,1));
			D->RefreshPresentation();
			Check(D->VisibleFragments() < Visible, TEXT("digging beneath quarry fragments hides unsupported dressing"));
			T->SetEdits(Before);
			D->RefreshPresentation();
			Check(D->VisibleFragments() == Visible, TEXT("restoring terrain restores the derived dressing exactly"));
			if (auto* Bin = St->GetFactory().Find(F->GetState().SpoilDepot))
			{
				const FInventory Original = Bin->Input;
				Bin->Input = FInventory(FFactory::DepotCapacity);
				D->RefreshPresentation();
				Check(D->DisplayedSpoilUnits() == 0 && !D->IsStockpileVisible(), TEXT("empty spoil storage has no visible stockpile"));
				Bin->Input.Add(EItemType::Stone,12);
				D->RefreshPresentation();
				Check(D->DisplayedSpoilUnits() == 12 && D->IsStockpileVisible(), TEXT("stockpile presentation follows real bin inventory"));
				Bin->Input = Original;
				D->RefreshPresentation();
			}
			St->SetSimulationSpeed(1);
		}
	}));
	Steps.Add(Do(CheckLayoutChanges));
	View(TEXT("02_golden_hour"),
		 [P, F, W]()
		 {
			 W->SetSun(18, 300);
			 F->SetEnabled(true);
			 P->DirectFreeCam(F->At(-14, -17, 2.0), F->At(7, 0, 6));
		 });
	Steps.Add(Do([F]() { F->SetEnabled(false); }));
	View(TEXT("03_service_deck"), [P, F]() { P->DirectFreeCam(F->At(-15, 10, 4.75), F->At(23, 0, 6)); });
	View(TEXT("04_planning"), [P, F, W]() { P->DirectPlanning(W->GetTestSite().At(-8, -45, 0), 210, -53, W->SiteForward); });
	View(TEXT("05_cavern"),
		 [P, W]()
		 {
			 const auto &S = W->GetTestSite();
			 P->DirectFreeCam(S.Chamber - S.Forward * 3 - S.Right * 2 + S.Up * 1.75, S.Chamber + S.Forward * 2 + S.Up * 2);
		 });
	View(TEXT("06_valley"),
		 [P, F, W, T]()
		 {
			 W->SetSun(32, 300);
			 const FVector3d Rim = T->GetTerrain().SurfaceAt(F->At(-18, -22, 0));
			 P->DirectWalk(Rim, (F->At(8, 0, 5) - Rim).GetSafeNormal(), -18);
		 });
	View(TEXT("07_hauler"),
		 [P, F, St]()
		 {
			 St->SetSimulationSpeed(0);
			 for (const auto &H : St->GetHaulers().All())
				 if (H.Source == F->GetState().OreDepot)
				 {
					 const auto Up = H.Position.GetSafeNormal();
					 const auto Side = Up.Cross(H.Heading).GetSafeNormal();
					 P->DirectFreeCam(H.Position - H.Heading * 8 + Side * 2 + Up * 2.5, H.Position + Up * 1.4);
					 break;
				 }
		 });
	View(TEXT("08_rock_contact"), [P,F,W]() { W->SetSun(36,300); P->DirectFreeCam(F->At(17,10,4.75),F->At(31,13,6)); });
	View(TEXT("09_spoil_storage"), [this,P,F,W,T]()
	{
		W->SetSun(36,300); P->DirectFreeCam(F->At(-21.5,-17,2),F->At(-18,-15,1));
		Check(T->Density(P->EyePosition())>.1,TEXT("spoil inspection camera is in open air"));
	});
	Steps.Add(Do([St]() { St->SetSimulationSpeed(1); }));
	Steps.Add(Do(
		[this]()
		{
			FString Report = TEXT("# Excavation frontier rendered gate\n\n");
			for (const auto &C : Checks)
				Report += C + TEXT("\n");
			Report += bAllPass ? TEXT("\nALL PASS\n") : TEXT("\nFAILURES\n");
			FFileHelper::SaveStringToFile(Report, *(Folder / TEXT("gate_report.md")));
		}));
}
