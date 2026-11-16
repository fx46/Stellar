#include "Player/BuildTool.h"
#include "Player/AstronautPawn.h"
#include "Player/PlayerFrame.h"
#include "Player/PlayerKeys.h"
#include "Game/Factory.h"
#include "Game/FoundationPanels.h"
#include "Game/Construction.h"
#include "Game/StellarWorld.h"
#include "Terrain/PlanetTerrainActor.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using PlayerFrame::Orthonormal;
using PlayerFrame::RotateAbout;

namespace
{
	/** How close the astronaut must be to hand items to, or take them from, a depot or machine. */
	constexpr double InteractReach = 6.0;
}

UAstronautBuildTool::UAstronautBuildTool()
{
	PrimaryComponentTick.bCanEverTick = false; // driven by the pawn, in its order
}

AAstronautPawn *UAstronautBuildTool::Pawn() const
{
	return CastChecked<AAstronautPawn>(GetOwner());
}

void UAstronautBuildTool::ToggleBuildMode()
{
	bBuildMode = !bBuildMode;
	Pawn()->Toast(bBuildMode ? TEXT("Build mode: 1-4 type, 5 foundation, 6 cargo bot, 7 floor area, R rotate, LMB place, RMB or X remove, T to leave") : TEXT("Build mode off"),
				  FLinearColor(0.85f, 0.75f, 0.4f));
}

void UAstronautBuildTool::HandleBuildKeys(const FPlayerKeys &Keys, bool bShift)
{
	const EStructureType Before = BuildType;
	const bool bWasRoad = bRoadMode || bFloorMode;
	if (Keys.Pressed(EKeys::One))
		BuildType = EStructureType::FoundationPad;
	if (Keys.Pressed(EKeys::Two))
		BuildType = EStructureType::Depot;
	if (Keys.Pressed(EKeys::Three))
		BuildType = EStructureType::Beacon;
	if (Keys.Pressed(EKeys::Four))
		BuildType = EStructureType::Refinery;
	if (Keys.Pressed(EKeys::One) || Keys.Pressed(EKeys::Two) || Keys.Pressed(EKeys::Three) || Keys.Pressed(EKeys::Four))
	{
		const bool bWasHauler = bHaulerMode;
		bRoadMode = false;
		bFloorMode=bFloorStarted=false;
		bRoadStarted = false;
		bHaulerMode = false;
		HaulerSource = 0;
		ReassignId = 0;
		if (BuildType != Before || bWasRoad || bWasHauler)
			Pawn()->Toast(FString::Printf(TEXT("%s: %s"), FStructureSet::NameOf(BuildType), *Construction::Describe(Construction::CostOf(BuildType))),
						  FLinearColor(0.85f, 0.75f, 0.4f));
	}
	if (Keys.Pressed(EKeys::Six) && !bHaulerMode)
	{
		bHaulerMode = true;
		HaulerSource = 0;
		ReassignId = 0;
		bRoadMode = false;
		bFloorMode=bFloorStarted=false;
		bRoadStarted = false;
		Pawn()->Toast(FString::Printf(TEXT("Cargo bot: LMB the depot or machine to load at, then where to unload; %s; it drives the foundation network"),
										*Construction::Describe(FHaulerSet::Cost())),
					  FLinearColor(0.85f, 0.75f, 0.4f));
	}
	if (Keys.Pressed(EKeys::Five) && !bRoadMode)
	{
		bRoadMode = true;
		bFloorMode=bFloorStarted=false;
		bRoadStarted = false;
		bHaulerMode = false;
		HaulerSource = 0;
		ReassignId = 0;
		Pawn()->Toast(FString::Printf(TEXT("Foundation: 6 m panels with snapping; B for free spans; LMB start/end, RMB cancel; %.1f Stone/metre, ramps to %.0f%%"),
										Construction::RoadStonePerMetre, Roads::MaxGrade * 100),
					  FLinearColor(0.85f, 0.75f, 0.4f));
	}
	if(Keys.Pressed(EKeys::Seven))
	{
		bFloorMode=true;bFloorStarted=false;bRoadMode=false;bRoadStarted=false;bHaulerMode=false;
		Pawn()->Toast(TEXT("Floor area: LMB corner, aim size, LMB build; 3-8 panels each way, 9 Stone per panel; RMB cancel"));
	}
	if (Keys.Pressed(EKeys::R))
		ScrollRotate(bShift?-1:1);
}

