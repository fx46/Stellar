#include "Game/ExcavationFrontier.h"
#include "Game/StellarWorld.h"
#include "Game/TestSite.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Game/QuarryDressing.h"
#include "Game/Plumes.h"
#include "Game/Ambience.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Stellar.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/AudioComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Player/AstronautPawn.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "HAL/IConsoleManager.h"

using Stellar::UU;

AExcavationFrontier::AExcavationFrontier()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	PrimaryActorTick.TickInterval = 1.f / 30.f;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("FrontierRoot"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;
}

FVector3d AExcavationFrontier::At(double X, double Y, double Z) const
{
	return Origin + Forward * X + Right * Y + Up * Z;
}

void AExcavationFrontier::Setup(AStellarWorld *World)
{
	Planet = World;
	Terrain = World->GetTerrain();
	const FTestSitePlan &S = World->GetTestSite();
	Up = S.Up;
	Forward = S.Forward;
	Right = S.Right;
	const double Floor = (S.RampBottom - S.Centre).Dot(Up);
	Origin = S.At(-3, -101, Floor);
	SetActorLocationAndRotation(Terrain->PlanetToWorld(Origin),
								FRotationMatrix::MakeFromXZ(Terrain->PlanetDirToWorld(Forward), Terrain->PlanetDirToWorld(Up)).ToQuat());
	State.bPresent = true;
	// Existing regression scenarios remain deterministic; the frontier's own gate starts it.
	const TCHAR *Cmd = FCommandLine::Get();
	State.bEnabled = !(FCString::Strifind(Cmd, TEXT("-gate=")) || FCString::Strifind(Cmd, TEXT("-trial=")) ||
					   FCString::Strifind(Cmd, TEXT("-quickbench=")) || FCString::Strifind(Cmd, TEXT("-visualbench=")) ||
					   FCString::Strifind(Cmd, TEXT("-shots=")));
	AuthorSite();
	BuildVisuals();
	if (!FParse::Param(FCommandLine::Get(), TEXT("noquarrydress")))
	{
		Dressing = GetWorld()->SpawnActor<AQuarryDressing>();
		Dressing->Setup(World, this);
	}
	UE_LOG(LogStellar, Display, TEXT("Excavation frontier: %d instance batches, ore depot #%u, spoil depot #%u"), NumBatches(),
		   State.OreDepot, State.SpoilDepot);
}

void AExcavationFrontier::AuthorSite()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarFrontierAuthor);
	const FTestSitePlan &S = Planet->GetTestSite();
	AStructuresActor *St = Planet->GetStructures();
	const double Floor = (Origin - S.Centre).Dot(Up);
	TArray<FEditOp> Ops;
	Ops.Add(FEditOp::Flatten(S.At(-2, -100, Floor), Up, Forward, 25, 21, 38, 0, 1.5));
	// A shallow starter cut makes the head meet real rock; subsequent cuts are live transactions.
	Ops.Add(FEditOp::Carve(At(23.6, 0, 5), 4.1));
	TArray<TPair<FVector3d, FVector3d>> Roads;
	auto Road = [&](const FVector3d &A, const FVector3d &B)
	{
		const int32 N = FMath::Max(1, FMath::CeilToInt(FVector3d::Dist(A, B) / 48.));
		for (int32 I = 0; I < N; ++I)
		{
			const FVector3d P = FMath::Lerp(A, B, double(I) / N), Q = FMath::Lerp(A, B, double(I + 1) / N);
			const FVector3d Flat = Q - P - Up * (Q - P).Dot(Up);
			const double Run = Flat.Length();
			Ops.Add(FEditOp::Flatten((P + Q) * .5, Up, Flat / Run, Run * .5 + 3, 6, 40, (Q - P).Dot(Up) / Run, 1.5));
			Roads.Add({P, Q});
		}
	};
	const double RampRun = FMath::Max(150., FMath::Abs(Floor) / .085), EndY = -89 + RampRun;
	Road(S.At(-27, -110, Floor), S.At(-27, -89, Floor));
	Road(S.At(-27, -89, Floor), S.At(-45, -89, Floor));
	Road(S.At(-45, -89, Floor), S.At(-45, EndY, 0));
	Road(S.At(-45, EndY, 0), S.At(-12, EndY, 0));
	Road(S.At(-12, EndY, 0), S.At(-12, 8, 0));
	Road(S.At(-12, 8, 0), S.At(-8, 8, 0));
	Terrain->ApplyNow(Ops);
	if (!FParse::Param(FCommandLine::Get(), TEXT("noquarrydress"))) ChipQuarryFaces();
	TArray<FDeposit> Deposits = S.Deposits;
	FDeposit Iron;
	Iron.Center = At(31, 0, 5);
	Iron.Radius = 3.2;
	Iron.Material = EGeoMaterial::IronOre;
	Iron.Name = TEXT("Frontier surveyed iron seam");
	Deposits.Add(Iron);
	Terrain->MutableTerrain().Field.SetDeposits(Deposits);
	auto Depot = [&](const FVector3d &P, const TCHAR *Name)
	{
		FPlacementCheck C;
		C.bValid = true;
		C.Position = P;
		C.Up = Up;
		C.Forward = -Forward;
		const uint32 Id = St->Place(C, EStructureType::Depot);
		return Id;
	};
	State.OreDepot = Depot(At(-15, 17, 0), TEXT("Drill ore loading"));
	State.SpoilDepot = Depot(At(-19, -10, 0), TEXT("Drill spoil bin"));
	for (const auto &R : Roads)
	{
		const FRoadCheck C = St->CheckRoad(R.Key, R.Value, false);
		if (C.bValid)
			St->PlaceRoad(C);
		else
			UE_LOG(LogStellar, Error, TEXT("Frontier road rejected: %s"), *C.Reason);
	}
	if (const FStructure *Ore = St->GetSet().At(S.OreDepot))
		St->PlaceHauler(State.OreDepot, Ore->Id);
	if (const FStructure *Spoil = St->GetSet().At(S.FarDepot))
		St->PlaceHauler(State.SpoilDepot, Spoil->Id);
}

