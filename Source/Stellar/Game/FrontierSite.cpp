// Authored starting quarry only. Editing a live cut plan must never call these functions.
#include "Game/ExcavationFrontier.h"
#include "Game/StellarWorld.h"
#include "Game/TestSite.h"
#include "Game/Structures.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Stellar.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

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
	Deposits.Add(SurveyedDeposit(S));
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

void AExcavationFrontier::RestoreAuthoredSurvey()
{
	TArray<FDeposit> Deposits = Planet->GetTestSite().Deposits;
	if (State.bPresent)
	{
		Deposits.Add(SurveyedDeposit(Planet->GetTestSite()));
	}
	Terrain->MutableTerrain().Field.SetDeposits(Deposits);
}

FDeposit AExcavationFrontier::SurveyedDeposit(const FTestSitePlan& Site)
{
	const double Floor=(Site.RampBottom-Site.Centre).Dot(Site.Up);
	const FVector3d Origin=Site.At(-3,-101,Floor);
    FDeposit D; D.Center=Origin+Site.Forward*31+Site.Up*5; D.Radius=3.2;
	D.Material=EGeoMaterial::IronOre; D.Name=TEXT("Frontier surveyed iron seam");
	return D;
}