void UAstronautBuildTool::ToggleSnap()
{
	bSnap = !bSnap;
	Pawn()->Toast(bSnap ? TEXT("Construction snapping on") : TEXT("Construction snapping off"));
}

void UAstronautBuildTool::HidePreview()
{
	AAstronautPawn *P = Pawn();
	if (P->Planet->GetStructures() != nullptr)
	{
		P->Planet->GetStructures()->HidePreview();
		P->Planet->GetStructures()->HideRoadPreview();
		P->Planet->GetStructures()->HideFloorPreview();
	}
	bPlacementTarget = false;
}

void UAstronautBuildTool::SelectHovered()
{
	Selected = Hovered;
	SelectedBot = AimedBot;
	Pawn()->Planet->GetStructures()->Highlight(Selected);
}

void UAstronautBuildTool::ClearSelection()
{
	Selected = SelectedBot = AimedBot = 0;
	AAstronautPawn *P = Pawn();
	if (P->Planet != nullptr && P->Planet->GetStructures() != nullptr)
		P->Planet->GetStructures()->Highlight(0);
}

void UAstronautBuildTool::UpdateBuild(const FPlayerKeys &Keys, const FVector3d &Hit, bool bHit, bool bInReachToPlace)
{
	AAstronautPawn *P = Pawn();
	AStructuresActor *S = P->Planet->GetStructures();
	const bool bPlanning = P->Mode == EViewMode::Planning;
	bPlacementTarget = bHit;
	if (!bHit)
	{
		S->HidePreview();
		S->HideRoadPreview();S->HideFloorPreview();
		return;
	}
	if(bFloorMode)
	{S->HidePreview();S->HideRoadPreview();UpdateFloor(Keys,Hit,bInReachToPlace);return;}
	S->HideFloorPreview();
	if (bRoadMode)
	{
		S->HidePreview();
		UpdateRoad(Keys, Hit, bInReachToPlace);
		return;
	}
	if (bHaulerMode)
	{
		S->HidePreview();
		S->HideRoadPreview();
		UpdateHauler(Keys, Hit, bInReachToPlace);
		return;
	}
	S->HideRoadPreview();
	const FVector3d Up = Hit.GetSafeNormal();
	const FVector3d Base = bPlanning ? P->Views->PlanHeading : P->Heading;
	FVector3d Forward = RotateAbout(Orthonormal(Base, Up, Base), Up, FMath::DegreesToRadians(BuildYawDeg));
	const FVector3d Point = bSnap ? S->Snap(BuildType, Hit, Forward) : Hit;
	Placement = S->Check(BuildType, Point, Forward, bSnap);
	bInReachToPlace =
		bInReachToPlace && (bPlanning || P->Suit.bGodMode || FVector3d::Dist(P->State.Position, Placement.Position) <= AAstronautPawn::BuildReach);
	if (Placement.bValid && !bInReachToPlace)
	{
		Placement.bValid = false;
		Placement.Reason = TEXT("too far - walk closer, or plan it from above (O)");
	}
	// The price, and whether the pockets hold it (god mode builds free).
	if (Placement.bValid && !P->Suit.bGodMode)
	{
		const FBuildCost Cost = Construction::CostOf(BuildType);
		if (Construction::CanPay(P->Inventory, Cost))
			Placement.Reason += TEXT(" - costs ") + Construction::Describe(Cost);
		else
		{
			Placement.bValid = false;
			Placement.Reason = TEXT("needs ") + Construction::Describe(Cost, &P->Inventory);
		}
	}
	S->ShowPreview(BuildType, Placement);
	if (P->IsLoading() || P->bAutomated || P->bToolClickConsumed || (!bPlanning && Keys.CursorShown()))
		return;
	if (Keys.Pressed(EKeys::LeftMouseButton))
	{
		FString Why;
		const FBuildCost Cost = P->Suit.bGodMode ? FBuildCost() : Construction::CostOf(BuildType);
		if (const uint32 Id = S->PlacePaid(Placement, BuildType, P->Inventory, P->Suit.bGodMode, Why))
			P->Toast(FString::Printf(TEXT("Placed %s #%u for %s"), FStructureSet::NameOf(BuildType), Id, *Construction::Describe(Cost)),
					 FLinearColor(0.6f, 1.f, 0.6f));
		else
			P->Toast(FString::Printf(TEXT("Can't place: %s"), *Why), FLinearColor(1.f, 0.5f, 0.3f));
	}
	if (Keys.Pressed(EKeys::RightMouseButton) || Keys.Pressed(EKeys::X))
		RemoveAt(Hit);
}

