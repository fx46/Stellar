#include "Player/BuildTool.h"
#include "Player/AstronautPawn.h"
#include "Player/PlayerKeys.h"
#include "Game/StellarWorld.h"
#include "Game/FoundationPanels.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Engine/World.h"

void UAstronautBuildTool::UpdateFloor(const FPlayerKeys& Keys,const FVector3d& Hit,bool InReach)
{
	auto* P=Pawn();auto* S=P->GetPlanet()->GetStructures();const bool Planning=P->GetViewMode()==EViewMode::Planning;
	const bool Ready=!(P->IsLoading()||P->bAutomated||P->bToolClickConsumed||(!Planning&&Keys.CursorShown()));
	if(!bFloorStarted)
	{
		S->HideFloorPreview();Placement=FPlacementCheck();Placement.Position=S->SnapFloorCorner(Hit);Placement.bValid=InReach;
		Placement.Reason=TEXT("floor area / click a corner, then size an 18-48 m rectangle");
		if(Ready&&Keys.Pressed(EKeys::LeftMouseButton)&&InReach){FloorStart=Placement.Position;bFloorStarted=true;LastFloorAim=FVector3d(1e30);}
		if(Ready&&(Keys.Pressed(EKeys::RightMouseButton)||Keys.Pressed(EKeys::X)))RemoveAt(Hit);
		return;
	}
	const auto Up=FloorStart.GetSafeNormal(),X=FoundationPanels::Axis(Up,P->GetPlanet()->SiteForward),Y=Up.Cross(X),D=Hit-FloorStart;
	const auto Key=FloorStart+X*FMath::RoundToDouble(D.Dot(X)/6)*6+Y*FMath::RoundToDouble(D.Dot(Y)/6)*6;
	const double Now=GetWorld()->GetTimeSeconds();const auto RoadRev=S->GetRoads().GetRevision(),SetRev=S->GetSet().GetGeometryRevision(),TerrainRev=P->GetTerrain()->GetEdits()->GetVersion();
	if(!LastFloorAim.Equals(Key,.001)||Now>=NextFloorPreviewAt||RoadRev!=FloorRoadRevision||SetRev!=FloorStructureRevision||TerrainRev!=FloorTerrainVersion)
	{
		FloorPlacement=S->CheckFloorArea(FloorStart,Key);LastFloorAim=Key;NextFloorPreviewAt=Now+.2;
		FloorRoadRevision=RoadRev;FloorStructureRevision=SetRev;FloorTerrainVersion=TerrainRev;
	}
	Placement=FPlacementCheck();Placement.Position=FloorPlacement.Floor.Center;Placement.bValid=FloorPlacement.bValid;Placement.Reason=FloorPlacement.Reason;
	const double Diagonal=FVector3d::Dist(P->GetMotionState().Position,FloorPlacement.Floor.Center)+FMath::Sqrt(FMath::Square(FloorPlacement.Floor.HalfX())+FMath::Square(FloorPlacement.Floor.HalfY()));
	if(!Planning&&!P->Suit.bGodMode&&(!InReach||Diagonal>AAstronautPawn::BuildReach)){Placement.bValid=false;Placement.Reason=TEXT("plan this area from above (O), or walk closer");}
	if(Placement.bValid&&!P->Suit.bGodMode&&!Construction::CanPay(P->Inventory,FloorPlacement.Cost))
	{Placement.bValid=false;Placement.Reason=TEXT("floor needs ")+Construction::Describe(FloorPlacement.Cost,&P->Inventory);}
	else if(Placement.bValid)Placement.Reason+=TEXT(" / ")+Construction::Describe(FloorPlacement.Cost);
	auto Shown=FloorPlacement;Shown.bValid=Placement.bValid;S->ShowFloorPreview(Shown);
	if(!Ready)return;
	if(Keys.Pressed(EKeys::RightMouseButton)||Keys.Pressed(EKeys::X)){bFloorStarted=false;S->HideFloorPreview();P->Toast(TEXT("Floor area cancelled"));return;}
	if(Keys.Pressed(EKeys::LeftMouseButton))CommitFloor();
}

bool UAstronautBuildTool::CommitFloor()
{
	auto* P=Pawn();auto* S=P->GetPlanet()->GetStructures();FString Why=Placement.Reason;
	if(bBuildMode&&bFloorMode&&bFloorStarted&&Placement.bValid&&S->PlaceFloorPaid(FloorPlacement,P->Inventory,P->Suit.bGodMode,Why))
	{
		P->Toast(TEXT("Built floor area / matching edge centres connect automatically"));bFloorStarted=false;S->HideFloorPreview();return true;
	}
	P->Toast(Why,FLinearColor(1,.5f,.3f));return false;
}
