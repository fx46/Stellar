// The astronaut's key bindings: every discrete key and the mouse look, read through FPlayerKeys
// and dispatched to the pawn and its parts. Continuous movement keys are read where they are used
// (StepMotion, the views). The README's controls list is the reference for what is bound here.

#include "Player/AstronautPawn.h"
#include "Player/PlayerFrame.h"
#include "Player/PlayerKeys.h"
#include "Game/StellarWorld.h"
#include "Game/ExcavationFrontier.h"
#include "Terrain/PlanetTerrainActor.h"
#include "GameFramework/PlayerController.h"

using PlayerFrame::Orthonormal;
using PlayerFrame::RotateAbout;

void AAstronautPawn::HandleInput(const FPlayerKeys &Keys, float Dt)
{
	APlayerController *PC = Keys.PC;
	const bool bCtrl = Keys.Ctrl();
	const bool bShift = Keys.Shift();

	// Look: yaw about the camera's up, pitch clamped short of straight up/down.
	if (Mode != EViewMode::Planning && !Keys.CursorShown())
	{
		const FVector2D Mouse = Keys.MouseDelta();
		const double Yaw = FMath::DegreesToRadians(Mouse.X * 2.5);
		Heading = Orthonormal(RotateAbout(Heading, CamUp, Yaw), CamUp, Heading);
		Pitch = FMath::Clamp(Pitch + FMath::DegreesToRadians(Mouse.Y * 2.5), -1.55, 1.55);
	}

	if (RobotProgram->IsEditing())
	{
		if (Keys.Pressed(EKeys::Escape) || Keys.Pressed(EKeys::RightMouseButton)) { RobotProgram->Cancel(); return; }
		if (Keys.Pressed(EKeys::O) || Keys.Pressed(EKeys::F) || Keys.Pressed(EKeys::T) || Keys.Pressed(EKeys::Home)) RobotProgram->Cancel();
		else
		{
			if (Keys.Pressed(EKeys::Up)) RobotProgram->SelectRow(-1);
			if (Keys.Pressed(EKeys::Down)) RobotProgram->SelectRow(1);
			if (Keys.Pressed(EKeys::Left)) RobotProgram->Adjust(-1);
			if (Keys.Pressed(EKeys::Right)) RobotProgram->Adjust(1);
			if (Keys.Pressed(EKeys::Enter)) RobotProgram->Apply();
			if (bCtrl && Keys.Pressed(EKeys::S)) Saves->SaveGame();
			if (bCtrl && Keys.Pressed(EKeys::L)) Saves->LoadGame();
			return;
		}
	}
	if (Keys.Pressed(EKeys::R) && !Build->bBuildMode && !Excavation->IsEditing()) { RobotProgram->Begin(); return; }
	if (Excavation->IsEditing())
	{
		if (Keys.Pressed(EKeys::Escape) || Keys.Pressed(EKeys::RightMouseButton) || Keys.Pressed(EKeys::J))
		{
			Excavation->Cancel();
			return;
		}
		if (Keys.Pressed(EKeys::O) || Keys.Pressed(EKeys::F) || Keys.Pressed(EKeys::T) || Keys.Pressed(EKeys::Home))
			Excavation->Cancel();
		else
		{
			if (Keys.Wheel()) Excavation->Scroll(Keys.Wheel());
			if (Keys.Pressed(EKeys::LeftMouseButton)) Excavation->Confirm();
			if (bCtrl && Keys.Pressed(EKeys::S)) Saves->SaveGame();
			if (bCtrl && Keys.Pressed(EKeys::L)) Saves->LoadGame();
			return;
		}
	}
	if (Keys.Pressed(EKeys::J)) { Excavation->Begin(); return; }

	if (Keys.Pressed(EKeys::Escape))
	{
		if (Mode == EViewMode::Planning)
			SetMode(EViewMode::Walk, PC);
		else
		{
			PC->bShowMouseCursor = !PC->bShowMouseCursor;
			if (PC->bShowMouseCursor)
				PC->SetInputMode(FInputModeGameAndUI());
			else
				PC->SetInputMode(FInputModeGameOnly());
		}
	}
	if (Mode != EViewMode::Planning && Keys.CursorShown() && Keys.Pressed(EKeys::LeftMouseButton))
	{
		// This click recaptures the mouse; it does not also dig or build.
		bToolClickConsumed = true;
		PC->bShowMouseCursor = false;
		PC->SetInputMode(FInputModeGameOnly());
	}

	if (Keys.Pressed(EKeys::O))
		SetMode(Mode == EViewMode::Planning ? EViewMode::Walk : EViewMode::Planning, PC);
	if (Keys.Pressed(EKeys::F))
	{
		SetMode(Mode == EViewMode::FreeCam ? EViewMode::Walk : EViewMode::FreeCam, PC);
		if (Mode == EViewMode::FreeCam)
			Toast(TEXT("Free camera: speed follows altitude, wheel boosts. F drops you to the ground below."));
	}
	if (Keys.Pressed(EKeys::K))
		if (auto* F = Planet->GetFrontier(); F && F->GetState().bPresent)
		{
			F->SetEnabled(!F->GetState().bEnabled);
			Toast(F->Status());
		}
	if (Keys.Pressed(EKeys::T))
		Build->ToggleBuildMode();
	if (Build->bBuildMode && !bCtrl)
		Build->HandleBuildKeys(Keys, bShift);
	if (Keys.Pressed(EKeys::G))
	{
		Suit.bGodMode = !Suit.bGodMode;
		Toast(Suit.bGodMode ? TEXT("God mode: infinite suit energy, uncapped pace, 120 m reach") : TEXT("God mode off"),
			  FLinearColor(1.f, 0.85f, 0.3f));
	}
	if (Keys.Pressed(EKeys::L) && !bCtrl)
		SetLampOn(!bLamp);

	// The light: [ and ] lower and raise it, with Shift they turn it around the horizon.
	const int32 SunStep = (Keys.Pressed(EKeys::RightBracket) ? 1 : 0) - (Keys.Pressed(EKeys::LeftBracket) ? 1 : 0);
	if (SunStep != 0)
	{
		if (bShift)
			Planet->SetSun(Planet->GetSunElevation(), Planet->GetSunAzimuth() + SunStep * 15.0);
		else
			Planet->SetSun(Planet->GetSunElevation() + SunStep * 3.0, Planet->GetSunAzimuth());
		Toast(FString::Printf(TEXT("Light %.0f deg up, %.0f deg around"), Planet->GetSunElevation(), Planet->GetSunAzimuth()));
	}
	if (Keys.Pressed(EKeys::H))
		bShowHints = !bShowHints;
	if (Mode==EViewMode::Planning && Keys.Pressed(EKeys::V))
	{ Build->bNetworkOverlay=!Build->bNetworkOverlay; Toast(Build->bNetworkOverlay?TEXT("Network overlay: cyan route / amber held zones"):TEXT("Network overlay off")); }
	if (Keys.Pressed(EKeys::P))
		bShowPerf = !bShowPerf;
	if (Keys.Pressed(EKeys::Home))
	{
		SetMode(EViewMode::Walk, PC);
		PlaceAtSite();
		Toast(TEXT("Back at the start site"));
	}

	if (!bCtrl && Keys.Pressed(EKeys::N))
		Build->RenameBeacon();
	if (Build->bBuildMode && Keys.Pressed(EKeys::B))
		Build->ToggleSnap();
	if (bCtrl && Keys.Pressed(EKeys::S))
		Saves->SaveGame();
	if (bCtrl && Keys.Pressed(EKeys::L))
		Saves->LoadGame();
	if (bCtrl && Keys.Pressed(EKeys::One))
	{
		bWireframe = !bWireframe;
		PC->ConsoleCommand(bWireframe ? TEXT("viewmode wireframe") : TEXT("viewmode lit"));
	}
	if (bCtrl && Keys.Pressed(EKeys::Two))
	{
		Terrain->bFreezeLod = !Terrain->bFreezeLod;
		Toast(Terrain->bFreezeLod ? TEXT("LOD frozen") : TEXT("LOD live"));
	}

	// Wheel: pace (Shift: brush size); free camera speed; planning zoom; build rotation.
	const int32 Wheel = Keys.Wheel();
	if (Wheel != 0)
	{
		if (Mode == EViewMode::FreeCam)
			Views->ScrollBoost(Wheel);
		else if (Mode == EViewMode::Planning && !(Build->bBuildMode && bShift))
			Views->ScrollZoom(Wheel);
		else if (Build->bBuildMode)
			Build->ScrollRotate(Wheel);
		else
			Sculpt->Scroll(Wheel, bShift);
	}
}