void AExcavationFrontier::ChipQuarryFaces()
{
	// Positive-only sculpting removes weathered face pockets without filling the working floor.
	// Keep the live cutter volume and the older cavern/ramp openings intact.
	TArray<FEditOp> Chips;
	FRandomStream Rng(31819);
	TArray<FEditOp> Benches;
	for (double Side : {-1.,1.})
		for (double X : {-16.,17.})
		{
			if (Side < 0 && X < 0) continue; // retain the walking-height observation spur
			const double Edge = Side > 0 ? 22. : 20.;
			const double Floor = 3.6 + Rng.FRandRange(-.4f,.7f);
			Benches.Add(FEditOp::CarveBox(At(X,Side*(Edge+1.5),20),Up,Forward,5.8,3.8,20-Floor));
			Benches.Add(FEditOp::CarveBox(At(X+.7,Side*(Edge+4.3),23),Up,Forward,5.3,4.4,23-8.8));
		}
	for (double Y : {-15.5,15.5})
	{
		Benches.Add(FEditOp::CarveBox(At(28,Y,20),Up,Forward,4.8,5.2,16.2));
		Benches.Add(FEditOp::CarveBox(At(31,Y+.5,23),Up,Forward,5.3,4.8,14.1));
	}
	Terrain->ApplyNow(Benches);
	for (double Side : {-1., 1.})
		for (double X : {-17., -9., 17.})
			for (double Z : {3., 7., 11.})
			{
				if (Side < 0 && X < -12) continue;
				FVector3d Hit;
				if (Terrain->GetTerrain().Trace(At(X,0,Z), Right*Side, 32, Terrain->GetEdits(), Hit))
					Chips.Add(FEditOp::Sculpt(Hit, Right*Side, Rng.FRandRange(2.5f,3.8f), Rng.FRandRange(1.8f,3.4f)));
			}
	for (double Y : {-17., -11., 11., 17.})
		for (double Z : {3., 7., 11.})
		{
			FVector3d Hit;
			if (Terrain->GetTerrain().Trace(At(0,Y,Z), Forward, 33, Terrain->GetEdits(), Hit))
				Chips.Add(FEditOp::Sculpt(Hit, Forward, Rng.FRandRange(2.3f,3.5f), Rng.FRandRange(.8f,1.8f)));
		}
	Terrain->ApplyNow(Chips);
}

