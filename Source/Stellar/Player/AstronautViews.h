#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AstronautViews.generated.h"

class AAstronautPawn;
struct FPlayerKeys;

/**
 * The astronaut's two detached views: the development free camera (fast travel) and the
 * overhead planning view (milestone 0b). Holds their state and moves them; the pawn decides
 * which view is active and places the camera.
 */
UCLASS()
class STELLAR_API UAstronautViews : public UActorComponent
{
	GENERATED_BODY()

public:
	UAstronautViews();

	// ---- free camera ----
	FVector3d FreeCamPosition = FVector3d::ZeroVector;
	/** Wheel multiplier on the altitude-scaled speed. */
	double FreeCamBoost = 1;
	double LastFreeCamSpeed = 0;

	// ---- planning view ----
	FVector3d PlanFocus = FVector3d::ZeroVector;
	FVector3d PlanHeading = FVector3d(1, 0, 0);
	double PlanDistance = 45;
	double PlanPitch = -0.95;

	/** Where the planning eye is: back along the heading and up, from the focus. */
	FVector3d PlanningEye() const;

	/** Entering the planning view: focus on the ground under the astronaut, looking its way. */
	void BeginPlanning(const FVector3d &Standing, const FVector3d &Heading);

	/** Fly the free camera for one frame (input unless automated); keeps it above the ground. */
	void UpdateFreeCam(const FPlayerKeys &Keys, double Dt);
	/** Pan, turn and pitch the planning view for one frame; keeps focus and eye clear of rock. */
	void UpdatePlanning(const FPlayerKeys &Keys, double Dt);

	/** Wheel in the free camera: speed boost. */
	void ScrollBoost(int32 Wheel);
	/** Wheel in the planning view: zoom. */
	void ScrollZoom(int32 Wheel);

private:
	AAstronautPawn *Pawn() const;
};
