#include "Game/StandIns.h"
#include "Stellar.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"

using Stellar::UU;

void FKit::Add(UStaticMesh *Mesh, UMaterialInterface *M, const FTransform &T)
{
	if (!Mesh || !M)
		return;
	const FVector Size = T.GetScale3D().GetAbs();
	const bool bDetail =
		Mesh == Meshes.Grating || Size.GetAbsMax() < .2 || (FMath::Min3(Size.X, Size.Y, Size.Z) < .12 && Size.GetAbsMax() < 3.);
	auto &Group = bDetail ? DetailBatches : Batches;
	UInstancedStaticMeshComponent *&C = Group.FindOrAdd(TPair<UStaticMesh *, UMaterialInterface *>(Mesh, M));
	if (C == nullptr)
	{
		C = NewObject<UInstancedStaticMeshComponent>(Owner);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Mesh);
		C->SetMaterial(0, M);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(!bDetail);
		C->SetCullDistances(0, int32((bDetail ? 500.0 : 12000.0) * UU));
		C->bAffectDistanceFieldLighting = !bDetail;
		C->SetVisibleInRayTracing(!bDetail);
		C->SetCanEverAffectNavigation(false);
		C->SetupAttachment(Parent);
	}
	Pending.FindOrAdd(C).Add(T);
}

FKit::~FKit()
{
	// Publish each complete mesh/material batch once. Thousands of facade panes do not issue
	// thousands of registered-component updates during scene construction.
	for (auto &Batch : Pending)
	{
		Batch.Key->AddInstances(Batch.Value, false, false, false);
		Batch.Key->RegisterComponent();
	}
}

void FKit::Box(UMaterialInterface *M, const FVector &Centre, const FVector &Size, const FRotator &Rotation)
{
	Add(Meshes.Cube, M, FTransform(Rotation, Centre * UU, Size)); // the cube is 1 m
}

void FKit::Cyl(UMaterialInterface *M, const FVector &Centre, double Radius, double Length, const FRotator &Rotation)
{
	Add(Meshes.Cylinder, M, FTransform(Rotation, Centre * UU, FVector(Radius * 2, Radius * 2, Length))); // 1 m across and tall
}

void FKit::Cone(UMaterialInterface *M, const FVector &Centre, double Radius, double Length, const FRotator &Rotation)
{
	Add(Meshes.Cone, M, FTransform(Rotation, Centre * UU, FVector(Radius * 2, Radius * 2, Length)));
}

void FKit::Ball(UMaterialInterface *M, const FVector &Centre, double Radius)
{
	Add(Meshes.Sphere, M, FTransform(FRotator::ZeroRotator, Centre * UU, FVector(Radius * 2)));
}

void FKit::Mesh(UStaticMesh *Shape, UMaterialInterface *M, const FVector &Centre, const FVector &Size, const FRotator &Rotation)
{
	if (Shape)
		Add(Shape, M, FTransform(Rotation, Centre * UU, Size));
}
void FKit::BeamBetween(UMaterialInterface *M, const FVector &A, const FVector &B, double Width)
{
	const FVector D = B - A;
	Mesh(Meshes.Beam ? Meshes.Beam : Meshes.Cube, M, (A + B) * 0.5, FVector(Width, Width, D.Length()),
		 FRotationMatrix::MakeFromZ(D).Rotator());
}
void FKit::PipeBetween(UMaterialInterface *M, const FVector &A, const FVector &B, double Radius)
{
	const FVector D = B - A;
	Cyl(M, (A + B) * 0.5, Radius, D.Length(), FRotationMatrix::MakeFromZ(D).Rotator());
}
void FKit::Rail(UMaterialInterface *M, const FVector &A, const FVector &B)
{
	const int32 Count = FMath::Max(1, FMath::CeilToInt(FVector::Dist(A, B) / 2.0));
	for (int32 I = 0; I <= Count; ++I)
	{
		const FVector P = FMath::Lerp(A, B, double(I) / Count);
		PipeBetween(M, P, P + FVector(0, 0, 1.1), .035);
	}
	PipeBetween(M, A + FVector(0, 0, 1.1), B + FVector(0, 0, 1.1), .035);
	PipeBetween(M, A + FVector(0, 0, .55), B + FVector(0, 0, .55), .025);
}
void FKit::ServiceDeck(UMaterialInterface *Floor, UMaterialInterface *Frame, const FVector &Centre, double Length, double Width)
{
	const int32 Tiles = FMath::CeilToInt(Length);
	for (int32 I = 0; I < Tiles; ++I)
		Mesh(Meshes.Grating ? Meshes.Grating : Meshes.Cube, Floor, Centre + FVector(-Length * .5 + (I + .5) * Length / Tiles, 0, 0),
			 FVector(Length / Tiles, Width, .12));
	for (double S : {-1., 1.})
	{
		BeamBetween(Frame, Centre + FVector(-Length * .5, S * Width * .5, -.13), Centre + FVector(Length * .5, S * Width * .5, -.13), .18);
		Rail(Frame, Centre + FVector(-Length * .5, S * Width * .5, .08), Centre + FVector(Length * .5, S * Width * .5, .08));
	}
}

