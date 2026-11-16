#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Game/Structures.h"
#include "BuildTool.generated.h"

class AAstronautPawn;
class SWidget;
struct FPlayerKeys;

/**
 * Construction and structure interaction: build mode (type, rotation, snapping, the placement
 * preview, LMB place, RMB / X remove), inspect lines, selection in the planning view, hand
 * delivery to depots and machines (E / Shift+E), and the beacon naming dialog.
 */
UCLASS()
class STELLAR_API UAstronautBuildTool : public UActorComponent
{
	GENERATED_BODY()

public:
	UAstronautBuildTool();

	// ---- state the HUD reads (through the pawn) ----
	bool bBuildMode = false;
	bool bSnap = true;
	EStructureType BuildType = EStructureType::FoundationPad;
	FPlacementCheck Placement;
	bool bPlacementTarget = false;
	uint32 Selected = 0;
	uint32 SelectedBot = 0, AimedBot = 0;
	/** What is under the planning cursor (or the crosshair, when inspecting), line by line. */
	TArray<FString> Inspect;
	/** Road mode (key 5): click the start, then the end; segments chain on from the last end. */
	bool bRoadMode = false;
	bool bFloorMode=false,bFloorStarted=false;
	FVector3d FloorStart=FVector3d::ZeroVector;
	FFloorCheck FloorPlacement;
	bool bRoadStarted = false;
	/** Optional planning-only route/held-zone overlay. */
	bool bNetworkOverlay = false;
	double RoadHeightOffset=0;
	FVector3d RoadStart = FVector3d::ZeroVector;
	FRoadCheck RoadPlacement;
	/** Hauler mode (key 6): click the structure to load at, then the one to unload at. */
	bool bHaulerMode = false;
	uint32 HaulerSource = 0;
	/** Hauler mode: LMB on an existing hauler picks it for a new loop (then source, then target). */
	uint32 ReassignId = 0;

	/** The naming dialog is open (input goes to it). */
	bool IsRenaming() const { return RenameOverlay.IsValid(); }

	// ---- keys ----
	bool CommitFloor();
	bool CommitRoad();
	void ToggleBuildMode();
	/** 1-4 choose the type, 5 roads, R / Shift+R rotate (build mode, without Ctrl). */
	void HandleBuildKeys(const FPlayerKeys &Keys, bool bShift);
	void ToggleSnap();
	/** Wheel while drawing a span adjusts height; otherwise rotates the structure. */
	void ScrollRotate(int32 Wheel) {if(bRoadMode&&bRoadStarted)RoadHeightOffset=FMath::Clamp(RoadHeightOffset+Wheel*.25,-6.,6.);else BuildYawDeg+=Wheel*15;}

	// ---- per frame ----
	/** Inspect lines and the hovered structure for what the view hits (planning view or build mode). */
	void UpdateInspect(const FVector3d &Hit, bool bHit);
	/** Walking: the depot or machine in front of the astronaut, and E / Shift+E to deliver or collect. */
	void UpdateInteract(const FPlayerKeys &Keys);
	/** Build mode: preview at the hit, place and remove. bInReachToPlace: whether the hit is close enough. */
	void UpdateBuild(const FPlayerKeys &Keys, const FVector3d &Hit, bool bHit, bool bInReachToPlace);
	/** Not building: no preview. */
	void HidePreview();
	/** Planning view LMB: select what is hovered. */
	void SelectHovered();
	/** Clear the selection (changing views). */
	void ClearSelection();

	/** N: rename the selected or hovered survey beacon in a small dialog. */
	void RenameBeacon();
	/** Close the dialog without saving (ending play). */
	void CloseRename();

private:
	AAstronautPawn *Pawn() const;
	/** Road mode's part of UpdateBuild. */
	void UpdateRoad(const FPlayerKeys &Keys, const FVector3d &Hit, bool bInReachToPlace);
	void UpdateFloor(const FPlayerKeys& Keys,const FVector3d& Hit,bool InReach);
	FVector3d LastFloorAim=FVector3d(1e30);
	uint32 FloorRoadRevision=MAX_uint32,FloorStructureRevision=MAX_uint32,FloorTerrainVersion=MAX_uint32;
	double NextFloorPreviewAt=0;
	/** Hauler mode's part of UpdateBuild. */
	void UpdateHauler(const FPlayerKeys &Keys, const FVector3d &Hit, bool bInReachToPlace);
	/** RMB / X: remove the hauler near the hit, else the hovered structure, else the road under the hit, with its refund. */
	void RemoveAt(const FVector3d &Hit);

	double BuildYawDeg = 0;
	uint32 Hovered = 0;
	TSharedPtr<SWidget> RenameOverlay;
};