FKit::FMeshes AExcavationFrontier::LoadMeshes()
{
	FKit::FMeshes M;
	auto Load = [&](const TCHAR *Name, const TCHAR *Fallback)
	{
		const FString Path = FString::Printf(TEXT("/Game/Visual/Meshes/SM_Frontier_%s.SM_Frontier_%s"), Name, Name);
		UStaticMesh *Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
		if (!Mesh && Fallback)
			Mesh = LoadObject<UStaticMesh>(nullptr, Fallback);
		MeshAssets.Add(Mesh);
		return Mesh;
	};
	M.Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Visual/Meshes/SM_BevelBox.SM_BevelBox"));
	M.Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	M.Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	M.Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	M.Wheel = Load(TEXT("Wheel"), nullptr);
	M.Tire = Load(TEXT("Tire"), nullptr);
	M.Cutter = Load(TEXT("Cutter"), nullptr);
	M.Beam = Load(TEXT("Beam"), nullptr);
	M.Grating = Load(TEXT("Grating"), nullptr);
	M.Tread = Load(TEXT("Tread"), nullptr);
	MeshAssets.Append({M.Cube, M.Cylinder, M.Sphere, M.Cone});
	return M;
}

FStandInPalette AExcavationFrontier::Palette()
{
	auto Mat = [&](uint8 R, uint8 G, uint8 B, float Rough = .7f, float Metal = .0f, float Glow = 0.f)
	{ return Planet->SolidMaterial(FLinearColor::FromSRGBColor(FColor(R, G, B)), Rough, Metal, Glow); };
	FStandInPalette P;
	P.Paint = Mat(148, 123, 72, .64f, .25f);
	P.PaintDark = Mat(85, 82, 70, .76f, .25f);
	P.Rust = Mat(93, 55, 36, .9f, .15f);
	P.Steel = Mat(115, 122, 125, .38f, .8f);
	P.SteelDark = Mat(37, 45, 48, .61f, .65f);
	P.Rubber = Mat(23, 25, 24, .94f);
	P.Concrete = Mat(128, 127, 116, .94f);
	P.ConcreteDark = Mat(68, 72, 70, .95f);
	P.Accent = Mat(203, 119, 40, .65f, .1f);
	P.Window = Mat(15, 31, 34, .2f, .45f);
	P.Lamp = Mat(255, 209, 144, .5f, 0, 7);
	P.Suit = Mat(197, 101, 40);
	P.Helmet = Mat(198, 201, 192);
	P.Visor = P.Window;
	return P;
}

USceneComponent *AExcavationFrontier::Group(USceneComponent *Parent, const FVector &Offset)
{
	USceneComponent *C = NewObject<USceneComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetupAttachment(Parent);
	C->SetRelativeLocation(Offset * UU);
	C->RegisterComponent();
	return C;
}

void AExcavationFrontier::SolidBox(FKit &K, UMaterialInterface *M, const FVector &Center, const FVector &Size)
{
	K.Box(M, Center, Size);
	Solids.Add(FBox3d(Center - Size * .5, Center + Size * .5));
}

