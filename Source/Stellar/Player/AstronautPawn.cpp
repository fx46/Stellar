#include "Player/AstronautPawn.h"
#include "Game/WorldSave.h"
#include "Async/Async.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Stellar.h"
#include "Player/SculptBrush.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Terrain/PlanetTerrainActor.h"

#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "ProceduralMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#include "Misc/Compression.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr double MotionHz = 120.0;
	constexpr double EyeOffset = 0.7; // capsule centre to eye (feet are Radius below the centre)
	/** How far a structure can be placed from the astronaut in the walking view. */
	constexpr double BuildReach = 16.0;
	/** How close the astronaut must be to hand items to, or take them from, a depot or machine. */
	constexpr double InteractReach = 6.0;

	double Axis(const APlayerController *PC, const FKey &Plus, const FKey &Minus)
	{
		return (PC->IsInputKeyDown(Plus) ? 1.0 : 0.0) - (PC->IsInputKeyDown(Minus) ? 1.0 : 0.0);
	}

	FVector3d Orthonormal(const FVector3d &V, const FVector3d &Up, const FVector3d &Fallback)
	{
		const FVector3d T = V - Up * V.Dot(Up);
		if (T.SizeSquared() > 1e-10)
			return T.GetSafeNormal();
		const FVector3d F = Fallback - Up * Fallback.Dot(Up);
		return F.SizeSquared() > 1e-10 ? F.GetSafeNormal() : Up.Cross(FVector3d(0, 1, 0)).GetSafeNormal();
	}

	FVector3d RotateAbout(const FVector3d &V, const FVector3d &Axis, double Angle)
	{
		const double C = FMath::Cos(Angle), S = FMath::Sin(Angle);
		return V * C + Axis.Cross(V) * S + Axis * (Axis.Dot(V) * (1 - C));
	}
} // namespace

AAstronautPawn::AAstronautPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	AutoPossessPlayer = EAutoReceiveInput::Player0;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetFieldOfView(80.f);
	Camera->bUsePawnControlRotation = false;
	RootComponent = Camera;

	// The helmet lamp: caves and cuts in shadow are really dark.
	Lamp = CreateDefaultSubobject<USpotLightComponent>(TEXT("HelmetLamp"));
	Lamp->SetupAttachment(Camera);
	Lamp->SetRelativeLocation(FVector(10, 0, 15));
	Lamp->SetIntensityUnits(ELightUnits::Lumens);
	Lamp->SetIntensity(25.f);
	Lamp->SetAttenuationRadius(3000.f);
	Lamp->SetInnerConeAngle(14.f);
	Lamp->SetOuterConeAngle(34.f);
	Lamp->SetLightColor(FLinearColor(1.f, 0.95f, 0.88f));
	Lamp->SetVisibility(false);

	Cursor = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BrushCursor"));
	Cursor->SetupAttachment(Camera);
	Cursor->SetUsingAbsoluteLocation(true);
	Cursor->SetUsingAbsoluteRotation(true);
	Cursor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Cursor->SetCastShadow(false);
}

void AAstronautPawn::BeginPlay()
{
	Super::BeginPlay();
	Planet = AStellarWorld::Get(GetWorld());
	Terrain = Planet != nullptr ? Planet->GetTerrain() : nullptr;
	if (APlayerController *PC = Cast<APlayerController>(GetController()))
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->bShowMouseCursor = false;
	}
	PlaceAtSite();
}

void AAstronautPawn::PlaceAtSite()
{
	if (Terrain == nullptr || Planet == nullptr)
		return;
	State = FCharacterState();
	State.Position = Planet->SiteSurface;
	DropToGround();
	Heading = Planet->SiteForward;
	CamUp = State.Up = Planet->SiteUp;
	Pitch = 0;
	bFlightActive = false;
	JumpJet.Reset();
	bPlaced = true;
	UpdateCamera(0);
}

void AAstronautPawn::DropToGround()
{
	const FPlanetTerrain &T = Terrain->GetTerrain();
	const FVector3d Up = State.Position.GetSafeNormal();
	const double R = T.Field.GetRadius();
	// From just above the point, or - when inside rock - from above the highest ground: the
	// first rock below.
	const double Top = R + FPlanetField::MaxHeight + 10;
	const double Above = FMath::Min(Top, State.Position.Length() + 2.0);
	FVector3d Hit;
	const FVector3d From = Up * (WorldDensity(State.Position) < 0 ? Top : Above);
	bool bHit = T.Trace(From, -Up, From.Length() - (R + FPlanetField::MinHeight - 10), Terrain->GetEdits(), Hit);
	FVector3d StructureHit;
	if (Planet->GetStructures()->GetSet().Trace(From, -Up, bHit ? FVector3d::Dist(From, Hit) : 20000.0, StructureHit))
	{
		Hit = StructureHit;
		bHit = true;
	}
	if (bHit)
		State.Position = Hit + Up * (CharacterMotion::Radius + 0.02);
	State.Velocity = FVector3d::ZeroVector;
	State.bGrounded = true;
	State.Up = Up;
}

double AAstronautPawn::DistanceFromSite() const
{
	if (Planet == nullptr || Terrain == nullptr)
		return 0;
	const FVector3d P = Mode == EViewMode::FreeCam ? FreeCamPosition : State.Position;
	const double Angle = FMath::Acos(FMath::Clamp(P.GetSafeNormal().Dot(Planet->SiteUp), -1.0, 1.0));
	return Angle * Terrain->GetTerrain().Field.GetRadius();
}

double AAstronautPawn::BrushPace() const
{
	return SculptBrush::Pace(PaceSetting, Suit.bGodMode);
}
double AAstronautPawn::BrushRadius() const
{
	return SculptBrush::Radius(RadiusSetting, Suit.bGodMode);
}

FVector3d AAstronautPawn::ViewForward() const
{
	return (Heading * FMath::Cos(Pitch) + CamUp * FMath::Sin(Pitch)).GetSafeNormal();
}

FVector3d AAstronautPawn::ViewRight() const
{
	return CamUp.Cross(Heading).GetSafeNormal();
}

FVector3d AAstronautPawn::PlanningEye() const
{
	const FVector3d Up = PlanFocus.GetSafeNormal();
	return PlanFocus + Up * (PlanDistance * FMath::Sin(-PlanPitch)) - PlanHeading * (PlanDistance * FMath::Cos(PlanPitch));
}

FVector3d AAstronautPawn::EyePosition() const
{
	switch (Mode)
	{
	case EViewMode::FreeCam:
		return FreeCamPosition;
	case EViewMode::Planning:
		return PlanningEye();
	default:
		return State.Position + CamUp * (EyeOffset - EyeDip);
	}
}

void AAstronautPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	PollSaveLoad();
	if (Terrain == nullptr || !bPlaced)
		return;
	APlayerController *PC = Cast<APlayerController>(GetController());
	if (PC == nullptr)
		return;
	const double Dt = FMath::Min(double(DeltaSeconds), 0.1);

	bToolClickConsumed = RenameOverlay.IsValid();
	if (!bAutomated && !RenameOverlay.IsValid() && !LoadJob.IsValid())
		HandleInput(PC, float(Dt));
	switch (Mode)
	{
	case EViewMode::FreeCam:
		if (!LoadJob.IsValid())
			UpdateFreeCam(PC, Dt);
		break;
	case EViewMode::Planning:
		// The astronaut keeps standing (and falling, and being dug under) while you plan.
		StepMotion(PC, Dt, false);
		if (!LoadJob.IsValid())
			UpdatePlanning(PC, Dt);
		break;
	default:
		StepMotion(PC, Dt, !bAutomated && !RenameOverlay.IsValid() && !LoadJob.IsValid());
		break;
	}
	UpdateTool(PC, Dt);
	UpdateCamera(Dt);

	const double Now = GetWorld()->GetTimeSeconds();
	Toasts.RemoveAll([Now](const FHudToast &T) { return T.Until < Now; });
}

void AAstronautPawn::SetMode(EViewMode NewMode, APlayerController *PC, bool bFastTravel)
{
	if (NewMode == Mode)
		return;
	if (bFastTravel && Mode != EViewMode::Walk && NewMode == EViewMode::Walk && Mode == EViewMode::FreeCam)
	{
		// Leaving the free camera is fast travel: the astronaut drops to the ground below it.
		State.Position = FreeCamPosition;
		DropToGround();
		CamUp = State.Up;
		Heading = Orthonormal(Heading, CamUp, Heading);
		bFlightActive = false;
		JumpJet.Reset();
	}
	if (NewMode == EViewMode::Planning)
	{
		FVector3d Ground;
		const FVector3d Up = State.Position.GetSafeNormal();
		PlanFocus = Terrain->GetTerrain().Trace(State.Position + Up * 2.0, -Up, 50.0, Terrain->GetEdits(), Ground) ? Ground : State.Position;
		PlanHeading = Orthonormal(Heading, PlanFocus.GetSafeNormal(), Heading);
		PlanDistance = 45;
		PlanPitch = FMath::DegreesToRadians(-55.0);
	}
	if (NewMode == EViewMode::FreeCam)
		FreeCamPosition = EyePosition();
	if (Mode == EViewMode::Planning)
	{
		// Back to the astronaut's own view.
		CamUp = State.Up;
		Heading = Orthonormal(Heading, CamUp, Heading);
	}
	Mode = NewMode;
	if (PC != nullptr)
	{
		const bool bCursor = Mode == EViewMode::Planning;
		PC->bShowMouseCursor = bCursor;
		if (bCursor)
		{
			FInputModeGameAndUI Input;
			Input.SetHideCursorDuringCapture(false);
			PC->SetInputMode(Input);
		}
		else
			PC->SetInputMode(FInputModeGameOnly());
	}
	Selected = 0;
	if (Planet != nullptr && Planet->GetStructures() != nullptr)
		Planet->GetStructures()->Highlight(0);
}

void AAstronautPawn::HandleInput(APlayerController *PC, float Dt)
{
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl);
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);

	// Look: yaw about the camera's up, pitch clamped short of straight up/down.
	if (Mode != EViewMode::Planning && !PC->bShowMouseCursor)
	{
		float Dx = 0, Dy = 0;
		PC->GetInputMouseDelta(Dx, Dy);
		const double Yaw = FMath::DegreesToRadians(Dx * 2.5);
		Heading = Orthonormal(RotateAbout(Heading, CamUp, Yaw), CamUp, Heading);
		Pitch = FMath::Clamp(Pitch + FMath::DegreesToRadians(Dy * 2.5), -1.55, 1.55);
	}

	if (PC->WasInputKeyJustPressed(EKeys::Escape))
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
	if (Mode != EViewMode::Planning && PC->bShowMouseCursor && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		bToolClickConsumed = true;
		PC->bShowMouseCursor = false;
		PC->SetInputMode(FInputModeGameOnly());
	}

	if (PC->WasInputKeyJustPressed(EKeys::O))
		SetMode(Mode == EViewMode::Planning ? EViewMode::Walk : EViewMode::Planning, PC);
	if (PC->WasInputKeyJustPressed(EKeys::F))
	{
		SetMode(Mode == EViewMode::FreeCam ? EViewMode::Walk : EViewMode::FreeCam, PC);
		if (Mode == EViewMode::FreeCam)
			Toast(TEXT("Free camera: speed follows altitude, wheel boosts. F drops you to the ground below."));
	}
	if (PC->WasInputKeyJustPressed(EKeys::T))
	{
		bBuildMode = !bBuildMode;
		Toast(bBuildMode ? TEXT("Build mode: 1-4 type, R rotate, LMB place, RMB or X remove, T to leave") : TEXT("Build mode off"),
			  FLinearColor(0.85f, 0.75f, 0.4f));
	}
	if (bBuildMode && !bCtrl)
	{
		if (PC->WasInputKeyJustPressed(EKeys::One))
			BuildType = EStructureType::FoundationPad;
		if (PC->WasInputKeyJustPressed(EKeys::Two))
			BuildType = EStructureType::Depot;
		if (PC->WasInputKeyJustPressed(EKeys::Three))
			BuildType = EStructureType::Beacon;
		if (PC->WasInputKeyJustPressed(EKeys::Four))
			BuildType = EStructureType::Refinery;
		if (PC->WasInputKeyJustPressed(EKeys::R))
			BuildYawDeg += bShift ? -15 : 15;
	}
	if (PC->WasInputKeyJustPressed(EKeys::G))
	{
		Suit.bGodMode = !Suit.bGodMode;
		Toast(Suit.bGodMode ? TEXT("God mode: infinite suit energy, uncapped pace, 120 m reach") : TEXT("God mode off"),
			  FLinearColor(1.f, 0.85f, 0.3f));
	}
	if (PC->WasInputKeyJustPressed(EKeys::L) && !bCtrl)
	{
		SetLampOn(!bLamp);
	}

	// The light: [ and ] lower and raise it, with Shift they turn it around the horizon.
	const int32 SunStep = (PC->WasInputKeyJustPressed(EKeys::RightBracket) ? 1 : 0) - (PC->WasInputKeyJustPressed(EKeys::LeftBracket) ? 1 : 0);
	if (SunStep != 0)
	{
		if (bShift)
			Planet->SetSun(Planet->GetSunElevation(), Planet->GetSunAzimuth() + SunStep * 15.0);
		else
			Planet->SetSun(Planet->GetSunElevation() + SunStep * 3.0, Planet->GetSunAzimuth());
		Toast(FString::Printf(TEXT("Light %.0f deg up, %.0f deg around"), Planet->GetSunElevation(), Planet->GetSunAzimuth()));
	}
	if (PC->WasInputKeyJustPressed(EKeys::H))
		bShowHints = !bShowHints;
	if (PC->WasInputKeyJustPressed(EKeys::P))
		bShowPerf = !bShowPerf;
	if (PC->WasInputKeyJustPressed(EKeys::Home))
	{
		SetMode(EViewMode::Walk, PC);
		PlaceAtSite();
		Toast(TEXT("Back at the start site"));
	}

	if (!bCtrl && PC->WasInputKeyJustPressed(EKeys::N))
		RenameBeacon();
	if (bBuildMode && PC->WasInputKeyJustPressed(EKeys::B))
	{
		bSnap = !bSnap;
		Toast(bSnap ? TEXT("Construction snapping on") : TEXT("Construction snapping off"));
	}
	if (bCtrl && PC->WasInputKeyJustPressed(EKeys::S))
		SaveGame();
	if (bCtrl && PC->WasInputKeyJustPressed(EKeys::L))
		LoadGame();
	if (bCtrl && PC->WasInputKeyJustPressed(EKeys::One))
	{
		bWireframe = !bWireframe;
		PC->ConsoleCommand(bWireframe ? TEXT("viewmode wireframe") : TEXT("viewmode lit"));
	}
	if (bCtrl && PC->WasInputKeyJustPressed(EKeys::Two))
	{
		Terrain->bFreezeLod = !Terrain->bFreezeLod;
		Toast(Terrain->bFreezeLod ? TEXT("LOD frozen") : TEXT("LOD live"));
	}

	// Wheel: pace (Shift: brush size); free camera speed; planning zoom; build rotation.
	const int32 Wheel = (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp) ? 1 : 0) - (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown) ? 1 : 0);
	if (Wheel != 0)
	{
		if (Mode == EViewMode::FreeCam)
			FreeCamBoost = FMath::Clamp(FreeCamBoost * (Wheel > 0 ? 1.25 : 0.8), 0.05, 50.0);
		else if (Mode == EViewMode::Planning && !(bBuildMode && bShift))
			PlanDistance = FMath::Clamp(PlanDistance * (Wheel > 0 ? 0.85 : 1.0 / 0.85), 8.0, 20000.0);
		else if (bBuildMode)
			BuildYawDeg += Wheel * 15;
		else if (bShift)
			RadiusSetting = SculptBrush::ScrollRadius(RadiusSetting, Wheel, Suit.bGodMode);
		else
			PaceSetting = SculptBrush::ScrollPace(PaceSetting, Wheel, Suit.bGodMode);
	}
}