void UAstronautBuildTool::RemoveAt(const FVector3d &Hit)
{
	AAstronautPawn *P = Pawn();
	AStructuresActor *S = P->Planet->GetStructures();
	FString Why;
	if (const uint32 Hauler = S->HaulerAt(Hit))
	{
		if (S->RemoveHaulerPaid(Hauler, P->Inventory, P->Suit.bGodMode, Why))
			P->Toast(FString::Printf(TEXT("Dismantled cargo bot #%u%s%s"), Hauler, Why.IsEmpty() ? TEXT("") : TEXT(", "), *Why), FLinearColor(1.f, 0.8f, 0.5f));
		else
			P->Toast(FString::Printf(TEXT("Cargo bot #%u: %s"), Hauler, *Why), FLinearColor(1.f, 0.5f, 0.3f));
		return;
	}
	if (Hovered != 0)
	{
		const FStructure *Found = S->GetSet().Find(Hovered);
		const FString Name = Found != nullptr ? FStructureSet::NameOf(Found->Type) : TEXT("structure");
		if (S->RemovePaid(Hovered, P->Inventory, P->Suit.bGodMode, Why))
			P->Toast(FString::Printf(TEXT("Removed %s #%u%s%s"), *Name, Hovered, Why.IsEmpty() ? TEXT("") : TEXT(", "), *Why), FLinearColor(1.f, 0.8f, 0.5f));
		else if (Found != nullptr)
			P->Toast(FString::Printf(TEXT("%s #%u: %s"), *Name, Hovered, *Why), FLinearColor(1.f, 0.5f, 0.3f));
		Hovered = 0;
		return;
	}
	if(const auto* Floor=S->GetRoads().FloorAt(Hit))
	{
		if(S->RemoveFloorPaid(Floor->Id,P->Inventory,P->Suit.bGodMode,Why))P->Toast(TEXT("Dismantled floor area"));
		else P->Toast(Why,FLinearColor(1,.5f,.3f));
		return;
	}
	if (const FRoad *Road = S->GetRoads().At(Hit))
	{
		const uint32 Id = Road->Id;
		if (S->RemoveRoadPaid(Id, P->Inventory, P->Suit.bGodMode, Why))
			P->Toast(FString::Printf(TEXT("Removed foundation #%u%s%s"), Id, Why.IsEmpty() ? TEXT("") : TEXT(", "), *Why), FLinearColor(1.f, 0.8f, 0.5f));
		else
			P->Toast(FString::Printf(TEXT("Foundation #%u: %s"), Id, *Why), FLinearColor(1.f, 0.5f, 0.3f));
	}
}

