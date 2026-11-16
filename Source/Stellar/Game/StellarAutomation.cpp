#include "Game/StellarAutomation.h"
#include "Stellar.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Player/AstronautPawn.h"
#include "Terrain/PlanetTerrainActor.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "RenderTimer.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "UnrealClient.h"

namespace
{
	FVector3d Tangent(const FVector3d &V, const FVector3d &Up)
	{
		return (V - Up * V.Dot(Up)).GetSafeNormal();
	}

	/** The direction Metres along the surface from U, toward T (unit, tangent). */
	FVector3d Along(const FVector3d &U, const FVector3d &T, double Metres, double Radius)
	{
		const double Theta = Metres / Radius;
		return (U * FMath::Cos(Theta) + T * FMath::Sin(Theta)).GetSafeNormal();
	}

	double Percentile(TArray<float> V, double Q)
	{
		if (V.Num() == 0)
			return 0;
		V.Sort();
		return V[FMath::Min(V.Num() - 1, int32(V.Num() * Q))];
	}
} // namespace

AStellarAutomation::AStellarAutomation()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
}

void AStellarAutomation::StartIfRequested(UWorld *World)
{
	FString Shots, Trial, Visual, Quick, GateDir, FrontierDir, YardDir;
	const bool bFleet=FParse::Value(FCommandLine::Get(),TEXT("-fleetbench="),YardDir);
	const bool bEdit=FParse::Value(FCommandLine::Get(),TEXT("-networkedit="),YardDir);
	const bool bFloor=FParse::Value(FCommandLine::Get(),TEXT("-floorarea="),YardDir);
	const bool bWorkshop=FParse::Value(FCommandLine::Get(),TEXT("-workshop="),YardDir);
	const bool bYard=FParse::Value(FCommandLine::Get(),TEXT("-yard="),YardDir) || bFleet || bWorkshop || bFloor || bEdit;
    const bool bFrontier=FParse::Value(FCommandLine::Get(),TEXT("-frontier="),FrontierDir) || bYard;
    if (bYard) FrontierDir=YardDir;
	const bool bQuick = FParse::Value(FCommandLine::Get(), TEXT("-quickbench="), Quick);
	const bool bGateRun = FParse::Value(FCommandLine::Get(), TEXT("-gate="), GateDir);
	const bool bVisual = FParse::Value(FCommandLine::Get(), TEXT("-visualbench="), Visual);
	const bool bShots = FParse::Value(FCommandLine::Get(), TEXT("-shots="), Shots);
	const bool bTrialRun = FParse::Value(FCommandLine::Get(), TEXT("-trial="), Trial);
	if (!bShots && !bTrialRun && !bVisual && !bQuick && !bGateRun && !bFrontier)
		return;
	AStellarAutomation *A = World->SpawnActor<AStellarAutomation>();
	A->bFrontierGate=bFrontier;
	A->bGate = bGateRun;
	A->bQuickBench = bQuick && !bGateRun;
	A->bTrial = bTrialRun && !bQuick && !bGateRun;
	A->bVisualBench = bFrontier || (bVisual && !bQuick && !bGateRun);
	A->Folder = bFrontier ? FrontierDir : bGateRun ? GateDir : bQuick ? Quick : bVisual ? Visual : bTrialRun ? Trial : Shots;
	IFileManager::Get().MakeDirectory(*A->Folder, true);
	A->Started = FPlatformTime::Seconds();
}

AAstronautPawn *AStellarAutomation::Pawn() const
{
	const APlayerController *PC = GetWorld()->GetFirstPlayerController();
	return PC != nullptr ? Cast<AAstronautPawn>(PC->GetPawn()) : nullptr;
}

AStellarAutomation::FStep AStellarAutomation::Do(TFunction<void()> Fn)
{
	return [Fn](double) {
		Fn();
		return true;
	};
}

AStellarAutomation::FStep AStellarAutomation::WaitIdle(double MinSeconds, double *OutWaited)
{
	// Done once the terrain has been up to date (no job, no pending edit, the last edit meshed)
	// for half a second, and at least MinSeconds have passed; gives up after a minute.
	return [this, MinSeconds, OutWaited](double Dt) {
		APlanetTerrainActor *T = Pawn()->GetTerrain();
		IdleTime = T->IsUpToDate() && T->HasTerrain() ? IdleTime + Dt : 0;
		const bool bDone = (StepTime >= MinSeconds && IdleTime >= 0.5) || StepTime > 60;
		if (bDone && OutWaited != nullptr)
			*OutWaited = StepTime - IdleTime;
		return bDone;
	};
}

AStellarAutomation::FStep AStellarAutomation::Shot(const FString &Name)
{
	// Done when the file exists: a screenshot is only taken when the window renders a frame (not
	// while it is minimised), so ask again every two seconds; give up after twenty.
	return [this, Name](double) {
		const FString Path = Folder / Name + TEXT(".png");
		static double LastAsked = -1;
		if (StepTime == 0)
		{
			Phase = TEXT("screenshot");
			IFileManager::Get().Delete(*Path);
			LastAsked = -10;
			APlanetTerrainActor *T = Pawn()->GetTerrain();
			UE_LOG(LogStellar, Log, TEXT("SHOT %s: %d nodes, %.2f M triangles, %d bricks"), *Path, T->NumNodes(), T->NumTriangles() / 1e6,
				   T->GetEdits()->NumBricks());
		}
		if (StepTime - LastAsked >= 2.0)
		{
			FScreenshotRequest::RequestScreenshot(Path, true, false);
			LastAsked = StepTime;
		}
		const bool bTaken = IFileManager::Get().FileSize(*Path) > 0;
		if (!bTaken && StepTime > 20)
			UE_LOG(LogStellar, Warning, TEXT("SHOT %s was not taken (is the window minimised?)"), *Path);
		const bool bDone = (bTaken && StepTime > 0.3) || StepTime > 20;
		if (bDone)
			Phase = TEXT("idle");
		return bDone;
	};
}

