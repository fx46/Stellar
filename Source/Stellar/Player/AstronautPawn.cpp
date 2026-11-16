#include "Player/AstronautPawn.h"
#include "Player/PlayerFrame.h"
#include "Player/PlayerKeys.h"
#include "Player/SculptBrush.h"
#include "Game/StellarWorld.h"
#include "Game/ExcavationFrontier.h"
#include "Game/Structures.h"
#include "Game/TestSite.h"
#include "Terrain/PlanetTerrainActor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "ProceduralMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"

using PlayerFrame::Orthonormal;

namespace
{
	constexpr double MotionHz = 120.0;
	constexpr double EyeOffset = 0.7; // capsule centre to eye (feet are Radius below the centre)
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

	Views = CreateDefaultSubobject<UAstronautViews>(TEXT("Views"));
	Sculpt = CreateDefaultSubobject<UAstronautSculptTool>(TEXT("SculptTool"));
	Build = CreateDefaultSubobject<UAstronautBuildTool>(TEXT("BuildTool"));
	Saves = CreateDefaultSubobject<UAstronautSaves>(TEXT("Saves"));
	Excavation = CreateDefaultSubobject<UAstronautExcavationTool>(TEXT("CutSurvey"));
	RobotProgram = CreateDefaultSubobject<URobotProgramTool>(TEXT("RobotProgram"));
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
	if (Planet && Planet->IsStarterYard())
	{
		Inventory.Add(EItemType::Stone,100); Inventory.Add(EItemType::IronIngot,40);
		Toast(TEXT("Assembly yard / R program robot / O plan / T build"));
	}
}

void AAstronautPawn::PlaceAtSite()
{
	if (Terrain == nullptr || Planet == nullptr)
		return;
	State = FCharacterState();
	State.Position = Planet->IsStarterYard() ? Planet->YardAt(-18,-9) : Planet->SiteSurface;
	if(const auto* F=Planet->GetFrontier(); F && F->GetState().bPresent) State.Position=F->At(-14,-17,0);
	DropToGround();
	Heading = Planet->IsStarterYard() ? (Planet->YardAt(-6,2)-State.Position).GetSafeNormal() : Planet->SiteForward;
	if(const auto* F=Planet->GetFrontier(); F && F->GetState().bPresent) Heading=(F->At(5,0,0)-State.Position).GetSafeNormal();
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
	if (Planet->GetStructures()->TraceBuilt(From, -Up, bHit ? FVector3d::Dist(From, Hit) : 20000.0, StructureHit))
	{
		Hit = StructureHit;
		bHit = true;
	}
	if (const auto* F=Planet->GetFrontier(); F && F->Trace(From,-Up,bHit?FVector3d::Dist(From,Hit):20000.,StructureHit)) { Hit=StructureHit;bHit=true; }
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
	const FVector3d P = Mode == EViewMode::FreeCam ? Views->FreeCamPosition : State.Position;
	const double Angle = FMath::Acos(FMath::Clamp(P.GetSafeNormal().Dot(Planet->SiteUp), -1.0, 1.0));
	return Angle * Terrain->GetTerrain().Field.GetRadius();
}

FVector3d AAstronautPawn::ViewForward() const
{
	return (Heading * FMath::Cos(Pitch) + CamUp * FMath::Sin(Pitch)).GetSafeNormal();
}

FVector3d AAstronautPawn::ViewRight() const
{
	return CamUp.Cross(Heading).GetSafeNormal();
}

FVector3d AAstronautPawn::EyePosition() const
{
	switch (Mode)
	{
	case EViewMode::FreeCam:
		return Views->FreeCamPosition;
	case EViewMode::Planning:
		return Views->PlanningEye();
	default:
		return State.Position + CamUp * (EyeOffset - EyeDip);
	}
}

void AAstronautPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Saves->Poll();
	if (Terrain == nullptr || !bPlaced)
		return;
	APlayerController *PC = Cast<APlayerController>(GetController());
	if (PC == nullptr)
		return;
	const FPlayerKeys Keys(PC);
	const double Dt = FMath::Min(double(DeltaSeconds), 0.1);

	const bool bRenaming = Build->IsRenaming();
	bToolClickConsumed = bRenaming;
	if (!bAutomated && !bRenaming && !IsLoading())
		HandleInput(Keys, float(Dt));
	switch (Mode)
	{
	case EViewMode::FreeCam:
		if (!IsLoading())
			Views->UpdateFreeCam(Keys, Dt);
		break;
	case EViewMode::Planning:
		// The astronaut keeps standing (and falling, and being dug under) while you plan.
		StepMotion(Keys, Dt, false);
		if (!IsLoading())
			Views->UpdatePlanning(Keys, Dt);
		break;
	default:
		// Input may just have opened the rename dialog or started a load: checked again.
		StepMotion(Keys, Dt, !bAutomated && !Build->IsRenaming() && !IsLoading());
		break;
	}
	UpdateTools(Keys, Dt);
	UpdateCamera(Dt);

	const double Now = GetWorld()->GetTimeSeconds();
	Toasts.RemoveAll([Now](const FHudToast &T) { return T.Until < Now; });
}

void AAstronautPawn::SetMode(EViewMode NewMode, APlayerController *PC, bool bFastTravel)
{
	if (NewMode == Mode)
		return;
	Excavation->Cancel();
	RobotProgram->Cancel();
	if (bFastTravel && Mode != EViewMode::Walk && NewMode == EViewMode::Walk && Mode == EViewMode::FreeCam)
	{
		// Leaving the free camera is fast travel: the astronaut drops to the ground below it.
		State.Position = Views->FreeCamPosition;
		DropToGround();
		CamUp = State.Up;
		Heading = Orthonormal(Heading, CamUp, Heading);
		bFlightActive = false;
		JumpJet.Reset();
	}
	if (NewMode == EViewMode::Planning)
		Views->BeginPlanning(State.Position, Heading);
	if (NewMode == EViewMode::FreeCam)
		Views->FreeCamPosition = EyePosition();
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
	Build->ClearSelection();
}

