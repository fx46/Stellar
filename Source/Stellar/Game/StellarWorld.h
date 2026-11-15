#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Game/TestSite.h"
#include "StellarWorld.generated.h"

class APlanetTerrainActor;
class AExcavationFrontier;
class AStructuresActor;
class ARockScatter;
class UPostProcessComponent;
class UExponentialHeightFogComponent;
class UVolumetricCloudComponent;
class UDirectionalLightComponent;
class USkyAtmosphereComponent;
class USkyLightComponent;
class UMaterialInterface;
class UStaticMesh;
class UStellarAmbience;

/**
 * The home planet and its sky: spawns the terrain, chooses the start site, lights it and places
 * the milestone 0 scale stand-ins. Built on demand (EnsureBuilt), so it does not depend on the
 * order in which actors begin play.
 *
 * The site (port of the Godot scale study's choice): open plain - flat within 2.5 m over 30 m
 * and off the escarpments - facing the highest ridge 15-42 km away. The planet is turned so the
 * site's up is the world's +Z and its view is +X, with the site's ground at the world origin:
 * the sky atmosphere's planet then sits exactly under it.
 */
UCLASS()
class STELLAR_API AStellarWorld : public AActor
{
	GENERATED_BODY()

  public:
	AStellarWorld();

	/** Finds the world's instance, spawning and building it if needed. */
	static AStellarWorld *Get(UWorld *World);

	void EnsureBuilt();

	APlanetTerrainActor *GetTerrain() const
	{
		return Terrain;
	}
	AStructuresActor *GetStructures() const
	{
		return Structures;
	}
	ARockScatter *GetRocks() const
	{
		return Rocks;
	}

	/** The industrial test site (milestone 0b), laid out at startup unless -notestsite. */
	const FTestSitePlan &GetTestSite() const
	{
		return TestSite;
	}
	bool HasTestSite() const
	{
		return bTestSite;
	}
	/** Lay the test site out on the current terrain (edits, deposits, structures). */
	void BuildTestSite();
	bool IsStarterYard() const { return bStarterYard; }
	FVector3d YardAt(double X,double Y,double Z=0) const { return SiteSurface+SiteForward*(20+X)+SiteUp.Cross(SiteForward)*Y+SiteUp*Z; }
	void BuildStarterYard(bool Bootstrap = true);
	void PrepareSavedScenario(bool Starter, bool Site, bool HasFrontier, bool Bootstrap = false);
	void PrepareSavedFrontier(bool Present, bool Starter);
	void FinishSavedScenario(bool Starter);
	void RefreshStarterPresentation();
	AActor* GetStarterProps() const { return StarterProps; }
	uint32 StarterSource = 0, StarterTarget = 0, StarterRobot = 0;

	AExcavationFrontier* GetFrontier() const;

	/** A landmark (mesa or spire field) visible from the site, for views: its ground point and
	 * kind; false if none is within 40 km. */
	bool FindLandmark(FVector3d &OutPoint, FString &OutKind) const;

	/** The start site (planet frame): its ground point, up and view direction. */
	FVector3d SiteSurface = FVector3d::ZeroVector;
	FVector3d SiteUp = FVector3d(0, 0, 1);
	FVector3d SiteForward = FVector3d(1, 0, 0);
	double SiteHeight = 0;
	double RidgeDistance = 0;
	double RidgeElevationDeg = 0;

	/** Where the megastructure stand-in stands (planet frame, its base). */
	FVector3d MegastructureBase = FVector3d::ZeroVector;

	/** The way its windowed face looks (planet frame). */
	FVector3d MegastructureFace = FVector3d::ZeroVector;

	/** Towards the light (planet frame). */
	FVector3d SunDirection = FVector3d(0, 0, 1);

	/** Place the light: elevation above the site's horizon and azimuth from its view (degrees). */
	void SetSun(double ElevationDeg, double AzimuthDeg);
	double GetSunElevation() const
	{
		return SunElevationDeg;
	}
	double GetSunAzimuth() const
	{
		return SunAzimuthDeg;
	}

	/** A shared solid-colour material instance for stand-ins and gadgets. */
	UMaterialInterface *SolidMaterial(const FLinearColor &Color, float Roughness, float Metallic = 0.f, float Emissive = 0.f);

	/** A translucent unlit colour, for placement previews and selection. */
	UMaterialInterface *GhostMaterial(const FLinearColor &Color);

	/** The unlit, vertex-coloured material the tool cursor uses. */
	UMaterialInterface *CursorMaterial() const
	{
		return Cursor;
	}


  protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

  private:
	void ChooseSite();
	void PlaceStandIns();
	void AddDust(USceneComponent *Parent, double Scale);
	/** Fade the site's dust haze with the camera's altitude and distance from the site. */
	void UpdateHaze();
	/** The day cycle (stellar.DayMinutes): moves the sun; true while it runs. */
	bool AdvanceDay(double DeltaSeconds);
	USceneComponent *Group(double Forward, double Side, float YawDeg, double Sink = 0.05);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UDirectionalLightComponent> Sun;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkyAtmosphereComponent> Atmosphere;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkyLightComponent> SkyLight;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UVolumetricCloudComponent> Clouds;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPostProcessComponent> PostProcess;

	/** Low dust haze over the site region (see UpdateHaze for why it is regional). */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UExponentialHeightFogComponent> Haze;

	/** Wind and machine drones (Game/Ambience). */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStellarAmbience> Ambience;

	UPROPERTY(Transient)
	TObjectPtr<AStructuresActor> Structures;


	UPROPERTY(Transient)
	TObjectPtr<ARockScatter> Rocks;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Ghost;


	UPROPERTY(Transient)
	TObjectPtr<APlanetTerrainActor> Terrain;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Solid;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Cursor;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> Instances;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> ConeMesh;

	UPROPERTY(Transient) TObjectPtr<AExcavationFrontier> Frontier;
	bool bBuilt = false;
	bool bSkyDirty = true;
	/** The haze weight last applied (0 none, 1 full), so fog parameters change only when it moves. */
	float HazeWeight = -1.f;
	double SkyProbeAt=-1;
	float QuarryOpen=1.f;
	float SkyIntensity = 1.f;
	/** Sky light lift at a sun on the horizon (1 + this), fading out by 24 degrees. */
	static constexpr float LowSunSkyBoost = 1.2f;
	/** How much the sky light lights the haze's volumetric dust, at full haze. */
	static constexpr float SkyHazeFill = 0.6f;
	static constexpr float BaseExposureBias = -0.3f;
	/** Exposure lift (stops) at a sun on the horizon, in the open; fades out with the sky boost. */
	static constexpr float LowSunExposureLift = 0.9f;
	double SunElevationDeg = 32, SunAzimuthDeg = 300;
	double HourAngle = 0;
	bool bHourAngleValid = false;
	double LastSkyCapture = 0;
	UPROPERTY() TObjectPtr<AActor> StarterProps;
	UPROPERTY() TObjectPtr<USceneComponent> LegacyRoot;
	TArray<FDeposit> StarterDeposits;
	uint32 StarterSupportRevision = MAX_uint32;
	bool bStarterYard = false, bStarterBuilt = false, bLegacySiteBuilt = false, bLegacyPropsBuilt = false;
	bool bTestSite = false;
	FTestSitePlan TestSite;
};
