#include "Player/SculptTool.h"
#include "Player/AstronautPawn.h"
#include "Player/PlayerKeys.h"
#include "Player/SculptBrush.h"
#include "Game/StellarWorld.h"
#include "Terrain/PlanetTerrainActor.h"
#include "ProceduralMeshComponent.h"

UAstronautSculptTool::UAstronautSculptTool()
{
	PrimaryComponentTick.bCanEverTick = false; // driven by the pawn, in its order
}

AAstronautPawn *UAstronautSculptTool::Pawn() const
{
	return CastChecked<AAstronautPawn>(GetOwner());
}

double UAstronautSculptTool::Pace() const
{
	return SculptBrush::Pace(PaceSetting, Pawn()->Suit.bGodMode);
}

double UAstronautSculptTool::Radius() const
{
	return SculptBrush::Radius(RadiusSetting, Pawn()->Suit.bGodMode);
}

void UAstronautSculptTool::Scroll(int32 Wheel, bool bShift)
{
	const bool bGod = Pawn()->Suit.bGodMode;
	if (bShift)
		RadiusSetting = SculptBrush::ScrollRadius(RadiusSetting, Wheel, bGod);
	else
		PaceSetting = SculptBrush::ScrollPace(PaceSetting, Wheel, bGod);
}

void UAstronautSculptTool::Idle()
{
	HideCursor();
	Status.Reset();
}

void UAstronautSculptTool::Update(const FPlayerKeys &Keys, const FVector3d &Hit, bool bHit, double Dt)
{
	AAstronautPawn *P = Pawn();
	APlanetTerrainActor *Terrain = P->Terrain;
	const FPlanetTerrain &T = Terrain->GetTerrain();
	const FTerrainEdits *Edits = Terrain->GetEdits();

	const bool bGod = P->Suit.bGodMode;
	const double Reach = bGod ? SculptBrush::GodReach : SculptBrush::Reach;
	const double BrushRadius = Radius();
	bAimed = bHit;
	if (!bAimed)
	{
		bInReach = false;
		DigWork = 0;
		HideCursor();
		Status = TEXT("no ground in reach");
		return;
	}
	bInReach = FVector3d::Dist(P->State.Position, Hit) <= Reach + BrushRadius;

	// A footprint-scale surface frame, smoothed, so the brush does not snap to every facet.
	const FVector3d N = T.Normal(Hit, Edits, FMath::Max(0.3, BrushRadius * 0.4));
	BrushNormal = BrushNormal.Dot(N) < 0.5 ? N : PlayerOrientation::SmoothUp(BrushNormal, N, 12.0, Dt);
	AimRock = T.RockAt(Hit - BrushNormal * 0.3, Edits);

	FVector3d Center = Hit;
	SculptBrush::ProjectSurface([Terrain](const FVector3d &At) { return Terrain->Density(At); }, Hit, BrushNormal, BrushRadius * 0.6, Center);

	// Input is held while automated, while a load is pending, and on the click that captured the mouse.
	const bool bLive = !P->bAutomated && !P->IsLoading() && !P->bToolClickConsumed && !Keys.CursorShown();
	const bool bCtrl = !P->bAutomated && Keys.Ctrl();
	const bool bDig = bLive && Keys.Down(EKeys::RightMouseButton);
	const bool bBuild = bLive && !bDig && Keys.Down(EKeys::LeftMouseButton);
	const bool bGrade = bDig && bCtrl && P->State.bGrounded;
	if (bGrade && !bGrading)
		GradePoint = Center; // the pad's height is where the grading started
	bGrading = bGrade;

	if ((bDig || bBuild) && bInReach)
	{
		DigWork = SculptBrush::Charge(DigWork, Dt, Pace(), 1);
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
				Op = FEditOp::Flatten(OnPlane, Up, P->Heading, BrushRadius, BrushRadius, FMath::Max(1.5, BrushRadius * 0.8), 0, BrushRadius * 0.35);
			}
			else
			{
				const double Depth = SculptBrush::Depth(BrushRadius, bDig ? AimRock.Hardness : 1.0, bGod);
				Op = FEditOp::Sculpt(Center, -BrushNormal, BrushRadius, bDig ? Depth : -Depth);
			}
			if (P->SubmitEdit(Op, bDig))
				DigWork -= 1.0;
			else if (!P->Suit.bGodMode && P->Suit.Power < FSuit::PowerPerBite)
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
	DrawCursor(Center, BrushNormal, BrushRadius, Progress(), bInReach);
}

void UAstronautSculptTool::DrawCursor(const FVector3d &Center, const FVector3d &Normal, double BrushRadius, double Charge, bool bReady)
{
	AAstronautPawn *P = Pawn();
	APlanetTerrainActor *Terrain = P->Terrain;
	UProceduralMeshComponent *Cursor = P->Cursor;
	const double Width = FMath::Max(0.025, FVector3d::Dist(P->EyePosition(), Center) * 0.0035);
	const uint32 Version = Terrain->GetEdits()->GetVersion();
	const FColor Color = bGrading ? FColor(240, 200, 80) : bReady ? FColor(80, 180, 255) : FColor(200, 60, 50);
	const bool bGeometry = CursorRadius != BrushRadius || CursorVersion != Version || FVector3d::DistSquared(CursorCenter, Center) > 0.0004 ||
						   CursorNormal.Dot(Normal) < 0.9999 || FMath::Abs(CursorWidth - Width) > FMath::Max(0.002, Width * 0.1);
	const bool bColor = CursorColor != Color;
	const int32 Segments = FMath::Clamp(FMath::RoundToInt(Charge * 32), 0, 32);
	if (bGeometry)
	{
		const FVector3d T1 = Normal.Cross(FMath::Abs(Normal.Z) < 0.9 ? FVector3d(0, 0, 1) : FVector3d(1, 0, 0)).GetSafeNormal();
		const FVector3d T2 = Normal.Cross(T1);
		const FVector Origin = Terrain->PlanetToWorld(Center);
		for (int32 Ring = 0; Ring < 2; ++Ring)
		{
			const int32 N = Ring == 0 ? 64 : 32;
			const double R = BrushRadius * (Ring == 0 ? 1.0 : 0.35);
			CursorVerts[Ring].Reset();
			CursorNormals[Ring].Reset();
			CursorTriangles[Ring].Reset();
			CursorColors[Ring].Reset();
			for (int32 I = 0; I <= N; ++I)
			{
				const double A = 2 * UE_DOUBLE_PI * I / N;
				const FVector3d Dir = T1 * FMath::Cos(A) + T2 * FMath::Sin(A);
				FVector3d Point = Center + Dir * R, Q;
				if (SculptBrush::ProjectSurface([Terrain](const FVector3d &At) { return Terrain->Density(At); }, Point, Normal, FMath::Max(0.5, R * 0.6), Q))
					Point = Q;
				Point += Normal * 0.04;
				for (int32 Side = 0; Side < 2; ++Side)
				{
					CursorVerts[Ring].Add(Terrain->PlanetToWorld(Point + Dir * (Side == 0 ? -Width : Width)) - Origin);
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
		CursorRadius = BrushRadius;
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
			Cursor->SetMaterial(1, P->Planet->CursorMaterial());
		}
	}
	CursorSegments = Segments;
	CursorColor = Color;
	Cursor->SetMaterial(0, P->Planet->CursorMaterial());
	Cursor->SetVisibility(true);
}

void UAstronautSculptTool::HideCursor()
{
	Pawn()->Cursor->SetVisibility(false);
}