void AAstronautPawn::StepMotion(APlayerController *PC, double Dt, bool bInput)
{
	const FPlanetTerrain &T = Terrain->GetTerrain();
	const FTerrainEdits *Edits = Terrain->GetEdits();
	auto Density = [this](const FVector3d &P) { return WorldDensity(P); };
	auto GravityUp = [](const FVector3d &P) { return P.GetSafeNormal(); };
	auto Normal = [this](const FVector3d &P) { return WorldNormal(P); };

	const bool bShift = bInput && PC->IsInputKeyDown(EKeys::LeftShift);
	const bool bSpace = bInput && PC->IsInputKeyDown(EKeys::SpaceBar);
	const bool bDown = bInput && (PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::C));
	const double Fwd = bInput ? Axis(PC, EKeys::W, EKeys::S) : 0, Side = bInput ? Axis(PC, EKeys::D, EKeys::A) : 0;

	StepAccumulator = FMath::Min(StepAccumulator + Dt, 8.0 / MotionHz);
	const double Step = 1.0 / MotionHz;
	// Walking directions follow the astronaut's own heading, also while another view is active.
	const FVector3d WalkUp = Mode == EViewMode::Walk ? CamUp : State.Up;
	const FVector3d WalkHeading = Orthonormal(Heading, WalkUp, Heading);
	while (StepAccumulator >= Step)
	{
		StepAccumulator -= Step;
		const FVector3d Right = WalkUp.Cross(WalkHeading).GetSafeNormal();
		const FVector3d Wish = WalkHeading * Fwd + Right * Side;

		bool bJump = false, bJet = false;
		JumpJet.Update(bSpace, State.bGrounded, Suit.CanThrust(), Step, bJump, bJet);
		if (bJet)
			bFlightActive = true;
		if (State.bGrounded || !Suit.CanThrust())
			bFlightActive = false;

		FVector3d FlightWish = ViewForward() * Fwd + Right * Side + WalkUp * ((bSpace ? 1.0 : 0.0) - (bDown ? 1.0 : 0.0));
		const double R = T.Field.GetRadius();
		const double Gravity = FMath::Square(R / FMath::Max(R, State.Position.Length()));
		State = CharacterMotion::Step(State, Density, GravityUp, Normal, Wish, bJump, bJet && !bFlightActive, bShift, Step, Gravity,
									  bFlightActive ? &FlightWish : nullptr);
		JumpJet.AfterStep(State.bGrounded, Step);
		Suit.Tick(Step, bFlightActive ? (FlightWish.SizeSquared() > 1e-6 ? ESuitActivity::Jetpack : ESuitActivity::Hovering)
									  : CharacterMotion::ActivityOf(State, bJet, Wish));
		if (State.bJustLanded)
			EyeDip = FMath::Min(0.25, State.LandingSpeed * 0.03);
	}
	EyeDip *= FMath::Exp(-6.0 * Dt);
	if (Mode == EViewMode::Walk)
		Altitude = FMath::Max(0.0, Density(State.Position) - CharacterMotion::Radius);
}

void AAstronautPawn::UpdateFreeCam(APlayerController *PC, double Dt)
{
	const FPlanetTerrain &T = Terrain->GetTerrain();
	Altitude = FMath::Max(0.0, T.Density(FreeCamPosition, Terrain->GetEdits()));
	if (!bAutomated)
	{
		const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift);
		const double Speed = FMath::Clamp(Altitude, 4.0, 300000.0) * (bShift ? 6.0 : 1.0) * FreeCamBoost;
		LastFreeCamSpeed = Speed;
		const FVector3d V = ViewForward() * Axis(PC, EKeys::W, EKeys::S) + ViewRight() * Axis(PC, EKeys::D, EKeys::A) +
							CamUp * ((PC->IsInputKeyDown(EKeys::SpaceBar) ? 1.0 : 0.0) -
									 (PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::C) ? 1.0 : 0.0));
		if (V.SizeSquared() > 1e-8)
			FreeCamPosition += V.GetSafeNormal() * Speed * Dt;
	}
	// Never below the ground.
	const double D = T.Density(FreeCamPosition, Terrain->GetEdits());
	if (D < 0.5)
		FreeCamPosition += FreeCamPosition.GetSafeNormal() * (0.5 - D);
}

