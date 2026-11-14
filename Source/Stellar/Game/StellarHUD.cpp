#include "Game/StellarHUD.h"
#include "Player/AstronautPawn.h"
#include "Game/StellarWorld.h"
#include "Game/ExcavationFrontier.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Terrain/PlanetTerrainActor.h"

#include "Terrain/RockScatter.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMemory.h"

namespace
{
	FString Distance(double Metres)
	{
		return FMath::Abs(Metres) >= 1000 ? FString::Printf(TEXT("%.1f km"), Metres / 1000) : FString::Printf(TEXT("%.1f m"), Metres);
	}

	/** Where the pockets panel (and, in the planning view, the site stock below it) ends: drawn at
	 * the top right from y = 16, one 16 px line per entry plus a header. */
	float PocketsPanelBottom(const AAstronautPawn* P, const AStellarWorld* W, EViewMode Mode)
	{
		float Bottom = 16.f + 16.f * (1 + P->GetInventory().Contents().Num());
		if (Mode == EViewMode::Planning && W != nullptr)
			Bottom += 8.f + 16.f * (1 + W->GetStructures()->SiteStock().Contents().Num());
		return Bottom;
	}
}

void AStellarHUD::Line(const FString& Text, float X, float& Y, const FLinearColor& Color, float Scale)
{
	UFont* Font = GEngine->GetSmallFont();
	// A dark offset copy keeps text readable over bright sky and pale rock.
	Canvas->SetDrawColor(FColor(0, 0, 0, 180));
	Canvas->DrawText(Font, Text, X + 1, Y + 1, Scale, Scale);
	Canvas->SetDrawColor(Color.ToFColor(true));
	Canvas->DrawText(Font, Text, X, Y, Scale, Scale);
	Y += 16.f * Scale;
}

