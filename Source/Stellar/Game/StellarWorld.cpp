#include "Game/StellarWorld.h"
#include "Stellar.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Terrain/RockScatter.h"
#include "Game/Structures.h"
#include "Game/StandIns.h"
#include "Game/ExcavationFrontier.h"
#include "Game/Plumes.h"
#include "Game/Ambience.h"
#include "Components/PostProcessComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Components/VolumetricCloudComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/PlatformTime.h"
#include "HAL/IConsoleManager.h"

using Stellar::UU;

namespace
{
	/** Minutes per full day; 0 holds the sun still (the default: tours and benches set it themselves). */
	TAutoConsoleVariable<float> CVarDayMinutes(TEXT("stellar.DayMinutes"), 0.f,
		TEXT("Length of a full day-night cycle in minutes; 0 keeps the sun where it is."), ECVF_Default);
	/** The site's latitude for the sun's path: a low southern arc at golden hour, never overhead. */
	constexpr double SiteLatitudeDeg = 35.0;
	// The site's dust haze (moodboard images 9-11, 14, 22: machines fading into ochre air).
	constexpr float HazeDensity = 0.0095f;
	/** Unreal's falloff is per 1000 uu: 0.035 is a scale height of about 1000 / 0.035 cm = 285 m,
	 * dense along the plain and thin enough overhead that the sky keeps its colour. */
	constexpr float HazeFalloff = 0.035f;

	void Tangents(const FVector3d &Up, FVector3d &North, FVector3d &East)
	{
		const FVector3d Reference = FMath::Abs(Up.Z) > 0.99 ? FVector3d(1, 0, 0) : FVector3d(0, 0, 1);
		East = Reference.Cross(Up).GetSafeNormal();
		North = Up.Cross(East);
	}

	/** The direction Metres along the surface from U, at Azimuth from North. */
	FVector3d Walk(const FVector3d &U, const FVector3d &North, const FVector3d &East, double Azimuth, double Metres, double Radius)
	{
		const FVector3d T = North * FMath::Cos(Azimuth) + East * FMath::Sin(Azimuth);
		const double Theta = Metres / Radius;
		return (U * FMath::Cos(Theta) + T * FMath::Sin(Theta)).GetSafeNormal();
	}
} // namespace

