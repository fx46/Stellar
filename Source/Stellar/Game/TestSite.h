#pragma once

#include "CoreMinimal.h"
#include "Terrain/TerrainEdits.h"
#include "Game/Structures.h"

class FPlanetTerrain;

/** The start site (port of the Godot scale study's choice): open plain - flat within 2.5 m over
 * 30 m, off escarpments, valleys and landmarks - facing the highest ridge 15-42 km away. */
struct FSiteChoice
{
	FVector3d Surface = FVector3d::ZeroVector;
	FVector3d Up = FVector3d(0, 0, 1);
	FVector3d Forward = FVector3d(1, 0, 0);
	double Height = 0;
	double RidgeDistance = 0;
	double RidgeElevationDeg = 0;
};

STELLAR_API FSiteChoice ChooseStartSite(const FPlanetTerrain& Terrain);

/**
 * The milestone 0b industrial test site, as data: a repeatable surface scenario authored beside
 * the start site on the planet itself, with the scale the stand-ins establish.
 *
 * - a graded yard, 70 x 44 m: room for a road loop;
 * - an incline: a 70 m ramp at about 11 degrees, cut 14 m down to a landing pit;
 * - a small cavern: a tunnel from the pit into rock under the plain, ending in a chamber;
 * - two deposits in different rock: iron in the sandstone of the ramp's wall, copper in the
 *   basalt of the chamber's wall, each marked by a beacon; a depot in the yard.
 *
 * Coordinates are a local level frame at the yard's centre: X forward (the site's view), Y right,
 * Z up, metres; the planet's curvature across the site is about a centimetre.
 */
struct STELLAR_API FTestSitePlan
{
	FVector3d Centre = FVector3d::ZeroVector;
	FVector3d Up = FVector3d(0, 0, 1), Forward = FVector3d(1, 0, 0), Right = FVector3d(0, 1, 0);

	TArray<FEditOp> Ops;
	TArray<FDeposit> Deposits;

	struct FMarker
	{
		EStructureType Type = EStructureType::Beacon;
		FVector3d Position = FVector3d::ZeroVector;
		FVector3d Forward = FVector3d(1, 0, 0);
	};
	TArray<FMarker> Structures;

	/** Milestone 1: authored road segments (start, end on the road surface) and two hauler loops:
	 * ore from the pit-head depot (HaulerSource) to the ore depot (HaulerTarget), and ingots from
	 * the ingot depot (OnwardSource) to the far depot (OnwardTarget). */
	TArray<TPair<FVector3d, FVector3d>> Roads;
	FVector3d HaulerSource = FVector3d::ZeroVector, HaulerTarget = FVector3d::ZeroVector;
	FVector3d OnwardSource = FVector3d::ZeroVector, OnwardTarget = FVector3d::ZeroVector;
	/** The milestone 1 chain's depots and machine, by where they stand (resolve with FStructureSet::At). */
	FVector3d OreDepot = FVector3d::ZeroVector, Refinery = FVector3d::ZeroVector, IngotDepot = FVector3d::ZeroVector, FarDepot = FVector3d::ZeroVector;
	/** Where the gate run removes and rebuilds a road (the pit-head road's ends). */
	FVector3d GateRoadA = FVector3d::ZeroVector, GateRoadB = FVector3d::ZeroVector;
	/** Milestone 2: the junction the two hauler loops share. */
	FVector3d Crossing = FVector3d::ZeroVector;

	// Named places, for the views and the trial.
	FVector3d RampTop = FVector3d::ZeroVector, RampBottom = FVector3d::ZeroVector, Chamber = FVector3d::ZeroVector;

	/** Planet-frame point at local (x, y, z) from the yard's centre. */
	FVector3d At(double X, double Y, double Z) const { return Centre + Forward * X + Right * Y + Up * Z; }

	/** Lay the site out beside the start site (SiteSurface, SiteUp, SiteForward). */
	static FTestSitePlan Build(const FPlanetTerrain& Terrain, const FVector3d& SiteSurface, const FVector3d& SiteUp, const FVector3d& SiteForward);
};