void AStellarAutomation::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AAstronautPawn *P = Pawn();
	if (P == nullptr || P->GetTerrain() == nullptr)
		return;
	if (Steps.Num() == 0)
	{
		P->SetAutomated(true);
		if (bFrontierGate)
			BuildFrontierGate();
		else if (bGate)
			BuildGate();
		else if (bQuickBench)
			BuildQuickBench();
		else if (bVisualBench)
			BuildVisualBench();
		else if (bTrial)
			BuildTrial();
		else
			BuildShots();
	}
	const double Now = FPlatformTime::Seconds();
	const float WallMs = LastFrameTime > 0 ? float((Now - LastFrameTime) * 1000.0) : DeltaSeconds * 1000.f;
	LastFrameTime = Now;
	if (VisualAt != INDEX_NONE)
	{
		VisualSamples[VisualAt].Wall.Add(WallMs);
		const float GPU = float(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
		if (GPU > 0)
			VisualSamples[VisualAt].GPU.Add(GPU);
	}
	if (bTrial || bQuickBench)
	{
		AllFrames.Add(WallMs);
		// Thread times (the previous frame's, as stat unit shows them): unlike wall time they do not
		// include waiting on presentation, so they stay comparable when the window is throttled.
		FrameRows.Add(FString::Printf(TEXT("%.6f,%s,%.3f,%.3f,%.3f,%.3f,%.3f"), Now - Started, *Phase, WallMs,
			FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
			FPlatformTime::ToMilliseconds(GRHIThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles())));
	}
	if (bRecordFrames)
		Frames.Add(WallMs);
	if (bGate)
		GateTick();
	if (At >= Steps.Num())
		return;
	if (Steps[At](DeltaSeconds))
	{
		At++;
		StepTime = 0;
		IdleTime = 0;
		if (At >= Steps.Num())
			Finish();
	}
	else
		StepTime += DeltaSeconds;
}

void AStellarAutomation::Finish()
{
	if (bTrial)
		WriteReport();
	if (bVisualBench)
		WriteVisualBench();
	if (bQuickBench)
		WriteQuickBench();
	if (bGate)
		WriteGateReport();
	UE_LOG(LogStellar, Log, TEXT("Automation finished (%s)"),
		   bTrial ? (bAllPass ? TEXT("trial: ALL PASS") : TEXT("trial: FAILURES")) : TEXT("shots"));
	FPlatformMisc::RequestExitWithStatus(false, (bTrial || bGate || bFrontierGate) && !bAllPass ? 1 : 0);
}

// ---------------- the visual gate ----------------