AStellarWorld::AStellarWorld()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;
	Ambience = CreateDefaultSubobject<UStellarAmbience>(TEXT("Ambience"));

	// Light from the black hole's accretion disk: warm, low, shadow casting - the scene's main
	// light, as in the Godot game (a star versus black hole setting is still open).
	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("AccretionLight"));
	Sun->SetupAttachment(Root);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetLightColor(FLinearColor(1.f, 0.7944f, 0.5464f));
	Sun->SetIntensity(10.f);
	Sun->SetAtmosphereSunLight(true);
	Sun->SetDynamicShadowDistanceMovableLight(40000.f * float(UU));
	Sun->SetCastShadows(true);

	Atmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("Atmosphere"));
	Atmosphere->SetupAttachment(Root);

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(Root);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->bRealTimeCapture = false; // recapture on explicit lighting changes, not every frame
	SkyLight->SetIntensity(1.f);
	// The sky light reaches volumetric fog unshadowed, so it would make cavern air glow; the haze
	// takes its outdoor ambient from the height fog's own inscattering instead.
	SkyLight->SetVolumetricScatteringIntensity(0.f); // UpdateHaze raises it with the haze (above ground)

	// Clouds over the plain: scale cues kilometres up (milestone 0 step 4).
	Clouds = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("Clouds"));
	Clouds->SetupAttachment(Root);
	Clouds->SetLayerBottomAltitude(6.f);
	Clouds->SetLayerHeight(5.f);

	// Exposure kept to a daylight band, so a shadowed pit reads dark instead of being lifted to
	// noon, and cave darkness is real (the helmet lamp is for that).
	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(Root);
	PostProcess->bUnbound = true;
	FPostProcessSettings &S = PostProcess->Settings;
	S.bOverride_AutoExposureMinBrightness = true;
	S.bOverride_AutoExposureMaxBrightness = true;
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureMinBrightness = 0.3f;
	S.AutoExposureMaxBrightness = 4.f;
	S.AutoExposureBias = BaseExposureBias;

	// A restrained grade toward the moodboard's gritty photographs: slightly warm highlights and
	// shadows, a touch less saturation and more contrast, grain and vignette. Nothing stylised; the light and the materials carry the look.
	S.bOverride_ColorGainHighlights = true;
	S.ColorGainHighlights = FVector4(1.03f, 1.0f, 0.95f, 1.f);
	// Warm the shadows by tint, not offset: an offset would lift cavern black.
	S.bOverride_ColorGainShadows = true;
	S.ColorGainShadows = FVector4(1.02f, 1.f, 0.96f, 1.f);
	S.bOverride_ColorSaturation = true;
	S.ColorSaturation = FVector4(1.f, 1.f, 1.f, 0.92f);
	S.bOverride_ColorContrast = true;
	S.ColorContrast = FVector4(1.f, 1.f, 1.f, 1.04f);
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.45f;
	S.bOverride_FilmGrainIntensity = true;
	S.FilmGrainIntensity = 0.12f;

	// Dust haze. Height fog is planar in world Z: with the site at the world origin and its up
	// along +Z it only describes the air near the site (a few tens of kilometres; beyond that the
	// planet curves away under the plane and the "up" it assumes is wrong). UpdateHaze fades it
	// out with altitude and distance from the site; the sky atmosphere's aerial perspective,
	// which follows the planet, carries the haze everywhere else.
	Haze = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("DustHaze"));
	Haze->SetupAttachment(Root);
	Haze->SetFogDensity(HazeDensity);
	Haze->SetFogHeightFalloff(HazeFalloff);
	Haze->SetFogMaxOpacity(0.72f);
	Haze->SetStartDistance(20.f * float(UU));
	Haze->SetFogInscatteringColor(FLinearColor(0.42f, 0.30f, 0.19f));
	// Sun-facing glow through the dust (golden hour, image 14).
	Haze->SetDirectionalInscatteringExponent(6.f);
	Haze->SetDirectionalInscatteringStartDistance(200.f * float(UU));
	Haze->SetDirectionalInscatteringColor(FLinearColor(0.55f, 0.36f, 0.16f));
	// Volumetric dust near the camera: sun shafts between machine legs and through the
	// megastructure's openings. Forward scattering, warm albedo, modest extinction.
	Haze->SetVolumetricFog(true);
	Haze->SetVolumetricFogScatteringDistribution(0.55f);
	Haze->SetVolumetricFogAlbedo(FColor(255, 222, 180));
	Haze->SetVolumetricFogExtinctionScale(1.f);
	Haze->SetVolumetricFogDistance(600.f * float(UU));
}

AStellarWorld *AStellarWorld::Get(UWorld *World)
{
	if (World == nullptr)
		return nullptr;
	AStellarWorld *Found = nullptr;
	for (TActorIterator<AStellarWorld> It(World); It; ++It)
	{
		Found = *It;
		break;
	}
	if (Found == nullptr)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Found = World->SpawnActor<AStellarWorld>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	}
	if (Found != nullptr)
		Found->EnsureBuilt();
	return Found;
}

void AStellarWorld::BeginPlay()
{
	Super::BeginPlay();
	EnsureBuilt();
}