void AAstronautPawn::StepMotion(const FPlayerKeys &Keys, double Dt, bool bInput)
{
	const FPlanetTerrain &T = Terrain->GetTerrain();
	auto Density = [this](const FVector3d &P) { return WorldDensity(P); };
	auto GravityUp = [](const FVector3d &P) { return P.GetSafeNormal(); };
	auto Normal = [this](const FVector3d &P) { return WorldNormal(P); };

	const bool bShift = bInput && Keys.Boost();
	const bool bSpace = bInput && Keys.Down(EKeys::SpaceBar);
	const bool bDown = bInput && Keys.Descend();
	const double Fwd = bInput ? Keys.Axis(EKeys::W, EKeys::S) : 0, Side = bInput ? Keys.Axis(EKeys::D, EKeys::A) : 0;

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

void AAstronautPawn::UpdateCamera(double Dt)
{
	if (Mode == EViewMode::Planning)
	{
		const FVector3d Eye = Views->PlanningEye();
		const FVector3d Up = Eye.GetSafeNormal();
		const FVector WorldForward = Terrain->PlanetDirToWorld((Views->PlanFocus - Eye).GetSafeNormal());
		SetActorLocationAndRotation(Terrain->PlanetToWorld(Eye), FRotationMatrix::MakeFromXZ(WorldForward, Terrain->PlanetDirToWorld(Up)).ToQuat());
		return;
	}
	const FVector3d TargetUp = Mode == EViewMode::FreeCam ? Views->FreeCamPosition.GetSafeNormal() : State.Up;
	const FVector3d OldUp = CamUp;
	CamUp = Dt > 0 ? PlayerOrientation::SmoothUp(CamUp, TargetUp, 10.0, Dt) : TargetUp;
	Heading = Orthonormal(PlayerOrientation::Transport(Heading, OldUp, CamUp), CamUp, Heading);

	const FVector WorldForward = Terrain->PlanetDirToWorld(ViewForward());
	const FVector WorldUp = Terrain->PlanetDirToWorld(CamUp);
	SetActorLocationAndRotation(Terrain->PlanetToWorld(EyePosition()), FRotationMatrix::MakeFromXZ(WorldForward, WorldUp).ToQuat());
}

void AAstronautPawn::UpdateTools(const FPlayerKeys &Keys, double Dt)
{
	if(bCleanCapture) { Cursor->SetVisibility(false);return; }
	if (Excavation->IsEditing() || RobotProgram->IsEditing() || bToolClickConsumed)
	{
		Cursor->SetVisibility(false);
		Sculpt->Idle();
		Build->HidePreview();
		return;
	}
	const FPlanetTerrain &T = Terrain->GetTerrain();
	const FTerrainEdits *Edits = Terrain->GetEdits();
	const bool bBuilding = Build->bBuildMode;

	// What the view points at: the crosshair, or in the planning view the mouse cursor.
	FVector3d From = EyePosition(), Dir = ViewForward();
	double Range = Suit.bGodMode ? SculptBrush::GodReach + 20 : SculptBrush::Reach + 20;
	if (Mode == EViewMode::Planning)
	{
		FVector WorldPos, WorldDir;
		if (!bAutomated && Keys.PC->DeprojectMousePositionToWorld(WorldPos, WorldDir))
			Dir = Terrain->WorldDirToPlanet(WorldDir).GetSafeNormal();
		else
			Dir = (Views->PlanFocus - From).GetSafeNormal();
		Range = 30000;
	}
	else if (bBuilding)
		Range = Suit.bGodMode ? 140 : BuildReach + 10;
	FVector3d Hit;
	bool bHit = Mode != EViewMode::FreeCam && T.Trace(From, Dir, Range, Edits, Hit);
	if (Mode == EViewMode::Planning || bBuilding)
	{
		FVector3d StructureHit;
		if (Planet->GetStructures()->TraceBuilt(From, Dir, bHit ? FVector3d::Dist(From, Hit) : Range, StructureHit))
		{
			Hit = StructureHit;
			bHit = true;
		}
	}

	Build->UpdateInspect(Hit, bHit);
	if (Mode == EViewMode::Walk && !bBuilding)
		Build->UpdateInteract(Keys);

	if (bBuilding && Mode != EViewMode::FreeCam)
	{
		Sculpt->Idle();
		Build->UpdateBuild(Keys, Hit, bHit, Mode == EViewMode::Planning || Suit.bGodMode || (bHit && FVector3d::Dist(State.Position, Hit) <= BuildReach));
		return;
	}
	Build->HidePreview();

	if (Mode != EViewMode::Walk)
	{
		Sculpt->Idle();
		// Selecting in the planning view.
		if (Mode == EViewMode::Planning && !bAutomated && Keys.Pressed(EKeys::LeftMouseButton))
			Build->SelectHovered();
		return;
	}
	Sculpt->Update(Keys, Hit, bHit, Dt);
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
	Views->FreeCamPosition = Eye;
	CamUp = Eye.GetSafeNormal();
	const FVector3d Dir = (Target - Eye).GetSafeNormal();
	Heading = Orthonormal(Dir, CamUp, Heading);
	Pitch = FMath::Asin(FMath::Clamp(Dir.Dot(CamUp), -0.999, 0.999));
	UpdateCamera(0);
}

void AAstronautPawn::DirectPlanning(const FVector3d &Focus, double Distance, double PitchDeg, const FVector3d &InHeading)
{
	SetMode(EViewMode::Planning, nullptr);
	Views->PlanFocus = Focus;
	Views->PlanDistance = Distance;
	Views->PlanPitch = FMath::DegreesToRadians(PitchDeg);
	Views->PlanHeading = Orthonormal(InHeading, Focus.GetSafeNormal(), Views->PlanHeading);
	UpdateCamera(0);
}

void AAstronautPawn::DirectReturn()
{
	if (Mode == EViewMode::FreeCam || Mode == EViewMode::Planning)
		SetMode(EViewMode::Walk, nullptr);
	UpdateCamera(0);
}

int32 AAstronautPawn::DirectDeliver(uint32 Target, EItemType Item, int32 Amount)
{
	return Planet->GetStructures()->GetFactory().Deliver(Inventory, Target, Item, Amount);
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

// ---- saves: what the player contributes; UAstronautSaves runs the transaction ----

FWorldSaveData AAstronautPawn::CaptureSave() const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarSaveSnapshot);
	FWorldSaveData D;
	D.Position = Mode == EViewMode::FreeCam ? Views->FreeCamPosition : State.Position;
	D.Heading = Heading;
	D.Pitch = Pitch;
	D.Power = Suit.Power;
	D.bGod = Suit.bGodMode;
	D.Pace = Sculpt->PaceSetting;
	D.Brush = Sculpt->RadiusSetting;
	D.Inventory = Inventory;
	D.Credit = Credit;
	D.Edits = Terrain->GetEditsSnapshot();
	D.Structures = Planet->GetStructures()->GetSet();
	D.Factory = Planet->GetStructures()->GetFactory();
	D.Roads = Planet->GetStructures()->GetRoads();
	D.Haulers = Planet->GetStructures()->GetHaulers();
	D.bSite = Planet->HasTestSite();
	D.bStarterYard = Planet->IsStarterYard();
	if (const auto* F = Planet->GetFrontier()) D.Frontier = F->GetState();
	return D;
}