void AAstronautPawn::UpdatePlanning(APlayerController *PC, double Dt)
{
	const FPlanetTerrain &T = Terrain->GetTerrain();
	const FTerrainEdits *Edits = Terrain->GetEdits();
	FVector3d Up = PlanFocus.GetSafeNormal();
	if (!bAutomated)
	{
		const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift);
		// Pan across the ground, faster the higher the view; Q/E and a middle-button drag turn it.
		const FVector3d Right = Up.Cross(PlanHeading).GetSafeNormal();
		const FVector3d Pan = PlanHeading * Axis(PC, EKeys::W, EKeys::S) + Right * Axis(PC, EKeys::D, EKeys::A);
		if (Pan.SizeSquared() > 1e-8)
			PlanFocus += Pan.GetSafeNormal() * PlanDistance * (bShift ? 3.0 : 1.0) * Dt;
		double Turn = Axis(PC, EKeys::E, EKeys::Q) * 1.2 * Dt;
		if (PC->IsInputKeyDown(EKeys::MiddleMouseButton))
		{
			float Dx = 0, Dy = 0;
			PC->GetInputMouseDelta(Dx, Dy);
			Turn += FMath::DegreesToRadians(Dx * 2.0);
			PlanPitch = FMath::Clamp(PlanPitch + FMath::DegreesToRadians(Dy * 2.0), FMath::DegreesToRadians(-88.0), FMath::DegreesToRadians(-12.0));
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
	Altitude = FMath::Max(0.0, D);
}

void AAstronautPawn::UpdateCamera(double Dt)
{
	if (Mode == EViewMode::Planning)
	{
		const FVector3d Eye = PlanningEye();
		const FVector3d Up = Eye.GetSafeNormal();
		const FVector WorldForward = Terrain->PlanetDirToWorld((PlanFocus - Eye).GetSafeNormal());
		SetActorLocationAndRotation(Terrain->PlanetToWorld(Eye), FRotationMatrix::MakeFromXZ(WorldForward, Terrain->PlanetDirToWorld(Up)).ToQuat());
		return;
	}
	const FVector3d TargetUp = Mode == EViewMode::FreeCam ? FreeCamPosition.GetSafeNormal() : State.Up;
	const FVector3d OldUp = CamUp;
	CamUp = Dt > 0 ? PlayerOrientation::SmoothUp(CamUp, TargetUp, 10.0, Dt) : TargetUp;
	Heading = Orthonormal(PlayerOrientation::Transport(Heading, OldUp, CamUp), CamUp, Heading);

	const FVector WorldForward = Terrain->PlanetDirToWorld(ViewForward());
	const FVector WorldUp = Terrain->PlanetDirToWorld(CamUp);
	SetActorLocationAndRotation(Terrain->PlanetToWorld(EyePosition()), FRotationMatrix::MakeFromXZ(WorldForward, WorldUp).ToQuat());
}

void AAstronautPawn::PayOut(const FEditResult &R)
{
	for (int32 M = 0; M < int32(EGeoMaterial::Count); M++)
	{
		if (R.Volume[M] <= 0)
			continue; // building pays nothing back
		const int32 Units = Credit.Credit(EGeoMaterial(M), R.Volume[M]);
		if (Units <= 0)
			continue;
		const EItemType Item = Items::ForMaterial(EGeoMaterial(M));
		const int32 Added = Inventory.Add(Item, Units);
		if (Added > 0)
			Toast(FString::Printf(TEXT("+%d %s"), Added, Items::NameOf(Item)), FLinearColor(0.6f, 0.9f, 1.f));
		if (Added < Units)
			Toast(TEXT("Pockets full"), FLinearColor(1.f, 0.4f, 0.3f));
	}
}

void AAstronautPawn::UpdateTool(APlayerController *PC, double Dt)
{
	const FPlanetTerrain &T = Terrain->GetTerrain();
	const FTerrainEdits *Edits = Terrain->GetEdits();

	// What the view points at: the crosshair, or in the planning view the mouse cursor.
	FVector3d From = EyePosition(), Dir = ViewForward();
	double Range = Suit.bGodMode ? SculptBrush::GodReach + 20 : SculptBrush::Reach + 20;
	if (Mode == EViewMode::Planning)
	{
		FVector WorldPos, WorldDir;
		if (!bAutomated && PC->DeprojectMousePositionToWorld(WorldPos, WorldDir))
			Dir = Terrain->WorldDirToPlanet(WorldDir).GetSafeNormal();
		else
			Dir = (PlanFocus - From).GetSafeNormal();
		Range = 30000;
	}
	else if (bBuildMode)
		Range = Suit.bGodMode ? 140 : BuildReach + 10;
	FVector3d Hit;
	bool bHit = Mode != EViewMode::FreeCam && T.Trace(From, Dir, Range, Edits, Hit);
	if (Mode == EViewMode::Planning || bBuildMode)
	{
		FVector3d StructureHit;
		if (Planet->GetStructures()->GetSet().Trace(From, Dir, bHit ? FVector3d::Dist(From, Hit) : Range, StructureHit))
		{
			Hit = StructureHit;
			bHit = true;
		}
	}

	UpdateInspect(Hit, bHit);
	if (Mode == EViewMode::Walk && !bBuildMode)
		UpdateInteract(PC);

	if (bBuildMode && Mode != EViewMode::FreeCam)
	{
		HideCursor();
		Status.Reset();
		UpdateBuild(PC, Hit, bHit, Mode == EViewMode::Planning || Suit.bGodMode || (bHit && FVector3d::Dist(State.Position, Hit) <= BuildReach));
		return;
	}
	if (Planet->GetStructures() != nullptr)
		Planet->GetStructures()->HidePreview();
	bPlacementTarget = false;

	if (Mode != EViewMode::Walk)
	{
		HideCursor();
		Status.Reset();
		// Selecting in the planning view.
		if (Mode == EViewMode::Planning && !bAutomated && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			Selected = Hovered;
			Planet->GetStructures()->Highlight(Selected);
		}
		return;
	}

	const bool bGod = Suit.bGodMode;
	const double Reach = bGod ? SculptBrush::GodReach : SculptBrush::Reach;
	const double Radius = BrushRadius();
	bAimed = bHit;
	if (!bAimed)
	{
		bInReach = false;
		DigWork = 0;
		HideCursor();
		Status = TEXT("no ground in reach");
		return;
	}
	bInReach = FVector3d::Dist(State.Position, Hit) <= Reach + Radius;

	// A footprint-scale surface frame, smoothed, so the brush does not snap to every facet.
	const FVector3d N = T.Normal(Hit, Edits, FMath::Max(0.3, Radius * 0.4));
	BrushNormal = BrushNormal.Dot(N) < 0.5 ? N : PlayerOrientation::SmoothUp(BrushNormal, N, 12.0, Dt);
	AimRock = T.RockAt(Hit - BrushNormal * 0.3, Edits);

	FVector3d Center = Hit;
	SculptBrush::ProjectSurface([this](const FVector3d &P) { return Terrain->Density(P); }, Hit, BrushNormal, Radius * 0.6, Center);

	const bool bCtrl = !bAutomated && (PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl));
	const bool bDig =
		!LoadJob.IsValid() && !bAutomated && !bToolClickConsumed && !PC->bShowMouseCursor && PC->IsInputKeyDown(EKeys::RightMouseButton);
	const bool bBuild =
		!LoadJob.IsValid() && !bAutomated && !bToolClickConsumed && !bDig && PC->IsInputKeyDown(EKeys::LeftMouseButton) && !PC->bShowMouseCursor;
	const bool bGrade = bDig && bCtrl && State.bGrounded;
	if (bGrade && !bGrading)
		GradePoint = Center; // the pad's height is where the grading started
	bGrading = bGrade;

	if ((bDig || bBuild) && bInReach)
	{
		DigWork = SculptBrush::Charge(DigWork, Dt, BrushPace(), 1);
		Status = bGrade ? FString(TEXT("grading a flat pad"))
				 : bDig ? FString::Printf(TEXT("sculpting - %s, hardness x%.1f"), FPlanetField::MaterialName(AimRock.Material), AimRock.Hardness)
						: FString(TEXT("building"));
		if (DigWork >= 1.0 && !Terrain->IsEditPending())
		{

			FEditOp Op;
			if (bGrade)
			{
				// Level to the plane through the starting point, under gravity's up.
				const FVector3d Up = GradePoint.GetSafeNormal();
				const FVector3d OnPlane = Center - Up * (Center - GradePoint).Dot(Up);
				Op = FEditOp::Flatten(OnPlane, Up, Heading, Radius, Radius, FMath::Max(1.5, Radius * 0.8), 0, Radius * 0.35);
			}
			else
			{
				const double Depth = SculptBrush::Depth(Radius, bDig ? AimRock.Hardness : 1.0, bGod);
				Op = FEditOp::Sculpt(Center, -BrushNormal, Radius, bDig ? Depth : -Depth);
			}
			if (SubmitEdit(Op, bDig))
				DigWork -= 1.0;
			else if (!Suit.bGodMode && Suit.Power < FSuit::PowerPerBite)
			{
				Status = TEXT("suit battery flat - stand still to recharge");
				DigWork = 0;
			}
		}
	}
	else
	{
		// Releasing cancels unfinished work.
		DigWork = 0;
		Status = bInReach ? FString::Printf(TEXT("%s, hardness x%.1f"), FPlanetField::MaterialName(AimRock.Material), AimRock.Hardness)
						  : FString(TEXT("out of reach"));
	}
	if (bGrading)
	{
		const double Height = GradePoint.Length() - T.Field.GetRadius();
		const double Error = (Center - GradePoint).Dot(GradePoint.GetSafeNormal());
		const double Slope = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(BrushNormal.Dot(Center.GetSafeNormal()), -1.0, 1.0)));
		Status += FString::Printf(TEXT(" | target %+.2f m | cut/fill %+.2f m | slope %.1f deg"), Height, Error, Slope);
	}
	DrawCursor(Center, BrushNormal, Radius, BiteProgress(), bInReach);
}