void AStellarWorld::EnsureBuilt()
{
	if (bBuilt)
		return;
	bBuilt = true;

	Solid = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/M_Workshop_Surface.M_Workshop_Surface"));
	if(!Solid)Solid=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Visual/Materials/M_IndustrialHQ.M_IndustrialHQ"));
	if (!Solid)
		Solid = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Solid.M_Solid"));
	if (Solid == nullptr)
		Solid = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	Ghost = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Ghost.M_Ghost"));
	if (UMaterialInterface *CloudMaterial = LoadObject<UMaterialInterface>(
			nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
		Clouds->SetMaterial(CloudMaterial);
	Cursor = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_BrushCursor.M_BrushCursor"));
	if (Cursor == nullptr)
		Cursor = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Visual/Meshes/SM_BevelBox.SM_BevelBox"));
	if (!CubeMesh)
		CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Owner = this;
	Terrain = GetWorld()->SpawnActor<APlanetTerrainActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	Terrain->Initialize();

	const double T0 = FPlatformTime::Seconds();
	ChooseSite();
	UE_LOG(LogStellar, Log, TEXT("Site height %.0f m, ridge %.1f deg at %.1f km (chosen in %.0f ms)"), SiteHeight, RidgeElevationDeg,
		   RidgeDistance / 1000.0, (FPlatformTime::Seconds() - T0) * 1000.0);

	// Planet axes -> world axes: the site's view to +X, its up to +Z, its ground at the origin.
	const FVector3d Right = SiteUp.Cross(SiteForward).GetSafeNormal();
	const FMatrix WorldToPlanet(FPlane(SiteForward, 0), FPlane(Right, 0), FPlane(SiteUp, 0), FPlane(0, 0, 0, 1));
	const FQuat Rotation = FQuat(WorldToPlanet).Inverse();
	const FVector Centre = -Rotation.RotateVector(SiteSurface * UU);
	Terrain->SetPlanetTransform(Centre, Rotation);

	// The sky's planet: concentric with the terrain, its ground at the site (world origin). Dusty
	// desert air, after the moodboard's machines in haze (images 9-11, 22): less Rayleigh (a paler
	// sky), more Mie dust that absorbs blue more than red (warm haze), and aerial perspective that
	// builds over kilometres.
	Atmosphere->SetBottomRadius(float((Terrain->RadiusMeters + SiteHeight) / 1000.0));
	Atmosphere->SetAtmosphereHeight(80.f);
	Atmosphere->SetRayleighScatteringScale(0.024f);
	Atmosphere->SetMieScatteringScale(0.012f);
	Atmosphere->SetMieAbsorptionScale(0.006f);
	Atmosphere->SetMieAbsorption(FLinearColor(0.3f, 0.5f, 0.85f));
	Atmosphere->SetMieExponentialDistribution(1.8f);
	Atmosphere->SetAerialPespectiveViewDistanceScale(1.25f);

	// Afternoon light, low and to the right of the view.
	SetSun(32.0, 300.0);

	const TCHAR* Cmd = FCommandLine::Get();
	const bool Regression = IsRunningCommandlet() || FCString::Strifind(Cmd,TEXT("Automation RunTests")) ||
		FCString::Strifind(Cmd,TEXT("-frontier=")) || FCString::Strifind(Cmd,TEXT("-gate=")) ||
		FCString::Strifind(Cmd,TEXT("-trial=")) || FCString::Strifind(Cmd,TEXT("-shots=")) ||
		FCString::Strifind(Cmd,TEXT("-quickbench=")) || FCString::Strifind(Cmd,TEXT("-visualbench="));
	bStarterYard = FParse::Param(Cmd,TEXT("starteryard")) || (!Regression && !FParse::Param(Cmd,TEXT("legacyquarry")) && !FParse::Param(Cmd,TEXT("notestsite")));
	LegacyRoot = NewObject<USceneComponent>(this);
	LegacyRoot->SetupAttachment(Root); LegacyRoot->RegisterComponent();
	if (!bStarterYard) { PlaceStandIns(); bLegacyPropsBuilt = true; }

	Structures = GetWorld()->SpawnActor<AStructuresActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	Structures->Setup(this, Terrain);
	Rocks = GetWorld()->SpawnActor<ARockScatter>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	Rocks->Setup(Terrain, Terrain->TerrainMaterial);
	{
		// Clear ground where the astronaut starts and where the stand-ins stand.
		const FVector3d SiteRight = SiteUp.Cross(SiteForward).GetSafeNormal();
		auto Clear = [&](double F, double S, double R) {
			Rocks->AddClearing(Terrain->GetTerrain().SurfaceAt(SiteSurface + SiteForward * F + SiteRight * S), R);
		};
		Clear(0, 0, 25);
		Clear(140, 38, 26);
		Clear(1200, -650, 30);
		Rocks->AddClearing(MegastructureBase, 900);
	}

	if (bStarterYard) BuildStarterYard();
	else if (!FParse::Param(FCommandLine::Get(), TEXT("notestsite")))
	{
		BuildTestSite();
		if (!FParse::Param(FCommandLine::Get(), TEXT("nofrontier")))
		{
			Frontier = GetWorld()->SpawnActor<AExcavationFrontier>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
			Frontier->SetupAuthored(this);
		}
	}
}

void AStellarWorld::BuildTestSite()
{
	const double T0 = FPlatformTime::Seconds();
	TestSite = FTestSitePlan::Build(Terrain->GetTerrain(), SiteSurface, SiteUp, SiteForward);
	Terrain->MutableTerrain().Field.SetDeposits(TestSite.Deposits);
	Terrain->ApplyNow(TestSite.Ops);
	for (const FTestSitePlan::FMarker &M : TestSite.Structures)
	{
		FPlacementCheck Where = Structures->Check(M.Type, M.Position, M.Forward);
		Where.bValid = true; // authored: placed even where the check would ask for grading
		Structures->Place(Where, M.Type);
	}
	Structures->PlaceSiteLogistics(TestSite); // milestone 1 item 10: the yard road and its hauler
	bTestSite = true;
	bLegacySiteBuilt = true;
	UE_LOG(LogStellar, Log, TEXT("Test site built in %.0f ms: %d edits, %d bricks (%.1f MB)"),
		   (FPlatformTime::Seconds() - T0) * 1000.0, TestSite.Ops.Num(), Terrain->GetEdits()->NumBricks(),
		   Terrain->GetEdits()->BrickBytes() / (1024.0 * 1024.0));
}

bool AStellarWorld::FindLandmark(FVector3d &OutPoint, FString &OutKind) const
{
	// Rings of samples around the site, out to 40 km: the nearest mesa or spire.
	const FPlanetField &F = Terrain->GetTerrain().Field;
	const double R = F.GetRadius();
	FVector3d North, East;
	Tangents(SiteUp, North, East);
	for (double D = 2000; D <= 40000; D += 1000)
		for (int32 A = 0; A < 72; A++)
		{
			const FVector3d U = Walk(SiteUp, North, East, A * UE_DOUBLE_PI / 36, D, R);
			const FHeightLayers L = F.Layers(U.X * R, U.Y * R, U.Z * R);
			if (L.Mesa > 300 || L.Spire > 150)
			{
				OutPoint = U * (R + L.Total());
				OutKind = L.Mesa > 300 ? TEXT("mesa") : TEXT("spire field");
				return true;
			}
		}
	return false;
}

UMaterialInterface *AStellarWorld::GhostMaterial(const FLinearColor &Color)
{
	if (Ghost == nullptr)
		return SolidMaterial(Color, 0.5f, 0.f, 2.f);
	UMaterialInstanceDynamic *M = UMaterialInstanceDynamic::Create(Ghost, this);
	M->SetVectorParameterValue(TEXT("Color"), Color);
	Instances.Add(M);
	return M;
}

void AStellarWorld::ChooseSite()
{
	const FSiteChoice C = ChooseStartSite(Terrain->GetTerrain());
	SiteUp = C.Up;
	SiteForward = C.Forward;
	SiteHeight = C.Height;
	SiteSurface = C.Surface;
	RidgeDistance = C.RidgeDistance;
	RidgeElevationDeg = C.RidgeElevationDeg;
}

UMaterialInterface *AStellarWorld::SolidMaterial(const FLinearColor &Color, float Roughness, float Metallic, float Emissive)
{
	UMaterialInstanceDynamic *M = UMaterialInstanceDynamic::Create(Solid, this);
	M->SetVectorParameterValue(TEXT("Color"), Color);
	M->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	M->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	M->SetScalarParameterValue(TEXT("Emissive"), Emissive);
	Instances.Add(M);
	return M;
}

USceneComponent *AStellarWorld::Group(double Forward, double Side, float YawDeg, double Sink)
{
	const FPlanetTerrain &T = Terrain->GetTerrain();
	const FVector3d Right = SiteUp.Cross(SiteForward).GetSafeNormal();
	auto Ground = [&](double F, double S, double &Height) { return T.SurfaceAt(SiteSurface + SiteForward * F + Right * S, &Height); };
	double Height;
	FVector3d Point = Ground(Forward, Side, Height);
	const FVector3d Up = Point.GetSafeNormal();
	if (Sink > 1)
	{
		// A big footprint: rest on its lowest ground, sunk in.
		double Low = TNumericLimits<double>::Max();
		for (int32 I = -2; I <= 2; I++)
			for (int32 J = -2; J <= 2; J++)
			{
				double H;
				Ground(Forward + I * 200, Side + J * 400, H);
				Low = FMath::Min(Low, H);
			}
		Point = Up * (T.Field.GetRadius() + Low);
	}
	Point -= Up * Sink;
	const FVector3d Fwd = (SiteForward - Up * SiteForward.Dot(Up)).GetSafeNormal();

	USceneComponent *Node = NewObject<USceneComponent>(this);
	Node->SetMobility(EComponentMobility::Movable);
	Node->SetupAttachment(LegacyRoot);
	Node->RegisterComponent();
	const FQuat Frame = FRotationMatrix::MakeFromXZ(Terrain->PlanetDirToWorld(Fwd), Terrain->PlanetDirToWorld(Up)).ToQuat();
	Node->SetWorldLocationAndRotation(Terrain->PlanetToWorld(Point), Frame * FQuat(FRotator(0, -YawDeg, 0)));
	return Node;
}

void AStellarWorld::SetSun(double ElevationDeg, double AzimuthDeg)
{
	SunElevationDeg = FMath::Clamp(ElevationDeg, -10.0, 90.0);
	SunAzimuthDeg = FMath::Fmod(AzimuthDeg + 360.0, 360.0);
	const FVector3d Right = SiteUp.Cross(SiteForward).GetSafeNormal();
	const double E = FMath::DegreesToRadians(SunElevationDeg), A = FMath::DegreesToRadians(SunAzimuthDeg);
	SunDirection = (SiteUp * FMath::Sin(E) + (SiteForward * FMath::Cos(A) + Right * FMath::Sin(A)) * FMath::Cos(E)).GetSafeNormal();
	Sun->SetWorldRotation((-Terrain->PlanetDirToWorld(SunDirection)).Rotation());
	bSkyDirty = true;
}

void AStellarWorld::PlaceStandIns()
{
	// Stand-ins at known sizes, after the moodboard's machines (Docs/MOODBOARD.md): what the
	// milestone 0 visual gate judges the landscape against.
	auto Lin = [](uint8 R, uint8 G, uint8 B) { return FLinearColor::FromSRGBColor(FColor(R, G, B)); };
	FStandInPalette P;
	P.Paint = SolidMaterial(Lin(186, 146, 58), 0.62f, 0.15f);
	P.PaintDark = SolidMaterial(Lin(132, 104, 62), 0.75f, 0.1f);
	P.Rust = SolidMaterial(Lin(112, 66, 42), 0.88f, 0.2f);
	P.Steel = SolidMaterial(Lin(98, 100, 102), 0.42f, 0.85f);
	P.SteelDark = SolidMaterial(Lin(46, 47, 49), 0.6f, 0.6f);
	P.Rubber = SolidMaterial(Lin(26, 26, 26), 0.92f);
	P.Concrete = SolidMaterial(Lin(150, 147, 140), 0.94f);
	P.ConcreteDark = SolidMaterial(Lin(96, 95, 91), 0.95f);
	P.Window = SolidMaterial(Lin(16, 20, 24), 0.15f, 0.5f);
	P.Lamp = SolidMaterial(Lin(255, 226, 170), 0.5f, 0.f, 60.f);
	P.Accent = SolidMaterial(Lin(214, 92, 30), 0.6f, 0.1f);
	P.Suit = SolidMaterial(Lin(220, 107, 31), 0.7f);
	P.Helmet = SolidMaterial(Lin(235, 235, 230), 0.4f);
	P.Visor = SolidMaterial(Lin(20, 23, 26), 0.15f, 0.6f);
	FKit::FMeshes Meshes;
	Meshes.Cube = CubeMesh;
	Meshes.Cylinder = CylinderMesh;
	Meshes.Cone = ConeMesh;
	Meshes.Sphere = SphereMesh;
	// The prevailing wind, across the site's view from right to left and a little away: the
	// plumes lean the same way everywhere.
	const FVector3d SiteRight = SiteUp.Cross(SiteForward).GetSafeNormal();
	const FVector WindWorld = Terrain->PlanetDirToWorld((-SiteRight * 0.85 + SiteForward * 0.5).GetSafeNormal());
	auto Make = [&](double Forward, double Side, float YawDeg, double Sink, void (*Build)(FKit &, const FStandInPalette &)) {
		USceneComponent *Node = Group(Forward, Side, YawDeg, Sink);
		FKit Kit(this, Node, Meshes);
		Build(Kit, P);
		for (const FKit::FPlume &Plume : Kit.GetPlumes())
			Plumes::Add(this, Node, Plume, WindWorld);
		return Node;
	};
	Make(7, 1.6, 0, 0.05, &StandIns::Person);
	Make(12, -2.4, 15, 0.05, &StandIns::Rover);
	USceneComponent* Crawler = nullptr; // The drill now belongs to the working excavation site.
	USceneComponent* Walker = Make(1200, -650, 35, 0.6, &StandIns::WalkingFactory);
	if (Crawler) AddDust(Crawler, 1.0);
	AddDust(Walker, 2.0);
	Ambience->Setup(Walker, Crawler);
	// The megastructure needs ground flat across 1.6 km, or it stands half buried in a dune: the
	// flattest footprint within a few kilometres of 2.6 km out, front-left of the view.
	double BestF = 2600, BestS = -900, BestScore = TNumericLimits<double>::Max();
	const FVector3d Right = SiteUp.Cross(SiteForward).GetSafeNormal();
	for (double F = 1800; F <= 4200; F += 200)
		for (double S = -2200; S <= 600; S += 200)
		{
			double Lo = TNumericLimits<double>::Max(), Hi = -Lo;
			for (int32 I = -2; I <= 2; I++)
				for (int32 J = -2; J <= 2; J++)
				{
					double H;
					Terrain->GetTerrain().SurfaceAt(SiteSurface + SiteForward * (F + I * 110) + Right * (S + J * 400), &H);
					Lo = FMath::Min(Lo, H);
					Hi = FMath::Max(Hi, H);
				}
			const double Score = (Hi - Lo) + 0.01 * FMath::Abs(FVector2d(F - 2600, S + 900).Size());
			if (Score < BestScore)
			{
				BestScore = Score;
				BestF = F;
				BestS = S;
			}
		}
	const USceneComponent *Mega = Make(BestF, BestS, 10, 40, &StandIns::Megastructure);
	MegastructureBase = Terrain->WorldToPlanet(Mega->GetComponentLocation());
	MegastructureFace = Terrain->WorldDirToPlanet(-Mega->GetForwardVector());
}

void AStellarWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const bool bCycling = AdvanceDay(DeltaSeconds);
	// A recapture costs a few milliseconds: while the sun moves on its own, at most every 2 s.
	const double Now = FPlatformTime::Seconds();
	if (bSkyDirty && Terrain && Terrain->HasTerrain() && (!bCycling || Now - LastSkyCapture >= 2.0))
	{
		SkyLight->RecaptureSky();
		bSkyDirty = false;
		LastSkyCapture = Now;
	}
	UpdateHaze();
	if (bStarterYard && StarterProps && Structures && StarterSupportRevision != Structures->GetSet().GetGeometryRevision())
		RefreshStarterPresentation();
}

bool AStellarWorld::AdvanceDay(double DeltaSeconds)
{
	const double Minutes = CVarDayMinutes.GetValueOnGameThread();
	if (Minutes <= 0.0)
	{
		bHourAngleValid = false;
		return false;
	}
	const double Lat = FMath::DegreesToRadians(SiteLatitudeDeg);
	if (!bHourAngleValid)
	{
		// Start from the sun as it is: the afternoon hour angle with its elevation (an equinox
		// path, declination 0: sin(elevation) = cos(latitude) cos(hour angle)).
		const double SinE = FMath::Sin(FMath::DegreesToRadians(SunElevationDeg));
		HourAngle = FMath::Acos(FMath::Clamp(SinE / FMath::Cos(Lat), -1.0, 1.0));
		bHourAngleValid = true;
	}
	HourAngle = FMath::Fmod(HourAngle + DeltaSeconds * UE_DOUBLE_TWO_PI / (Minutes * 60.0), UE_DOUBLE_TWO_PI);
	// Local frame: the site's forward is north, its right east. The sun crosses the southern sky.
	const double Up = FMath::Cos(Lat) * FMath::Cos(HourAngle);
	const double North = -FMath::Sin(Lat) * FMath::Cos(HourAngle);
	const double East = -FMath::Sin(HourAngle);
	const double Elevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Up, -1.0, 1.0)));
	const double Azimuth = FMath::RadiansToDegrees(FMath::Atan2(East, North));
	// Skip imperceptible steps; SetSun clamps night to -10 degrees (dusk light, not darkness).
	if (FMath::Abs(Elevation - SunElevationDeg) + FMath::Abs(FMath::FindDeltaAngleDegrees(SunAzimuthDeg, Azimuth)) >= 0.05)
		SetSun(Elevation, Azimuth);
	return true;
}