void UAstronautBuildTool::UpdateRoad(const FPlayerKeys &Keys, const FVector3d &Hit, bool bInReachToPlace)
{
	AAstronautPawn *P = Pawn();
	AStructuresActor *S = P->Planet->GetStructures();
	const bool bPlanning = P->Mode == EViewMode::Planning;
	const bool bReady = !(P->IsLoading() || P->bAutomated || P->bToolClickConsumed || (!bPlanning && Keys.CursorShown()));
	if (!bRoadStarted)
	{
		S->HideRoadPreview();
		const FVector3d Start = bSnap ? S->SnapFoundationStart(Hit) : Hit;
		Placement = FPlacementCheck();
		Placement.Position = Start;
		Placement.bValid = bInReachToPlace;
		Placement.Reason = bInReachToPlace ? TEXT("foundation start / 6 m panel grid; B toggles free spans") : TEXT("too far - walk closer, or plan it from above (O)");
		if (bReady && Keys.Pressed(EKeys::LeftMouseButton) && bInReachToPlace)
		{
			RoadStart = Start;RoadHeightOffset=0;
			bRoadStarted = true;
		}
		if (bReady && (Keys.Pressed(EKeys::RightMouseButton) || Keys.Pressed(EKeys::X)))
			RemoveAt(Hit);
		return;
	}
	RoadPlacement = bSnap ? S->CheckFoundationPanel(RoadStart,Hit,RoadHeightOffset) : S->CheckRoad(RoadStart,Hit+Hit.GetSafeNormal()*RoadHeightOffset,false);
	Placement = FPlacementCheck();
	Placement.Position = RoadPlacement.Road.End;
	Placement.bValid = RoadPlacement.bValid;
	Placement.Reason = TEXT("foundation ") + RoadPlacement.Reason;
	if(bSnap)Placement.Reason+=FString::Printf(TEXT(" / height %+.2f m / R or wheel adjust, Shift R lower"),RoadHeightOffset);
	if (Placement.bValid && !P->Suit.bGodMode)
	{
		if (Construction::CanPay(P->Inventory, RoadPlacement.Cost))
			Placement.Reason += TEXT(" - costs ") + Construction::Describe(RoadPlacement.Cost);
		else
		{
			Placement.bValid = false;
			Placement.Reason = TEXT("foundation needs ") + Construction::Describe(RoadPlacement.Cost, &P->Inventory);
		}
	}
	FRoadCheck Shown = RoadPlacement;
	Shown.bValid = Placement.bValid;
	S->ShowRoadPreview(Shown);
	if (!bReady)
		return;
	if (Keys.Pressed(EKeys::RightMouseButton) || Keys.Pressed(EKeys::X))
	{
		bRoadStarted = false;
		S->HideRoadPreview();
		P->Toast(TEXT("Foundation cancelled"));
		return;
	}
	if(Keys.Pressed(EKeys::LeftMouseButton))CommitRoad();
}

bool UAstronautBuildTool::CommitRoad()
{
	auto* P=Pawn();FString Why=Placement.Reason;
	if(bBuildMode&&bRoadMode&&bRoadStarted&&Placement.bValid)
	{
		if(const auto Id=P->GetPlanet()->GetStructures()->PlaceRoadPaid(RoadPlacement,P->Inventory,P->Suit.bGodMode,Why))
		{
			P->Toast(FString::Printf(TEXT("Built foundation #%u / %s"),Id,*Construction::Describe(RoadPlacement.Cost)),FLinearColor(.6f,1.f,.6f));
			RoadStart=RoadPlacement.Road.End;return true;
		}
	}
	P->Toast(TEXT("Can't build: ")+Why,FLinearColor(1.f,.5f,.3f));return false;
}