void AExcavationFrontier::BuildVisuals()
{
	const FKit::FMeshes M = LoadMeshes();
	const FStandInPalette P = Palette();
	FKit K(this, Root, M);
	StandIns::DrillChassis(K, P);
	// Collision is deliberately simple and stable: chassis, service decks and ordinary steps.
	Solids.Add(FBox3d(FVector(-14, -7, .2), FVector(12, 7, 4.9)));
	for (double Y : {-5., 5.})
		Solids.Add(FBox3d(FVector(-14, Y - .75, 5.5), FVector(10, Y + .75, 5.7)));
	for (int32 I = 0; I < 32; ++I)
		Solids.Add(FBox3d(FVector(-23.145 + I * .28, -5.6, .115 + I * .175), FVector(-22.855 + I * .28, -4.4, .235 + I * .175)));
	HeadSlide = Group(Root, FVector(21, 0, 5));
	Cutter = Group(HeadSlide);
	FKit Head(this, Cutter, M);
	StandIns::DrillHead(Head, P);
	FeedRam = Group(Root, FVector(14, 0, 5));
	FKit Ram(this, FeedRam, M);
	Ram.Cyl(P.Steel, FVector::ZeroVector, .55, 14, FRotator(90, 0, 0));
	// A gallery beside the machine. The walking path stays clear of the cutting envelope.
	for (double X : {-20., -12., -4., 4., 12., 20.})
	{
		K.BeamBetween(P.SteelDark, FVector(X, 9, 0), FVector(X, 9, 3), .3);
		K.BeamBetween(P.SteelDark, FVector(X, 11, 0), FVector(X, 11, 3), .3);
	}
	K.ServiceDeck(P.SteelDark, P.Steel, FVector(0, 10, 3), 42, 2);
	Solids.Add(FBox3d(FVector(-21, 9, 2.94), FVector(21, 11, 3.06)));
	for (int32 I = 0; I < 17; ++I)
		SolidBox(K, P.Steel, FVector(-20, 15.5 - I * .28, .175 + I * .175), FVector(1.4, .31, .12));
	K.PipeBetween(P.Accent, FVector(-20.8, 15.5, 1.2), FVector(-20.8, 11.02, 4.0), .04);
	// Intake/outlet chutes connect the machine to its two local bins, visibly rather than remotely.
	for (double Y : {-10., 16.})
	{
		K.Box(P.SteelDark, FVector(-13, Y * .5, 6.2), FVector(2.2, FMath::Abs(Y), .35));
		for (double S : {-1., 1.})
			K.Box(P.PaintDark, FVector(-13 + S * 1.1, Y * .5, 6.65), FVector(.12, FMath::Abs(Y), .85));
		K.BeamBetween(P.Steel, FVector(-13, Y, 0), FVector(-13, Y, 6.2), .2);
	}
	// Spoil turns into its bin, while both chutes drop through short enclosed spouts.
	K.Box(P.SteelDark, FVector(-16, -10, 6.2), FVector(6, 2.2, .35));
	for (double Y : {-11.1, -8.9})
		K.Box(P.PaintDark, FVector(-16, Y, 6.65), FVector(6, .12, .85));
	K.Cyl(P.SteelDark, FVector(-19, -10, 5.1), .65, 2.2);
	K.Cyl(P.SteelDark, FVector(-13, 16, 5.1), .65, 2.2);
	// Repeated tunnel ribs follow the finished starter opening. Future cut is left as exposed rock.
	for (double X : {22., 25.})
	{
		for (double Y : {-4.5, 4.5})
		{
			SolidBox(K, P.Concrete, FVector(X, Y, 2.7), FVector(.65, .8, 5.4));
			K.BeamBetween(P.Steel, FVector(X, Y, 5.4), FVector(X, Y * .7, 8.5), .28);
		}
		K.BeamBetween(P.SteelDark, FVector(X, -3.2, 8.5), FVector(X, 3.2, 8.5), .5);
	}
	// Real local work lights: few, shadowless, bounded, with emissive housings for the distant view.
	auto Light = [&](const FVector &Local, const FLinearColor &Color, float Lumens, float Radius)
	{
		UPointLightComponent *L = NewObject<UPointLightComponent>(this);
		L->SetupAttachment(Root);
		L->SetRelativeLocation(Local * UU);
		L->SetMobility(EComponentMobility::Movable);
		L->SetIntensityUnits(ELightUnits::Lumens);
		L->SetIntensity(Lumens);
		L->SetLightColor(Color);
		L->SetAttenuationRadius(Radius * UU);
		L->SetCastShadows(false);
		L->SetVolumetricScatteringIntensity(.25f);
		L->RegisterComponent();
		Lights.Add(L);
		K.Box(P.SteelDark, Local + FVector(0, 0, .04), FVector(.24, .64, .18));
		K.Box(P.Lamp, Local - FVector(0, 0, .065), FVector(.16, .5, .025));
	};
	Light(FVector(22, -3.3, 7), FLinearColor(.28f, .7f, .8f), 1800, 14);
	Light(FVector(22, 3.3, 7), FLinearColor(.28f, .7f, .8f), 1800, 14);
	Light(FVector(-7, 7, 7), FLinearColor(1, .65f, .32f), 2200, 16);
	Light(FVector(-8, -7, 5.2), FLinearColor(.8f, .86f, 1.f), 1600, 12);
	Light(FVector(4, -7, 5.2), FLinearColor(.8f, .86f, 1.f), 1600, 12);
	if (!FParse::Param(FCommandLine::Get(), TEXT("noquarrydress")))
	{
		// Maintained floodlights belong to the gallery and loading bay, with ordinary-size posts.
		for (const FVector Base : {FVector(18,11,3),FVector(-17,-14,0)})
		{
			const FVector Top = Base + FVector(0,0,3.5);
			K.BeamBetween(P.SteelDark,Base,Top,.12);
			K.Box(P.ConcreteDark,Base,FVector(.45,.45,.16));
			K.PipeBetween(P.Rubber,Base+FVector(.08,0,.1),Top+FVector(.08,0,0),.018);
			Light(Top,FLinearColor(.67f,.78f,.8f),Base.Z>1 ? 2600 : 3200,18);
		}
	}
	// Work lamps/supports in the original cavern establish a second, cooler industrial space.
	const FTestSitePlan &Site = Planet->GetTestSite();
	const FVector3d Cav = Site.Chamber - Origin;
	const FVector C(Cav.Dot(Forward), Cav.Dot(Right), Cav.Dot(Up));
	for (double Y : {C.Y - 3, C.Y + 3})
	{
		for (double X : {-3.5, 3.5})
			K.BeamBetween(P.SteelDark, FVector(C.X + X, Y, C.Z), FVector(C.X + X, Y, C.Z + 5.5), .24);
		K.BeamBetween(P.SteelDark, FVector(C.X - 3.5, Y, C.Z + 5.5), FVector(C.X + 3.5, Y, C.Z + 5.5), .3);
		Light(FVector(C.X, Y, C.Z + 5), FLinearColor(.25f, .55f, .65f), 600, 10);
	}
	// A maintained service bay: pump skids, isolated manifolds, cables and a normal-sized console.
	// This is the site's art kit; it is not a simulated reactor or new production recipe.
	const FVector Base = C + FVector(2.5, 0, .2);
	SolidBox(K, P.SteelDark, Base, FVector(2, 4, .4));
	for (double Y : {-1.1, 1.1})
	{
		K.Box(P.SteelDark, C + FVector(3, Y, .45), FVector(1.2, 1.2, .2));
		K.Cyl(P.Steel, C + FVector(3, Y, 2.1), .55, 3.1);
		for (double Z : {.7, 3.4})
			K.Cyl(P.PaintDark, C + FVector(3, Y, Z), .62, .14);
		K.PipeBetween(P.Rust, C + FVector(3, Y, 3.7), C + FVector(3, -2, 3.7), .14);
		K.PipeBetween(P.SteelDark, C + FVector(2, Y, .8), C + FVector(2, Y, 2), .22);
	}
	SolidBox(K, P.PaintDark, C + FVector(1.6, 0, 1.5), FVector(.35, 1.3, 1.8));
	K.Box(P.SteelDark, C + FVector(1.6, 0, .5), FVector(.2, .8, .4));
	K.Box(P.Window, C + FVector(1.4, 0, 1.8), FVector(.025, .95, .65));
	UMaterialInterface *Readout = Planet->SolidMaterial(FLinearColor(.1f, .5f, .6f), .5f, 0, 3.f);
	for (int32 I = 0; I < 5; ++I)
		K.Box(Readout, C + FVector(1.38, -.36 + I * .17, 1.8), FVector(.02, .06, .34));
	K.PipeBetween(P.Rubber, C + FVector(3, -2, 3.7), C + FVector(-3, -2, 3.7), .055);
	K.PipeBetween(P.SteelDark, C + FVector(1, 1, 0), C + FVector(1, 1, 2.65), .035);
	Light(C + FVector(1, 1, 2.6), FLinearColor(1, .45f, .15f), 450, 7);
	const FVector Wind = Terrain->PlanetDirToWorld((-Right * .85 + Forward * .5).GetSafeNormal());
	for (const FKit::FPlume &Plume : K.GetPlumes())
		if (auto *E = Plumes::Add(this, Root, Plume, Wind))
			WorkingPlumes.Add(E);
	if (auto *Dust = Plumes::Add(this, HeadSlide, {FVector(2, 0, -3), FKit::EPlume::Dust, .35}, Wind))
		WorkingPlumes.Add(Dust);
	DrillSound = UStellarAmbience::MakeLoop(this, HeadSlide, TEXT("SW_Drill"), UStellarAmbience::BigMachine(), .35f, false);
	for (UInstancedStaticMeshComponent *Plume : WorkingPlumes)
		Plume->SetVisibility(false);
}