void AStellarWorld::UpdateHaze()
{
	if (Haze == nullptr || Terrain == nullptr || !Terrain->IsInitialized())
		return;
	const APlayerController *PC = GetWorld() != nullptr ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (PC == nullptr || PC->PlayerCameraManager == nullptr)
		return;
	const FVector3d Cam = Terrain->WorldToPlanet(PC->PlayerCameraManager->GetCameraLocation());
	const double R = Terrain->RadiusMeters;
	const double Altitude = Cam.Length() - (R + SiteHeight);
	const double FromSite = R * FMath::Acos(FMath::Clamp(Cam.GetSafeNormal().Dot(SiteUp), -1.0, 1.0));
	// Underground (below the untouched ground: a cavern, a shaft) the sunlit dust would wash the
	// dark out, and the helmet lamp is meant to be the only light.
	const double Ground = Terrain->GetTerrain().Field.Height(Cam.GetSafeNormal());
	const double Depth = (R + Ground) - Cam.Length();
	// Full haze within 6 km of the site and below 1.5 km; gone by 20 km away or 6 km up.
	float Open = float(1.0 - FMath::SmoothStep(2.0, 8.0, Depth));
	// An open quarry is below the original heightfield too. Probe its edited overhead, at 4 Hz.
	if(Depth>2 && Depth<45 && FromSite<600)
	{
		const double Now=FPlatformTime::Seconds();
		if(Now-SkyProbeAt>.25)
		{
			SkyProbeAt=Now;FVector3d Hit;
			QuarryOpen=Terrain->GetTerrain().Trace(Cam,Cam.GetSafeNormal(),Depth+5,Terrain->GetEdits(),Hit)?0.f:1.f;
		}
		Open=QuarryOpen;
	}
	// The wind follows the same test: full in the open, a muffled draught underground.
	Ambience->SetListener(Open, Altitude);
	const float W = float((1.0 - FMath::SmoothStep(6000.0, 20000.0, FromSite)) * (1.0 - FMath::SmoothStep(1500.0, 6000.0, Altitude))) * Open;
	auto Changed = [](float New, float Old) { return FMath::Abs(New - Old) >= 0.01f || (New == 0.f && Old != 0.f) || (New == 1.f && Old != 1.f); };
	if (Changed(W, HazeWeight))
	{
		HazeWeight = W;
		Haze->SetVisibility(W > 0.f);
		Haze->SetFogDensity(HazeDensity * W);
		Haze->SetVolumetricFog(W > 0.5f);
		// The sky fills the dust with soft light (no sun shafts, just body), but only where there
		// is haze: underground it is zero, so cavern air stays black under the helmet lamp.
		SkyLight->SetVolumetricScatteringIntensity(SkyHazeFill * W);
	}
	// A low sun leaves most ground in long shadows lit only by the sky, and the dusty sky at golden
	// hour is dim: the near ground went almost black (15_golden_hour_machines). The open sky dome
	// still lights it strongly in reality, so the sky light is lifted as the sun goes down - in the
	// open only, never underground.
	const float Low = float(1.0 - FMath::SmoothStep(4.0, 24.0, SunElevationDeg));
	const float Sky = 1.f + LowSunSkyBoost * Low * Open;
	if (FMath::Abs(Sky - SkyIntensity) >= 0.01f)
	{
		SkyIntensity = Sky;
		SkyLight->SetIntensity(Sky);
		// The bright low sky also pulls auto exposure down, so the ground is lifted there too.
		PostProcess->Settings.AutoExposureBias = BaseExposureBias + LowSunExposureLift * Low * Open;
	}
}
void AStellarWorld::AddDust(USceneComponent *Parent, double Scale)
{
	UMaterialInterface *Dust = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Visual/Materials/M_DustHQ.M_DustHQ"));
	if (!Dust)
		return;
	UInstancedStaticMeshComponent *C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetupAttachment(Parent);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
	C->SetMaterial(0, Dust);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(false);
	C->bAffectDistanceFieldLighting = false;
	C->bAffectDynamicIndirectLighting = false;
	C->SetCullDistances(20000, 40000);
	C->RegisterComponent();
	FRandomStream Rng(42);
	for (int32 I = 0; I < 6; ++I)
	{
		const FVector Position(Rng.FRandRange(-15, 15) * Scale * UU, Rng.FRandRange(-9, 9) * Scale * UU, (2 + I * .4) * Scale * UU);
		C->AddInstance(FTransform(FRotator(90, I * 57, 0), Position, FVector(7 * Scale, 18 * Scale, 1)), false);
	}
}
