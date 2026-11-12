#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Terrain/PlanetField.h"
#include "SculptTool.generated.h"

class AAstronautPawn;
struct FPlayerKeys;

/**
 * The astronaut's terrain tool in the walking view: aim, pace and size, digging and building
 * bites (RMB / LMB), Ctrl+RMB grading to a level pad, and the brush contour drawn on the ground.
 * The bite itself is submitted through the pawn, which pays suit power and collects the spoil.
 */
UCLASS()
class STELLAR_API UAstronautSculptTool : public UActorComponent
{
	GENERATED_BODY()

public:
	UAstronautSculptTool();

	// ---- settings (saved) ----
	double PaceSetting = 1;
	double RadiusSetting = 2.5;

	// ---- what the HUD reads ----
	double Pace() const;
	double Radius() const;
	/** The current bite's charge, 0 to 1. */
	double Progress() const { return FMath::Clamp(DigWork, 0.0, 1.0); }
	bool IsAimed() const { return bAimed; }
	bool IsInReach() const { return bInReach; }
	const FGeoSample &AimedRock() const { return AimRock; }
	const FString &GetStatus() const { return Status; }

	/** Wheel: pace, or brush size with Shift. */
	void Scroll(int32 Wheel, bool bShift);

	/** One walking-view frame: aim at Hit, charge and submit bites, draw the contour. */
	void Update(const FPlayerKeys &Keys, const FVector3d &Hit, bool bHit, double Dt);

	/** Another view or build mode has the crosshair: no contour, no status. */
	void Idle();
	/** Terrain was replaced (a load): rebuild the contour next frame. */
	void InvalidateCursor() { CursorVersion = MAX_uint32; }

private:
	AAstronautPawn *Pawn() const;
	void DrawCursor(const FVector3d &Center, const FVector3d &Normal, double Radius, double Progress, bool bReady);
	void HideCursor();

	double DigWork = 0;
	bool bAimed = false;
	bool bInReach = false;
	FVector3d BrushNormal = FVector3d(0, 0, 1);
	FGeoSample AimRock;
	FString Status;
	/** Grading: the plane point fixed when Ctrl+RMB went down. */
	bool bGrading = false;
	FVector3d GradePoint = FVector3d::ZeroVector;

	// The contour's last geometry, rebuilt only when it moves.
	FVector3d CursorCenter = FVector3d::ZeroVector, CursorNormal = FVector3d::ZeroVector;
	double CursorRadius = -1, CursorWidth = -1;
	uint32 CursorVersion = MAX_uint32;
	FColor CursorColor = FColor::Transparent;
	int32 CursorSegments = -1;
	TArray<FVector> CursorVerts[2], CursorNormals[2];
	TArray<FColor> CursorColors[2];
	TArray<int32> CursorTriangles[2];
};