int32 AExcavationFrontier::NumBatches() const
{
	TArray<UInstancedStaticMeshComponent *> C;
	GetComponents(C);
	return C.Num();
}

void AExcavationFrontier::Restore(const FExcavationState &InState)
{
	++Epoch;
	bCutPending = false;
	Clock = 0;
	TransferClock = 0;
	State = InState;
	SetActorHiddenInGame(!State.bPresent);
	SetWorking(false);
	TArray<FDeposit> Deposits = Planet->GetTestSite().Deposits;
	if (State.bPresent)
	{
		FDeposit D;
		D.Center = At(31, 0, 5);
		D.Radius = 3.2;
		D.Material = EGeoMaterial::IronOre;
		D.Name = TEXT("Frontier surveyed iron seam");
		Deposits.Add(D);
	}
	Terrain->MutableTerrain().Field.SetDeposits(Deposits);
	if (Dressing) Dressing->InvalidateGround();
}

FString AExcavationFrontier::Status() const
{
	if (!State.bPresent)
		return TEXT("");
	if (State.Advance >= State.PlanMetres - 1e-6)
		return TEXT("Cut plan complete");
	if (!State.bEnabled)
		return TEXT("Drill paused");
	if (!Planet->GetStructures()->GetSet().Find(State.OreDepot) || !Planet->GetStructures()->GetSet().Find(State.SpoilDepot))
		return TEXT("Drill stopped: restore a depot at each loading chute");
	if (State.Buffer.FreeSpace() < State.CutReservation)
		return TEXT("Drill waiting: clear ore / spoil storage");
	return bCutPending ? TEXT("Drilling rock") : TEXT("Drill advancing");
}