void AStellarAutomation::BuildShots()
{
	AStellarWorld *W = Pawn()->GetPlanet();
	APlanetTerrainActor *T = Pawn()->GetTerrain();
	const FVector3d Site = W->SiteSurface, Up = W->SiteUp, Fwd = W->SiteForward;
	const FTestSitePlan &S = W->GetTestSite();
	auto P = [this]() { return Pawn(); };
	// -only=views,machines,site runs a part of the tour.
	FString Only;
	FParse::Value(FCommandLine::Get(), TEXT("-only="), Only, false);
	auto Want = [&Only](const TCHAR *Group) { return Only.IsEmpty() || Only.Contains(Group); };

	if (Want(TEXT("views")))
	{
		Steps.Add(Do([P, Site, Fwd]() { P()->DirectWalk(Site, Fwd, 0); }));
		Steps.Add(WaitIdle(6));
		Steps.Add(Shot(TEXT("01_eye")));

		Steps.Add(Do([P, Site, Fwd]() { P()->DirectWalk(Site, -Fwd, 0); }));
		Steps.Add(WaitIdle(3));
		Steps.Add(Shot(TEXT("02_eye_back")));

		FVector3d Landmark;
		FString Kind;
		if (W->FindLandmark(Landmark, Kind))
		{
			const double Km = FMath::Acos(FMath::Clamp(Landmark.GetSafeNormal().Dot(Up), -1.0, 1.0)) * T->RadiusMeters / 1000;
			UE_LOG(LogStellar, Log, TEXT("Landmark: a %s %.1f km from the site"), *Kind, Km);
			Steps.Add(Do([P, Site, Up, Landmark]() { P()->DirectWalk(Site, Tangent(Landmark - Site, Up), 2); }));
			Steps.Add(WaitIdle(4));
			Steps.Add(Shot(FString::Printf(TEXT("03_landmark_%s_%.0fkm"), *Kind.Replace(TEXT(" "), TEXT("_")), Km)));
		}

		Steps.Add(Do([P, Site, Up, Fwd]() { P()->DirectFreeCam(Site + Up * 150.0, Site + Fwd * 3000.0); }));
		Steps.Add(WaitIdle(3));
		Steps.Add(Shot(TEXT("04_rise_150m")));
		Steps.Add(Do([P, Site, Up, Fwd]() { P()->DirectFreeCam(Site + Up * 2000.0 - Fwd * 1000.0, Site + Fwd * 9000.0); }));
		Steps.Add(WaitIdle(3));
		Steps.Add(Shot(TEXT("05_rise_2km")));
		Steps.Add(Do([P, Site, Up, Fwd]() { P()->DirectFreeCam(Site + Up * 30000.0, Site + Fwd * 90000.0); }));
		Steps.Add(WaitIdle(4));
		Steps.Add(Shot(TEXT("06_high_30km")));
	}

	if (Want(TEXT("machines")))
	{
		// The moodboard's machine compositions (Docs/MOODBOARD.md): the stand-ins at golden hour
		// with the light ahead (board images 9 and 14), under the crawler with a figure for scale,
		// the walking factory, and the megastructure in haze.
		const FVector3d Right = Up.Cross(Fwd).GetSafeNormal();
		const FPlanetTerrain &Ground = T->GetTerrain();
		auto Spot = [Site, Fwd, Right, &Ground](double F, double R, double H) {
			const FVector3d G = Ground.SurfaceAt(Site + Fwd * F + Right * R);
			return G + G.GetSafeNormal() * H;
		};
		Steps.Add(Do([W]() { W->SetSun(5, 20); }));
		Steps.Add(Do([P, Spot]() { P()->DirectFreeCam(Spot(60, 0, 2.2), Spot(260, -40, 12)); }));
		Steps.Add(WaitIdle(4));
		Steps.Add(Shot(TEXT("15_golden_hour_machines")));
		// Lit from behind the camera, as the board's machine portraits are.
		Steps.Add(Do([W]() { W->SetSun(16, -40); }));
		Steps.Add(Do([P, Spot]() { P()->DirectFreeCam(Spot(178, 10, 1.6), Spot(140, 38, 8)); }));
		Steps.Add(WaitIdle(3));
		Steps.Add(Shot(TEXT("16_under_the_crawler")));
		Steps.Add(Do([W]() { W->SetSun(18, 150); }));
		Steps.Add(Do([P, Spot]() { P()->DirectFreeCam(Spot(250, -110, 1.7), Spot(330, -150, 24)); }));
		Steps.Add(WaitIdle(3));
		Steps.Add(Shot(TEXT("17_walking_factory")));
		Steps.Add(Do([W]() { W->SetSun(12, 120); }));
		Steps.Add(Do([P, W]() {
			// A three-quarter view of its face from 2.8 km and 380 m up, far enough for the haze.
			const FVector3d Base = W->MegastructureBase, BaseUp = Base.GetSafeNormal();
			const FVector3d Toward = FQuat4d(BaseUp, FMath::DegreesToRadians(35.0)).RotateVector(Tangent(W->MegastructureFace, BaseUp));
			P()->DirectFreeCam(Base + Toward * 2800.0 + BaseUp * 380.0, Base + BaseUp * 140.0);
		}));
		Steps.Add(WaitIdle(4));
		Steps.Add(Shot(TEXT("18_megastructure_haze")));
		Steps.Add(Do([W]() { W->SetSun(17, 65); }));
	}

	if (!W->HasTestSite() || !Want(TEXT("site")))
		return;
	// The test site from the planning view, with a pad and a depot placed through the same checks
	// the player's placement uses.
	Steps.Add(Do([P, W, S]() {
		AStructuresActor *St = W->GetStructures();
		St->Place(St->Check(EStructureType::FoundationPad, S.At(-14, 6, 0), S.Forward), EStructureType::FoundationPad);
		St->Place(St->Check(EStructureType::FoundationPad, S.At(-4, 6, 0), S.Forward), EStructureType::FoundationPad);
		P()->DirectPlanning(S.At(0, -40, 0), 210, -48, (S.Forward - S.Right * 0.8).GetSafeNormal());
	}));
	Steps.Add(WaitIdle(4));
	Steps.Add(Shot(TEXT("07_test_site_planning")));

	Steps.Add(Do([P, S]() { P()->DirectWalk(S.RampTop + S.Right * 2.0, -S.Right, -12); }));
	Steps.Add(WaitIdle(3));
	Steps.Add(Shot(TEXT("08_ramp")));

	// Down the ramp, a third of the way, facing its right wall (the iron).
	Steps.Add(Do([P, S]() {
		P()->DirectWalk(FMath::Lerp(S.RampTop, S.RampBottom, 23.0 / 70.0) - S.Forward * 1.0, S.Forward, -4);
		P()->SetLampOn(true); // the wall faces away from the low light
	}));
	Steps.Add(WaitIdle(3));
	Steps.Add(Shot(TEXT("09_deposit_iron_in_sandstone")));
	Steps.Add(Do([P]() { P()->SetLampOn(false); }));

	Steps.Add(Do([P, S]() {
		const FVector3d Eye = S.Chamber + S.Forward * 2.0 + S.Right * 3.0;
		P()->DirectWalk(Eye, Tangent(S.Deposits[1].Center - Eye, S.Up), 6);
		P()->SetLampOn(true);
	}));
	Steps.Add(WaitIdle(4));
	Steps.Add(Shot(TEXT("10_cavern_copper_in_basalt")));
	Steps.Add(Do([P]() { P()->SetLampOn(false); }));

	// Milestone 1's chain: ore depot -> refinery -> ingot depot, docked. Ore is put in the first
	// depot directly here (the player mines and carries it), then the chain runs on its own.
	Steps.Add(Do([P, W, S]() {
		AStructuresActor *St = W->GetStructures();
		for (const FStructure &Item : St->GetSet().All())
			if (Item.Type == EStructureType::Depot && FVector3d::Dist(Item.Position, S.At(28, 15, 0)) < 3)
				if (FFactoryNode *N = St->GetFactory().Find(Item.Id))
					N->Input.Add(EItemType::IronOre, 60);
		P()->DirectFreeCam(S.At(2, 32, 7), S.At(22, 15, 2));
	}));
	Steps.Add(WaitIdle(12));
	Steps.Add(Do([W]() {
		const FFactory &F = W->GetStructures()->GetFactory();
		int32 Ingots = 0;
		bool bWorking = false;
		for (const FFactoryNode &N : F.Nodes())
		{
			Ingots += N.Input.Count(EItemType::IronIngot) + N.Output.Count(EItemType::IronIngot);
			bWorking |= N.Status == EMachineStatus::Working;
		}
		UE_LOG(LogStellar, Display, TEXT("Refinery chain: %d links, %d ingots made, %s"), F.Links().Num(), Ingots,
			   bWorking ? TEXT("working") : TEXT("not working"));
	}));
	Steps.Add(Shot(TEXT("11_refinery_chain")));

	// Milestone 1 item 9: a road across the yard and a ramp off its edge onto the plain, through
	// the same checks the player's road tool uses (unsnapped, so the layout is fixed), graded by
	// queued terrain edits. The ramp's far end sits on the plain, held to 10 %.
	Steps.Add(Do([P, W, T, S]() {
		AStructuresActor *St = W->GetStructures();
		const FRoadCheck Yard = St->CheckRoad(S.At(-6, 14, 0), S.At(-30, 14, 0), false);
		const uint32 YardId = St->PlaceRoad(Yard);
		const double Run = 28;
		const double Plain = (T->GetTerrain().SurfaceAt(S.At(-30 - Run, 14, 0)) - S.Centre).Dot(S.Up);
		const FRoadCheck Ramp = St->CheckRoad(S.At(-30, 14, 0), S.At(-30 - Run, 14, FMath::Clamp(Plain, -0.1 * Run, 0.1 * Run)), false);
		const uint32 RampId = St->PlaceRoad(Ramp);
		UE_LOG(LogStellar, Display, TEXT("Road kit: yard road #%u (%s), ramp #%u (%s)"), YardId, *Yard.Reason, RampId, *Ramp.Reason);
		P()->DirectFreeCam(S.At(-8, -6, 10), S.At(-40, 16, -1));
	}));
	Steps.Add(WaitIdle(6));
	Steps.Add(Shot(TEXT("12_road_and_ramp")));

	// Milestone 1 item 10: the yard hauler. Ore dropped at the pit-head depot goes by road to the
	// ore depot that feeds the refinery. The shot comes about 6 s after the ore arrives (4 s of
	// loading, then some 10 m along the road), from beside the road's middle.
	Steps.Add(Do([P, S]() { P()->DirectFreeCam(S.At(25, -8, 6), S.At(15, 0, 0.5)); }));
	Steps.Add(WaitIdle(4));
	Steps.Add(Do([W, S]() {
		AStructuresActor *St = W->GetStructures();
		if (const FStructure *Pit = St->GetSet().At(S.HaulerSource))
		{
			FInventory Carrier;
			Carrier.Add(EItemType::IronOre, 80);
			St->GetFactory().Deliver(Carrier, Pit->Id, EItemType::IronOre, 80);
		}
	}));
	Steps.Add(WaitIdle(6));
	Steps.Add(Do([W]() {
		const AStructuresActor *St = W->GetStructures();
		for (const FHauler &H : St->GetHaulers().All())
			for (const FString &Line : St->GetHaulers().Describe(H.Id, St->GetSet()))
				UE_LOG(LogStellar, Display, TEXT("Tour hauler: %s"), *Line);
	}));
	Steps.Add(Shot(TEXT("13_hauler")));

	// Milestone 2: the crossing both loops share. A second hauler joins each loop and both sources
	// are stocked, so traffic meets at the junction; the shot waits (up to 45 s) for a hauler held
	// short of it while another crosses, or queued behind one that is.
	Steps.Add(Do([P, W, S]() {
		AStructuresActor *St = W->GetStructures();
		const FStructure *Pit = St->GetSet().At(S.HaulerSource), *Ore = St->GetSet().At(S.HaulerTarget);
		const FStructure *Ingots = St->GetSet().At(S.OnwardSource), *Far = St->GetSet().At(S.OnwardTarget);
		if (Pit != nullptr && Ore != nullptr && Ingots != nullptr && Far != nullptr)
		{
			FInventory Carrier;
			Carrier.Add(EItemType::IronOre, 160);
			St->GetFactory().Deliver(Carrier, Pit->Id, EItemType::IronOre, 160);
			Carrier.Add(EItemType::IronIngot, 160);
			St->GetFactory().Deliver(Carrier, Ingots->Id, EItemType::IronIngot, 160);
			St->PlaceHauler(Pit->Id, Ore->Id);
			St->PlaceHauler(Ingots->Id, Far->Id);
		}
		P()->DirectFreeCam(S.At(24, -14, 12), S.At(6, 7, 0));
	}));
	Steps.Add([this, W, S](double) {
		Phase = TEXT("crossing traffic");
		for (const FHauler &H : W->GetStructures()->GetHaulers().All())
			if (H.Blocked.StartsWith(TEXT("waiting for junction")) && StepTime > 2)
				return true;
		return StepTime > 45;
	});
	Steps.Add(Do([W]() {
		const AStructuresActor *St = W->GetStructures();
		for (const FHauler &H : St->GetHaulers().All())
			for (const FString &Line : St->GetHaulers().Describe(H.Id, St->GetSet()))
				UE_LOG(LogStellar, Display, TEXT("Tour crossing: %s"), *Line);
	}));
	Steps.Add(Shot(TEXT("14_crossing")));
}