void AAstronautPawn::UpdateBuild(APlayerController *PC, const FVector3d &Hit, bool bHit, bool bInReachToPlace)
{
	AStructuresActor *S = Planet->GetStructures();
	bPlacementTarget = bHit;
	if (!bHit)
	{
		S->HidePreview();
		return;
	}
	const FVector3d Up = Hit.GetSafeNormal();
	const FVector3d Base = Mode == EViewMode::Planning ? PlanHeading : Heading;
	FVector3d Forward = RotateAbout(Orthonormal(Base, Up, Base), Up, FMath::DegreesToRadians(BuildYawDeg));
	const FVector3d Point = bSnap ? S->Snap(BuildType, Hit, Forward) : Hit;
	Placement = S->Check(BuildType, Point, Forward, bSnap);
	bInReachToPlace =
		bInReachToPlace && (Mode == EViewMode::Planning || Suit.bGodMode || FVector3d::Dist(State.Position, Placement.Position) <= BuildReach);
	if (Placement.bValid && !bInReachToPlace)
	{
		Placement.bValid = false;
		Placement.Reason = TEXT("too far - walk closer, or plan it from above (O)");
	}
	S->ShowPreview(BuildType, Placement);
	if (LoadJob.IsValid() || bAutomated || bToolClickConsumed || (Mode != EViewMode::Planning && PC->bShowMouseCursor))
		return;
	if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		if (Placement.bValid)
		{
			const uint32 Id = S->Place(Placement, BuildType);
			Toast(FString::Printf(TEXT("Placed %s #%u"), FStructureSet::NameOf(BuildType), Id), FLinearColor(0.6f, 1.f, 0.6f));
		}
		else
			Toast(FString::Printf(TEXT("Can't place: %s"), *Placement.Reason), FLinearColor(1.f, 0.5f, 0.3f));
	}
	if ((PC->WasInputKeyJustPressed(EKeys::RightMouseButton) || PC->WasInputKeyJustPressed(EKeys::X)) && Hovered != 0)
	{
		const FStructure *Found = S->GetSet().Find(Hovered);
		const FString Name = Found != nullptr ? FStructureSet::NameOf(Found->Type) : TEXT("structure");
		if (S->Remove(Hovered))
			Toast(FString::Printf(TEXT("Removed %s #%u"), *Name, Hovered), FLinearColor(1.f, 0.8f, 0.5f));
		else if (Found != nullptr)
			Toast(FString::Printf(TEXT("%s #%u still holds items - empty it first (Shift+E)"), *Name, Hovered), FLinearColor(1.f, 0.5f, 0.3f));
		Hovered = 0;
	}
}

void AAstronautPawn::UpdateInspect(const FVector3d &Hit, bool bHit)
{
	Inspect.Reset();
	Hovered = 0;
	if (!bHit || (Mode != EViewMode::Planning && !bBuildMode))
		return;
	const FPlanetTerrain &T = Terrain->GetTerrain();
	const FTerrainEdits *Edits = Terrain->GetEdits();
	const double R = T.Field.GetRadius();
	const FVector3d Up = Hit.GetSafeNormal();
	const FVector3d N = T.Normal(Hit, Edits, 0.5);
	double Original = 0;
	T.SurfaceAt(Hit, &Original);
	const double Depth = (R + Original) - Hit.Length();
	const FGeoSample Rock = T.RockAt(Hit - N * 0.3, Edits);

	if (const FStructure *S = Planet->GetStructures()->GetSet().At(Hit))
	{
		Hovered = S->Id;
		Inspect.Add(FString::Printf(TEXT("%s #%u  (body %d)"), FStructureSet::NameOf(S->Type), S->Id, S->BodyId));
		if (S->Type == EStructureType::Beacon)
			Inspect.Add(S->Name + TEXT("  (select, then N to rename)"));
		Inspect.Append(Planet->GetStructures()->GetFactory().Describe(S->Id, Planet->GetStructures()->GetSet()));
	}
	Inspect.Add(FString::Printf(TEXT("%s, hardness x%.1f"), FPlanetField::MaterialName(Rock.Material), Rock.Hardness));
	if (const FDeposit *D = T.Field.DepositAt(Hit - N * 1.0))
		Inspect.Add(D->Name);
	Inspect.Add(FString::Printf(TEXT("ground %+.1f m, slope %.0f deg"), Hit.Length() - R,
								FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(N.Dot(Up), -1.0, 1.0)))));
	if (Depth > 0.3)
		Inspect.Add(FString::Printf(TEXT("cut %.1f m below the original ground"), Depth));
	else if (Depth < -0.3)
		Inspect.Add(FString::Printf(TEXT("built %.1f m above the original ground"), -Depth));
	Inspect.Add(FString::Printf(TEXT("%.0f m from the astronaut"), FVector3d::Dist(Hit, State.Position)));
}

