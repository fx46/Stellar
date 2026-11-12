#include "Player/AstronautViews.h"
#include "Player/AstronautPawn.h"
#include "Player/PlayerFrame.h"
#include "Player/PlayerKeys.h"
#include "Terrain/PlanetTerrainActor.h"

using PlayerFrame::Orthonormal;
using PlayerFrame::RotateAbout;

UAstronautViews::UAstronautViews()
{
	PrimaryComponentTick.bCanEverTick = false; // driven by the pawn, in its order
}

AAstronautPawn *UAstronautViews::Pawn() const
{
	return CastChecked<AAstronautPawn>(GetOwner());
}

FVector3d UAstronautViews::PlanningEye() const
{
	const FVector3d Up = PlanFocus.GetSafeNormal();
	return PlanFocus + Up * (PlanDistance * FMath::Sin(-PlanPitch)) - PlanHeading * (PlanDistance * FMath::Cos(PlanPitch));
}

void UAstronautViews::BeginPlanning(const FVector3d &Standing, const FVector3d &Heading)
{
	const APlanetTerrainActor *Terrain = Pawn()->Terrain;
	FVector3d Ground;
	const FVector3d Up = Standing.GetSafeNormal();
	PlanFocus = Terrain->GetTerrain().Trace(Standing + Up * 2.0, -Up, 50.0, Terrain->GetEdits(), Ground) ? Ground : Standing;
	PlanHeading = Orthonormal(Heading, PlanFocus.GetSafeNormal(), Heading);
	PlanDistance = 45;
	PlanPitch = FMath::DegreesToRadians(-55.0);
}

void UAstronautViews::UpdateFreeCam(const FPlayerKeys &Keys, double Dt)
{
	AAstronautPawn *P = Pawn();
	const FPlanetTerrain &T = P->Terrain->GetTerrain();
	P->Altitude = FMath::Max(0.0, T.Density(FreeCamPosition, P->Terrain->GetEdits()));
	if (!P->bAutomated)
	{
		const double Speed = FMath::Clamp(P->Altitude, 4.0, 300000.0) * (Keys.Boost() ? 6.0 : 1.0) * FreeCamBoost;
		LastFreeCamSpeed = Speed;
		const FVector3d V = P->ViewForward() * Keys.Axis(EKeys::W, EKeys::S) + P->ViewRight() * Keys.Axis(EKeys::D, EKeys::A) +
							P->CamUp * ((Keys.Down(EKeys::SpaceBar) ? 1.0 : 0.0) - (Keys.Descend() ? 1.0 : 0.0));
		if (V.SizeSquared() > 1e-8)
			FreeCamPosition += V.GetSafeNormal() * Speed * Dt;
	}
	// Never below the ground.
	const double D = T.Density(FreeCamPosition, P->Terrain->GetEdits());
	if (D < 0.5)
		FreeCamPosition += FreeCamPosition.GetSafeNormal() * (0.5 - D);
}

void UAstronautViews::UpdatePlanning(const FPlayerKeys &Keys, double Dt)
{
	AAstronautPawn *P = Pawn();
	const FPlanetTerrain &T = P->Terrain->GetTerrain();
	const FTerrainEdits *Edits = P->Terrain->GetEdits();
	FVector3d Up = PlanFocus.GetSafeNormal();
	if (!P->bAutomated)
	{
		// Pan across the ground, faster the higher the view; Q/E and a middle-button drag turn it.
		const FVector3d Right = Up.Cross(PlanHeading).GetSafeNormal();
		const FVector3d Pan = PlanHeading * Keys.Axis(EKeys::W, EKeys::S) + Right * Keys.Axis(EKeys::D, EKeys::A);
		if (Pan.SizeSquared() > 1e-8)
			PlanFocus += Pan.GetSafeNormal() * PlanDistance * (Keys.Boost() ? 3.0 : 1.0) * Dt;
		double Turn = Keys.Axis(EKeys::E, EKeys::Q) * 1.2 * Dt;
		if (Keys.Down(EKeys::MiddleMouseButton))
		{
			const FVector2D Mouse = Keys.MouseDelta();
			Turn += FMath::DegreesToRadians(Mouse.X * 2.0);
			PlanPitch = FMath::Clamp(PlanPitch + FMath::DegreesToRadians(Mouse.Y * 2.0), FMath::DegreesToRadians(-88.0), FMath::DegreesToRadians(-12.0));
		}
		PlanHeading = Orthonormal(RotateAbout(PlanHeading, Up, Turn), Up, PlanHeading);
	}
	// Keep the focus on the ground (a cave roof counts, as seen from above).
	Up = PlanFocus.GetSafeNormal();
	FVector3d Ground;
	if (T.Trace(PlanFocus + Up * 400.0, -Up, 1200.0, Edits, Ground))
		PlanFocus = Ground;
	PlanHeading = Orthonormal(PlanHeading, Up, PlanHeading);
	// And the eye above it.
	const FVector3d Eye = PlanningEye();
	const double D = T.Density(Eye, Edits);
	if (D < 2.0)
		PlanDistance = FMath::Min(20000.0, PlanDistance + (2.0 - D) * 1.5);
	P->Altitude = FMath::Max(0.0, D);
}

void UAstronautViews::ScrollBoost(int32 Wheel)
{
	FreeCamBoost = FMath::Clamp(FreeCamBoost * (Wheel > 0 ? 1.25 : 0.8), 0.05, 50.0);
}

void UAstronautViews::ScrollZoom(int32 Wheel)
{
	PlanDistance = FMath::Clamp(PlanDistance * (Wheel > 0 ? 0.85 : 1.0 / 0.85), 8.0, 20000.0);
}