void AExcavationFrontier::SetWorking(bool bOn)
{
	if (bWorking == bOn)
		return;
	bWorking = bOn;
	for (UInstancedStaticMeshComponent *Plume : WorkingPlumes)
		if (Plume)
			Plume->SetVisibility(bOn);
	if (DrillSound)
	{
		if (bOn)
			DrillSound->Play();
		else
			DrillSound->FadeOut(.4f, 0);
	}
}

void AExcavationFrontier::Simulate(double Dt)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarFrontierSimulation);
	if (DrillSound)
		if (const auto *Volume = IConsoleManager::Get().FindConsoleVariable(TEXT("stellar.Volume")))
			if (AudioVolume != Volume->GetFloat())
			{
				AudioVolume = Volume->GetFloat();
				DrillSound->SetVolumeMultiplier(.35f * AudioVolume);
			}
	AStructuresActor *St = Planet->GetStructures();
	// Reconnect a paid replacement at a missing bin's physical chute, never an arbitrary depot.
	if (!St->GetSet().Find(State.OreDepot))
		if (const auto *Bin = St->GetSet().Nearest(EStructureType::Depot, At(-15, 17, 0), 1.0))
			State.OreDepot = Bin->Id;
	if (!St->GetSet().Find(State.SpoilDepot))
		if (const auto *Bin = St->GetSet().Nearest(EStructureType::Depot, At(-19, -10, 0), 1.0))
			State.SpoilDepot = Bin->Id;
	// A loading chute only feeds its own nearby bin. A moved/deleted bin cannot remotely receive.
	TransferClock = FMath::Min(TransferClock + Dt * 12, 24.);
	const int32 Budget = FMath::FloorToInt(TransferClock);
	int32 Left = Budget;
	TArray<EItemType> Types;
	State.Buffer.Contents().GetKeys(Types);
	Types.Sort([](EItemType A, EItemType B) { return uint8(A) < uint8(B); });
	for (EItemType Item : Types)
	{
		const uint32 Id = Item == EItemType::Stone ? State.SpoilDepot : State.OreDepot;
		const FStructure *Bin = St->GetSet().Find(Id);
		if (Left <= 0)
			break;
		if (Bin && FVector3d::Dist(Bin->Position, At(Item == EItemType::Stone ? -19 : -15, Item == EItemType::Stone ? -10 : 17, 0)) < 1.0)
			Left -= St->GetFactory().Deliver(State.Buffer, Id, Item, Left);
	}
	TransferClock -= Budget - Left;
	if (!State.CanCut() || !St->GetSet().Find(State.OreDepot) || !St->GetSet().Find(State.SpoilDepot))
	{
		SetWorking(false);
		Clock = 0;
		return;
	}
	SetWorking(true);
	Clock = FMath::Min(Clock + Dt, 8.0);
	const FVector3d Face = At(24 + State.Advance + State.StepMetres, 0, 5);
	const double Hardness = Terrain->GetTerrain().Field.Geology(Face, -Terrain->GetTerrain().Field.Density(Face)).Hardness;
	if (Clock < 1.4 * FMath::Clamp(Hardness, .5, 4.) || bCutPending || Terrain->IsEditPending() || St->IsGradingPending())
		return;
	if (const auto *PC = GetWorld()->GetFirstPlayerController())
		if (const auto *P = Cast<AAstronautPawn>(PC->GetPawn()); P && P->IsSaveLoadPending())
			return;
	const uint32 Ticket = Epoch;
	TWeakObjectPtr<AExcavationFrontier> Self(this);
	const FEditOp Cut = FEditOp::Carve(At(24 + State.Advance + State.StepMetres, 0, 5), State.CutRadius);
	bCutPending = Terrain->RequestEdit(Cut,
									   [Self, Ticket](const FEditResult &R)
									   {
										   if (auto *F = Self.Get(); F && F->Epoch == Ticket)
										   {
											   F->State.Commit(R);
											   F->bCutPending = false;
										   }
									   });
	if (bCutPending)
		Clock = 0;
}