void AAstronautPawn::UpdateInteract(APlayerController *PC)
{
	AStructuresActor *S = Planet->GetStructures();
	FFactory &Factory = S->GetFactory();
	FVector3d Hit;
	const FVector3d Eye = EyePosition();
	if (!S->GetSet().Trace(Eye, ViewForward(), InteractReach, Hit))
		return;
	const FStructure *Target = S->GetSet().At(Hit);
	if (Target == nullptr || Factory.Find(Target->Id) == nullptr)
		return;
	const bool bMachine = FFactory::IsMachine(Target->Type);
	Inspect.Add(FString::Printf(TEXT("%s #%u"), FStructureSet::NameOf(Target->Type), Target->Id));
	Inspect.Append(Factory.Describe(Target->Id, S->GetSet()));
	Inspect.Add(bMachine ? TEXT("E load ore from pockets   Shift+E take output") : TEXT("E unload pockets   Shift+E take everything"));
	if (bAutomated || LoadJob.IsValid() || PC->bShowMouseCursor || !PC->WasInputKeyJustPressed(EKeys::E))
		return;
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	// Hand delivery: what the astronaut carries is physically here, so it may go in.
	int32 Moved = 0;
	TArray<EItemType> Kinds;
	if (bShift)
	{
		const FFactoryNode *N = Factory.Find(Target->Id);
		(bMachine ? N->Output : N->Input).Contents().GetKeys(Kinds);
		for (EItemType Item : Kinds)
			Moved += Factory.Collect(Target->Id, Inventory, Item, MAX_int32);
		Toast(Moved > 0 ? FString::Printf(TEXT("Took %d items"), Moved) : FString(Inventory.IsFull() ? TEXT("Pockets full") : TEXT("Nothing to take")),
			  Moved > 0 ? FLinearColor(0.6f, 1.f, 0.6f) : FLinearColor(1.f, 0.8f, 0.5f));
	}
	else
	{
		Inventory.Contents().GetKeys(Kinds);
		for (EItemType Item : Kinds)
			Moved += Factory.Deliver(Inventory, Target->Id, Item, MAX_int32);
		Toast(Moved > 0 ? FString::Printf(TEXT("Delivered %d items"), Moved)
						: FString(bMachine ? TEXT("Nothing it can use (or its input is full)") : TEXT("Nothing to unload (or the depot is full)")),
			  Moved > 0 ? FLinearColor(0.6f, 1.f, 0.6f) : FLinearColor(1.f, 0.8f, 0.5f));
	}
}

void AAstronautPawn::DrawCursor(const FVector3d &Center, const FVector3d &Normal, double Radius, double Progress, bool bReady)
{
	const double Width = FMath::Max(0.025, FVector3d::Dist(EyePosition(), Center) * 0.0035);
	const uint32 Version = Terrain->GetEdits()->GetVersion();
	const FColor Color = bGrading ? FColor(240, 200, 80) : bReady ? FColor(80, 180, 255) : FColor(200, 60, 50);
	const bool bGeometry = CursorRadius != Radius || CursorVersion != Version || FVector3d::DistSquared(CursorCenter, Center) > 0.0004 ||
						   CursorNormal.Dot(Normal) < 0.9999 || FMath::Abs(CursorWidth - Width) > FMath::Max(0.002, Width * 0.1);
	const bool bColor = CursorColor != Color;
	const int32 Segments = FMath::Clamp(FMath::RoundToInt(Progress * 32), 0, 32);
	if (bGeometry)
	{
		const FVector3d T1 = Normal.Cross(FMath::Abs(Normal.Z) < 0.9 ? FVector3d(0, 0, 1) : FVector3d(1, 0, 0)).GetSafeNormal();
		const FVector3d T2 = Normal.Cross(T1);
		const FVector Origin = Terrain->PlanetToWorld(Center);
		for (int32 Ring = 0; Ring < 2; ++Ring)
		{
			const int32 N = Ring == 0 ? 64 : 32;
			const double R = Radius * (Ring == 0 ? 1.0 : 0.35);
			CursorVerts[Ring].Reset();
			CursorNormals[Ring].Reset();
			CursorTriangles[Ring].Reset();
			CursorColors[Ring].Reset();
			for (int32 I = 0; I <= N; ++I)
			{
				const double A = 2 * UE_DOUBLE_PI * I / N;
				const FVector3d Dir = T1 * FMath::Cos(A) + T2 * FMath::Sin(A);
				FVector3d P = Center + Dir * R, Q;
				if (SculptBrush::ProjectSurface([this](const FVector3d &At) { return Terrain->Density(At); }, P, Normal, FMath::Max(0.5, R * 0.6), Q))
					P = Q;
				P += Normal * 0.04;
				for (int32 Side = 0; Side < 2; ++Side)
				{
					CursorVerts[Ring].Add(Terrain->PlanetToWorld(P + Dir * (Side == 0 ? -Width : Width)) - Origin);
					CursorNormals[Ring].Add(Terrain->PlanetDirToWorld(Normal));
					CursorColors[Ring].Add(Ring == 0 ? Color : FColor(220, 240, 255));
				}
				if (I > 0)
				{
					const int32 A0 = (I - 1) * 2, A1 = A0 + 1, B0 = A0 + 2, B1 = A0 + 3;
					CursorTriangles[Ring].Append({A0, B0, A1, A1, B0, B1, A0, A1, B0, A1, B1, B0});
				}
			}
		}
		CursorCenter = Center;
		CursorNormal = Normal;
		CursorRadius = Radius;
		CursorWidth = Width;
		CursorVersion = Version;
		Cursor->SetWorldLocationAndRotation(Origin, FQuat::Identity);
	}
	if (bGeometry || bColor)
	{
		for (FColor &C : CursorColors[0])
			C = Color;
		if (Cursor->GetProcMeshSection(0) == nullptr)
			Cursor->CreateMeshSection(0, CursorVerts[0], CursorTriangles[0], CursorNormals[0], TArray<FVector2D>(), CursorColors[0],
									  TArray<FProcMeshTangent>(), false);
		else
			Cursor->UpdateMeshSection(0, CursorVerts[0], CursorNormals[0], TArray<FVector2D>(), CursorColors[0], TArray<FProcMeshTangent>());
	}
	if (bGeometry || Segments != CursorSegments)
	{
		if (Segments == 0)
			Cursor->ClearMeshSection(1);
		else
		{
			TArray<int32> Indices;
			Indices.Append(CursorTriangles[1].GetData(), Segments * 12);
			Cursor->CreateMeshSection(1, CursorVerts[1], Indices, CursorNormals[1], TArray<FVector2D>(), CursorColors[1], TArray<FProcMeshTangent>(),
									  false);
			Cursor->SetMaterial(1, Planet->CursorMaterial());
		}
	}
	CursorSegments = Segments;
	CursorColor = Color;
	Cursor->SetMaterial(0, Planet->CursorMaterial());
	Cursor->SetVisibility(true);
}

