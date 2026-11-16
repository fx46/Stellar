#include "Game/StellarAutomation.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Player/AstronautPawn.h"
#include "Terrain/PlanetTerrainActor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"

void AStellarAutomation::BuildNetworkGate()
{
	auto* P=Pawn();auto* W=P->GetPlanet();auto* St=W->GetStructures();auto* T=P->GetTerrain();
	auto* B=P->FindComponentByClass<UAstronautBuildTool>();
	const auto Center=MakeShared<FVector3d>(),RampEnd=MakeShared<FVector3d>();const auto LegacyId=MakeShared<uint32>(0);
	const FString Save=Folder/TEXT("network_edit_scratch.bin");
	P->SetCleanCapture(false);P->GetWorld()->GetFirstPlayerController()->GetHUD()->bShowHUD=true;
	auto View=[&](const TCHAR* Name){Steps.Add(WaitIdle(1));Steps.Add(Shot(Name));};
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([this,P,W,St,T,B,Center,LegacyId]()
	{
		*Center=W->YardAt(0,-70);const auto C=*Center;
		const auto Grade=FEditOp::Flatten(C,W->SiteUp,W->SiteForward,30,30,8,0,6);T->ApplyNow(MakeArrayView(&Grade,1));
		FStructureSet Layout;FFactory Factory;FRoadSet Roads;FHaulerSet Fleet;
		const auto A=Layout.Add(EStructureType::Depot,C-W->SiteForward*20+W->SiteUp*.7,W->SiteUp,W->SiteForward);
		const auto Z=Layout.Add(EStructureType::Depot,C+W->SiteForward*20+W->SiteUp*.7,W->SiteUp,W->SiteForward);
		Factory.Sync(Layout);FInventory Ore;Ore.Add(EItemType::IronOre,100);Factory.Deliver(Ore,A,EItemType::IronOre,100);
		FRoad Main;Main.Start=C-W->SiteForward*12;Main.End=C+W->SiteForward*12;*LegacyId=Roads.Add(Main);
		const auto Id=Fleet.Add(A,Z,FHaulerSet::StopFor(*Layout.Find(A),C));Fleet.Find(Id)->Heading=W->SiteForward;Fleet.Find(Id)->Program.bRunning=false;
		St->Restore(MoveTemp(Layout),MoveTemp(Factory),MoveTemp(Roads),MoveTemp(Fleet));St->SetSimulationSpeed(0);
		B->bBuildMode=B->bRoadMode=B->bRoadStarted=B->bSnap=true;B->bFloorMode=B->bHaulerMode=false;
		B->RoadStart=St->SnapFoundationStart(C+W->SiteForward*.1);B->RoadHeightOffset=0;
		Check(B->RoadStart.Equals(C,.01),TEXT("construction snaps to a legacy span's interior socket"));
		P->DirectPlanning(C+W->SiteUp.Cross(W->SiteForward)*6,75,-58,W->SiteForward);
	}));
	View(TEXT("edit_01_branch"));
	Steps.Add(Do([this,P,St,B,Center,LegacyId]()
	{
		Check(B->Placement.bValid&&B->RoadPlacement.Splits.Num()==1,TEXT("real branch preview identifies exactly one existing split"));
		const int32 Before=P->GetInventory().Count(EItemType::Stone);
		Check(B->CommitRoad()&&Before-P->GetInventory().Count(EItemType::Stone)==9,TEXT("branch commits through the real tool and costs only its new six metres"));
		Check(St->GetRoads().All().Num()==3&&St->GetRoads().Find(*LegacyId)->End.Equals(*Center,.01),TEXT("legacy identity and both split halves survive construction"));
		Check(St->SiteStock().Total()==100,TEXT("branch editing does not create or consume freight"));
		const auto* Main=St->GetRoads().Find(*LegacyId);const auto Mid=(Main->Start+Main->End)*.5;
		const auto Draft=St->CheckRoad(Mid,Mid-Main->Right()*6,false);Check(Draft.bValid,TEXT("clear inherited span accepts a second branch draft"));
		auto* H=St->GetHaulers().Find(1);const auto Original=*H;H->Position=Mid;
		FInventory Bag;Bag.Add(EItemType::Stone,100);FString Why;const auto Count=St->GetRoads().All().Num();
		Check(St->PlaceRoadPaid(Draft,Bag,false,Why)==0&&Why.Contains(TEXT("occupied"))&&Bag.Count(EItemType::Stone)==100&&St->GetRoads().All().Num()==Count,TEXT("stale draft revalidates occupancy before payment or splitting"));*H=Original;
		B->RoadHeightOffset=.5;
		P->DirectPlanning(B->RoadStart+(B->RoadStart-*Center).GetSafeNormal()*6,70,-45,P->GetPlanet()->SiteForward);
	}));
	View(TEXT("edit_02_ramp"));
	Steps.Add(Do([this,P,W,St,B,RampEnd]()
	{
		Check(B->Placement.bValid&&B->RoadPlacement.Road.Grade()>.07&&B->RoadPlacement.Road.Grade()<.10,TEXT("height-adjusted ramp remains inside the twelve-percent limit"));
		*RampEnd=B->RoadPlacement.Road.End;Check(B->CommitRoad(),TEXT("height-adjusted ramp builds through paid construction"));
		const auto Start=*RampEnd-W->SiteForward*6-W->SiteUp*.5;
		const auto Connect=St->CheckFoundationPanel(Start,*RampEnd);
		Check(Connect.bValid&&Connect.Road.End.Equals(*RampEnd,.01),TEXT("nearby elevated endpoint automatically aligns the incoming ramp height"));
		B->RoadHeightOffset=2;
		P->DirectPlanning(B->RoadStart+W->SiteUp.Cross(W->SiteForward)*6,70,-45,W->SiteForward);
	}));
	View(TEXT("edit_03_blocked"));
	Steps.Add(Do([this,P,St,B,Save]()
	{
		const int32 Before=P->GetInventory().Count(EItemType::Stone),Count=St->GetRoads().All().Num();
		Check(!B->Placement.bValid&&!B->CommitRoad()&&P->GetInventory().Count(EItemType::Stone)==Before&&St->GetRoads().All().Num()==Count,TEXT("excessive ramp grade is visible and refuses without payment or geometry changes"));
		B->bBuildMode=B->bRoadMode=B->bRoadStarted=false;St->HideRoadPreview();
		Check(P->BeginSaveTo(Save),TEXT("network edit snapshot waits for queued grading"));
	}));
	Steps.Add([this,P](double){return !P->IsSaveLoadPending()||StepTime>30;});
	Steps.Add(Do([this,P,St,Save,RampEnd,LegacyId]()
	{
		FString Why;Check(P->LastSaveLoadSucceeded()&&P->LoadFrom(Save,Why),TEXT("split network and ramp reload through player save"));
		bool Ramp=false;for(const auto& R:St->GetRoads().All())Ramp|=R.End.Equals(*RampEnd,.01);
		Check(St->GetRoads().All().Num()==4&&St->GetRoads().Find(*LegacyId)&&Ramp&&St->SiteStock().Total()==100,TEXT("reload retains stable identity, all four pieces, ramp height and freight"));
		auto* H=St->GetHaulers().Find(1);H->Program.Item=uint8(EItemType::IronOre);H->Program.Batch=8;H->Program.bRunning=true;St->SetSimulationSpeed(4);
	}));
	Steps.Add([this,St](double){return St->GetHaulers().Find(1)->Trips>=1||StepTime>30;});
	Steps.Add(Do([this,P,W,St,B,Center]()
	{
		Check(St->GetHaulers().Find(1)->Trips>=1,TEXT("live cargo robot routes and delivers through the split legacy junction"));
		Check(St->SiteStock().Total()==100,TEXT("working edited network conserves all one hundred ore units"));
		St->SetSimulationSpeed(0);B->SelectedBot=1;B->bNetworkOverlay=true;P->DirectPlanning(*Center,80,-58,W->SiteForward);
	}));
	View(TEXT("edit_04_connected"));
}
