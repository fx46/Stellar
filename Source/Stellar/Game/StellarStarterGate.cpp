#include "Game/StellarAutomation.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Game/ExcavationFrontier.h"
#include "Game/QuarryDressing.h"
#include "Player/AstronautPawn.h"
#include "Terrain/PlanetTerrainActor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"

void AStellarAutomation::BuildStarterGate()
{
	auto* P=Pawn(); auto* W=P->GetPlanet(); auto* St=W->GetStructures(); auto* T=P->GetTerrain();
	auto* Tool=P->FindComponentByClass<URobotProgramTool>();
	const uint32 Bot=W->StarterRobot,Source=W->StarterSource,Target=W->StarterTarget;
	const auto LegacyCount=MakeShared<int32>(0); const auto LegacyVersion=MakeShared<uint32>(0);
    const FString Save=Folder/TEXT("yard_scratch.bin"), Legacy=Folder/TEXT("legacy_scratch.bin");
	auto View=[&](const TCHAR* Name,TFunction<void()> Move)
	{
		Steps.Add(Do(Move)); Steps.Add(WaitIdle(2)); Steps.Add([this](double){return StepTime>=3;}); Steps.Add(Shot(Name));
	};
	P->SetCleanCapture(false); if (auto* Hud=P->GetWorld()->GetFirstPlayerController()->GetHUD()) Hud->bShowHUD=true;
	Steps.Add(WaitIdle(2));
	Steps.Add(Do([this,P,W,St,Bot,Source,Target]()
	{
		Check(W->IsStarterYard() && !W->GetFrontier(),TEXT("fresh starter yard contains no giant drill"));
		Check(St->GetHaulers().All().Num()==1 && St->GetHaulers().Find(Bot),TEXT("one starter robot exists"));
		Check(St->GetFactory().Find(Source)->Input.Count(EItemType::Stone)==160 && St->GetFactory().Find(Target)->Input.Total()==0,TEXT("finite starter stock is stored physically, not a global pool"));
		Check(P->GetInventory().Count(EItemType::Stone)==100 && P->GetInventory().Count(EItemType::IronIngot)==40,TEXT("starter pockets contain construction materials"));
		Check(!St->GetHaulers().Find(Bot)->Program.bRunning,TEXT("starter robot waits for a player program"));
	}));
	View(TEXT("yard_01_walking"),[P,W]() { W->SetSun(36,300);P->DirectWalk(W->YardAt(-18,-9),(W->YardAt(-6,2,1)-W->YardAt(-18,-9)).GetSafeNormal(),3); });
	Steps.Add(Do([this,P,St,Tool,Bot]()
	{
		Check(Tool->Begin(Bot),TEXT("robot instruction draft opens"));
		Tool->Draft.Batch=13;Tool->Draft.bRunning=true;Tool->Cancel();
		Check(!St->GetHaulers().Find(Bot)->Program.bRunning && St->GetHaulers().Find(Bot)->Program.Batch==8,TEXT("cancel discards edits without changing execution"));
		Tool->Begin(Bot);Tool->Draft.Item=uint8(EItemType::IronOre);Tool->Draft.Batch=7;
		Tool->Draft.bWaitForBatch=true;Tool->Draft.bRepeat=false;Tool->Draft.bRunning=true;
		for(int32 I=0;I<6;++I)Tool->SelectRow(1);
	}));
	View(TEXT("yard_02_program"),[](){});
	Steps.Add(Do([this,Tool]() { Check(Tool->Apply(),TEXT("player program applies through the real editor")); }));
	Steps.Add([this,St,Bot](double)
	{
		const auto* H=St->GetHaulers().Find(Bot);
		return (H && H->Task==EHaulerTask::Loading && !H->Program.bRunning) || StepTime>45;
	});
	Steps.Add(Do([this,St,Bot,Source,Target]()
	{
		const auto* H=St->GetHaulers().Find(Bot);
		Check(H->Task==EHaulerTask::Loading && !H->Program.bRunning && H->Cargo.Total()==0,TEXT("one-delivery program returns and parks safely at its source"));
		Check(St->GetFactory().Find(Target)->Input.Count(EItemType::IronOre)==7,TEXT("program delivers exactly seven selected items"));
		Check(St->GetFactory().Find(Source)->Input.Count(EItemType::Stone)==160,TEXT("program leaves unselected stone untouched"));
		Check(St->SiteStock().Total()==192,TEXT("all 192 authored freight units remain accounted for"));
	}));
	View(TEXT("yard_03_planning"),[P,W]() { P->DirectPlanning(W->YardAt(0,1),85,-52,W->SiteForward); });
	Steps.Add(Do([this,W,St]()
	{
		const auto* Pad=St->GetSet().Nearest(EStructureType::FoundationPad,W->YardAt(0,7),.3);
		if (!Pad) { Check(false,TEXT("workshop foundation exists")); return; }
		const FStructure Original=*Pad;
		St->Remove(Original.Id);W->RefreshStarterPresentation();
		Check(W->GetStarterProps()->IsHidden(),TEXT("dismantling the supporting foundation hides workshop props"));
		FPlacementCheck Restore;Restore.bValid=true;Restore.Position=Original.Position;Restore.Up=Original.Up;Restore.Forward=Original.Forward;
		St->Place(Restore,EStructureType::FoundationPad);W->RefreshStarterPresentation();
		Check(!W->GetStarterProps()->IsHidden(),TEXT("restoring the foundation restores the workshop presentation"));
	}));
	Steps.Add(Do([this,P,Tool,Bot,Save]()
	{
		Tool->Begin(Bot);Tool->Draft.Batch=25;
		Check(P->BeginSaveTo(Save),TEXT("asynchronous yard save starts during a draft"));
		Check(!Tool->IsEditing(),TEXT("saving cancels the transient program draft"));
	}));
	Steps.Add([this,P](double){return !P->IsSaveLoadPending() || StepTime>30;});
	Steps.Add(Do([this,P,St,Tool,Bot,Save]()
	{
		Check(P->LastSaveLoadSucceeded(),TEXT("yard save finishes successfully"));
		Tool->Begin(Bot);Tool->Draft.Batch=11;Tool->Apply();
		FString Error;Check(P->LoadFrom(Save,Error),TEXT("yard save reloads"));
		const auto* H=St->GetHaulers().Find(Bot);
		Check(H && H->Program.Batch==7 && H->Program.Item==uint8(EItemType::IronOre) && !H->Program.bRunning,TEXT("reload restores committed program and pause state"));
		Check(St->SiteStock().Total()==192,TEXT("save and reload conserve yard freight"));
	}));
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([this,P,W,St,T,Legacy,LegacyCount,LegacyVersion]()
	{
		W->PrepareSavedScenario(false,true,true,true);W->FinishSavedScenario(false);
		W->GetFrontier()->SetEnabled(false);
		FString Error;Check(P->SaveTo(Legacy,Error),TEXT("legacy quarry scenario snapshot writes"));
        *LegacyCount=St->GetSet().All().Num(); *LegacyVersion=T->GetEdits()->GetVersion();
	}));
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([this,P,W,St,T,Save,Legacy,Bot,LegacyCount,LegacyVersion]()
	{
		FString Error;
		if (auto* OldRig=W->GetFrontier()) { if (auto* Dressing=OldRig->GetDressing()) Dressing->Destroy(); OldRig->Destroy(); }
        Check(P->LoadFrom(Save,Error) && W->IsStarterYard(),TEXT("yard save restores its scene after visiting the quarry"));
		Check(St->GetHaulers().All().Num()==1 && St->GetHaulers().Find(Bot)->Program.Batch==7,TEXT("scenario switching creates no duplicate starter robot"));
		Check(P->LoadFrom(Legacy,Error) && !W->IsStarterYard() && W->GetFrontier()->GetState().bPresent,TEXT("quarry save restores a newly created rig and its scene"));
        Check(St->GetSet().All().Num()==*LegacyCount && T->GetEdits()->GetVersion()==*LegacyVersion,TEXT("restoring a rig authors no extra terrain, bins or roads"));
		Check(P->LoadFrom(Save,Error) && W->IsStarterYard() && St->SiteStock().Total()==192,TEXT("returning to the yard restores exact freight again"));
		const int32 Stone=P->GetInventory().Count(EItemType::Stone);
		P->DirectReturn();
		Check(P->GetInventory().Count(EItemType::Stone)==Stone,TEXT("view changes do not regrant starter materials"));
	}));
}