void AExcavationFrontier::Animate(double Dt)
{
	const APlayerController *PC = GetWorld()->GetFirstPlayerController();
	const bool Near = PC && PC->PlayerCameraManager &&
					  FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), GetActorLocation()) < FMath::Square(1200 * UU);
	for (UPointLightComponent *L : Lights)
		if (L && L->IsVisible() != Near)
			L->SetVisibility(Near);
	if (!Near)
		return;
	if (bWorking)
		Spin = FMath::Fmod(Spin + Dt * 32, 360.);
	if (bWorking)
		Cutter->SetRelativeRotation(FRotator(0, 0, Spin));
	if (ShownAdvance != State.Advance)
	{
		ShownAdvance = State.Advance;
		HeadSlide->SetRelativeLocation(FVector(21 + State.Advance, 0, 5) * UU);
		FeedRam->SetRelativeLocation(FVector(14 + State.Advance * .5, 0, 5) * UU);
		FeedRam->SetRelativeScale3D(FVector(1 + State.Advance / 14, 1, 1));
	}
}

void AExcavationFrontier::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!State.bPresent || !Terrain)
		return;
	SimulationClock = FMath::Min(SimulationClock + double(Dt), .5);
	while (SimulationClock >= .1)
	{
		Simulate(.1);
		SimulationClock -= .1;
	}
	Animate(Dt);
}

double AExcavationFrontier::Distance(const FVector3d &P, double Limit) const
{
	if (!State.bPresent || FVector3d::DistSquared(P, Origin) > 100 * 100)
		return Limit;
	const FVector3d D = P - Origin;
	const FVector3d Local(D.Dot(Forward), D.Dot(Right), D.Dot(Up));
	for (const FBox3d &B : Solids)
	{
		const FVector3d Q = (Local - B.GetCenter()).GetAbs() - B.GetExtent();
		const double V =
			FVector3d(FMath::Max(Q.X, 0.), FMath::Max(Q.Y, 0.), FMath::Max(Q.Z, 0.)).Length() + FMath::Min(FMath::Max3(Q.X, Q.Y, Q.Z), 0.);
		Limit = FMath::Min(Limit, V);
	}
	return Limit;
}

bool AExcavationFrontier::Trace(const FVector3d &From, const FVector3d &Dir, double Reach, FVector3d &Hit) const
{
	if (!State.bPresent)
		return false;
	const FVector3d Q = From - Origin;
	const FVector3d A(Q.Dot(Forward), Q.Dot(Right), Q.Dot(Up));
	const FVector3d D(Dir.Dot(Forward), Dir.Dot(Right), Dir.Dot(Up));
	bool Found = false;
	double Best = Reach;
	for (const FBox3d &B : Solids)
	{
		double Enter = 0, Exit = Best;
		bool Intersects = true;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (FMath::Abs(D[Axis]) < 1e-12)
			{
				if (A[Axis] < B.Min[Axis] || A[Axis] > B.Max[Axis])
					Intersects = false;
				continue;
			}
			double Lo = (B.Min[Axis] - A[Axis]) / D[Axis], Hi = (B.Max[Axis] - A[Axis]) / D[Axis];
			if (Lo > Hi)
				Swap(Lo, Hi);
			Enter = FMath::Max(Enter, Lo);
			Exit = FMath::Min(Exit, Hi);
		}
		if (Intersects && Enter <= Exit && Exit >= 0 && Enter <= Best)
		{
			Best = Enter;
			Found = true;
		}
	}
	if (Found)
		Hit = From + Dir * Best;
	return Found;
}