// ---------------- the technical gate ----------------

void AStellarAutomation::Check(bool bOk, const FString &What)
{
	Checks.Add(FString::Printf(TEXT("- [%s] %s"), bOk ? TEXT("x") : TEXT(" "), *What));
	bAllPass &= bOk;
	UE_LOG(LogStellar, Log, TEXT("TRIAL %s: %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *What);
}

void AStellarAutomation::BuildTrial()
{
	AStellarWorld *W = Pawn()->GetPlanet();
	APlanetTerrainActor *T = Pawn()->GetTerrain();
	const double R = T->RadiusMeters;
	const FVector3d Up = W->SiteUp, Fwd = W->SiteForward;
	auto P = [this]() { return Pawn(); };

	Steps.Add(WaitIdle(1));
	Steps.Add(Do([this]() { StartupSeconds = FPlatformTime::Seconds() - GStartTime; }));

	struct FPlan
	{
		const TCHAR *Name;
		double Km;
	};
	Stops.Reserve(8); // steps keep pointers into it
	const FPlan Plans[] = {{TEXT("start site"), 0},
						   {TEXT("25 km"), 25},
						   {TEXT("120 km"), 120},
						   {TEXT("400 km"), 400},
						   {TEXT("far side"), UE_DOUBLE_PI * R / 1000 - 0.5}};
	for (const FPlan &Plan : Plans)
	{
		const int32 Index = Stops.AddDefaulted();
		FStop &S0 = Stops[Index];
		S0.Name = Plan.Name;
		S0.DistanceKm = Plan.Km;
		const FVector3d Dir = Along(Up, Fwd, Plan.Km * 1000, R);
		S0.Ground = T->GetTerrain().SurfaceAt(Dir);
		const FVector3d Heading = Tangent(Fwd, Dir).IsNearlyZero() ? Tangent(FVector3d(1, 0, 0), Dir) : Tangent(Fwd, Dir);

		// Fast travel, then wait for the cut around the new place.
		Steps.Add(Do([P, this, Index, Heading]() {
			const FStop &S = Stops[Index];
			Frames.Reset();
			bRecordFrames = true;
			Phase = TEXT("travel");
			P()->DirectFreeCam(S.Ground + S.Ground.GetSafeNormal() * 60.0, S.Ground + Heading * 500.0);
		}));
		Steps.Add(WaitIdle(0.5, &Stops[Index].StreamSeconds));
		Steps.Add(Do([P, Index, this, Heading]() { P()->DirectWalk(Stops[Index].Ground, Heading, -40); }));
		Steps.Add(WaitIdle(1));
		// Six bites; latency from the first request to the last bite meshed.
		Steps.Add([P, T, this, Index](double) {
			FStop &S = Stops[Index];
			static int32 Bites = 0;
			static double T0 = 0;
			if (StepTime == 0)
			{
				Bites = 0;
				Phase = TEXT("dig");
				T0 = FPlatformTime::Seconds();
				FVector3d Hit;
				if (T->GetTerrain().Trace(P()->EyePosition(), P()->ViewForward(), 30, T->GetEdits(), Hit))
				{
					S.Dug = Hit - T->Normal(Hit) * 0.3;
					S.DensityBefore = T->Density(S.Dug);
				}
			}
			if (Bites < 6)
			{
				if (P()->DirectBite(2.5, 0.35))
					Bites++;
				return false;
			}
			if (!T->IsUpToDate())
				return false;
			S.EditSeconds = FPlatformTime::Seconds() - T0;
			S.DensityAfter = T->Density(S.Dug);
			return true;
		});
		Steps.Add(WaitIdle(0.5));
		Steps.Add(Do([P, T, this, Index]() {
			FStop &S = Stops[Index];
			const FCharacterState &M = P()->GetMotionState();
			S.bGrounded = M.bGrounded;
			S.FootingError = FMath::Abs(T->Density(M.Position) - CharacterMotion::Radius);
			// Precision: the density at the dig point evaluated from the node origin plus a float
			// offset, against all doubles.
			const FPlanetOctree &O = T->GetTerrain().Octree;
			const FNodeKey Leaf(0, int32((S.Dug.X + O.Half) / O.LeafSize), int32((S.Dug.Y + O.Half) / O.LeafSize),
								int32((S.Dug.Z + O.Half) / O.LeafSize));
			const FVector3d Min = O.Min(Leaf);
			const FVector3f Local(S.Dug - Min);
			S.SplitErrorMm =
				FMath::Abs(T->GetTerrain().Field.Density(Min.X, Min.Y, Min.Z, Local.X, Local.Y, Local.Z) - T->GetTerrain().Field.Density(S.Dug)) *
				1000;
			Phase = TEXT("settled"); // keep travel, meshing and digging frames in this stop's sample
		}));
		Steps.Add([this](double) { return StepTime >= 3.0; });
		Steps.Add(Do([T, this, Index]() {
			FStop &S = Stops[Index];
			bRecordFrames = false;
			S.P50 = Percentile(Frames, 0.5);
			S.P95 = Percentile(Frames, 0.95);
			S.P99 = Percentile(Frames, 0.99);
			S.MaxFrame = Frames.Num() ? FMath::Max(Frames) : 0;
			S.Nodes = T->NumNodes();
			S.Triangles = T->NumTriangles() / 1e6;
			S.Bricks = T->GetEdits()->NumBricks();
			S.MemoryMB = FPlatformMemory::GetStats().UsedPhysical / (1024.0 * 1024.0);
			MaxNodes = FMath::Max(MaxNodes, double(S.Nodes));
			MaxTriangles = FMath::Max(MaxTriangles, S.Triangles);
		}));
		Steps.Add(Shot(FString::Printf(TEXT("trial_%d_%s"), Index, *FString(Plan.Name).Replace(TEXT(" "), TEXT("_")))));
	}

	// More laps over the same stops: the first lap's memory includes first-use growth (pools and
	// caches reaching their working size); later laps tell whether residency keeps growing with
	// the area explored or levels off.
	int32 Laps = 5;
	FParse::Value(FCommandLine::Get(), TEXT("-triallaps="), Laps);
	Laps = FMath::Clamp(Laps, 2, 12);
	for (int32 Lap = 2; Lap <= Laps; Lap++)
		for (int32 Index = 0; Index < Stops.Num(); Index++)
		{
			Steps.Add(Do([P, this, Index]() {
				Phase = TEXT("revisit");
				P()->DirectWalk(Stops[Index].Ground, Tangent(FVector3d(1, 0, 0), Stops[Index].Ground.GetSafeNormal()), -10);
			}));
			Steps.Add(WaitIdle(2));
			Steps.Add(Do([this, T, Index, Lap]() {
				const double MB = FPlatformMemory::GetStats().UsedPhysical / (1024.0 * 1024.0);
				Stops[Index].Laps.Add(MB);
				UE_LOG(LogStellar, Log,
					   TEXT("TRIAL memory lap %d stop %d: %.0f MB, %d active nodes, %d resident components (%d pooled), %d cached surface nodes"),
					   Lap, Index, MB, T->NumNodes(), T->NumResidentComponents(), T->NumPooledComponents(), T->GetTerrain().CachedNodes());
				// -trialmemdiag: what the process memory is made of at each sample, so a step between
				// laps can be traced to a pool (ray tracing geometry, RHI buffers, textures).
				if (FParse::Param(FCommandLine::Get(), TEXT("trialmemdiag")))
				{
					const FPlatformMemoryStats M = FPlatformMemory::GetStats();
					UE_LOG(LogStellar, Log, TEXT("TRIALDIAG lap %d stop %d: used physical %.1f MB, peak %.1f MB, used virtual %.1f MB"), Lap, Index,
						   M.UsedPhysical / 1048576.0, M.PeakUsedPhysical / 1048576.0, M.UsedVirtual / 1048576.0);
					UE_LOG(LogStellar, Log, TEXT("TRIALDIAG begin lap %d stop %d"), Lap, Index);
					GEngine->Exec(GetWorld(), TEXT("D3D12.DumpRayTracingGeometries 3"));
					GEngine->Exec(GetWorld(), TEXT("rhi.DumpMemory"));
					UE_LOG(LogStellar, Log, TEXT("TRIALDIAG end lap %d stop %d"), Lap, Index);
				}
			}));
		}

	// Revisit two stops after leaving their render range: their cuts must be there.
	for (const int32 Index : {1, 3})
	{
		Steps.Add(
			Do([P, this, Index]() { P()->DirectWalk(Stops[Index].Ground, Tangent(FVector3d(1, 0, 0), Stops[Index].Ground.GetSafeNormal()), -40); }));
		Steps.Add(WaitIdle(1));
		Steps.Add(
			Do([T, this, Index]() { Stops[Index].bRevisitKept = FMath::Abs(T->Density(Stops[Index].Dug) - Stops[Index].DensityAfter) < 1e-4; }));
		Steps.Add(Shot(FString::Printf(TEXT("trial_revisit_%d"), Index)));
	}

	// Exercise the gameplay asynchronous save/load path, with clear measured as its own phase.
	Steps.Add(Do([P, W, this]() {
		Phase = TEXT("async_save");
		P()->DirectWalk(W->SiteSurface, W->SiteForward, 0);
		SavedStructures = W->GetStructures()->GetSet().All().Num();
		Check(P()->BeginSaveTo(Folder / TEXT("trial_save.bin")), TEXT("queued async save"));
	}));
	Steps.Add([P, this](double) { return !P()->IsSaveLoadPending() || StepTime > 30; });
	Steps.Add(Do([P, T, this]() {
		Check(!P()->IsSaveLoadPending() && P()->LastSaveLoadSucceeded(), TEXT("async save completed"));
		Phase = TEXT("clear_for_test");
		T->SetEdits(MakeShared<FTerrainEdits>(T->GetTerrain().LeafStride()));
	}));
	Steps.Add(WaitIdle(1));
	Steps.Add(Do([T, this]() {
		bool bCleared = true;
		for (const FStop &S : Stops)
			bCleared &= FMath::Abs(T->Density(S.Dug) - T->GetTerrain().Field.Density(S.Dug)) < 1e-6;
		Check(bCleared, TEXT("clearing the edits restores procedural ground"));
	}));
	Steps.Add(Do([P, this]() {
		Phase = TEXT("async_load");
		Check(P()->BeginLoadFrom(Folder / TEXT("trial_save.bin")), TEXT("queued async load"));
	}));
	Steps.Add([P, this](double) { return !P()->IsSaveLoadPending() || StepTime > 30; });
	Steps.Add(Do([P, W, T, this]() {
		Check(!P()->IsSaveLoadPending() && P()->LastSaveLoadSucceeded(), TEXT("async load completed"));
		for (FStop &S : Stops)
			S.bReloadKept = FMath::Abs(T->Density(S.Dug) - S.DensityAfter) < 1e-4;
		Check(W->GetStructures()->GetSet().All().Num() == SavedStructures, TEXT("structures survive save/load"));

	}));

	Steps.Add(WaitIdle(1));
	Steps.Add(Shot(TEXT("trial_reloaded_site")));
}

void AStellarAutomation::WriteReport()
{
	for (const FStop &S : Stops)
	{
		Check(S.StreamSeconds < 15, FString::Printf(TEXT("%s: the terrain streamed in within 15 s (%.2f s)"), *S.Name, S.StreamSeconds));
		Check(S.DensityAfter > S.DensityBefore + 0.2,
			  FString::Printf(TEXT("%s: digging removed ground (%.2f m)"), *S.Name, S.DensityAfter - S.DensityBefore));
		Check(S.bGrounded && S.FootingError < 0.08,
			  FString::Printf(TEXT("%s: the astronaut stands on the ground (footing error %.3f m)"), *S.Name, S.FootingError));
		Check(S.SplitErrorMm < 1.0, FString::Printf(TEXT("%s: node-local density matches doubles (%.3f mm)"), *S.Name, S.SplitErrorMm));
		Check(S.bReloadKept, FString::Printf(TEXT("%s: the cut survives save, clear and load"), *S.Name));
	}
	for (const int32 Index : {1, 3})
		if (Stops.IsValidIndex(Index))
			Check(Stops[Index].bRevisitKept,
				  FString::Printf(TEXT("%s: the cut is there after leaving render range and returning"), *Stops[Index].Name));
	// The view's residency budget: set from the first trial (2,500 nodes was a guess made before
	// measuring; rugged ground needs about 3,400 at 4 ms p95 on the reference machine).
	Check(MaxNodes <= 4000 && MaxTriangles <= 4.5,
		  FString::Printf(TEXT("resident terrain within the budget of 4,000 nodes / 4.5 M triangles (max %.0f / %.2f M)"), MaxNodes, MaxTriangles));
	// Levelling off: the last lap uses no more than 50 MB over the one before at any stop.
	double Growth = -1e9;
	for (const FStop &S : Stops)
		if (S.Laps.Num() >= 2)
			Growth = FMath::Max(Growth, S.Laps.Last() - S.Laps[S.Laps.Num() - 2]);
	Check(Growth <= 50,
		  FString::Printf(
			  TEXT("memory levels off as the same ground is revisited: the last lap uses at most %+.0f MB more than the one before at any stop"),
			  Growth));
	double WorstP95 = 0;
	for (const FStop &S : Stops)
		WorstP95 = FMath::Max(WorstP95, S.P95);
	Check(WorstP95 < 16.7, FString::Printf(TEXT("p95 frame time under 16.7 ms at every stop (worst %.1f ms)"), WorstP95));

	FString Csv = TEXT("seconds,phase,frame_ms,game_ms,render_ms,rhi_ms,gpu_ms\n");
	for (const FString &Row : FrameRows)
		Csv += Row + TEXT("\n");
	FFileHelper::SaveStringToFile(Csv, *(Folder / TEXT("frames.csv")));
	FString Md;
	Md += FString::Printf(TEXT("Whole trial, including travel, edits, save and load: p50 %.2f / p95 %.2f / p99 %.2f ms; max %.2f ms (%d frames). Raw "
							   "samples: frames.csv.\n\n"),
						  Percentile(AllFrames, 0.5), Percentile(AllFrames, 0.95), Percentile(AllFrames, 0.99),
						  AllFrames.Num() ? FMath::Max(AllFrames) : 0.f, AllFrames.Num());
	Md += TEXT("# Milestone 0 technical trial\n\n");
	Md +=
		FString::Printf(TEXT("Generated by `-trial` on %s. Hardware: %s, %s, %d logical cores, %.0f GB RAM. Development build, 1600x900 window.\n\n"),
						*FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M")), *GRHIAdapterName, *FPlatformMisc::GetCPUBrand().TrimStartAndEnd(),
						FPlatformMisc::NumberOfCoresIncludingHyperthreads(), FPlatformMemory::GetConstants().TotalPhysicalGB * 1.0);
	Md += FString::Printf(TEXT("Startup (process start to the first complete terrain cut): %.1f s.\n\n"), StartupSeconds);
	Md += TEXT("| stop | distance | streaming | 6 bites to meshed | nodes | triangles | edited bricks | p50 / p95 / p99 / max frame (travel + "
			   "digging + settled) | footing | density split |\n");
	Md += TEXT("|---|---|---|---|---|---|---|---|---|---|\n");
	for (const FStop &S : Stops)
		Md += FString::Printf(TEXT("| %s | %.0f km | %.2f s | %.2f s | %d | %.2f M | %d | %.1f / %.1f / %.1f / %.1f ms | %.3f m | %.3f mm |\n"),
							  *S.Name, S.DistanceKm, S.StreamSeconds, S.EditSeconds, S.Nodes, S.Triangles, S.Bricks, S.P50, S.P95, S.P99, S.MaxFrame,
							  S.FootingError, S.SplitErrorMm);
	const int32 Extra = Stops.Num() > 0 ? Stops[0].Laps.Num() : 0;
	Md += TEXT("\nResident memory (MB) at each stop, lap by lap over the same ground:\n\n| stop | lap 1");
	for (int32 L = 0; L < Extra; L++)
		Md += FString::Printf(TEXT(" | lap %d"), L + 2);
	Md += TEXT(" |\n|---|---");
	for (int32 L = 0; L < Extra; L++)
		Md += TEXT("|---");
	Md += TEXT("|\n");
	for (const FStop &S : Stops)
	{
		Md += FString::Printf(TEXT("| %s | %.0f"), *S.Name, S.MemoryMB);
		for (double M : S.Laps)
			Md += FString::Printf(TEXT(" | %.0f"), M);
		Md += TEXT(" |\n");
	}
	Md += TEXT("\n## Checks\n\n");
	for (const FString &C : Checks)
		Md += C + TEXT("\n");
	Md += FString::Printf(TEXT("\n%s\n"), bAllPass ? TEXT("**ALL PASS**") : TEXT("**FAILURES** - see the unchecked items."));
	FFileHelper::SaveStringToFile(Md, *(Folder / TEXT("report.md")));
}

void AStellarAutomation::BuildVisualBench()
{
	AStellarWorld *W = Pawn()->GetPlanet();
	AAstronautPawn *P = Pawn();
	const FVector3d Site = W->SiteSurface, Up = W->SiteUp, Fwd = W->SiteForward;
	const FTestSitePlan S = W->GetTestSite();
	const FVector3d Rocky = P->GetTerrain()->GetTerrain().SurfaceAt(Site + Fwd * 80);

	FString ViewFilter;
	FParse::Value(FCommandLine::Get(), TEXT("-benchview="), ViewFilter);
	auto View = [&](const TCHAR *Name, TFunction<void()> Move) {
		if (!ViewFilter.IsEmpty() && !FString(Name).Contains(ViewFilter))
			return;
		Steps.Add(Do(Move));
		Steps.Add(WaitIdle(4));
		Steps.Add(Do([this, Name]() {
			VisualAt = VisualSamples.AddDefaulted();
			VisualSamples.Last().Name = Name;
		}));
		Steps.Add([this](double) { return StepTime >= 8.0; });
		Steps.Add(Do([this]() { VisualAt = INDEX_NONE; }));
		Steps.Add(Shot(Name));
	};
	View(TEXT("01_eye"), [P, Site, Fwd]() { P->DirectWalk(Site, Fwd, 0); });
	View(TEXT("02_rock_field"), [P, Rocky, Up, Fwd]() { P->DirectFreeCam(Rocky + Up * 3 - Fwd * 5, Rocky + Fwd * 10); });
	View(TEXT("03_planning"), [P, S]() { P->DirectPlanning(S.At(0, -40, 0), 210, -48, (S.Forward - S.Right * 0.8).GetSafeNormal()); });
	View(TEXT("04_cavern"), [P, S]() {
		P->DirectWalk(S.Chamber + S.Forward * 2 + S.Right * 3, S.Forward, 6);
		P->SetLampOn(true);
	});
	View(TEXT("06_orbit"), [P, Site, Up, Fwd]() { P->DirectFreeCam(Site + Up * 2000 - Fwd * 1000, Site + Fwd * 9000); });
	if (FParse::Param(FCommandLine::Get(), TEXT("lightingdiagnostics")))
	{
		Steps.Add(Do([P, S]() {
			P->DirectWalk(S.Chamber + S.Forward * 2 + S.Right * 3, S.Forward, 6);
			P->SetLampOn(true);
			P->GetWorld()->GetFirstPlayerController()->ConsoleCommand(TEXT("r.Lumen.Visualize 3"));
		}));
		Steps.Add(WaitIdle(2));
		Steps.Add(Shot(TEXT("07_lumen_cavern")));
		Steps.Add(Do([P]() {
			P->GetWorld()->GetFirstPlayerController()->ConsoleCommand(TEXT("r.Lumen.Visualize 0"));
			P->GetWorld()->GetFirstPlayerController()->ConsoleCommand(TEXT("ShowFlag.VisualizeMeshDistanceFields 1"));
		}));
		Steps.Add(WaitIdle(2));
		Steps.Add(Shot(TEXT("08_distance_fields_cavern")));
	}
}

void AStellarAutomation::WriteVisualBench()
{
	FString Md = TEXT("# Visual performance benchmark\n\n1600 x 900, Development, identical cameras; three seconds warm-up and four seconds for frontier views; other views use four seconds warm-up and eight seconds "
					  "sampling per view. Screenshot readback is outside measurement. GPU values are hardware timestamp durations reported by the "
					  "RHI (n/a when unavailable).\n\n| View | wall p50 / p95 / max ms | GPU p50 / p95 ms | frames |\n|---|---|---|---|\n");
	FString Csv = TEXT("view,frame,wall_ms,gpu_ms\n");
	for (const FVisualSample &S : VisualSamples)
	{
		Md += FString::Printf(TEXT("| %s | %.3f / %.3f / %.3f | %.3f / %.3f | %d |\n"), *S.Name, Percentile(S.Wall, .5), Percentile(S.Wall, .95),
							  S.Wall.Num() ? FMath::Max(S.Wall) : 0.f, Percentile(S.GPU, .5), Percentile(S.GPU, .95), S.Wall.Num());
		for (int32 I = 0; I < S.Wall.Num(); ++I)
			Csv += FString::Printf(TEXT("%s,%d,%.4f,%.4f\n"), *S.Name, I, S.Wall[I], S.GPU.IsValidIndex(I) ? S.GPU[I] : 0.f);
	}
	FFileHelper::SaveStringToFile(Md, *(Folder / TEXT("report.md")));
	FFileHelper::SaveStringToFile(Csv, *(Folder / TEXT("frames.csv")));
}

// ---------------- the quick A/B benchmark ----------------

void AStellarAutomation::BuildQuickBench()
{
	// About 30 s of measurement for comparing two builds (run them alternately): the frame at rest
	// at the site, a fixed low flight that keeps terrain streaming and remeshing, and the frame at
	// rest where the flight ends. Phases site / travel / far in frames.csv and report.md.
	AStellarWorld *W = Pawn()->GetPlanet();
	AAstronautPawn *P = Pawn();
	const FVector3d Site = W->SiteSurface, Up = W->SiteUp, Fwd = W->SiteForward;
	const double R = P->GetTerrain()->RadiusMeters;
	constexpr double TravelSeconds = 12, Speed = 250, Height = 150;
	auto Along = [Site, Up, Fwd, R](double Metres) {
		const double A = Metres / R;
		return (Site.GetSafeNormal() * FMath::Cos(A) + Fwd * FMath::Sin(A)).GetSafeNormal();
	};
	auto Measure = [this](const TCHAR *Name, double Seconds) {
		Steps.Add(Do([this, Name]() { Phase = Name; }));
		Steps.Add([this, Seconds](double) { return StepTime >= Seconds; });
		Steps.Add(Do([this]() { Phase = TEXT("idle"); }));
	};

	Steps.Add(Do([P, Site, Fwd]() { P->DirectWalk(Site, Fwd, 0); }));
	Steps.Add(WaitIdle(2));
	Measure(TEXT("site"), 8);
	Steps.Add(Do([this]() { Phase = TEXT("travel"); }));
	Steps.Add([this, P, Along, R, Up](double) {
		const double D = StepTime * Speed;
		const FVector3d Dir = Along(D), Ahead = Along(D + 400);
		const double Ground = P->GetTerrain()->GetTerrain().SurfaceAt(Dir * R).Length();
		P->DirectFreeCam(Dir * (Ground + Height), Ahead * Ground);
		return StepTime >= TravelSeconds;
	});
	Steps.Add(Do([this, P, Along, R]() {
		Phase = TEXT("idle");
		const FVector3d End = P->GetTerrain()->GetTerrain().SurfaceAt(Along(TravelSeconds * Speed) * R);
		const FVector3d Next = P->GetTerrain()->GetTerrain().SurfaceAt(Along(TravelSeconds * Speed + 100) * R);
		P->DirectWalk(End, (Next - End).GetSafeNormal(), 0);
	}));
	// How long the terrain takes to catch up with the flight: streaming and remeshing latency.
	Steps.Add(WaitIdle(0, &QuickSettleSeconds));
	Measure(TEXT("far"), 6);
}

void AStellarAutomation::WriteQuickBench()
{
	TMap<FString, TArray<TArray<float>>> ByPhase; // phase -> column -> samples
	static const TCHAR *Columns[] = {TEXT("frame"), TEXT("game"), TEXT("render"), TEXT("rhi"), TEXT("gpu")};
	for (const FString &Row : FrameRows)
	{
		TArray<FString> F;
		Row.ParseIntoArray(F, TEXT(","));
		if (F.Num() < 7 || (F[1] != TEXT("site") && F[1] != TEXT("travel") && F[1] != TEXT("far")))
			continue;
		TArray<TArray<float>> &Cols = ByPhase.FindOrAdd(F[1]);
		Cols.SetNum(5);
		for (int32 C = 0; C < 5; C++)
			Cols[C].Add(FCString::Atof(*F[2 + C]));
	}
	FString Out = TEXT("# Quick benchmark\n\nPer phase: p50 / p95 ms. Compare builds with alternating runs on a quiet machine.\n\n| phase | frames |");
	for (const TCHAR *C : Columns)
		Out += FString::Printf(TEXT(" %s |"), C);
	Out += TEXT("\n|---|---|---|---|---|---|---|\n");
	for (const TCHAR *Name : {TEXT("site"), TEXT("travel"), TEXT("far")})
		if (TArray<TArray<float>> *Cols = ByPhase.Find(Name))
		{
			Out += FString::Printf(TEXT("| %s | %d |"), Name, (*Cols)[0].Num());
			for (TArray<float> &V : *Cols)
				Out += FString::Printf(TEXT(" %.2f / %.2f |"), Percentile(V, 0.5), Percentile(V, 0.95));
			Out += TEXT("\n");
		}
	Out += FString::Printf(TEXT("\nTerrain settled %.2f s after the flight (streaming and remeshing).\n"), QuickSettleSeconds);
	FFileHelper::SaveStringToFile(Out, *(Folder / TEXT("report.md")));
	FString Csv = TEXT("seconds,phase,frame_ms,game_ms,render_ms,rhi_ms,gpu_ms\n");
	for (const FString &Row : FrameRows)
		Csv += Row + TEXT("\n");
	FFileHelper::SaveStringToFile(Csv, *(Folder / TEXT("frames.csv")));
	UE_LOG(LogStellar, Display, TEXT("Quick benchmark written to %s (%.0f s)"), *Folder, FPlatformTime::Seconds() - Started);
}