void UAstronautBuildTool::UpdateHauler(const FPlayerKeys &Keys, const FVector3d &Hit, bool bInReachToPlace)
{
	AAstronautPawn *P = Pawn();
	AStructuresActor *S = P->Planet->GetStructures();
	const bool bPlanning = P->Mode == EViewMode::Planning;
	const bool bReady = !(P->IsLoading() || P->bAutomated || P->bToolClickConsumed || (!bPlanning && Keys.CursorShown()));
	const FStructure *Under = S->GetSet().At(Hit);
	const bool bStop = Under != nullptr && FFactory::HasNode(Under->Type);
	Placement = FPlacementCheck();
	Placement.Position = Hit;
	// Aiming at an existing hauler (before a source is picked) offers to reassign it.
	const uint32 AimedHauler = (HaulerSource == 0 && ReassignId == 0) ? S->HaulerAt(Hit) : 0;
	if (AimedHauler != 0)
	{
		Placement.bValid = bInReachToPlace;
		Placement.Reason = bInReachToPlace ? FString::Printf(TEXT("LMB: give cargo bot #%u a new loop (it keeps its cargo)"), AimedHauler)
										   : TEXT("too far - walk closer, or plan it from above (O)");
	}
	else if (HaulerSource == 0)
	{
		Placement.bValid = bStop && bInReachToPlace;
		Placement.Reason = !bStop ? (ReassignId != 0 ? FString::Printf(TEXT("cargo bot #%u: aim at where it should load (RMB cancels)"), ReassignId)
												   : FString(TEXT("cargo bot: aim at the depot or machine to load at")))
					   : !bInReachToPlace ? TEXT("too far - walk closer, or plan it from above (O)")
										  : FString::Printf(TEXT("cargo bot loads at %s #%u"), FStructureSet::NameOf(Under->Type), Under->Id);
	}
	else
	{
		FString Why;
		Placement.bValid = bStop && S->CheckHauler(HaulerSource, Under->Id, Why);
		Placement.Reason = !bStop ? TEXT("cargo bot: aim at where to unload (RMB cancels)") : !Placement.bValid ? TEXT("cargo bot: ") + Why
			: FString::Printf(TEXT("cargo bot unloads at %s #%u"), FStructureSet::NameOf(Under->Type), Under->Id);
		if (Placement.bValid && !P->Suit.bGodMode && ReassignId == 0)
		{
			if (Construction::CanPay(P->Inventory, FHaulerSet::Cost()))
				Placement.Reason += TEXT(" - costs ") + Construction::Describe(FHaulerSet::Cost());
			else
			{
				Placement.bValid = false;
				Placement.Reason = TEXT("cargo bot needs ") + Construction::Describe(FHaulerSet::Cost(), &P->Inventory);
			}
		}
	}
	if (!bReady)
		return;
	if (Keys.Pressed(EKeys::RightMouseButton) || Keys.Pressed(EKeys::X))
	{
		if (HaulerSource != 0 || ReassignId != 0)
		{
			HaulerSource = 0;
			ReassignId = 0;
			P->Toast(TEXT("Cargo bot cancelled"));
		}
		else
			RemoveAt(Hit);
		return;
	}
	if (!Keys.Pressed(EKeys::LeftMouseButton))
		return;
	if (!Placement.bValid)
	{
		P->Toast(FString::Printf(TEXT("Can't: %s"), *Placement.Reason), FLinearColor(1.f, 0.5f, 0.3f));
		return;
	}
	if (AimedHauler != 0)
	{
		ReassignId = AimedHauler;
		P->Toast(FString::Printf(TEXT("Cargo bot #%u: LMB where it should load, then where to unload"), AimedHauler), FLinearColor(0.85f, 0.75f, 0.4f));
		return;
	}
	if (HaulerSource == 0)
	{
		HaulerSource = Under->Id;
		P->Toast(FString::Printf(TEXT("Loads at %s #%u - now LMB where to unload"), FStructureSet::NameOf(Under->Type), Under->Id), FLinearColor(0.85f, 0.75f, 0.4f));
		return;
	}
	FString Why;
	if (ReassignId != 0)
	{
		if (S->ReassignHauler(ReassignId, HaulerSource, Under->Id, Why))
			P->Toast(FString::Printf(TEXT("Cargo bot #%u now runs %s #%u -> %s #%u"), ReassignId, FStructureSet::NameOf(S->GetSet().Find(HaulerSource)->Type),
									 HaulerSource, FStructureSet::NameOf(Under->Type), Under->Id),
					 FLinearColor(0.6f, 1.f, 0.6f));
		else
			P->Toast(FString::Printf(TEXT("Can't reassign cargo bot #%u: %s"), ReassignId, *Why), FLinearColor(1.f, 0.5f, 0.3f));
		HaulerSource = 0;
		ReassignId = 0;
		return;
	}
	const FBuildCost Cost = P->Suit.bGodMode ? FBuildCost() : FHaulerSet::Cost();
	if (const uint32 Id = S->PlaceHaulerPaid(HaulerSource, Under->Id, P->Inventory, P->Suit.bGodMode, Why))
		P->Toast(FString::Printf(TEXT("Cargo bot #%u: %s #%u -> %s #%u, for %s"), Id, FStructureSet::NameOf(S->GetSet().Find(HaulerSource)->Type), HaulerSource,
								 FStructureSet::NameOf(Under->Type), Under->Id, *Construction::Describe(Cost)),
				 FLinearColor(0.6f, 1.f, 0.6f));
	else
		P->Toast(FString::Printf(TEXT("Can't build the cargo bot: %s"), *Why), FLinearColor(1.f, 0.5f, 0.3f));
	HaulerSource = 0;
	ReassignId = 0;
}

