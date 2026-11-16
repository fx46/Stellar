#include "Game/StellarAutomation.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Player/AstronautPawn.h"
#include "Terrain/PlanetTerrainActor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "Engine/Engine.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "RHIStats.h"
#include "HAL/PlatformMemory.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"

void AStellarAutomation::BuildFleetBench()
{
	auto* P=Pawn();auto* W=P->GetPlanet();auto* St=W->GetStructures();auto* T=P->GetTerrain();
	const bool CpuOnly=FParse::Param(FCommandLine::Get(),TEXT("nullrhi"));
    const bool Close=FParse::Param(FCommandLine::Get(),TEXT("closefleet"));
    int32 Count=Close?20:100;FParse::Value(FCommandLine::Get(),TEXT("-fleetcount="),Count);Count=FMath::Clamp(Count,1,500);
	P->SetCleanCapture(true);if(auto* Hud=P->GetWorld()->GetFirstPlayerController()->GetHUD())Hud->bShowHUD=false;
	const auto Positions=MakeShared<TArray<FVector3d>>();
    const auto Bots=MakeShared<TArray<FHauler*>>();
    const auto RawPositions=MakeShared<TArray<FVector3d>>();
    const auto RawRoads=MakeShared<FRoadSet>();
	const auto Rows=MakeShared<TArray<FString>>();Rows->Add(TEXT("phase,game_ms,render_ms,rhi_ms,gpu_ms,presentation_ms,ground_queries,draw_calls,wheel_ms,wheel_instances"));
	const auto Resources=MakeShared<TArray<FString>>();Resources->Add(TEXT("phase,process_physical_mib,process_virtual_mib,robot_components"));
	Steps.Add(Do([this,P,W,St,T,Count,Positions,Bots,RawPositions,RawRoads,Close]()
	{
		St->SetSimulationSpeed(0);
		FHaulerSet Fleet;
		for(int32 I=0;I<Count;++I)
		{
			const auto Guess=W->YardAt(40+(I%(Close?10:25))*4,-40+(I/(Close?10:25))*4);
			const auto Up=Guess.GetSafeNormal();FVector3d Ground=T->GetTerrain().SurfaceAt(Guess);
			T->GetTerrain().Trace(Guess+Up*60,-Up,120,T->GetEdits(),Ground);
			Positions->Add(Ground);
			const auto Id=Fleet.Add(W->StarterSource,W->StarterTarget,Ground);
			auto* H=Fleet.Find(Id);H->Heading=W->SiteForward;H->Program.bRunning=false;H->Task=EHaulerTask::Loading;
		}
		*RawPositions=*Positions;*RawRoads=St->GetRoads();
        FStructureSet Layout=St->GetSet();FFactory Factory=St->GetFactory();FRoadSet Roads=St->GetRoads();
		St->Restore(MoveTemp(Layout),MoveTemp(Factory),MoveTemp(Roads),MoveTemp(Fleet));
		for (int32 I=0;I<Count;++I) Bots->Add(St->GetHaulers().Find(I+1));
        if(Close)
        {
            const auto Eye=T->GetTerrain().SurfaceAt(W->YardAt(34,-47));
            P->DirectFreeCam(Eye+Eye.GetSafeNormal()*1.8,(*Positions)[FMath::Min(Count-1,15)]+W->SiteUp*.65);
            int32 Near=0;for(const auto& Pos:*Positions)Near+=FVector3d::Dist(Pos,Eye)<85;
            Check(Near==Count,TEXT("every close-view robot is within wheel-animation range"));
        }
        else P->DirectFreeCam(W->YardAt(-5,-80,100),W->YardAt(85,-4,0));
		Check(St->GetHaulers().All().Num()==Count,TEXT("requested presentation fleet exists"));
		Check(St->NumHaulerComponents()<=Count*12,FString::Printf(TEXT("%d robots use %d components"),Count,St->NumHaulerComponents()));
	}));
	auto Measure=[&](const TCHAR* Name,bool Moving)
	{
		if(CpuOnly) Steps.Add([this](double){return StepTime>=3.;}); else Steps.Add(WaitIdle(3));
		Steps.Add(Do([this,Name]() {VisualAt=VisualSamples.AddDefaulted();VisualSamples.Last().Name=Name;}));
		Steps.Add([this,W,St,Positions,Bots,Rows,Moving,Name,Count,Close](double)
		{
			// Presentation stress only: shared motion on real edited ground, with simulation paused.
			if(Moving)
				for(int32 I=0;I<Positions->Num();++I)
					if(auto* H=(*Bots)[I])
					{H->Position=(*Positions)[I]+W->SiteForward*(FMath::Sin(StepTime)*1.5);H->Velocity=FMath::Abs(FMath::Cos(StepTime)*1.5);}
			if(Close&&Moving&&StepTime>1&&FMath::Abs(FMath::Cos(StepTime))>.2&&St->GetHaulerWheelInstances()!=Count*8)Check(false,TEXT("all nearby wheels animate each moving frame"));
			Rows->Add(FString::Printf(TEXT("%s,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,%.6f,%d"),Name,
				FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(GRenderThreadTime),FPlatformTime::ToMilliseconds(GRHIThreadTime),
				FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()),St->GetHaulerPresentationMs(),St->GetHaulerGroundQueries(),GNumDrawCallsRHI[0],St->GetHaulerWheelMs(),St->GetHaulerWheelInstances()));
			return StepTime>=8.;
		});
		Steps.Add(Do([this,St,Resources,Name](){
			VisualAt=INDEX_NONE;const auto M=FPlatformMemory::GetStats();
			Resources->Add(FString::Printf(TEXT("%s,%.3f,%.3f,%d"),Name,M.UsedPhysical/(1024.*1024.),M.UsedVirtual/(1024.*1024.),St->NumHaulerComponents()));
		}));
		if(!CpuOnly) Steps.Add(Shot(Name));
	};
	Measure(TEXT("idle"),false);Measure(TEXT("moving"),true);
	Steps.Add(Do([W,St,Positions,Bots,RawPositions,Count,Close,P]()
	{
		double Height=-1e9;
		for(const auto& GroundPos:*RawPositions) Height=FMath::Max(Height,(GroundPos-W->YardAt(0,0)).Dot(W->SiteUp));
		Height+=.25;
		FRoadSet Roads=St->GetRoads();
		if(Close)
        {
            FFoundationFloor F;F.Center=W->YardAt(58,-32,Height);F.Forward=(W->SiteForward-F.Up()*W->SiteForward.Dot(F.Up())).GetSafeNormal();F.CellsX=F.CellsY=8;Roads.AddFloor(F);
            P->DirectFreeCam(W->YardAt(34,-47,Height+1.8),W->YardAt(58,-32,Height+.65));
        }
        else
		for(int32 Row=0;Row<FMath::DivideAndRoundUp(Count,25);++Row)
			for(int32 Segment=0;Segment<2;++Segment)
			{
				FRoad R;R.Start=W->YardAt(36+Segment*52,-40+Row*4,Height);R.End=W->YardAt(88+Segment*52,-40+Row*4,Height);Roads.Add(R);
			}
		FHaulerSet Fleet=St->GetHaulers();
		for(int32 I=0;I<Count;++I)
		{
			(*Positions)[I]=W->YardAt(40+(I%(Close?10:25))*4,-40+(I/(Close?10:25))*4,Height);
			auto* H=Fleet.Find(I+1);H->Position=(*Positions)[I];H->Velocity=0;
		}
		FStructureSet Layout=St->GetSet();FFactory Factory=St->GetFactory();
		St->Restore(MoveTemp(Layout),MoveTemp(Factory),MoveTemp(Roads),MoveTemp(Fleet));
		Bots->Reset();for(int32 I=0;I<Count;++I)Bots->Add(St->GetHaulers().Find(I+1));
	}));
	Measure(TEXT("network_moving"),true);
	Steps.Add(Do([St,Positions,RawPositions,RawRoads,Count]()
	{
		FHaulerSet Fleet=St->GetHaulers();
		for(int32 I=0;I<Count;++I) {auto* H=Fleet.Find(I+1);H->Position=(*RawPositions)[I];H->Velocity=0;}
		*Positions=*RawPositions;
		FStructureSet Layout=St->GetSet();FFactory Factory=St->GetFactory();FRoadSet Roads=*RawRoads;
		St->Restore(MoveTemp(Layout),MoveTemp(Factory),MoveTemp(Roads),MoveTemp(Fleet));
	}));
	Steps.Add([this](double){return StepTime>=.3;});

	const auto BeforePose=MakeShared<FTransform>();
	const auto SavedGround=MakeShared<TSharedPtr<const FTerrainEdits>>();
	Steps.Add(Do([this,St,T,BeforePose,SavedGround]()
	{
		for(const auto& Bot:St->GetHaulers().All()) St->GetHaulers().Find(Bot.Id)->Velocity=0;
		Check(St->GetHaulerVisualPose(1,*BeforePose),TEXT("first robot has a visible ground pose"));
		*SavedGround=T->GetEditsSnapshot();
		const auto P=T->WorldToPlanet(BeforePose->GetLocation());
		const FEditOp Cut=FEditOp::Carve(P,1.2);T->ApplyNow(MakeArrayView(&Cut,1));
	}));

	Steps.Add([this](double){return StepTime>=.3;});
	Steps.Add(Do([this,St,T,BeforePose,SavedGround]()
	{
		FTransform After;St->GetHaulerVisualPose(1,After);
		const auto Up=St->GetHaulers().Find(1)->Position.GetSafeNormal();
		const auto Delta=T->WorldToPlanet(BeforePose->GetLocation())-T->WorldToPlanet(After.GetLocation());
		Check(Delta.Dot(Up)>.5,TEXT("stationary robot re-grounds after terrain is removed"));
		T->SetEdits(SavedGround->ToSharedRef());
	}));
	Steps.Add([this](double){return StepTime>=.3;});
	Steps.Add(Do([this,St,BeforePose]()
	{
		FTransform After;St->GetHaulerVisualPose(1,After);
		Check(After.GetLocation().Equals(BeforePose->GetLocation(),2.),TEXT("restoring terrain restores the stationary robot pose"));
	}));

	Steps.Add(Do([this,St]()
	{
		const auto* H=St->GetHaulers().Find(1);
		const auto* W=Pawn()->GetPlanet();
		const auto Along=W->SiteForward;
		const auto Deck=St->CheckRoad(H->Position-Along*4,H->Position+Along*4,false);
		Check(Deck.bValid,TEXT("a foundation can be placed under the stationary test robot"));
		if(Deck.bValid)
		{
			const auto Id=St->PlaceRoad(Deck);
			Check(!St->RemoveRoad(Id),TEXT("occupied foundation refuses removal with the compact footprint"));
		}
	}));
	Steps.Add([this,St,T](double){return (StepTime>.3 && !St->IsGradingPending() && !T->IsEditPending()) || StepTime>30;});
	const auto RoadPose=MakeShared<FTransform>();
	Steps.Add(Do([this,St,T,RoadPose]()
	{
		St->GetHaulerVisualPose(1,*RoadPose);
		const auto* H=St->GetHaulers().Find(1);
		const auto Expected=H->Position+H->Position.GetSafeNormal()*.05;
		Check(FVector3d::Dist(T->WorldToPlanet(RoadPose->GetLocation()),Expected)<.02,TEXT("network changes invalidate the stationary ground pose"));
		FStructureSet Layout=St->GetSet();FFactory Factory=St->GetFactory();FRoadSet Roads=St->GetRoads();FHaulerSet Fleet=St->GetHaulers();
		St->Restore(MoveTemp(Layout),MoveTemp(Factory),MoveTemp(Roads),MoveTemp(Fleet));
	}));
	Steps.Add([this](double){return StepTime>.3;});
	Steps.Add(Do([this,St,RoadPose]()
	{
		FTransform After;St->GetHaulerVisualPose(1,After);
		Check(After.GetLocation().Equals(RoadPose->GetLocation(),2.),TEXT("scene restore rebuilds an identical pose despite repeated robot IDs"));
	}));

	Steps.Add(Do([this,St,Rows,Resources,Count]()
	{
		FFileHelper::SaveStringArrayToFile(*Rows,*(Folder/TEXT("presentation.csv")));
		FFileHelper::SaveStringArrayToFile(*Resources,*(Folder/TEXT("resources.csv")));
		Check(St->GetHaulers().All().Num()==Count,TEXT("render benchmark does not consume or spawn robots"));
	}));
}