void AAstronautPawn::HideCursor()
{
	Cursor->SetVisibility(false);
}

void AAstronautPawn::Toast(const FString &Text, const FLinearColor &Color)
{
	FHudToast T;
	T.Text = Text;
	T.Color = Color;
	T.Until = GetWorld()->GetTimeSeconds() + 3.0;
	// Merge repeated pickups of one item into the newest toast.
	if (Toasts.Num() > 0 && Toasts.Last().Text == Text)
		Toasts.Last().Until = T.Until;
	else
		Toasts.Add(T);
	if (Toasts.Num() > 6)
		Toasts.RemoveAt(0);
}

void AAstronautPawn::SetLampOn(bool bOn)
{
	bLamp = bOn;
	Lamp->SetVisibility(bOn);
}

// ---- director ----

void AAstronautPawn::SetAutomated(bool bOn)
{
	bAutomated = bOn;
	if (bOn)
		bShowHints = false;
}

void AAstronautPawn::DirectWalk(const FVector3d &Ground, const FVector3d &Forward, double PitchDeg)
{
	SetMode(EViewMode::Walk, nullptr);
	State = FCharacterState();
	State.Position = Ground + Ground.GetSafeNormal() * 1.5;
	DropToGround();
	CamUp = State.Up;
	Heading = Orthonormal(Forward, CamUp, Heading);
	Pitch = FMath::DegreesToRadians(PitchDeg);
	bFlightActive = false;
	JumpJet.Reset();
	UpdateCamera(0);
}

void AAstronautPawn::DirectFreeCam(const FVector3d &Eye, const FVector3d &Target)
{
	SetMode(EViewMode::FreeCam, nullptr);
	FreeCamPosition = Eye;
	CamUp = Eye.GetSafeNormal();
	const FVector3d Dir = (Target - Eye).GetSafeNormal();
	Heading = Orthonormal(Dir, CamUp, Heading);
	Pitch = FMath::Asin(FMath::Clamp(Dir.Dot(CamUp), -0.999, 0.999));
	UpdateCamera(0);
}

void AAstronautPawn::DirectPlanning(const FVector3d &Focus, double Distance, double PitchDeg, const FVector3d &InHeading)
{
	SetMode(EViewMode::Planning, nullptr);
	PlanFocus = Focus;
	PlanDistance = Distance;
	PlanPitch = FMath::DegreesToRadians(PitchDeg);
	PlanHeading = Orthonormal(InHeading, Focus.GetSafeNormal(), PlanHeading);
	UpdateCamera(0);
}

void AAstronautPawn::DirectReturn()
{
	if (Mode == EViewMode::FreeCam)
		SetMode(EViewMode::Walk, nullptr);
	else if (Mode == EViewMode::Planning)
		SetMode(EViewMode::Walk, nullptr);
	UpdateCamera(0);
}

bool AAstronautPawn::DirectBite(double Radius, double Depth)
{
	if (Terrain->IsEditPending())
		return false;
	FVector3d Hit;
	if (!Terrain->GetTerrain().Trace(EyePosition(), ViewForward(), 200.0, Terrain->GetEdits(), Hit))
		return false;
	const FVector3d N = Terrain->Normal(Hit);
	return SubmitEdit(FEditOp::Sculpt(Hit, -N, Radius, Depth), false);
}

// ---- saves ----

FString AAstronautPawn::SavePath() const
{
	return FPaths::ProjectSavedDir() / TEXT("SaveGames") / TEXT("stellar_save.bin");
}

void AAstronautPawn::SaveGame()
{
	if (Mode == EViewMode::Walk && !State.bGrounded)
	{
		Toast(TEXT("Save while standing on the ground"), FLinearColor(1.f, 0.6f, 0.3f));
		return;
	}
	if (BeginSaveTo(SavePath()))
		Toast(TEXT("Saving..."));
	else
		Toast(TEXT("Save/load already in progress"));
}

void AAstronautPawn::LoadGame()
{
	if (Mode == EViewMode::Walk && !State.bGrounded)
	{
		Toast(TEXT("Load while standing on the ground"), FLinearColor(1.f, 0.6f, 0.3f));
		return;
	}
	if (BeginLoadFrom(SavePath()))
		Toast(TEXT("Loading..."));
	else
		Toast(TEXT("Save/load already in progress"));
}