void AAstronautPawn::ApplyLoaded(FWorldSaveData &D)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarLoadCommit);
	Planet->PrepareSavedScenario(D.bStarterYard,D.bSite,D.Frontier.bPresent);
	Terrain->SetEdits(D.Edits.ToSharedRef());
	if (D.bSite && !Planet->HasTestSite())
		Terrain->MutableTerrain().Field.SetDeposits(
			FTestSitePlan::Build(Terrain->GetTerrain(), Planet->SiteSurface, Planet->SiteUp, Planet->SiteForward).Deposits);
	AStructuresActor *S = Planet->GetStructures();
	S->Restore(MoveTemp(D.Structures), MoveTemp(D.Factory), MoveTemp(D.Roads), MoveTemp(D.Haulers));
	Planet->PrepareSavedFrontier(D.Frontier.bPresent,D.bStarterYard);
	if (auto* F = Planet->GetFrontier()) F->Restore(D.Frontier);
	Planet->FinishSavedScenario(D.bStarterYard);
	Build->ClearSelection();
	Sculpt->InvalidateCursor();
	SetMode(EViewMode::Walk, Cast<APlayerController>(GetController()), false);
	State = FCharacterState();
	State.Position = D.Position;
	DropToGround();
	Heading = Orthonormal(D.Heading, State.Up, Heading);
	CamUp = State.Up;
	Pitch = D.Pitch;
	Suit.Power = D.Power;
	Suit.bGodMode = D.bGod;
	Sculpt->PaceSetting = D.Pace;
	Sculpt->RadiusSetting = D.Brush;
	Inventory = MoveTemp(D.Inventory);
	Credit = D.Credit;
	bFlightActive = false;
	JumpJet.Reset();
}

double AAstronautPawn::WorldDensity(const FVector3d &P) const
{
	const double D = Planet->GetStructures()->GetRoads().FloorDistance(P,Planet->GetStructures()->GetSet().Distance(P,Terrain->Density(P)));
	return Planet->GetFrontier() ? Planet->GetFrontier()->Distance(P, D) : D;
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

void AAstronautPawn::EndPlay(const EEndPlayReason::Type Reason)
{
	Saves->Finish();
	Build->CloseRename();
	Super::EndPlay(Reason);
}