void AStellarHUD::DrawHUD()
{
	Super::DrawHUD();
	const AAstronautPawn* P = Cast<AAstronautPawn>(GetOwningPawn());
	if (P == nullptr || Canvas == nullptr)
		return;
	const APlanetTerrainActor* T = P->GetTerrain();
	const AStellarWorld* W = P->GetPlanet();

	const float Wd = Canvas->ClipX, H = Canvas->ClipY;
	const float Cx = Wd * 0.5f, Cy = H * 0.5f;
	const EViewMode Mode = P->GetViewMode();

	// Crosshair (not in the planning view, which has a mouse cursor).
	if (Mode != EViewMode::Planning)
	{
		const FLinearColor Cross = P->IsBrushInReach() ? FLinearColor(0.5f, 0.8f, 1.f) : FLinearColor(1.f, 1.f, 1.f, 0.6f);
		DrawLine(Cx - 8, Cy, Cx - 3, Cy, Cross, 1.5f);
		DrawLine(Cx + 3, Cy, Cx + 8, Cy, Cross, 1.5f);
		DrawLine(Cx, Cy - 8, Cx, Cy - 3, Cross, 1.5f);
		DrawLine(Cx, Cy + 3, Cx, Cy + 8, Cross, 1.5f);
	}

	// Status, top left.
	float Y = 16;
	const FCharacterState& S = P->GetMotionState();
	const FString ModeText = Mode == EViewMode::Planning ? TEXT("PLANNING") : Mode == EViewMode::FreeCam ? TEXT("FREE CAMERA")
		: P->IsFlying() ? TEXT("JETPACK") : S.bGrounded ? TEXT("WALKING") : TEXT("AIRBORNE");
	Line(FString::Printf(TEXT("%s   %s %s   speed %.1f m/s%s"), *ModeText, Mode == EViewMode::Planning ? TEXT("view") : TEXT("altitude"),
		*Distance(P->AltitudeAboveGround()), Mode == EViewMode::FreeCam ? P->FreeCamSpeed() : P->GroundSpeed(),
		P->IsLampOn() ? TEXT("   LAMP") : TEXT("")), 16, Y);
	Line(FString::Printf(TEXT("%s from the start site"), *Distance(P->DistanceFromSite())), 16, Y, FLinearColor(0.8f, 0.8f, 0.8f));
	const FSuit& Suit = P->GetSuit();
	Line(Suit.bGodMode ? FString(TEXT("SUIT  GOD MODE")) : FString::Printf(TEXT("SUIT  %.0f%%"), Suit.Power), 16, Y,
		Suit.bGodMode ? FLinearColor(1.f, 0.85f, 0.3f) : Suit.Power < 15 ? FLinearColor(1.f, 0.4f, 0.3f) : FLinearColor(0.7f, 1.f, 0.7f));

	if (W && W->GetFrontier() && W->GetFrontier()->GetState().bPresent &&
		(Mode == EViewMode::Planning || FVector3d::Dist(P->EyePosition(), W->GetFrontier()->At(0,0,0)) < 350))
	{
		const auto* F = W->GetFrontier(); const auto& Cut = F->GetState();
		Y += 10;
		Line(TEXT("EXCAVATION FRONTIER"),16,Y,FLinearColor(.8f,.72f,.5f));
		Line(FString::Printf(TEXT("%s   %.1f / %.0f m   [K] run / pause"),*F->Status(),Cut.Advance,Cut.PlanMetres),16,Y);
		Line(FString::Printf(TEXT("Loading buffer %d / %d   %.0f m3 excavated"),Cut.Buffer.Total(),Cut.BufferCapacity,Cut.RemovedVolume),16,Y,FLinearColor(.65f,.78f,.8f));
	}
	// Bottom centre: the build panel, or the brush.
	float By = H - (P->IsBuildMode() ? 90.f : 74.f);
	if (P->IsBuildMode() && Mode != EViewMode::FreeCam)
	{
		const FPlacementCheck& C = P->GetPlacement();
		Line(P->IsSnapping() ? TEXT("SNAP ON: pads 8 m, other structures 1 m, rotation 15 deg") : TEXT("SNAP OFF: free placement"), Cx - 170, By,
			 FLinearColor(0.7f, 0.8f, 0.7f));
		Line(FString::Printf(TEXT("BUILD  %s   (1 pad  2 depot  3 beacon  4 refinery  5 road  6 hauler,  R / wheel rotate)"),
			P->IsRoadMode() ? TEXT("Road") : P->IsHaulerMode() ? TEXT("Hauler") : FStructureSet::NameOf(P->GetBuildType())), Cx - 170, By,
			FLinearColor(0.95f, 0.8f, 0.4f));
		Line(P->HasPlacementTarget() ? (C.bValid ? TEXT("LMB place - ") : TEXT("blocked - ")) + C.Reason : FString(TEXT("aim at the ground")),
			Cx - 170, By, C.bValid ? FLinearColor(0.6f, 1.f, 0.6f) : FLinearColor(1.f, 0.5f, 0.35f));
		Line(TEXT("RMB / X remove   B toggle snapping   T leave build mode"), Cx - 170, By, FLinearColor(0.6f, 0.6f, 0.6f));
	}
	else if (Mode == EViewMode::Walk)
	{
		const double Pace = P->BrushPace();
		const FString PaceText = Pace >= 1000 ? FString::Printf(TEXT("%.1e"), Pace) : FString::SanitizeFloat(FMath::RoundToDouble(Pace * 100) / 100);
		Line(FString::Printf(TEXT("SCULPT  %s %s%s  R%.2f m"), *PaceText, Pace == 1 ? TEXT("bite/s") : TEXT("bites/s"),
			!Suit.bGodMode && Pace >= 1 ? TEXT(" MAX") : TEXT(""), P->BrushRadius()), Cx - 150, By, FLinearColor(0.6f, 0.85f, 1.f));
		Line(P->ToolStatus(), Cx - 150, By, FLinearColor(0.85f, 0.85f, 0.85f));
		Line(TEXT("RMB sculpt  Ctrl+RMB grade  LMB build  wheel pace  Shift+wheel size"), Cx - 150, By, FLinearColor(0.6f, 0.6f, 0.6f));
	}
	else if (Mode == EViewMode::Planning)
		Line(TEXT("WASD pan  Q/E or middle-drag turn  wheel zoom  LMB select  T build  O / Esc back"), Cx - 210, By, FLinearColor(0.7f, 0.7f, 0.7f));

	// Inspect, beside the cursor (planning) or under the crosshair (building).
	if (P->GetInspect().Num() > 0)
	{
		float Mx = Cx + 24, My = Cy + 18;
		if (Mode == EViewMode::Planning)
			if (APlayerController* PC = GetOwningPlayerController())
			{
				float X = 0, Yp = 0;
				if (PC->GetMousePosition(X, Yp))
				{
					Mx = X + 22;
					My = Yp + 12;
				}
			}
		// Keep the block on screen and clear of the pockets panel (top right), which it overlapped
		// when the cursor was near that corner.
		float BlockW = 0;
		for (const FString& Text : P->GetInspect())
		{
			float Tw = 0, Th = 0;
			Canvas->StrLen(GEngine->GetSmallFont(), Text, Tw, Th);
			BlockW = FMath::Max(BlockW, Tw);
		}
		const float BlockH = 16.f * P->GetInspect().Num();
		Mx = FMath::Clamp(Mx, 16.f, FMath::Max(16.f, Wd - BlockW - 16.f));
		My = FMath::Clamp(My, 16.f, FMath::Max(16.f, H - BlockH - 16.f));
		const float PanelX = Wd - 200.f - 8.f, PanelBottom = PocketsPanelBottom(P, W, Mode);
		if (Mx + BlockW > PanelX && My < PanelBottom)
		{
			if (PanelX - BlockW - 8.f >= 16.f)
				Mx = PanelX - BlockW - 8.f;
			else
				My = PanelBottom + 8.f;
		}
		for (int32 I = 0; I < P->GetInspect().Num(); I++)
			Line(P->GetInspect()[I], Mx, My, I == 0 ? FLinearColor(1.f, 1.f, 1.f) : FLinearColor(0.8f, 0.85f, 0.9f));
	}
	// Survey markers stay visible through terrain and show surface distance. Hide the far side of the planet.
	if (W != nullptr && T != nullptr)
	{
		const FVector3d Eye = P->EyePosition();
		const double R = T->RadiusMeters;
		for (const FStructure& Beacon : W->GetStructures()->GetSet().All())
		{
			if (Beacon.Type != EStructureType::Beacon)
				continue;
			const double Angle = FMath::Acos(FMath::Clamp(Eye.GetSafeNormal().Dot(Beacon.Position.GetSafeNormal()), -1.0, 1.0));
			if (Angle > 0.25)
				continue;
			const FVector Target = T->PlanetToWorld(Beacon.Position + Beacon.Up * 7.0);
			FVector2D Screen;
			if (GetOwningPlayerController()->ProjectWorldLocationToScreen(Target, Screen) && Screen.X > 20 && Screen.X < Wd - 180 && Screen.Y > 20 &&
				Screen.Y < H - 150)
			{
				float MarkerY = float(Screen.Y);
				DrawRect(FLinearColor(1.f, 0.8f, 0.2f), float(Screen.X) - 3, MarkerY - 8, 6, 6);
				Line(Beacon.Name + TEXT("  ") + Distance(Angle * R), float(Screen.X), MarkerY, FLinearColor(1.f, 0.85f, 0.35f));
			}
		}
	}
	if (P->GetSelected() != 0 && W != nullptr)
		if (const FStructure* Sel = W->GetStructures()->GetSet().Find(P->GetSelected()))
		{
			float Sy = 70;
			if (Sel->Type == EStructureType::Beacon)
				Line(Sel->Name + TEXT("  N rename"), 16, Sy, FLinearColor(1.f, 0.85f, 0.35f));
			Line(FString::Printf(TEXT("SELECTED  %s #%u"), FStructureSet::NameOf(Sel->Type), Sel->Id), 16, Sy, FLinearColor(0.5f, 0.8f, 1.f));
			Line(FString::Printf(TEXT("body %d, planet frame (%.1f, %.1f, %.1f) km"), Sel->BodyId, Sel->Position.X / 1000, Sel->Position.Y / 1000,
				Sel->Position.Z / 1000), 16, Sy, FLinearColor(0.75f, 0.8f, 0.85f));
		}

	if (P->IsSaveLoadPending())
 {
  float SaveY=76;
  Line(TEXT("Saving / loading..."),Wd-220,SaveY,FLinearColor(1.f,.85f,.4f));
 }
 // Pockets, top right.
	float Iy = 16;
	const FInventory& Inv = P->GetInventory();
	Line(FString::Printf(TEXT("POCKETS %d / %d"), Inv.Total(), Inv.Capacity), Wd - 200, Iy);
	for (const TPair<EItemType, int32>& Pair : Inv.Contents())
		Line(FString::Printf(TEXT("%4d  %s"), Pair.Value, Items::NameOf(Pair.Key)), Wd - 200, Iy, FLinearColor(0.85f, 0.85f, 0.85f));

	// The planning view sees the whole site's stock. It is visibility only: machines take nothing
	// from it, every item still has to reach a machine's input port.
	if (Mode == EViewMode::Planning && W != nullptr)
	{
		// Depots, machines and haulers' cargo (milestone 1 item 10).
		const FInventory Stock = W->GetStructures()->SiteStock();
		Iy += 8;
		Line(FString::Printf(TEXT("SITE STOCK %d  (view only)"), Stock.Total()), Wd - 200, Iy, FLinearColor(0.95f, 0.8f, 0.4f));
		for (const TPair<EItemType, int32>& Pair : Stock.Contents())
			Line(FString::Printf(TEXT("%4d  %s"), Pair.Value, Items::NameOf(Pair.Key)), Wd - 200, Iy, FLinearColor(0.85f, 0.8f, 0.7f));
	}

	// ---- haulers (milestone 1 item 10): each loop's state in the planning view, bottom right ----
	if (Mode == EViewMode::Planning && W != nullptr && W->GetStructures()->GetHaulers().All().Num() > 0)
	{
		const AStructuresActor* St = W->GetStructures();
		TArray<FString> Lines;
		// Milestone 2: a deadlock alert above the loops.
		for (const TArray<uint32>& Loop : St->GetHaulers().GetDeadlocks())
		{
			FString Ids;
			for (const uint32 Id : Loop)
				Ids += FString::Printf(TEXT("%s#%u"), Ids.IsEmpty() ? TEXT("") : TEXT(", "), Id);
			Lines.Add(FString::Printf(TEXT("DEADLOCK: haulers %s wait on each other"), *Ids));
		}
		for (const FHauler& Hl : St->GetHaulers().All())
			Lines.Append(St->GetHaulers().Describe(Hl.Id, St->GetSet()));
		float Hy = H - 60.f - 16.f * Lines.Num();
		for (const FString& L : Lines)
		{
			const bool bStuck = L.StartsWith(TEXT("  no route")) || L.StartsWith(TEXT("  deadlocked")) || L.StartsWith(TEXT("  stuck")) ||
								L.StartsWith(TEXT("DEADLOCK"));
			const bool bWaiting = L.StartsWith(TEXT("  waiting")) || L.StartsWith(TEXT("  queued")) || L.StartsWith(TEXT("  following"));
			Line(L, Wd - 420, Hy, bStuck ? FLinearColor(1.f, 0.45f, 0.35f) : bWaiting ? FLinearColor(1.f, 0.75f, 0.35f) : FLinearColor(0.8f, 0.9f, 0.8f));
		}
	}

	// Toasts, above the bottom panel.
	float Ty = H - 110 - 16.f * P->GetToasts().Num();
	for (const FHudToast& Toast : P->GetToasts())
		Line(Toast.Text, Cx - 150, Ty, Toast.Color);

	// Frame times.
	const float Ms = GetWorld()->GetDeltaSeconds() * 1000.f;
	if (Frames.Num() < 600)
		Frames.Add(Ms);
	else
		Frames[FrameAt] = Ms;
	FrameAt = (FrameAt + 1) % 600;

	if (P->ShowPerf() && T != nullptr)
	{
		TArray<float> Sorted = Frames;
		Sorted.Sort();
		auto Pct = [&Sorted](float Q) { return Sorted.Num() > 0 ? Sorted[FMath::Min(Sorted.Num() - 1, int32(Sorted.Num() * Q))] : 0.f; };
		float Py = 110;
		const FLinearColor C(1.f, 1.f, 0.6f);
		const FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
		Line(FString::Printf(TEXT("frame %.1f ms   p50 %.1f  p95 %.1f  p99 %.1f"), Ms, Pct(0.5f), Pct(0.95f), Pct(0.99f)), 16, Py, C);
		Line(FString::Printf(TEXT("terrain %d nodes, %.2f M triangles, %d edited bricks (%.1f MB)"), T->NumNodes(), T->NumTriangles() / 1e6,
			T->GetEdits()->NumBricks(), T->GetEdits()->BrickBytes() / (1024.0 * 1024.0)), 16, Py, C);
		Line(FString::Printf(TEXT("last cut: select %.1f ms, meshed %d nodes in %.0f ms%s%s"), T->LastSelectMs(), T->LastMeshedNodes(),
			T->LastMeshMs(), T->IsJobRunning() ? TEXT("  [meshing]") : TEXT(""), T->bFreezeLod ? TEXT("  [LOD frozen]") : TEXT("")), 16, Py, C);
		if (W != nullptr && W->GetStructures() != nullptr && W->GetRocks() != nullptr)
		{
			Line(FString::Printf(TEXT("structures %d   scattered rocks %d in %d tiles"), W->GetStructures()->GetSet().All().Num(),
				W->GetRocks()->NumRocks(), W->GetRocks()->NumTiles()), 16, Py, C);
		}
		Line(FString::Printf(TEXT("memory %.0f MB used"), Mem.UsedPhysical / (1024.0 * 1024.0)), 16, Py, C);
	}

	if (P->ShowHints())
	{
		static const TCHAR* Hints[] = {
			TEXT("WASD walk, Shift sprint, Space jump (hold / press again in air: jetpack)"),
			TEXT("In flight: WASD view-relative, Space up, Ctrl down, Shift boost; release to brake"),
			TEXT("RMB sculpt, Ctrl+RMB grade, LMB build, wheel pace, Shift+wheel brush size"),
			TEXT("O planning view   T build mode   L helmet lamp"),
			TEXT("G god mode   F free camera / fast travel   Home back to the site"),
			TEXT("Ctrl+S save   Ctrl+L load   P performance   Ctrl+1 wireframe   Ctrl+2 freeze LOD"),
			TEXT("Esc release mouse   H hide hints"),
		};
		float Hy = H - 16.f * (UE_ARRAY_COUNT(Hints) + 1);
		for (const TCHAR* Hint : Hints)
			Line(Hint, 16, Hy, FLinearColor(0.75f, 0.75f, 0.75f));
	}
}
