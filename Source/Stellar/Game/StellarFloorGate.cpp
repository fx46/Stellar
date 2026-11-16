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
bool FloorBodiesTouch(const FHauler& A,const FHauler& B)
{
	const auto Up=A.Position.GetSafeNormal();
	const auto X=(A.Heading-Up*A.Heading.Dot(Up)).GetSafeNormal(),Y=Up.Cross(X);
	const auto U=(B.Heading-Up*B.Heading.Dot(Up)).GetSafeNormal(),V=Up.Cross(U),D=B.Position-A.Position;
	for(const auto& Axis:{X,Y,U,V})
		if(FMath::Abs(D.Dot(Axis))>1.3*(FMath::Abs(X.Dot(Axis))+FMath::Abs(U.Dot(Axis)))+.75*(FMath::Abs(Y.Dot(Axis))+FMath::Abs(V.Dot(Axis))))return false;
	return true;
}
}

void AStellarAutomation::BuildFloorGate()
{
	auto* P=Pawn();auto* W=P->GetPlanet();auto* St=W->GetStructures();auto* T=P->GetTerrain();
	auto* Build=P->FindComponentByClass<UAstronautBuildTool>();auto* Programs=P->FindComponentByClass<URobotProgramTool>();
	const auto FloorId=MakeShared<uint32>(0);const auto Floor=MakeShared<FFoundationFloor>();
	const auto Center=MakeShared<FVector3d>();const auto Contacts=MakeShared<int32>(0),Drift=MakeShared<int32>(0),Waits=MakeShared<int32>(0);
	const auto SavedPositions=MakeShared<TArray<FVector3d>>();const auto SavedCargo=MakeShared<TArray<int32>>();
	const FString Save=Folder/TEXT("floor_scratch.bin"),FleetSave=Folder/TEXT("floor_fleet_scratch.bin");
	auto View=[&](const TCHAR* Name,TFunction<void()> Move)
	{Steps.Add(Do(Move));Steps.Add(WaitIdle(2));Steps.Add(Shot(Name));};
	P->SetCleanCapture(false);P->GetWorld()->GetFirstPlayerController()->GetHUD()->bShowHUD=true;
	Steps.Add(WaitIdle(2));
	Steps.Add(Do([this,P,W,St,Build]()
	{
		Check(W->IsStarterYard()&&St->GetHaulers().All().Num()==1,TEXT("normal opening remains a one-robot workshop"));
		St->SetSimulationSpeed(0);TArray<uint32> Ids;
		for(const auto& R:St->GetRoads().All())Ids.Add(R.Id);
		for(auto Id:Ids)Check(St->RemoveRoad(Id),TEXT("scratch fixture clears unoccupied starter spans"));
		if(const auto* Pad=St->GetSet().Nearest(EStructureType::FoundationPad,W->YardAt(0,7),1))St->Remove(Pad->Id);
		W->RefreshStarterPresentation();Check(W->GetStarterProps()->IsHidden(),TEXT("unsupported workshop dressing hides"));
		const auto OddCorner=St->SnapFloorCorner(W->YardAt(-9,-30))-W->YardAt(0,0);
		Check(FMath::Abs(OddCorner.Dot(W->SiteForward)+9)<.01,TEXT("floor corners preserve half-panel alignment for odd-width edge ports"));
		W->SetSun(38,300);P->DirectPlanning(W->YardAt(12,18),92,-57,W->SiteForward);
		Build->bBuildMode=true;Build->bFloorMode=true;Build->bFloorStarted=true;Build->FloorStart=St->SnapFloorCorner(W->YardAt(-6,0));
	}));
	View(TEXT("floor_01_preview"),[](){});
	Steps.Add(Do([this,P,W,St,Build,FloorId,Floor]()
	{
		Check(Build->Placement.bValid&&Build->FloorPlacement.Floor.CellsX==3&&Build->FloorPlacement.Floor.CellsY==3,TEXT("real floor tool previews a green snapped 18 m area"));
		const int32 Before=P->GetInventory().Count(EItemType::Stone);FString Why;
		if(Build->CommitFloor())*FloorId=St->GetRoads().AllFloors().Last().Id;
		Check(*FloorId!=0&&Before-P->GetInventory().Count(EItemType::Stone)==81,TEXT("floor commit spends exactly 81 physical stone"));
		*Floor=Build->FloorPlacement.Floor;Build->bBuildMode=Build->bFloorStarted=Build->bFloorMode=false;St->HideFloorPreview();
		Check(!W->GetStarterProps()->IsHidden(),TEXT("new floor supports workshop dressing at its actual height"));
		Check(St->SiteStock().Total()==192,TEXT("workshop construction preserves all freight"));
	}));
	Steps.Add(WaitIdle(1));
	View(TEXT("floor_02_workshop"),[P,W]() {P->DirectWalk(W->YardAt(-3,2),W->SiteForward*.35+W->SiteUp.Cross(W->SiteForward),1);});
	Steps.Add(Do([this,P,St,Floor,FloorId,Save]()
	{
		const auto Corner=Floor->Center+Floor->X()*7+Floor->Y()*7;FVector3d Hit;
		Check(St->TraceBuilt(Corner+Floor->Up()*4,-Floor->Up(),8,Hit)&&FMath::Abs((Hit-Floor->Center).Dot(Floor->Up())-.05)<.005,TEXT("full floor supports footing away from its navigation corridors"));
		P->DirectWalk(Corner,Floor->X(),0);FString Why;
		FInventory Refund;Check(!St->RemoveFloorPaid(*FloorId,Refund,false,Why)&&Why.Contains(TEXT("step off")),TEXT("floor dismantling refuses the astronaut standing on it"));
		Check(P->SaveTo(Save,Why)&&P->LoadFrom(Save,Why),TEXT("real player snapshot saves and reloads the floor"));
		Check(St->GetRoads().AllFloors().Num()==1&&St->SiteStock().Total()==192,TEXT("reload retains floor topology and finite freight"));
	}));
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([this,P,W,St,Build,Floor]()
	{
		const auto Height=(*Floor).Local(P->GetMotionState().Position).Z;
		Check(Height>.05&&Height<2,TEXT("walking character stays above the whole floor after reload"));
		P->DirectWalk(W->YardAt(-12,-12),W->SiteForward,0);
		P->DirectPlanning(W->YardAt(12,36),110,-57,W->SiteForward);
		Build->bBuildMode=true;Build->bFloorMode=true;Build->bFloorStarted=true;Build->FloorStart=St->SnapFloorCorner(W->YardAt(-6,18));
	}));
	View(TEXT("floor_03_budget"),[](){});
	Steps.Add(Do([this,P,St,Build,Floor,FloorId,Save]()
	{
		Check(Build->FloorPlacement.bValid&&!Build->Placement.bValid&&Build->Placement.Reason.Contains(TEXT("floor needs")),TEXT("unaffordable floor turns red with a material explanation"));
		const int32 Before=P->GetInventory().Count(EItemType::Stone);FString Why;
		Check(!Build->CommitFloor()&&P->GetInventory().Count(EItemType::Stone)==Before,TEXT("failed payment places no partial floor and consumes nothing"));
		FInventory TestBudget;TestBudget.Add(EItemType::Stone,1000);
		const auto Neighbor=St->PlaceFloorPaid(Build->FloorPlacement,TestBudget,false,Why);
		Check(Neighbor!=0,TEXT("matching edge area builds with a separate scratch budget"));
		Check(St->PlaceFloorPaid(Build->FloorPlacement,TestBudget,false,Why)==0,TEXT("stale duplicate draft is revalidated before payment"));
		FLaneGraph G;G.Build(St->GetRoads());FRoute Route;
		const auto& B=Build->FloorPlacement.Floor;
		Check(G.FindRoute(Floor->Center-Floor->Y()*Floor->HalfY(),Floor->Y(),B.Center+B.Y()*B.HalfY(),4,0,0,Route,Why),TEXT("adjoining floor edge centres form an automatic navigation connection"));
		Build->bBuildMode=Build->bFloorMode=Build->bFloorStarted=false;St->HideFloorPreview();
		auto* H=St->GetHaulers().Find(St->GetHaulers().All()[0].Id);const auto Original=*H;H->Position=Floor->Center;
		Check(!St->RemoveFloorPaid(*FloorId,TestBudget,false,Why)&&Why.Contains(TEXT("robot")),TEXT("occupied floor cannot be dismantled beneath a robot"));*H=Original;
		Check(P->SaveTo(Save,Why)&&P->LoadFrom(Save,Why)&&St->GetRoads().AllFloors().Num()==2,TEXT("connected floor areas survive a real player reload"));
		const int32 Balance=TestBudget.Count(EItemType::Stone);
		Check(St->RemoveFloorPaid(Neighbor,TestBudget,false,Why)&&TestBudget.Count(EItemType::Stone)-Balance==40,TEXT("empty floor dismantling refunds half its actual stone cost"));
		Check(St->PlaceFloorPaid(Build->FloorPlacement,TestBudget,false,Why)!=0,TEXT("rebuilt neighboring floor restores its automatic connection"));
		const auto Port=Floor->Center-Floor->X()*Floor->HalfX();
		const auto Ramp=St->CheckRoad(Port,Port-Floor->X()*6+Floor->Up()*.4,false);
		const auto RampId=Ramp.bValid?St->PlaceRoadPaid(Ramp,TestBudget,false,Why):0;
		Check(RampId!=0,TEXT("ordinary paid ramp connects at a floor edge port"));
		Check(RampId&&St->RemoveRoadPaid(RampId,TestBudget,false,Why),TEXT("clear floor access ramp can be dismantled normally"));

	}));
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([this,P,W,St,T,Programs,Center]()
	{
		// An isolated explicitly stocked worksite. No normal opening, player save or inventory is changed.
		*Center=W->YardAt(0,-90);FVector3d Hit;
		if(T->GetTerrain().Trace(*Center+W->SiteUp*12,-W->SiteUp,30,T->GetEdits(),Hit))*Center=Hit;
		const auto C=*Center,Up=C.GetSafeNormal(),X=FoundationPanels::Axis(Up,W->SiteForward),Y=Up.Cross(X);
		const auto Grade=FEditOp::Flatten(C-Up*.25,Up,X,42,42,8,0,6);T->ApplyNow(MakeArrayView(&Grade,1));
		FStructureSet Layout;FFactory Factory;FRoadSet Roads;FHaulerSet Fleet;TArray<uint32> Stops;
		FFoundationFloor F;F.Center=C;F.Forward=X;F.CellsX=F.CellsY=8;Roads.AddFloor(F);
		for(const auto& D:TArray<FVector3d>{-X,X,-Y,Y})for(int32 J=0;J<5;++J)
			Stops.Add(Layout.Add(EStructureType::Depot,C+D*33.5+Up.Cross(D)*(J-2)*10+Up*.7,Up,X));
		Factory.Sync(Layout);
		for(int32 I=0;I<20;++I)
		{
			FInventory Ore;Ore.Add(EItemType::IronOre,80);Factory.Deliver(Ore,Stops[I],EItemType::IronOre,80);
			const auto* S=Layout.Find(Stops[I]);FVector3d End;Roads.NearestEnd(S->Position,30,End);
			const auto Pos=FHaulerSet::StopFor(*S,End);const auto Id=Fleet.Add(Stops[I],Stops[((I/5+1)%4)*5+I%5],Pos);
			Fleet.Find(Id)->Heading=(End-Pos).GetSafeNormal();Fleet.Find(Id)->Program.bRunning=false;
		}
		St->Restore(MoveTemp(Layout),MoveTemp(Factory),MoveTemp(Roads),MoveTemp(Fleet));
		for(uint32 Id=1;Id<=20;++Id)
		{
			Check(Programs->Begin(Id),TEXT("live worksite robot opens in the cargo program editor"));
			Programs->Draft.Item=uint8(EItemType::IronOre);Programs->Draft.Batch=8;Programs->Draft.bWaitForBatch=true;
			Programs->Draft.bRepeat=Programs->Draft.bRunning=true;Check(Programs->Apply(),TEXT("live worksite cargo program applies"));
		}
		Check(St->SiteStock().Total()==1600,TEXT("worksite starts with 1600 physical freight units"));
		P->DirectPlanning(C,135,-65,X);St->SetSimulationSpeed(4);
	}));
	Steps.Add(WaitIdle(1));
	Steps.Add([this,St,Contacts,Drift,Waits](double)
	{
		const auto& All=St->GetHaulers().All();bool Done=All.Num()==20;*Drift+=St->SiteStock().Total()!=1600;
		for(int32 I=0;I<All.Num();++I)
		{
			Done&=All[I].Trips>=1;*Waits+=!All[I].WaitingFor.IsEmpty();
			for(int32 J=I+1;J<All.Num();++J)*Contacts+=FloorBodiesTouch(All[I],All[J]);
		}
		return Done||StepTime>120;
	});
	Steps.Add(Do([this,P,St,Build,Contacts,Drift,Waits,Center]()
	{
		for(const auto& H:St->GetHaulers().All())Check(H.Trips>=1,TEXT("each of twenty live robots completes a programmed delivery"));
		Check(*Contacts==0,TEXT("twenty live robot bodies do not overlap"));Check(*Drift==0,TEXT("all 1600 freight units are conserved in every sampled worksite frame"));
		Check(*Waits>0,TEXT("live worksite exercises traffic reservations"));St->SetSimulationSpeed(0);
		Build->SelectedBot=1;Build->bNetworkOverlay=true;
		for(const auto& H:St->GetHaulers().All())if(H.Cargo.Total()>0&&H.Route.Legs.Num()>0){Build->SelectedBot=H.Id;break;}
		P->DirectPlanning(*Center,130,-65,P->GetPlanet()->SiteForward);
	}));
	View(TEXT("floor_04_worksite"),[](){});
	Steps.Add(Do([this,P,St,SavedPositions,SavedCargo,FleetSave]()
	{
		for(const auto& H:St->GetHaulers().All()){SavedPositions->Add(H.Position);SavedCargo->Add(H.Cargo.Total());}
		FString Why;Check(P->SaveTo(FleetSave,Why)&&P->LoadFrom(FleetSave,Why),TEXT("busy floor worksite saves and reloads"));
		Check(St->GetHaulers().All().Num()==20&&St->GetRoads().AllFloors().Num()==1&&St->SiteStock().Total()==1600,TEXT("worksite reload retains twenty robots, one floor and all freight"));
		for(int32 I=0;I<St->GetHaulers().All().Num()&&I<SavedPositions->Num();++I)
			Check(St->GetHaulers().All()[I].Position.Equals((*SavedPositions)[I],.001)&&St->GetHaulers().All()[I].Cargo.Total()==(*SavedCargo)[I],TEXT("reload preserves each robot position and cargo"));
	}));
	View(TEXT("floor_05_scale"),[P,W,St]()
	{
		P->SetCleanCapture(true);P->GetWorld()->GetFirstPlayerController()->GetHUD()->bShowHUD=false;
		const auto Pos=St->GetHaulers().All()[0].Position;
		P->DirectFreeCam(Pos+W->SiteForward*4-W->SiteUp.Cross(W->SiteForward)*4+W->SiteUp*1.9,Pos+W->SiteUp*.55);
	});
}
