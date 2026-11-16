#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Player/CharacterMotion.h"
#include "Player/AstronautViews.h"
#include "Player/SculptTool.h"
#include "Player/BuildTool.h"
#include "Player/AstronautSaves.h"
#include "Player/ExcavationTool.h"
#include "Player/RobotProgramTool.h"
#include "Game/Items.h"
#include "Game/WorldSave.h"
#include "Game/Structures.h"
#include "Terrain/PlanetField.h"
#include "AstronautPawn.generated.h"

class UCameraComponent;
class USpotLightComponent;
class UProceduralMeshComponent;
class APlanetTerrainActor;
class AStellarWorld;
struct FPlayerKeys;

/** A short message on the HUD ("+3 Iron Ore", "Saved"). */
struct FHudToast
{
	FString Text;
	double Until = 0;
	FLinearColor Color = FLinearColor::White;
};

/** How the player sees the world. */
enum class EViewMode : uint8
{
	/** First person, walking and flying. */
	Walk,
	/** Development free camera: fast travel. */
	FreeCam,
	/** Overhead planning view (milestone 0b): pan, zoom, inspect, select and place. */
	Planning,
};

/**
 * The player: a first-person astronaut on the planet (port of the Godot PlayerController's
 * walking, jetpack and terrain-tool parts), plus the milestone 0b planning view and structure
 * placement. Motion runs against the density field in the planet frame at a fixed 120 Hz and
 * keeps running in every view, so switching views never pauses the simulation.
 *
 * The pawn owns the body (motion, suit, pockets), the view mode and camera, and the order of a
 * frame. Its parts, each driven from Tick in a fixed order:
 * - UAstronautViews: the free camera and the planning view,
 * - UAstronautSculptTool: the terrain brush and grading,
 * - UAstronautBuildTool: build mode, inspection, selection, hand delivery, beacon names,
 * - UAstronautSaves: saving and loading.
 * Key bindings live in AstronautInput.cpp and read keys through FPlayerKeys (no input assets);
 * see the README's controls.
 */
UCLASS()
class STELLAR_API AAstronautPawn : public APawn
{
	GENERATED_BODY()

	friend class UAstronautViews;
	friend class UAstronautSculptTool;
	friend class UAstronautBuildTool;
	friend class UAstronautSaves;
	friend class UAstronautExcavationTool;
	friend class URobotProgramTool;

  public:
	AAstronautPawn();

	virtual void Tick(float DeltaSeconds) override;

	/** How far a structure can be placed from the astronaut in the walking view. */
	static constexpr double BuildReach = 16.0;

	// ---- state the HUD reads ----
	const FCharacterState &GetMotionState() const { return State; }
	const FSuit &GetSuit() const { return Suit; }
	const FInventory &GetInventory() const { return Inventory; }
	const TArray<FHudToast> &GetToasts() const { return Toasts; }
	EViewMode GetViewMode() const { return Mode; }
	bool IsFreeCam() const { return Mode == EViewMode::FreeCam; }
	bool IsFlying() const { return bFlightActive; }
	bool ShowHints() const { return bShowHints; }
	bool ShowPerf() const { return bShowPerf; }
	double AltitudeAboveGround() const { return Altitude; }
	double GroundSpeed() const { return State.Velocity.Length(); }
	double FreeCamSpeed() const { return Views->LastFreeCamSpeed; }
	double DistanceFromSite() const;
	double BrushPace() const { return Sculpt->Pace(); }
	double BrushRadius() const { return Sculpt->Radius(); }
	double BiteProgress() const { return Sculpt->Progress(); }
	bool IsBrushAimed() const { return Sculpt->IsAimed(); }
	bool IsBrushInReach() const { return Sculpt->IsInReach(); }
	const FGeoSample &AimedRock() const { return Sculpt->AimedRock(); }
	const FString &ToolStatus() const { return Sculpt->GetStatus(); }
	const URobotProgramTool* GetRobotProgram() const { return RobotProgram; }
	uint32 GetSelectedBot() const { return Build->SelectedBot; }
	const UAstronautExcavationTool* GetCutTool() const { return Excavation; }
	bool IsBuildMode() const { return Build->bBuildMode; }
	bool IsSnapping() const { return Build->bSnap; }
	EStructureType GetBuildType() const { return Build->BuildType; }
	/** Build mode is laying road segments (key 5) rather than placing structures. */
	bool IsRoadMode() const { return Build->bRoadMode; }
	bool IsFloorMode() const {return Build->bFloorMode;}
	bool ShowNetworkOverlay() const { return Build->bNetworkOverlay; }
	/** Build mode is assigning a hauler (key 6): pick where it loads, then where it unloads. */
	bool IsHaulerMode() const { return Build->bHaulerMode; }
	const FPlacementCheck &GetPlacement() const { return Build->Placement; }
	bool HasPlacementTarget() const { return Build->bPlacementTarget; }
	/** What is under the planning cursor (or the crosshair, when inspecting), line by line. */
	const TArray<FString> &GetInspect() const { return Build->Inspect; }
	uint32 GetSelected() const { return Build->Selected; }
	bool IsLampOn() const { return bLamp; }
	void SetLampOn(bool bOn);
	APlanetTerrainActor *GetTerrain() const { return Terrain; }
	AStellarWorld *GetPlanet() const { return Planet; }