FWorldSaveData AAstronautPawn::CaptureSave() const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarSaveSnapshot);
	FWorldSaveData D;
	D.Position = Mode == EViewMode::FreeCam ? FreeCamPosition : State.Position;
	D.Heading = Heading;
	D.Pitch = Pitch;
	D.Power = Suit.Power;
	D.bGod = Suit.bGodMode;
	D.Pace = PaceSetting;
	D.Brush = RadiusSetting;
	D.Inventory = Inventory;
	D.Credit = Credit;
	D.Edits = Terrain->GetEditsSnapshot();
	D.Structures = Planet->GetStructures()->GetSet();
	D.Factory = Planet->GetStructures()->GetFactory();
	D.bSite = Planet->HasTestSite();
	return D;
}
bool AAstronautPawn::SaveTo(const FString &Path, FString &OutError)
{
	if (IsSaveLoadPending())
	{
		OutError = TEXT("save/load already in progress");
		return false;
	}
	Terrain->FlushEdits();
	FWorldSaveContext C(Terrain->GetTerrain().Field, Terrain->Seed, Terrain->GetTerrain().LeafStride());
	const bool Ok = StellarSave::Write(Path, C, CaptureSave(), Path == RecoveredSavePath, OutError);
	if (Ok && Path == RecoveredSavePath)
		RecoveredSavePath.Reset();
	return Ok;
}
bool AAstronautPawn::LoadFrom(const FString &Path, FString &OutError)
{
	if (IsSaveLoadPending())
	{
		OutError = TEXT("save/load already in progress");
		return false;
	}
	FWorldSaveContext C(Terrain->GetTerrain().Field, Terrain->Seed, Terrain->GetTerrain().LeafStride());
	FWorldSaveResult Result = StellarSave::Read(Path, C);
	OutError = Result.Error;
	if (!Result.bSuccess)
		return false;
	RecoveredSavePath = Result.bRecovered ? Path : FString();
	ApplyLoaded(*Result.Data);
	if (Result.bRecovered)
		Toast(TEXT("Recovered the previous save from .bak"));
	return true;
}
void AAstronautPawn::ApplyLoaded(FWorldSaveData &D)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarLoadCommit);
	Terrain->SetEdits(D.Edits.ToSharedRef());
	if (D.bSite && !Planet->HasTestSite())
		Terrain->MutableTerrain().Field.SetDeposits(
			FTestSitePlan::Build(Terrain->GetTerrain(), Planet->SiteSurface, Planet->SiteUp, Planet->SiteForward).Deposits);
	AStructuresActor *S = Planet->GetStructures();
	S->Restore(MoveTemp(D.Structures), MoveTemp(D.Factory));
	CursorVersion = MAX_uint32;
	SetMode(EViewMode::Walk, Cast<APlayerController>(GetController()), false);
	State = FCharacterState();
	State.Position = D.Position;
	DropToGround();
	Heading = Orthonormal(D.Heading, State.Up, Heading);
	CamUp = State.Up;
	Pitch = D.Pitch;
	Suit.Power = D.Power;
	Suit.bGodMode = D.bGod;
	PaceSetting = D.Pace;
	RadiusSetting = D.Brush;
	Inventory = MoveTemp(D.Inventory);
	Credit = D.Credit;
	bFlightActive = false;
	JumpJet.Reset();
}
bool AAstronautPawn::BeginSaveTo(const FString &Path)
{
	if (IsSaveLoadPending())
		return false;
	PendingIOPath = Path;
	bLastIOSuccess = false;
	bQueuedSave = true;
	return true;
}
bool AAstronautPawn::BeginLoadFrom(const FString &Path)
{
	if (IsSaveLoadPending())
		return false;
	PendingIOPath = Path;
	bLastIOSuccess = false;
	FWorldSaveContext C(Terrain->GetTerrain().Field, Terrain->Seed, Terrain->GetTerrain().LeafStride());
	LoadJob = Async(EAsyncExecution::ThreadPool, [C = MoveTemp(C), Path]() { return StellarSave::Read(Path, C); });
	return true;
}
void AAstronautPawn::PollSaveLoad()
{
	if (bQueuedSave && !Terrain->IsEditPending())
	{
		bQueuedSave = false;
		FWorldSaveData D = CaptureSave();
		FWorldSaveContext C(Terrain->GetTerrain().Field, Terrain->Seed, Terrain->GetTerrain().LeafStride());
		SaveJob = Async(EAsyncExecution::ThreadPool,
						[D = MoveTemp(D), C = MoveTemp(C), Path = PendingIOPath, Keep = PendingIOPath == RecoveredSavePath]() mutable {
							FWorldSaveResult R;
							R.bSuccess = StellarSave::Write(Path, C, MoveTemp(D), Keep, R.Error);
							return R;
						});
	}
	if (SaveJob.IsValid() && SaveJob.IsReady())
	{
		const FWorldSaveResult R = SaveJob.Get();
		SaveJob.Reset();
		bLastIOSuccess = R.bSuccess;
		if (R.bSuccess && PendingIOPath == RecoveredSavePath)
			RecoveredSavePath.Reset();
		Toast(R.bSuccess ? TEXT("Saved") : TEXT("Save failed: ") + R.Error, R.bSuccess ? FLinearColor(.6f, 1, .6f) : FLinearColor(1, .3f, .3f));
	}
	// Await terrain idle without blocking a frame; input is held while an async load is pending.
	if (LoadJob.IsValid() && LoadJob.IsReady() && !Terrain->IsJobRunning() && !Terrain->IsEditPending())
	{
		FWorldSaveResult R = LoadJob.Get();
		LoadJob.Reset();
		bLastIOSuccess = R.bSuccess;
		if (R.bSuccess)
		{
			RecoveredSavePath = R.bRecovered ? PendingIOPath : FString();
			ApplyLoaded(*R.Data);
			Toast(R.bRecovered ? TEXT("Loaded backup") : TEXT("Loaded"), FLinearColor(.6f, 1, .6f));
		}
		else
			Toast(TEXT("Load failed: ") + R.Error, FLinearColor(1, .3f, .3f));
	}
}

double AAstronautPawn::WorldDensity(const FVector3d &P) const
{
	return Planet->GetStructures()->GetSet().Distance(P, Terrain->Density(P));
}

FVector3d AAstronautPawn::WorldNormal(const FVector3d &P) const
{
	constexpr double H = 0.04;
	const FVector3d Gradient(WorldDensity(P + FVector3d(H, 0, 0)) - WorldDensity(P - FVector3d(H, 0, 0)),
							 WorldDensity(P + FVector3d(0, H, 0)) - WorldDensity(P - FVector3d(0, H, 0)),
							 WorldDensity(P + FVector3d(0, 0, H)) - WorldDensity(P - FVector3d(0, 0, H)));
	return Gradient.IsNearlyZero() ? P.GetSafeNormal() : Gradient.GetSafeNormal();
}

bool AAstronautPawn::SubmitEdit(const FEditOp &Op, bool bPayPower)
{
	if (Terrain->IsEditPending())
		return false;
	const double PreviousPower = Suit.Power;
	if (bPayPower && !Suit.TryPay(FSuit::PowerPerBite))
		return false;
	TWeakObjectPtr<AAstronautPawn> Self(this);
	const bool bAccepted = Terrain->RequestEdit(Op, [Self](const FEditResult &R) {
		if (AAstronautPawn *P = Self.Get())
			P->PayOut(R);
	});
	if (!bAccepted)
		Suit.Power = PreviousPower;
	return bAccepted;
}


void AAstronautPawn::RenameBeacon()
{
	const uint32 Id = Selected != 0 ? Selected : Hovered;
	const FStructure *S = Planet->GetStructures()->GetSet().Find(Id);
	if (S == nullptr || S->Type != EStructureType::Beacon)
	{
		Toast(TEXT("Select a survey beacon in planning view, then press N"));
		return;
	}
	if (GEngine == nullptr || GEngine->GameViewport == nullptr)
		return;
	TSharedPtr<SEditableTextBox> Entry;
	TWeakObjectPtr<AAstronautPawn> Self(this);
	const auto FinishNaming = [Self, Id](const FText &Text, ETextCommit::Type Commit) {
		AAstronautPawn *P = Self.Get();
		if (P == nullptr || !P->RenameOverlay.IsValid())
			return;
		if (Commit == ETextCommit::OnEnter)
			P->Planet->GetStructures()->GetSet().RenameBeacon(Id, Text.ToString());
		const TSharedPtr<SWidget> Overlay = MoveTemp(P->RenameOverlay);
		if (GEngine && GEngine->GameViewport)
			GEngine->GameViewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
		if (APlayerController *PC = Cast<APlayerController>(P->GetController()))
		{
			PC->bShowMouseCursor = P->Mode == EViewMode::Planning;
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
	if (APlayerController *PC = Cast<APlayerController>(GetController()))
	{
		FInputModeUIOnly Input;
		Input.SetWidgetToFocus(Entry);
		PC->SetInputMode(Input);
		PC->bShowMouseCursor = true;
	}
	FSlateApplication::Get().SetKeyboardFocus(Entry);
}

void AAstronautPawn::EndPlay(const EEndPlayReason::Type Reason)
{
	if (bQueuedSave && Terrain)
	{
		Terrain->FlushEdits();
		PollSaveLoad();
	}
	if (SaveJob.IsValid())
		SaveJob.Wait();
	if (LoadJob.IsValid())
		LoadJob.Wait();
	if (RenameOverlay.IsValid() && GEngine && GEngine->GameViewport)
		GEngine->GameViewport->RemoveViewportWidgetContent(RenameOverlay.ToSharedRef());
	RenameOverlay.Reset();
	Super::EndPlay(Reason);
}