void UAstronautBuildTool::UpdateInspect(const FVector3d &Hit, bool bHit)
{
	AAstronautPawn *P = Pawn();
	Inspect.Reset();
	Hovered = AimedBot = 0;
	if (!bHit || (P->Mode != EViewMode::Planning && !bBuildMode))
		return;
	const FPlanetTerrain &T = P->Terrain->GetTerrain();
	const FTerrainEdits *Edits = P->Terrain->GetEdits();
	const double R = T.Field.GetRadius();
	const FVector3d Up = Hit.GetSafeNormal();
	const FVector3d N = T.Normal(Hit, Edits, 0.5);
	double Original = 0;
	T.SurfaceAt(Hit, &Original);
	const double Depth = (R + Original) - Hit.Length();
	const FGeoSample Rock = T.RockAt(Hit - N * 0.3, Edits);

	AStructuresActor *Structures = P->Planet->GetStructures();
	if (const uint32 Hauler = Structures->HaulerAt(Hit))
	{
		AimedBot = Hauler;
		Inspect.Append(Structures->GetHaulers().Describe(Hauler, Structures->GetSet()));
	}
	if (const FStructure *S = Structures->GetSet().At(Hit))
	{
		Hovered = S->Id;
		Inspect.Add(FString::Printf(TEXT("%s #%u  (body %d)"), FStructureSet::NameOf(S->Type), S->Id, S->BodyId));
		if (S->Type == EStructureType::Beacon)
			Inspect.Add(S->Name + TEXT("  (select, then N to rename)"));
		Inspect.Append(Structures->GetFactory().Describe(S->Id, Structures->GetSet()));
	}
	Inspect.Add(FString::Printf(TEXT("%s, hardness x%.1f"), FPlanetField::MaterialName(Rock.Material), Rock.Hardness));
	if (Hovered == 0)
		if (const FRoad *Road = Structures->GetRoads().At(Hit))
			Inspect.Add(FString::Printf(TEXT("Foundation #%u: %.0f m, grade %+.0f%%, %.0f m wide, %d lanes"), Road->Id, Road->Run(), Road->Grade() * 100,
										Road->Width, int32(Road->Lanes)));
	if (const FDeposit *D = T.Field.DepositAt(Hit - N * 1.0))
		Inspect.Add(D->Name);
	Inspect.Add(FString::Printf(TEXT("ground %+.1f m, slope %.0f deg"), Hit.Length() - R,
								FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(N.Dot(Up), -1.0, 1.0)))));
	if (Depth > 0.3)
		Inspect.Add(FString::Printf(TEXT("cut %.1f m below the original ground"), Depth));
	else if (Depth < -0.3)
		Inspect.Add(FString::Printf(TEXT("built %.1f m above the original ground"), -Depth));
	Inspect.Add(FString::Printf(TEXT("%.0f m from the astronaut"), FVector3d::Dist(Hit, P->State.Position)));
}

void UAstronautBuildTool::UpdateInteract(const FPlayerKeys &Keys)
{
	AAstronautPawn *P = Pawn();
	AStructuresActor *S = P->Planet->GetStructures();
	FFactory &Factory = S->GetFactory();
	FVector3d Hit;
	if (!S->GetSet().Trace(P->EyePosition(), P->ViewForward(), InteractReach, Hit))
		return;
	const FStructure *Target = S->GetSet().At(Hit);
	if (Target == nullptr || Factory.Find(Target->Id) == nullptr)
		return;
	const bool bMachine = FFactory::IsMachine(Target->Type);
	Inspect.Add(FString::Printf(TEXT("%s #%u"), FStructureSet::NameOf(Target->Type), Target->Id));
	Inspect.Append(Factory.Describe(Target->Id, S->GetSet()));
	Inspect.Add(bMachine ? TEXT("E load ore from pockets   Shift+E take output") : TEXT("E unload pockets   Shift+E take everything"));
	if (P->bAutomated || P->IsLoading() || Keys.CursorShown() || !Keys.Pressed(EKeys::E))
		return;
	FInventory &Inventory = P->Inventory;
	// Hand delivery: what the astronaut carries is physically here, so it may go in.
	int32 Moved = 0;
	TArray<EItemType> Kinds;
	if (Keys.Shift())
	{
		const FFactoryNode *N = Factory.Find(Target->Id);
		(bMachine ? N->Output : N->Input).Contents().GetKeys(Kinds);
		for (EItemType Item : Kinds)
			Moved += Factory.Collect(Target->Id, Inventory, Item, MAX_int32);
		P->Toast(Moved > 0 ? FString::Printf(TEXT("Took %d items"), Moved) : FString(Inventory.IsFull() ? TEXT("Pockets full") : TEXT("Nothing to take")),
				 Moved > 0 ? FLinearColor(0.6f, 1.f, 0.6f) : FLinearColor(1.f, 0.8f, 0.5f));
	}
	else
	{
		Inventory.Contents().GetKeys(Kinds);
		for (EItemType Item : Kinds)
			Moved += Factory.Deliver(Inventory, Target->Id, Item, MAX_int32);
		P->Toast(Moved > 0 ? FString::Printf(TEXT("Delivered %d items"), Moved)
						   : FString(bMachine ? TEXT("Nothing it can use (or its input is full)") : TEXT("Nothing to unload (or the depot is full)")),
				 Moved > 0 ? FLinearColor(0.6f, 1.f, 0.6f) : FLinearColor(1.f, 0.8f, 0.5f));
	}
}