	// ---- director: what the automated trial and screenshot tours drive ----
	/** Hand control to automation (no mouse look or keys) or back. */
	void SetAutomated(bool bOn);
	/** The astronaut standing at a ground point, facing Forward, the camera pitched. */
	void DirectWalk(const FVector3d &Ground, const FVector3d &Forward, double PitchDeg);
	/** The free camera at Eye, looking at Target. */
	void DirectFreeCam(const FVector3d &Eye, const FVector3d &Target);
	/** The planning view around Focus. */
	void DirectPlanning(const FVector3d &Focus, double Distance, double PitchDeg, const FVector3d &Heading);
	/** Leave the free camera or planning view, dropping the astronaut to the ground below the view. */
	void DirectReturn();
	/** Dig where the view points (one god-mode bite); false if the terrain is busy or nothing is aimed. */
	bool DirectBite(double Radius, double Depth);
	/** Hand delivery, as E does at a depot: up to Amount of Item from the pockets into Target; returns how many moved. */
	int32 DirectDeliver(uint32 Target, EItemType Item, int32 Amount);
	bool SaveTo(const FString &Path, FString &OutError) { return Saves->SaveTo(Path, OutError); }
	bool LoadFrom(const FString &Path, FString &OutError) { return Saves->LoadFrom(Path, OutError); }
	bool BeginSaveTo(const FString &Path) { return Saves->BeginSaveTo(Path); }
	bool BeginLoadFrom(const FString &Path) { return Saves->BeginLoadFrom(Path); }
	bool LastSaveLoadSucceeded() const { return Saves->LastSucceeded(); }
	bool IsSaveLoadPending() const { return Saves->IsPending(); }
	FVector3d EyePosition() const;
	void SetCleanCapture(bool bOn) { bCleanCapture=bOn; }
	FVector3d ViewForward() const;

  protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

  private:
	bool bCleanCapture=false;
	void PlaceAtSite();
	/** Key bindings (AstronautInput.cpp). */
	void HandleInput(const FPlayerKeys &Keys, float Dt);
	void StepMotion(const FPlayerKeys &Keys, double Dt, bool bInput);
	/** Aim from the active view, then hand the hit to the build tool or the sculpt tool. */
	void UpdateTools(const FPlayerKeys &Keys, double Dt);
	void UpdateCamera(double Dt);
	void Toast(const FString &Text, const FLinearColor &Color = FLinearColor::White);
	void DropToGround();
	void SetMode(EViewMode NewMode, APlayerController *PC, bool bFastTravel = true);
	void PayOut(const struct FEditResult &R);
	bool SubmitEdit(const struct FEditOp &Op, bool bPayPower);
	double WorldDensity(const FVector3d &P) const;
	FVector3d WorldNormal(const FVector3d &P) const;
	FVector3d ViewRight() const;
	/** An asynchronous load is in flight: input and tools are held. */
	bool IsLoading() const { return Saves->IsLoading(); }

	/** Everything a save records about the player and the world. */
	FWorldSaveData CaptureSave() const;
	/** Replace the world and the player with a loaded save. */
	void ApplyLoaded(FWorldSaveData &Data);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpotLightComponent> Lamp;

	/** The sculpt brush's contour on the ground (drawn by the sculpt tool). */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Cursor;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAstronautViews> Views;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAstronautSculptTool> Sculpt;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAstronautBuildTool> Build;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAstronautSaves> Saves;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAstronautExcavationTool> Excavation;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<URobotProgramTool> RobotProgram;

	UPROPERTY(Transient)
	TObjectPtr<APlanetTerrainActor> Terrain;

	UPROPERTY(Transient)
	TObjectPtr<AStellarWorld> Planet;

	FCharacterState State;
	FJumpJetInput JumpJet;
	FSuit Suit;
	FInventory Inventory = FInventory(400);
	FMiningCredit Credit;

	EViewMode Mode = EViewMode::Walk;
	bool bAutomated = false;

	/** Camera frame: smoothed up, a heading in its tangent plane, and pitch (radians). */
	FVector3d CamUp = FVector3d(0, 0, 1);
	FVector3d Heading = FVector3d(1, 0, 0);
	double Pitch = 0;
	double EyeDip = 0;

	bool bFlightActive = false;
	double StepAccumulator = 0;
	double Altitude = 0;

	/** This frame's first tool click went to capturing the mouse (or a dialog is open). */
	bool bToolClickConsumed = false;
	bool bLamp = false;
	// Context controls remain in the footer; H expands the complete field guide.
	bool bShowHints = false;
	bool bShowPerf = false;
	bool bWireframe = false;
	TArray<FHudToast> Toasts;
	bool bPlaced = false;
};