void FKit::Greeble(UMaterialInterface *M, const FVector &FaceCentre, const FVector &Normal, const FVector &Across1, const FVector &Across2,
				   int32 Count, double MaxSize, FRandomStream &Rng)
{
	// Panels, boxes and vents standing a little proud of a face: the "readable mechanism" detail.
	const FRotator Frame =
		FRotationMatrix::MakeFromXZ(Normal, FMath::Abs(Normal.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).Rotator();
	for (int32 I = 0; I < Count; I++)
	{
		const FVector At = FaceCentre + Across1 * Rng.FRandRange(-1, 1) + Across2 * Rng.FRandRange(-1, 1);
		const double A = Rng.FRandRange(0.2, 1.0) * MaxSize, B = Rng.FRandRange(0.2, 1.0) * MaxSize,
					 D = Rng.FRandRange(0.05, 0.35) * MaxSize;
		// Size along the face's normal is the depth; the frame's X is the normal.
		Box(M, At + Normal.GetSafeNormal() * D * 0.5, FVector(D, A, B), Frame);
	}
}

void StandIns::Person(FKit &K, const FStandInPalette &P)
{
	for (int32 S = -1; S <= 1; S += 2)
	{
		K.Box(P.Suit, FVector(0, 0.1 * S, 0.43), FVector(0.17, 0.16, 0.86));
		K.Box(P.Suit, FVector(0.04, 0.29 * S, 1.12), FVector(0.12, 0.12, 0.6), FRotator(0, 0, 8 * S));
	}
	K.Box(P.Suit, FVector(0, 0, 1.18), FVector(0.3, 0.46, 0.62));
	K.Box(P.SteelDark, FVector(-0.25, 0, 1.22), FVector(0.22, 0.38, 0.48)); // life-support pack
	K.Ball(P.Helmet, FVector(0, 0, 1.63), 0.16);
	K.Box(P.Visor, FVector(0.12, 0, 1.64), FVector(0.07, 0.2, 0.09));
}

void StandIns::Rover(FKit &K, const FStandInPalette &P)
{
	// A six-wheeled survey rover with a sensor mast and headlights (board image 16).
	K.Box(P.Paint, FVector(0, 0, 0.56), FVector(1.3, 0.8, 0.32));
	K.Box(P.SteelDark, FVector(-0.1, 0, 0.86), FVector(0.85, 0.7, 0.28));
	for (int32 I = -1; I <= 1; I++)
		for (int32 S = -1; S <= 1; S += 2)
		{
			K.Cyl(P.Rubber, FVector(0.45 * I, 0.48 * S, 0.25), 0.25, 0.17, FRotator(0, 0, 90));
			K.Box(P.Steel, FVector(0.45 * I, 0.4 * S, 0.42), FVector(0.08, 0.1, 0.3));
		}
	K.Cyl(P.Steel, FVector(0.3, 0, 1.25), 0.035, 0.5);
	K.Cyl(P.SteelDark, FVector(0.3, 0, 1.53), 0.09, 0.09);
	K.Cyl(P.Steel, FVector(-0.45, -0.25, 1.35), 0.01, 0.7);
	for (int32 S = -1; S <= 1; S += 2)
		K.Box(P.Lamp, FVector(0.66, 0.24 * S, 0.62), FVector(0.02, 0.12, 0.06));
	K.Box(P.PaintDark, FVector(-0.4, 0.15, 1.08), FVector(0.3, 0.3, 0.18));
	K.Box(P.Accent, FVector(0.651, 0, 0.5), FVector(0.01, 0.6, 0.05));
}

// Deliberate load-bearing members and repeated assemblies; no random facade greebles.
void StandIns::DrillChassis(FKit &K, const FStandInPalette &P)
{
	for (double Y : {-6.0, 6.0})
	{
		K.BeamBetween(P.SteelDark, FVector(-13, Y, 3.0), FVector(11, Y, 3.0), 1.0);
		for (double X : {-11.0, -6.0, -1.0, 4.0, 9.0})
		{
			K.Mesh(K.GetMeshes().Tire, P.Rubber, FVector(X, Y, 2.5), FVector(4.5, 1.4, 4.5));
			K.Mesh(K.GetMeshes().Wheel, P.Steel, FVector(X, Y * 1.115, 2.5), FVector(4.1, .65, 4.1));
			K.PipeBetween(P.Steel, FVector(X, Y, 3), FVector(X + 1, Y, 4.4), .16);
		}
		for (int32 I = 0; I < 21; ++I)
			for (double Z : {.22, 4.8})
				K.Mesh(K.GetMeshes().Tread, P.SteelDark, FVector(-11 + I, Y, Z), FVector(.96, 2.3, .36), FRotator(Z < 1 ? 180 : 0, 0, 0));
		for (double X : {-11.0, 9.0})
			for (int32 I = 0; I < 9; ++I)
			{
				const double A = (-90 + I * 22.5) * UE_DOUBLE_PI / 180;
				K.Mesh(K.GetMeshes().Tread, P.SteelDark,
					   FVector(X + (X < 0 ? -1 : 1) * 2.25 * FMath::Cos(A), Y, 2.5 + 2.25 * FMath::Sin(A)), FVector(.92, 2.3, .36),
					   FRotator((X < 0 ? -1 : 1) * (-I * 22.5 + 180), 0, 0));
			}
	}
	for (double X : {-11., -5., 1., 7.})
	{
		K.BeamBetween(P.SteelDark, FVector(X, -6, 4.4), FVector(X, 6, 4.4), .6);
		for (double S : {-1., 1.})
		{
			K.BeamBetween(P.Steel, FVector(X, S * 4.0, 4.5), FVector(X + 2.5, S * 4.0, 10), .3);
			K.BeamBetween(P.Steel, FVector(X + 2.5, S * 4.0, 4.5), FVector(X, S * 4.0, 10), .2);
		}
	}
	// Discrete generator skids, radiators and tanks leave the central mechanism visible.
	for (double X : {-10., -5., 0.})
	{
		K.Box(P.Paint, FVector(X, -2.5, 7.1), FVector(3.7, 3.4, 4.5));
		K.Box(P.SteelDark, FVector(X, -4.23, 7.4), FVector(2.9, .12, 2.6));
		for (int32 J = 0; J < 8; ++J)
			K.Box(P.Steel, FVector(X, -4.34, 6.35 + J * .28), FVector(2.8, .12, .08));
		K.Cyl(P.Steel, FVector(X, 2.1, 7.7), 1.25, 4.0, FRotator(90, 0, 0));
		for (double S : {-1., 1.})
			K.Cyl(P.PaintDark, FVector(X + S * 1.9, 2.1, 7.7), 1.34, .13, FRotator(90, 0, 0));
	}
	K.ServiceDeck(P.SteelDark, P.Steel, FVector(-2, -5, 5.6), 24, 1.5);
	K.ServiceDeck(P.SteelDark, P.Steel, FVector(-2, 5, 5.6), 24, 1.5);
	// A 2 m service door, a 1.1 m handrail, and normal-sized stair treads anchor scale.
	K.Box(P.PaintDark, FVector(-11, 0, 10.5), FVector(4.5, 5.4, 3.1));
	K.Box(P.Window, FVector(-8.72, 0, 10.8), FVector(.08, 4.5, 1.25));
	K.Box(P.SteelDark, FVector(-11, -2.73, 10), FVector(.9, .06, 2.05));
	for (int32 I = 0; I < 32; ++I)
		K.Box(P.Steel, FVector(-23 + I * .28, -5, .175 + I * .175), FVector(.29, 1.2, .12));
	K.PipeBetween(P.Steel, FVector(-23, -5.65, 1.2), FVector(-14.32, -5.65, 6.6), .035);
	for (double Y : {-1.8, 1.8})
	{
		K.Cyl(P.Rust, FVector(-5, Y, 12.4), .4, 7);
		K.Cyl(P.SteelDark, FVector(-5, Y, 16), .62, .25);
		K.Plume(FVector(-5, Y, 16.2), FKit::EPlume::Smoke, .6);
	}
	// Cutter thrust bridge, hydraulic rams and three parallel feed/cooling pipes.
	for (double Y : {-2.8, 2.8})
	{
		K.BeamBetween(P.SteelDark, FVector(-2, Y, 5.8), FVector(13, Y, 5.8), .65);
		K.PipeBetween(P.PaintDark, FVector(2, Y, 7.2), FVector(10, Y, 7.2), .32);
		K.PipeBetween(P.Steel, FVector(8, Y, 7.2), FVector(15, Y, 7.2), .17);
	}
	for (int32 I = 0; I < 3; ++I)
		K.PipeBetween(P.Rubber, FVector(-7, 3.8, 8 + I * .22), FVector(12, 3.8, 8 + I * .22), .075);
	K.Box(P.Accent, FVector(-1, -4.3, 9.2), FVector(18, .08, .18));
	for (double Y : {-4.6, 4.6})
		K.Box(P.Lamp, FVector(10, Y, 6.6), FVector(.14, .55, .16));
}
void StandIns::DrillHead(FKit &K, const FStandInPalette &P)
{
	K.Mesh(K.GetMeshes().Cutter, P.Steel, FVector(0, 0, 0), FVector(8, 8, 6), FRotator(90, 0, 0));
	K.Cyl(P.SteelDark, FVector(-2.8, 0, 0), 3.8, .45, FRotator(90, 0, 0));
	for (int32 I = 0; I < 20; ++I)
	{
		const double A = I * UE_DOUBLE_TWO_PI / 20;
		K.Cyl(P.PaintDark, FVector(-3.1, 3.35 * FMath::Cos(A), 3.35 * FMath::Sin(A)), .14, .23, FRotator(90, 0, 0));
	}
}
void StandIns::DrillCrawler(FKit &K, const FStandInPalette &P)
{
	DrillChassis(K, P);
	K.Mesh(K.GetMeshes().Cutter, P.Steel, FVector(18.5, 0, 5), FVector(8, 8, 6), FRotator(90, 0, 0));
}

void StandIns::WalkingFactory(FKit &K, const FStandInPalette &P)
{
	// A mobile factory on six legs, 40 m to the roof and 52 m to the top of its stack (board
	// image 8): a worn box of a body with rows of windows, plates, a smokestack and lamps under it.
	FRandomStream Rng(8);
	K.Box(P.PaintDark, FVector(0, 0, 26), FVector(34, 22, 16));
	K.Box(P.Rust, FVector(-4, 0, 35.2), FVector(22, 16, 2.4));
	K.Box(P.Concrete, FVector(8, -4, 37.5), FVector(8, 8, 3));
	K.Cyl(P.Rust, FVector(-8, 4, 44), 1.7, 18);
	K.Cyl(P.SteelDark, FVector(-8, 4, 53.2), 2.0, 0.6);
	K.Plume(FVector(-8, 4, 53.6), FKit::EPlume::Smoke, 3.2);
	K.Box(P.Accent, FVector(0, 0, 18.6), FVector(34.1, 22.1, 0.8));
	for (int32 S = -1; S <= 1; S += 2)
	{
		for (int32 Row = 0; Row < 2; Row++)
			for (int32 I = 0; I < 9; I++)
				K.Box(P.Window, FVector(-14 + I * 3.5, 11.02 * S, 24 + Row * 5), FVector(2.2, 0.08, 1.6));
		K.Greeble(P.Rust, FVector(0, 11 * S, 30.5), FVector(0, S, 0), FVector(15, 0, 0), FVector(0, 0, 1.5), 24, 2.4, Rng);
		K.Greeble(P.SteelDark, FVector(0, 11 * S, 20.5), FVector(0, S, 0), FVector(15, 0, 0), FVector(0, 0, 1.0), 20, 1.8, Rng);
	}
	K.Greeble(P.Steel, FVector(17, 0, 26), FVector(1, 0, 0), FVector(0, 9, 0), FVector(0, 0, 6), 22, 2.2, Rng);
	for (int32 I = 0; I < 8; I++)
		K.Box(P.Steel, FVector(-14 + I * 4, 10.8, 37.4), FVector(0.08, 0.08, 1.2));
	// Six legs, splayed: hip, thigh with a piston, shin, foot.
	for (int32 I = -1; I <= 1; I++)
		for (int32 S = -1; S <= 1; S += 2)
		{
			const double X = 12 * I;
			K.Box(P.SteelDark, FVector(X, 11.6 * S, 19.2), FVector(3.4, 3.4, 3.4));
			K.Box(P.Steel, FVector(X, 15.6 * S, 15.8), FVector(2.2, 2.2, 10.5), FRotator(0, 0, 40 * S));
			K.Cyl(P.Steel, FVector(X + 1.4, 14.6 * S, 14.6), 0.35, 8, FRotator(0, 0, 32 * S));
			K.Box(P.SteelDark, FVector(X, 19.6 * S, 6.6), FVector(1.8, 1.8, 12.6), FRotator(0, 0, -6 * S));
			K.Box(P.Rust, FVector(X, 20.3 * S, 0.45), FVector(4.2, 4.2, 0.9));
			K.Box(P.Lamp, FVector(X, 9 * S, 17.9), FVector(1.2, 0.4, 0.15));
		}
}

void StandIns::Megastructure(FKit &K, const FStandInPalette &P)
{
	// A brutalist industrial mass, 1.6 km long and 340 m tall (board images 21-26): few large
	// planes, rows of openings, vertical fins, one orange accent band, small lights for scale.
	FRandomStream Rng(21);
	K.Box(P.Concrete, FVector(0, 0, 150), FVector(420, 1600, 300));
	K.Box(P.ConcreteDark, FVector(40, -250, 330), FVector(300, 900, 80));
	K.Box(P.Concrete, FVector(-30, 520, 360), FVector(260, 260, 140));
	K.Box(P.ConcreteDark, FVector(-260, -500, 250), FVector(100, 380, 60)); // a cantilevered gallery
	const double Face = -210;
	for (int32 Row = 0; Row < 6; Row++)
		for (int32 I = 0; I < 40; I++)
		{
			K.Box(P.SteelDark, FVector(Face - 1, -780 + I * 40, 52 + Row * 30), FVector(3, 27, 12));
			for (int32 Floor = 0; Floor < 3; ++Floor)
				for (int32 Win = 0; Win < 8; ++Win)
					K.Box((Win + I + Row) % 5 == 0 ? P.Lamp : P.Window,
						  FVector(Face - 2.6, -791 + I * 40 + Win * 3.1, 48 + Row * 30 + Floor * 3.6), FVector(.08, 1.7, 1.6));
		}
	for (int32 I = 0; I < 17; I++)
		K.Box(P.ConcreteDark, FVector(Face - 12, -800 + I * 100, 150), FVector(24, 9, 300));
	K.Box(P.Accent, FVector(Face - 2, 0, 232), FVector(4, 1600, 14));
	K.Box(P.Accent, FVector(Face - 2.5, 560, 300), FVector(4, 90, 64));
	K.Box(P.Concrete, FVector(Face - 3, 560, 300), FVector(4, 50, 24));
	for (int32 I = 0; I < 48; I++)
		K.Box(P.Lamp, FVector(Face - 4.5, -780 + I * 33, 241), FVector(1, 6, 3));
	for (int32 I = 0; I < 6; I++)
		K.Cyl(P.Steel, FVector(Rng.FRandRange(-150, 150), Rng.FRandRange(-700, 700), 320), 1.2, 45);
	K.Greeble(P.ConcreteDark, FVector(0, 0, 300), FVector(0, 0, 1), FVector(180, 0, 0), FVector(0, 760, 0), 60, 40, Rng);
}