void UAstronautBuildTool::RenameBeacon()
{
	AAstronautPawn *P = Pawn();
	const uint32 Id = Selected != 0 ? Selected : Hovered;
	const FStructure *S = P->Planet->GetStructures()->GetSet().Find(Id);
	if (S == nullptr || S->Type != EStructureType::Beacon)
	{
		P->Toast(TEXT("Select a survey beacon in planning view, then press N"));
		return;
	}
	if (GEngine == nullptr || GEngine->GameViewport == nullptr)
		return;
	TSharedPtr<SEditableTextBox> Entry;
	TWeakObjectPtr<UAstronautBuildTool> Self(this);
	const auto FinishNaming = [Self, Id](const FText &Text, ETextCommit::Type Commit) {
		UAstronautBuildTool *Tool = Self.Get();
		if (Tool == nullptr || !Tool->RenameOverlay.IsValid())
			return;
		AAstronautPawn *Owner = Tool->Pawn();
		if (Commit == ETextCommit::OnEnter)
			Owner->Planet->GetStructures()->GetSet().RenameBeacon(Id, Text.ToString());
		const TSharedPtr<SWidget> Overlay = MoveTemp(Tool->RenameOverlay);
		if (GEngine && GEngine->GameViewport)
			GEngine->GameViewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
		if (APlayerController *PC = Cast<APlayerController>(Owner->GetController()))
		{
			PC->bShowMouseCursor = Owner->Mode == EViewMode::Planning;
			if (PC->bShowMouseCursor)
			{
				FInputModeGameAndUI Input;
				Input.SetHideCursorDuringCapture(false);
				PC->SetInputMode(Input);
			}
			else
				PC->SetInputMode(FInputModeGameOnly());
		}
	};
	Entry = SNew(SEditableTextBox)
				.Text(FText::FromString(S->Name))
				.SelectAllTextWhenFocused(true)
				.ClearKeyboardFocusOnCommit(false) // FinishNaming restores focus; do not clear it afterward.
				.OnTextCommitted_Lambda(FinishNaming)
				.OnKeyDownHandler_Lambda([FinishNaming](const FGeometry &, const FKeyEvent &Key) {
					if (Key.GetKey() == EKeys::Escape)
					{
						FinishNaming(FText::GetEmpty(), ETextCommit::OnCleared);
						return FReply::Handled();
					}
					return FReply::Unhandled();
				});
	// clang-format off
	const TSharedRef<SVerticalBox> Fields = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
		[ SNew(STextBlock).Text(FText::FromString(TEXT("Beacon name (Enter to save, Escape to cancel)"))) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Entry.ToSharedRef() ];
	RenameOverlay = SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[ SNew(SBox).WidthOverride(440)
			[ SNew(SBorder).Padding(20) [ Fields ] ]
		];
	// clang-format on

	GEngine->GameViewport->AddViewportWidgetContent(RenameOverlay.ToSharedRef(), 100);
	if (APlayerController *PC = Cast<APlayerController>(P->GetController()))
	{
		FInputModeUIOnly Input;
		Input.SetWidgetToFocus(Entry);
		PC->SetInputMode(Input);
		PC->bShowMouseCursor = true;
	}
	FSlateApplication::Get().SetKeyboardFocus(Entry);
}

void UAstronautBuildTool::CloseRename()
{
	if (RenameOverlay.IsValid() && GEngine && GEngine->GameViewport)
		GEngine->GameViewport->RemoveViewportWidgetContent(RenameOverlay.ToSharedRef());
	RenameOverlay.Reset();
}
