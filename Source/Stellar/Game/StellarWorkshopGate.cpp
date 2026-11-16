#include "Game/StellarAutomation.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Game/FoundationPanels.h"
#include "Player/AstronautPawn.h"
#include "Terrain/PlanetTerrainActor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"

namespace
{
bool WorkshopBodiesTouch(const FHauler& A,const FHauler& B)
{
	const auto Up=A.Position.GetSafeNormal();
	const auto X=(A.Heading-Up*A.Heading.Dot(Up)).GetSafeNormal(),Y=Up.Cross(X);
	const auto U=(B.Heading-Up*B.Heading.Dot(Up)).GetSafeNormal(),V=Up.Cross(U),D=B.Position-A.Position;
	for(const auto& Axis:{X,Y,U,V})
		if(FMath::Abs(D.Dot(Axis))>1.3*(FMath::Abs(X.Dot(Axis))+FMath::Abs(U.Dot(Axis)))+.75*(FMath::Abs(Y.Dot(Axis))+FMath::Abs(V.Dot(Axis))))return false;
	return true;
}
}

void AStellarAutomation::BuildWorkshopGate()
{
	auto* P=Pawn();auto* W=P->GetPlanet();auto* St=W->GetStructures();auto* T=P->GetTerrain();
	auto* Build=P->FindComponentByClass<UAstronautBuildTool>();
	auto* Programs=P->FindComponentByClass<URobotProgramTool>();
	const auto Links=MakeShared<TArray<uint32>>();const auto Contacts=MakeShared<int32>(0),Drift=MakeShared<int32>(0),Waits=MakeShared<int32>(0);
	const auto PriorTrips=MakeShared<TArray<int32>>();const auto CutLink=MakeShared<FRoad>();
	const FString Save=Folder/TEXT("workshop_scratch.bin");
	auto View=[&](const TCHAR* Name,TFunction<void()> Move)
	{Steps.Add(Do(Move));Steps.Add(WaitIdle(2));Steps.Add(Shot(Name));};
	P->SetCleanCapture(true);P->GetWorld()->GetFirstPlayerController()->GetHUD()->bShowHUD=false;
	Steps.Add(WaitIdle(2));
	Steps.Add(Do([this,W,St]()
	{
		Check(W->IsStarterYard()&&St->GetHaulers().All().Num()==1,TEXT("small opening still starts with one programmable robot"));
		Check(St->NumHaulerComponents()==6,TEXT("detailed robot uses six components, including wheels/cargo/status"));
		Check(St->GetRoads().All().Num()==5,TEXT("starter deck has four modular spans and a branch socket"));
	}));
	View(TEXT("workshop_01_robot"),[P,W,St]()
	{
		W->SetSun(42,300);const auto Pos=St->GetHaulers().All()[0].Position;
		P->DirectFreeCam(Pos+W->SiteForward*4.0-W->SiteUp.Cross(W->SiteForward)*3.5+W->SiteUp*1.85,Pos+W->SiteUp*.65);
	});
	View(TEXT("workshop_02_bench"),[P,W]() {P->DirectFreeCam(W->YardAt(-4,1,2.3),W->YardAt(0,7,1.6));});
	Steps.Add(Do([this,W,St,Links]()
	{
		const auto Start=St->SnapFoundationStart(W->YardAt(0,-6));FInventory Bag;Bag.Add(EItemType::Stone,100);
		for(const auto& Aim:{W->YardAt(0,-20),W->YardAt(-20,-6),W->YardAt(20,-6)})
		{
			const auto C=St->CheckFoundationPanel(Start,Aim);Check(C.bValid,TEXT("a six-metre panel fits the branch socket"));
			if(!C.bValid)continue;
			const int32 Before=Bag.Count(EItemType::Stone);FString Why;
			Links->Add(St->PlaceRoadPaid(C,Bag,false,Why));
			Check(Links->Last()!=0&&Before-Bag.Count(EItemType::Stone)==Construction::Total(C.Cost),TEXT("panel construction pays its actual material cost"));
			Check(!St->CheckFoundationPanel(Start,Aim).bValid,TEXT("duplicate panel placement is rejected"));
		}
		FLaneGraph G;G.Build(St->GetRoads());bool FourWay=false;
		for(const auto& N:G.Nodes())FourWay|=N.Ends==4&&N.Position.Equals(Start,.1);
		Check(FourWay,TEXT("shared panel endpoints automatically form a four-way junction"));
		Check(St->SiteStock().Total()==192,TEXT("constructing test panels does not create or consume freight"));
	}));
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([this,P,St,Save,Links]()
	{
		FString Why;const int32 Count=St->GetRoads().All().Num();
		Check(P->SaveTo(Save,Why),TEXT("modular workshop snapshot saves"));
		if(!Links->IsEmpty())St->RemoveRoad((*Links)[0]);
		Check(P->LoadFrom(Save,Why)&&St->GetRoads().All().Num()==Count,TEXT("panel connections survive save and reload"));
	}));
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([this,W,St,T,Programs,Links]()
	{
		// Scratch-only, explicitly stocked network; no normal game or player save is modified.
		St->SetSimulationSpeed(0);const auto C=W->YardAt(0,-64);
		const auto Grade=FEditOp::Flatten(C,W->SiteUp,W->SiteForward,30,30,8,0,6);T->ApplyNow(MakeArrayView(&Grade,1));
		FStructureSet Layout;FFactory Factory;FRoadSet Roads;FHaulerSet Fleet;
		const TArray<FVector2D> Dirs={{-1,0},{1,0},{0,-1},{0,1}};TArray<uint32> Stops;Links->Reset();
		for(const auto& D:Dirs)
			Stops.Add(Layout.Add(EStructureType::Depot,C+W->SiteForward*D.X*24+W->SiteUp.Cross(W->SiteForward)*D.Y*24+W->SiteUp*.7,W->SiteUp,W->SiteForward));
		Factory.Sync(Layout);
		for(int32 I=0;I<4;++I)
		{
			FInventory Ore;Ore.Add(EItemType::IronOre,128);Factory.Deliver(Ore,Stops[I],EItemType::IronOre,128);
			for(int32 J=0;J<2;++J)
			{FRoad R;R.Start=C+(W->SiteForward*Dirs[I].X+W->SiteUp.Cross(W->SiteForward)*Dirs[I].Y)*J*6;R.End=C+(W->SiteForward*Dirs[I].X+W->SiteUp.Cross(W->SiteForward)*Dirs[I].Y)*(J+1)*6;Links->Add(Roads.Add(R));}
		}
		for(int32 I=0;I<4;++I)
		{
			const auto* S=Layout.Find(Stops[I]);const auto Pos=FHaulerSet::StopFor(*S,C);
			const auto Id=Fleet.Add(Stops[I],Stops[I^1],Pos);Fleet.Find(Id)->Heading=(C-Pos).GetSafeNormal();Fleet.Find(Id)->Program.bRunning=false;
		}
		St->Restore(MoveTemp(Layout),MoveTemp(Factory),MoveTemp(Roads),MoveTemp(Fleet));
		for(uint32 Id=1;Id<=4;++Id)
		{
			Check(Programs->Begin(Id),TEXT("competing robot opens in the real cargo-program editor"));
			Programs->Draft.Item=uint8(EItemType::IronOre);Programs->Draft.Batch=8;Programs->Draft.bWaitForBatch=true;
			Programs->Draft.bRepeat=true;Programs->Draft.bRunning=true;Check(Programs->Apply(),TEXT("cargo program commits for the shared junction"));
		}
		Check(St->SiteStock().Total()==512,TEXT("scratch junction starts with exactly 512 physical freight units"));
		St->SetSimulationSpeed(4);
	}));
	Steps.Add(WaitIdle(1));
	Steps.Add([this,St,Contacts,Drift,Waits](double)
	{
		const auto& All=St->GetHaulers().All();bool Done=All.Num()==4;
		*Drift+=St->SiteStock().Total()!=512;
		for(int32 I=0;I<All.Num();++I)
		{
			Done&=All[I].Trips>=3;*Waits+=!All[I].WaitingFor.IsEmpty();
			for(int32 J=I+1;J<All.Num();++J)*Contacts+=WorkshopBodiesTouch(All[I],All[J]);
		}
		return Done||StepTime>50;
	});
	Steps.Add(Do([this,P,W,St,Build,Contacts,Drift,Waits]()
	{
		for(const auto& H:St->GetHaulers().All())Check(H.Trips>=3,TEXT("every live robot completes three shared-junction deliveries"));
		Check(*Contacts==0,TEXT("competing live robot bodies never overlap"));
		Check(*Drift==0,TEXT("live shared-junction freight is conserved every sampled frame"));
		Check(*Waits>0,TEXT("competing live programs wait for traffic reservations"));
		P->SetCleanCapture(false);P->GetWorld()->GetFirstPlayerController()->GetHUD()->bShowHUD=true;
		P->DirectPlanning(W->YardAt(0,-64),95,-58,W->SiteForward);
		Build->SelectedBot=1;Build->bNetworkOverlay=true;
		for(const auto& H:St->GetHaulers().All())if(H.Velocity>.1){Build->SelectedBot=H.Id;break;}
		St->SetSimulationSpeed(0);
	}));
	View(TEXT("workshop_03_network"),[](){});
	Steps.Add(Do([St]() {St->SetSimulationSpeed(4);for(const auto& H:St->GetHaulers().All())St->GetHaulers().Find(H.Id)->Program.bRunning=false;}));
	Steps.Add([this,St](double) {bool Parked=true;for(const auto& H:St->GetHaulers().All())Parked&=H.Task==EHaulerTask::Loading&&H.Cargo.Total()==0;return Parked||StepTime>30;});
	Steps.Add(Do([this,St,Links,CutLink]()
	{
		*CutLink=*St->GetRoads().Find((*Links)[0]);
		Check(St->RemoveRoad(CutLink->Id),TEXT("an empty inner panel can be dismantled after parking"));
		for(const auto& H:St->GetHaulers().All())St->GetHaulers().Find(H.Id)->Program.bRunning=true;
	}));
	Steps.Add([this](double){return StepTime>5;});
	Steps.Add(Do([this,St,CutLink,PriorTrips]()
	{
		bool Missing=false;for(const auto& H:St->GetHaulers().All()){Missing|=H.Blocked.Contains(TEXT("no route"));PriorTrips->Add(H.Trips);}
		Check(Missing,TEXT("a disconnected arm produces a visible no-route state"));
		const auto C=St->CheckRoad(CutLink->Start,CutLink->End,false);
		Check(C.bValid&&St->PlaceRoad(C),TEXT("the missing panel reconnects through ordinary foundation validation"));
	}));
	Steps.Add([this,St,PriorTrips](double){bool Done=PriorTrips->Num()==4;for(int32 I=0;I<St->GetHaulers().All().Num();++I)Done&=St->GetHaulers().All()[I].Trips>(*PriorTrips)[I];return Done||StepTime>35;});
	Steps.Add(Do([this,St,PriorTrips]()
	{
		for(int32 I=0;I<4;++I)Check(St->GetHaulers().All()[I].Trips>(*PriorTrips)[I],TEXT("robot automatically resumes delivery after reconnection"));
		Check(St->SiteStock().Total()==512,TEXT("disconnect/reconnect conserves all 512 freight units"));
	}));
}
