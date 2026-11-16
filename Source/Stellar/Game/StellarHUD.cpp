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
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "HAL/PlatformMemory.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
	const FLinearColor Warm(.84f, .63f, .32f), Cool(.37f, .72f, .74f), Muted(.48f, .59f, .60f),
		Ink(.86f, .89f, .86f), Warning(1.f, .48f, .28f);

	FString Distance(double Metres)
	{
		return FMath::Abs(Metres) >= 1000 ? FString::Printf(TEXT("%.1f km"), Metres / 1000) : FString::Printf(TEXT("%.1f m"), Metres);
	}

	TArray<FStellarHudRow> InventoryRows(const FInventory& I)
	{
		TArray<EItemType> Types;
		I.Contents().GetKeys(Types);
		Types.Sort([](EItemType A, EItemType B) { return uint8(A) < uint8(B); });
		TArray<FStellarHudRow> Out;
		for (EItemType Item : Types)
			Out.Add({FString::Printf(TEXT("%4d   %s"), I.Count(Item), Items::NameOf(Item)), Ink});
		if (Out.IsEmpty()) Out.Add({TEXT("Empty"), Muted});
		return Out;
	}
}

void AStellarHUD::Label(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale)
{
	const float FontScale = UiScale * Scale * 1.1f;
	Canvas->SetDrawColor(FColor(0, 0, 0, 160));
	Canvas->DrawText(GEngine->GetSmallFont(), Text, X + 1, Y + 1, FontScale, FontScale);
	Canvas->SetDrawColor(Color.ToFColor(true));
	Canvas->DrawText(GEngine->GetSmallFont(), Text, X, Y, FontScale, FontScale);
}

TArray<FString> AStellarHUD::Wrap(const FString& Text, float Width, float Scale) const
{
	TArray<FString> Lines, Words;
	Text.ParseIntoArrayWS(Words);
	FString Line;
	auto Fits = [&](const FString& S)
	{
		float W = 0, H = 0;
		Canvas->StrLen(GEngine->GetSmallFont(), S, W, H);
		return W * UiScale * Scale * 1.1f <= Width;
	};
	for (const FString& Word : Words)
	{
		const FString Next = Line + Word;
		if (!Line.IsEmpty() && !Fits(Next)) { Lines.Add(Line.TrimEnd()); Line.Empty(); }
		if (Fits(Word)) { Line += Word + TEXT(" "); continue; }
		// Also split unbroken identifiers, rather than drawing outside a card.
		for (TCHAR Ch : Word)
		{
			if (!Line.IsEmpty() && !Fits(Line + FString::Chr(Ch))) { Lines.Add(Line); Line.Empty(); }
			Line.AppendChar(Ch);
		}
		Line += TEXT(" ");
	}
	if (!Line.IsEmpty()) Lines.Add(Line.TrimEnd());
	return Lines;
}

float AStellarHUD::Card(const FString& Title, float X, float Y, float Width, const TArray<FStellarHudRow>& Rows,
	const FLinearColor& Accent, int32 MaxLines)
{
	if (!CardLayouts.IsValidIndex(CardAt)) CardLayouts.AddDefaulted();
	auto& Layout = CardLayouts[CardAt++];
	bool Same = Layout.Width == Width && Layout.Scale == UiScale && Layout.MaxLines == MaxLines && Layout.Source.Num() == Rows.Num();
	for (int32 I = 0; Same && I < Rows.Num(); ++I)
		Same = Layout.Source[I].Text == Rows[I].Text && Layout.Source[I].Color == Rows[I].Color;
	if (!Same)
	{
		Layout.Source = Rows;
		Layout.Width = Width; Layout.Scale = UiScale; Layout.MaxLines = MaxLines;
		Layout.Lines.Reset();
		for (const auto& Row : Rows)
			for (const auto& Line : Wrap(Row.Text, Width - 28 * UiScale, 1.f))
				Layout.Lines.Add({Line, Row.Color});
		if (Layout.Lines.Num() > MaxLines)
		{
			const int32 Hidden = Layout.Lines.Num() - MaxLines + 1;
			Layout.Lines.SetNum(MaxLines);
			Layout.Lines.Last() = {FString::Printf(TEXT("+ %d additional lines"), Hidden), Muted};
		}
	}
	const auto& Lines = Layout.Lines;
	const float Height = (44 + 20 * Lines.Num()) * UiScale;
	DrawRect(FLinearColor(.012f, .022f, .026f, .86f), X, Y, Width, Height);
	DrawRect(FLinearColor(.23f, .32f, .33f, .5f), X, Y, Width, UiScale);
	DrawRect(Accent, X, Y, 2 * UiScale, 26 * UiScale);
	Label(Title, X + 14 * UiScale, Y + 10 * UiScale, Accent, .88f);
	float RowY = Y + 32 * UiScale;
	for (const auto& Row : Lines)
	{
		Label(Row.Text, X + 14 * UiScale, RowY, Row.Color);
		RowY += 20 * UiScale;
	}
	return Y + Height;
}

void AStellarHUD::Meter(float X, float Y, float Width, double Fraction, const FLinearColor& Color)
{
	DrawRect(FLinearColor(.16f, .23f, .24f, .85f), X, Y, Width, 3 * UiScale);
	DrawRect(Color, X, Y, Width * float(FMath::Clamp(Fraction, 0., 1.)), 3 * UiScale);
}

void AStellarHUD::RefreshPlanning(const AAstronautPawn* P, const AStellarWorld* W)
{
	const double Now = FPlatformTime::Seconds();
	if (Now < NextPlanningAt && CachedSelected == P->GetSelected()) return;
	NextPlanningAt = Now + .25;
	CachedSelected = P->GetSelected();
	const auto* St = W->GetStructures();
	const auto Stock = St->SiteStock();
	StockRows = {{FString::Printf(TEXT("%d items across the site"), Stock.Total()), Ink}};
	StockRows.Append(InventoryRows(Stock));
	StockRows.Add({TEXT("Local buffers + cargo; transport required"), Muted});
	SelectedRows.Reset();
	if (const auto* Sel = St->GetSet().Find(CachedSelected))
	{
		SelectedRows.Add({FString::Printf(TEXT("%s #%u"), FStructureSet::NameOf(Sel->Type), Sel->Id), Ink});
		if (Sel->Type == EStructureType::Beacon) SelectedRows.Add({Sel->Name + TEXT("   [N] rename"), Warm});
		for (const auto& Line : St->GetFactory().Describe(Sel->Id, St->GetSet())) SelectedRows.Add({Line, Ink});
	}

	TArray<const FHauler*> Visible;
	int32 Loaded = 0, Blocked = 0;
	for (const auto& H : St->GetHaulers().All())
	{
		Visible.Add(&H);
		Loaded += H.Cargo.Total() > 0;
		Blocked += !H.Blocked.IsEmpty();
	}
	// Problems remain visible even when the fleet grows beyond the sidebar.
	Visible.Sort([](const FHauler& A, const FHauler& B)
	{
		if (A.Blocked.IsEmpty() != B.Blocked.IsEmpty()) return !A.Blocked.IsEmpty();
		return A.Id < B.Id;
	});
	FleetRows = {{FString::Printf(TEXT("%d vehicles / %d loaded / %d waiting"), Visible.Num(), Loaded, Blocked), Ink}};
	const int32 Deadlocks = St->GetHaulers().GetDeadlocks().Num();
	if (Deadlocks) FleetRows.Add({FString::Printf(TEXT("DEADLOCK: %d traffic loops"), Deadlocks), Warning});
	for (int32 I = 0; I < FMath::Min(4, Visible.Num()); ++I)
	{
		const auto& H = *Visible[I];
		const TCHAR* Task = H.Task == EHaulerTask::Loading ? TEXT("loading") : H.Task == EHaulerTask::Unloading ? TEXT("unloading") :
			H.Task == EHaulerTask::ToSource ? TEXT("to load") : TEXT("to unload");
		FleetRows.Add({FString::Printf(TEXT("#%u  %s  %d/%d"), H.Id, Task, H.Cargo.Total(), H.Cargo.Capacity),
			H.Blocked.IsEmpty() ? Cool : Warm});
		if (!H.Blocked.IsEmpty()) FleetRows.Add({H.Blocked, Warm});
	}
	if (Visible.Num() > 4) FleetRows.Add({FString::Printf(TEXT("+ %d vehicles; inspect for details"), Visible.Num() - 4), Muted});
	if (Visible.IsEmpty()) FleetRows.Add({TEXT("No cargo bots assigned"), Muted});
}

void AStellarHUD::DrawCutPreview(const AAstronautPawn* P)
{
	const auto* Tool = P->GetCutTool();
	const auto* F = P->GetPlanet()->GetFrontier();
	const auto* T = P->GetTerrain();
	if (!Tool->IsEditing() || !F || !T) return;
	FString Why;
	const FLinearColor Color = Tool->Check(Why) ? Cool : Warning;
	const double Start = 24 + F->GetState().Advance, End = 24 + Tool->GetDraft().EndMetres, R = FExcavationState::CutRadius;
	auto Line = [&](const FVector3d& A, const FVector3d& B, float Width = 1.f)
	{
		FVector2D U,V;
		if (GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(A),U) &&
			GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(B),V))
		{
			DrawLine(U.X,U.Y,V.X,V.Y,FLinearColor(.005f,.015f,.02f,.8f),Width+2);
			DrawLine(U.X,U.Y,V.X,V.Y,Color,Width);
		}
	};
	// Swept radius-4 sphere: cylinder plus hemispherical endcaps, matching the terrain cutter.
	for (int32 I=0; I<24; ++I)
	{
		const double A=2*UE_DOUBLE_PI*I/24, B=2*UE_DOUBLE_PI*(I+1)/24;
		for (double X : {Start,End}) Line(F->At(X,R*FMath::Cos(A),5+R*FMath::Sin(A)),F->At(X,R*FMath::Cos(B),5+R*FMath::Sin(B)));
		if (I%6==0) Line(F->At(Start,R*FMath::Cos(A),5+R*FMath::Sin(A)),F->At(End,R*FMath::Cos(A),5+R*FMath::Sin(A)),1.5f);
	}
	for (int32 Plane=0; Plane<2; ++Plane)
		for (int32 Side : {-1,1})
			for (int32 I=0; I<12; ++I)
			{
				const double A=-UE_DOUBLE_PI/2+UE_DOUBLE_PI*I/12, B=A+UE_DOUBLE_PI/12;
				auto Point = [&](double V) { return F->At((Side<0?Start:End)+Side*R*FMath::Cos(V),Plane==0?R*FMath::Sin(V):0,5+(Plane==1?R*FMath::Sin(V):0)); };
				Line(Point(A),Point(B));
			}
	Line(F->At(Start,0,5),F->At(End,0,5),2);
	// A separate feed dimension stays readable even when a short cut looks almost spherical.
	Line(F->At(Start,-6,5),F->At(End,-6,5),2);
	for (double X : {Start,End}) Line(F->At(X,-6,4.4),F->At(X,-6,5.6),2);
	FVector2D EndScreen;
	if (GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(F->At(End,0,9.8)),EndScreen))
		Label(FString::Printf(TEXT("END / %.1f m FEED"),Tool->GetDraft().EndMetres),EndScreen.X+8,EndScreen.Y,Color,.9f);
}

void AStellarHUD::DrawSpanPreview(const AAstronautPawn* P)
{
	const auto* B=P->FindComponentByClass<UAstronautBuildTool>();if(!B||!B->bRoadStarted||!P->HasPlacementTarget())return;
	const auto& R=B->RoadPlacement.Road;const auto* T=P->GetTerrain();const auto Color=B->Placement.bValid?Cool:Warning;
	auto Line=[&](const FVector3d& A,const FVector3d& C,const FLinearColor& InkColor,float Width=2.f)
	{
		FVector2D U,V;if(!GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(A),U)||!GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(C),V))return;
		DrawLine(U.X,U.Y,V.X,V.Y,FLinearColor(.01f,.02f,.02f,.8f),Width+2);DrawLine(U.X,U.Y,V.X,V.Y,InkColor,Width);
	};
	const auto Side=R.Right()*R.Width*.5,Up=R.Up()*.1;
	for(double S:{-1.,1.})Line(R.Start+Side*S+Up,R.End+Side*S+Up,Color);
	Line(R.Start-Side+Up,R.Start+Side+Up,Color);Line(R.End-Side+Up,R.End+Side+Up,Color);
	for(const auto& End:{R.Start,R.End})for(int32 I=0;I<16;++I)
	{
		const double A=I*UE_DOUBLE_TWO_PI/16,C=(I+1)*UE_DOUBLE_TWO_PI/16;
		Line(End+Up+(R.Axis()*FMath::Cos(A)+R.Right()*FMath::Sin(A))*.5,End+Up+(R.Axis()*FMath::Cos(C)+R.Right()*FMath::Sin(C))*.5,Color);
	}
	for(auto Id:B->RoadPlacement.Splits)if(const auto* Old=P->GetPlanet()->GetStructures()->GetRoads().Find(Id))Line(Old->Start+Up,Old->End+Up,Warm,3.f);
}

void AStellarHUD::DrawFloorPreview(const AAstronautPawn* P)
{
	const auto* Build=P->FindComponentByClass<UAstronautBuildTool>();
	if(!Build||!Build->bFloorStarted||!P->HasPlacementTarget())return;
	const auto& F=Build->FloorPlacement.Floor;const auto* T=P->GetTerrain();
	const FLinearColor Color=Build->Placement.bValid?FLinearColor(.3f,.9f,.6f):FLinearColor(1.f,.3f,.2f);
	// Projected construction lines stay visible through ground that will be cut away.
	// At most 18 grid lines; no terrain traces or per-cell scene components.
	auto Line=[&](const FVector3d& A,const FVector3d& B,float Width,float Alpha)
	{
		FVector2D U,V;
		if(!GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(A+F.Up()*.1),U)||
		   !GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(B+F.Up()*.1),V))return;
		DrawLine(U.X,U.Y,V.X,V.Y,FLinearColor(.01f,.02f,.02f,.75f),Width+2);
		auto InkColor=Color;InkColor.A=Alpha;DrawLine(U.X,U.Y,V.X,V.Y,InkColor,Width);
	};
	for(int32 X=0;X<=F.CellsX;++X)
	{
		const auto C=F.Center+F.X()*(-F.HalfX()+X*6);
		const bool Edge=X==0||X==F.CellsX;
		Line(C-F.Y()*F.HalfY(),C+F.Y()*F.HalfY(),Edge?2.f:1.f,Edge?1.f:.45f);
	}
	for(int32 Y=0;Y<=F.CellsY;++Y)
	{
		const auto C=F.Center+F.Y()*(-F.HalfY()+Y*6);
		const bool Edge=Y==0||Y==F.CellsY;
		Line(C-F.X()*F.HalfX(),C+F.X()*F.HalfX(),Edge?2.f:1.f,Edge?1.f:.45f);
	}
}

void AStellarHUD::DrawNetworkOverlay(const AAstronautPawn* P)
{
	const auto* St=P->GetPlanet()->GetStructures();const auto* T=P->GetTerrain();
	int32 Budget=768;
	auto Line=[&](const FVector3d& A,const FVector3d& B,const FLinearColor& Color,float Width)
	{
		if(--Budget<0)return;
		FVector2D U,V;
		if(GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(A+A.GetSafeNormal()*.2),U) &&
			GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(B+B.GetSafeNormal()*.2),V))
		{
			DrawLine(U.X,U.Y,V.X,V.Y,FLinearColor(.005f,.015f,.02f,.75f),Width+2);
			DrawLine(U.X,U.Y,V.X,V.Y,Color,Width);
		}
	};
	for(const auto& R:St->GetRoads().All()) { if(Budget<256)break;Line(R.Start,R.End,FLinearColor(.30f,.57f,.59f,.55f),1); }
	if(const auto* H=St->GetHaulers().Find(P->GetSelectedBot()))
	{
		auto MapLabel=[&](const FVector3d& Pos,const FString& Text,const FLinearColor& Color)
		{
			FVector2D S;if(!GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(Pos+Pos.GetSafeNormal()*2),S))return;
			if(S.X<Canvas->ClipX*.22||S.X>Canvas->ClipX*.77||S.Y<150*UiScale||S.Y>Canvas->ClipY-130*UiScale)return;
			DrawRect(FLinearColor(.015f,.025f,.03f,.85f),S.X-4,S.Y-3,FMath::Min(340.f,Text.Len()*7.4f)*UiScale,24*UiScale);
			Label(Text.Left(48),S.X,S.Y,Color,.85f);
		};
		const TCHAR* Action=!H->Blocked.IsEmpty()?TEXT("WAIT"):H->Task==EHaulerTask::Loading?(H->Program.bRunning?TEXT("COLLECT"):TEXT("PAUSED")):
			H->Task==EHaulerTask::ToTarget?TEXT("DELIVER"):H->Task==EHaulerTask::Unloading?TEXT("UNLOAD"):TEXT("RETURN");
		const FString Item=H->Program.Item==FCargoProgram::AnyItem?TEXT("cargo"):Items::NameOf(EItemType(H->Program.Item));
		MapLabel(H->Position,FString::Printf(TEXT("#%u %s / %d of %d %s"),H->Id,Action,H->Cargo.Total(),H->Program.Batch,*Item),H->Blocked.IsEmpty()?Cool:Warm);
		if(const auto* Source=St->GetSet().Find(H->Source))MapLabel(Source->Position,TEXT("LOAD / ")+FString::FromInt(H->Source),Cool);
		if(const auto* Target=St->GetSet().Find(H->Target))MapLabel(Target->Position,TEXT("UNLOAD / ")+FString::FromInt(H->Target),Warm);
		for(const auto& Leg:H->Route.Legs)
		{
			if(Leg.EndS()<H->Along)continue;
			bool Held=false;for(const auto& Zone:H->Held)Held|=Leg.Zones.Contains(Zone.Key);
			for(int32 I=1;I<Leg.Points.Num()&&Budget>0;++I)
			{
				if(Leg.StartS+Leg.Cum[I]<H->Along)continue;
				Line(Leg.StartS+Leg.Cum[I-1]<H->Along?H->Position:Leg.Points[I-1],Leg.Points[I],Held?Warm:Cool,Held?3.f:2.f);
			}
		}
	}
}

void AStellarHUD::DrawHUD()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(StellarHudDraw);
	Super::DrawHUD();
	const auto* P = Cast<AAstronautPawn>(GetOwningPawn());
	if (!P || !Canvas) return;
	CardAt = 0;
	const auto* W = P->GetPlanet();
	const auto* T = P->GetTerrain();
	const auto Mode = P->GetViewMode();
	const bool Planning = Mode == EViewMode::Planning;
	const bool Programming = P->GetRobotProgram()->IsEditing();
	const bool Survey = P->GetCutTool()->IsEditing();
	// Review switches exercise optional overlays in the normal rendered HUD without changing input.
	static const bool ReviewPerf = FParse::Param(FCommandLine::Get(), TEXT("hudperf"));
	static const bool ReviewHelp = FParse::Param(FCommandLine::Get(), TEXT("hudhelp"));
	const bool Perf = P->ShowPerf() || ReviewPerf, Help = P->ShowHints() || ReviewHelp;
	const float Wd = Canvas->ClipX, H = Canvas->ClipY;
	UiScale = FMath::Clamp(H / 900.f, .8f, 1.35f);
	const float S = UiScale, Gap = 12 * S, Margin = 20 * S;
	const bool Compact = H / S < 740;
	const float LeftW = 304 * S, RightW = 280 * S, RightX = Wd - Margin - RightW;
	const float CentreStart = Margin + LeftW + Gap;
	const float CentreW = FMath::Min(520 * S, FMath::Max(100.f, RightX - Gap - CentreStart));
	const float CentreX = (CentreStart + RightX - Gap - CentreW) * .5f;
	const float FooterY = H - Margin - (Compact ? 84 : 104) * S;
	const bool Activity = P->IsSaveLoadPending() || !P->GetToasts().IsEmpty();
	const float CentreBottom = FooterY - Gap - (Activity ? 122 * S : 0);
	float LeftY = Margin, RightY = Margin;
	if (P->IsBuildMode()&&P->IsRoadMode()) DrawSpanPreview(P);
	if (P->IsBuildMode()&&P->IsFloorMode()) DrawFloorPreview(P);
	if (Survey) DrawCutPreview(P);
	if (Planning && P->ShowNetworkOverlay()) DrawNetworkOverlay(P);

	const auto& Motion = P->GetMotionState();
	const auto& Suit = P->GetSuit();
	const FString ModeText = Planning ? TEXT("SITE PLANNING") : Mode == EViewMode::FreeCam ? TEXT("FREE CAMERA") :
		P->IsFlying() ? TEXT("JETPACK") : Motion.bGrounded ? TEXT("ON FOOT") : TEXT("AIRBORNE");
	const TArray<FStellarHudRow> Pilot = {
		{FString::Printf(TEXT("%s  %s | %.1f m/s"), Planning ? TEXT("View") : TEXT("Altitude"), *Distance(P->AltitudeAboveGround()),
			Mode == EViewMode::FreeCam ? P->FreeCamSpeed() : P->GroundSpeed()), Ink},
		{Suit.bGodMode ? TEXT("Suit override active") : FString::Printf(TEXT("Suit power  %.0f%%"), Suit.Power), Suit.Power < 15 ? Warning : Cool},
		{Distance(P->DistanceFromSite()) + TEXT(" from start") + (P->IsLampOn() ? TEXT(" / lamp on") : TEXT("")), Muted}};
	LeftY = Card(ModeText, Margin, LeftY, LeftW, Pilot, Cool) + Gap;
	Meter(Margin + 14 * S, LeftY - Gap - 7 * S, LeftW - 28 * S, Suit.bGodMode ? 1 : Suit.Power / 100., Cool);

	if (W && W->GetFrontier() && W->GetFrontier()->GetState().bPresent &&
		(Planning || FVector3d::Dist(P->EyePosition(), W->GetFrontier()->At(0, 0, 0)) < 350))
	{
		const auto* F = W->GetFrontier();
		const auto& Cut = F->GetState();
		TArray<FStellarHudRow> Rows = {{F->Status(), Ink},
			{FString::Printf(TEXT("Feed  %.1f / %.1f m"), Cut.Advance, Cut.Plan.EndMetres), Warm},
			{FString::Printf(TEXT("Buffer  %d / %d"), Cut.Buffer.Total(), Cut.BufferCapacity), Cool}};
		if (!Compact) Rows.Add({FString::Printf(TEXT("%.0f m3   [J] survey / [K] run"), Cut.RemovedVolume), Muted});
		else Rows.Add({TEXT("[J] survey / [K] run / pause"), Muted});
		LeftY = Card(TEXT("01 / EXCAVATION FRONTIER"), Margin, LeftY, LeftW, Rows, Warm, Compact ? 5 : 6) + Gap;
		Meter(Margin + 14 * S, LeftY - Gap - 7 * S, LeftW - 28 * S, Cut.Advance / Cut.Plan.EndMetres, Warm);
	}

	if (W && W->IsStarterYard())
	{
		const TArray<FStellarHudRow> Rows = {{TEXT("One cargo robot / finite starter stock"),Ink},
			{TEXT("[R] robot program / [O] plan / [T] build"),Cool},
			{TEXT("Stone and iron ore at the west depot. Shift+E collects stock at a depot."),Muted}};
		LeftY=Card(TEXT("ASSEMBLY YARD / FIRST SHIFT"),Margin,LeftY,LeftW,Rows,Warm,Compact?5:7)+Gap;
	}
	const auto& Inv = P->GetInventory();
	if (Planning && W) RefreshPlanning(P, W);
	const auto BagRows = InventoryRows(Inv);
	const int32 EntriesPerPage = Compact ? 3 : 6;
	const int32 MaxPages = FMath::Max(1, FMath::DivideAndRoundUp(FMath::Max(BagRows.Num(), Planning ? StockRows.Num() : 0), EntriesPerPage));
	if (const auto* PC = GetOwningPlayerController())
	{
		if (PC->WasInputKeyJustPressed(EKeys::PageDown)) ++ReadoutPage;
		if (PC->WasInputKeyJustPressed(EKeys::PageUp)) ReadoutPage += MaxPages - 1;
	}
	ReadoutPage %= MaxPages;
	auto PageRows = [&](const TArray<FStellarHudRow>& All)
	{
		const int32 Pages = FMath::Max(1, FMath::DivideAndRoundUp(All.Num(), EntriesPerPage));
		const int32 Page = ReadoutPage % Pages, Start = Page * EntriesPerPage;
		TArray<FStellarHudRow> Rows;
		for (int32 I = Start; I < FMath::Min(Start + EntriesPerPage, All.Num()); ++I) Rows.Add(All[I]);
		if (Pages > 1) Rows.Add({FString::Printf(TEXT("Page %d/%d  [PgUp/PgDn]"), Page + 1, Pages), Muted});
		return Rows;
	};
	RightY = Card(FString::Printf(TEXT("POCKETS   %d / %d"), Inv.Total(), Inv.Capacity), RightX, RightY, RightW,
		PageRows(BagRows), Cool, EntriesPerPage + 1) + Gap;
	Meter(RightX + 14 * S, RightY - Gap - 7 * S, RightW - 28 * S, double(Inv.Total()) / FMath::Max(1, Inv.Capacity), Cool);

	if (Planning && W)
	{
		RightY = Card(TEXT("SITE STOCK / DISTRIBUTED"), RightX, RightY, RightW, PageRows(StockRows), Warm, EntriesPerPage + 1) + Gap;
		const int32 Room = FMath::Max(1, int32((FooterY - Gap - RightY) / (20 * S)) - 3);
		Card(TEXT("FLEET / LIVE"), RightX, RightY, RightW, FleetRows, Cool, Room);
	}

	// Inspection has a stable home, rather than following the cursor over stock and status text.
	float CentreY = Margin;
	if (Programming)
	{
		const auto* Editor = P->GetRobotProgram();
		const auto Text = Editor->Rows();
		TArray<FStellarHudRow> Rows;
		for (int32 I=0; I<Text.Num(); ++I) Rows.Add({(I==Editor->GetRow()?TEXT("> "):TEXT("  "))+Text[I],I==Editor->GetRow()?Warm:Ink});
		if (const auto* Bot = W->GetStructures()->GetHaulers().Find(Editor->GetRobot()))
			Rows.Add({FString::Printf(TEXT("LIVE / %s / cargo %d"),Bot->Task==EHaulerTask::Loading?TEXT("1 load"):Bot->Task==EHaulerTask::ToTarget?TEXT("2 travel"):Bot->Task==EHaulerTask::Unloading?TEXT("2 unload"):TEXT("3 return"),Bot->Cargo.Total()),Cool});
		CentreY = Card(FString::Printf(TEXT("ROBOT #%u / PROGRAM DRAFT"),Editor->GetRobot()),CentreX,CentreY,CentreW,Rows,Cool,Compact?10:12)+Gap;
	}
	else if (Planning && P->GetSelectedBot())
	{
		TArray<FStellarHudRow> Rows;
		for (const auto& Line : W->GetStructures()->GetHaulers().Describe(P->GetSelectedBot(),W->GetStructures()->GetSet())) Rows.Add({Line,Ink});
		CentreY = Card(TEXT("SELECTED ROBOT"),CentreX,CentreY,CentreW,Rows,Cool,Compact?7:9)+Gap;
	}
	if (Survey)
	{
		FString Why;
		const bool Valid = P->GetCutTool()->Check(Why);
		const auto& State = W->GetFrontier()->GetState();
		const double End = P->GetCutTool()->GetDraft().EndMetres;
		const TArray<FStellarHudRow> Rows = {
			{FString::Printf(TEXT("FEED END  %.1f m / 14 m reach"),End),Cool},
			{FString::Printf(TEXT("%.1f m complete / %.1f m remaining"),State.Advance,FMath::Max(0.,End-State.Advance)),Ink},
			{TEXT("8 m bore / fixed rig axis"),Muted},
			{Valid ? TEXT("Ready to commit / drill stays paused") : Why,Valid?Warm:Warning}};
		CentreY = Card(TEXT("CUT SURVEY / DRAFT"),CentreX,CentreY,CentreW,Rows,Cool,Compact?7:8)+Gap;
	}
	if (!Programming && !Survey && !SelectedRows.IsEmpty() && Planning && CachedSelected == P->GetSelected())
		CentreY = Card(TEXT("SELECTED STRUCTURE"), CentreX, CentreY, CentreW, SelectedRows, Warm, Compact ? 6 : 8) + Gap;
	if (!Programming && !(Planning && P->GetSelectedBot()) && !Survey && !P->GetInspect().IsEmpty() && Mode != EViewMode::FreeCam)
	{
		TArray<FStellarHudRow> Rows;
		for (const auto& Text : P->GetInspect()) Rows.Add({Text, Ink});
		CentreY = Card(Planning ? TEXT("SURVEY / UNDER CURSOR") : TEXT("INTERACTION"), CentreX, CentreY, CentreW,
			Rows, Cool, Compact ? 4 : 8) + Gap;
	}

	if (Perf && T)
	{
		const float Ms = GetWorld()->GetDeltaSeconds() * 1000.f;
		if (Frames.Num() < 600) Frames.Add(Ms); else Frames[FrameAt] = Ms;
		FrameAt = (FrameAt + 1) % 600;
		const double Now = FPlatformTime::Seconds();
		if (Now >= NextPerfAt)
		{
			NextPerfAt = Now + .25;
			TArray<float> Sorted = Frames;
			Sorted.Sort();
			auto Pct = [&Sorted](float Q) { return Sorted[FMath::Min(Sorted.Num() - 1, int32(Sorted.Num() * Q))]; };
			PerfRows = {{FString::Printf(TEXT("Frame p50 %.1f / p95 %.1f ms"), Pct(.5f), Pct(.95f)), Cool},
				{FString::Printf(TEXT("%d nodes / %.2f M triangles"), T->NumNodes(), T->NumTriangles() / 1e6), Ink},
				{FString::Printf(TEXT("Edits %d / %.1f MB"), T->GetEdits()->NumBricks(), T->GetEdits()->BrickBytes() / 1048576.), Muted},
				{FString::Printf(TEXT("Meshing %.0f ms%s"), T->LastMeshMs(), T->IsJobRunning() ? TEXT(" / active") : TEXT("")), Muted},
				{FString::Printf(TEXT("Select %.1f ms / %d meshed nodes"), T->LastSelectMs(), T->LastMeshedNodes()), Muted},
				{FString::Printf(TEXT("p99 %.1f ms / %.0f MB used"), Pct(.99f), FPlatformMemory::GetStats().UsedPhysical / 1048576.), Muted}};
		}
		const int32 Room = FMath::Max(1, int32((FooterY - Gap - LeftY) / (20 * S)) - 3);
		Card(TEXT("DIAGNOSTICS   [P]"), Margin, LeftY, LeftW, PerfRows, Muted, Room);
	}
	else { Frames.Reset(); FrameAt = 0; NextPerfAt = 0; }

	if (Help && !Survey && !Programming)
	{
		const TArray<FStellarHudRow> Rows = {
			{TEXT("WASD move / Shift sprint / Space jump + jetpack"), Ink},
			{TEXT("In flight: Space up / Ctrl down / Shift boost"), Muted},
			{TEXT("[O] planning / [T] construction / [J] cut survey / [K] drill"), Ink},
			{TEXT("[L] lamp / [F] free camera / [Home] start"), Muted},
			{TEXT("Ctrl+S save / Ctrl+L load / [P] diagnostics"), Ink},
			{TEXT("[G] suit override / Ctrl+1 wireframe / Ctrl+2 freeze LOD"), Muted},
			{TEXT("[Esc] release cursor / [H] close controls"), Cool}};
		const int32 Room = FMath::Max(1, int32((CentreBottom - CentreY) / (20 * S)) - 3);
		CentreY = Card(TEXT("FIELD CONTROLS   [H]"), CentreX, CentreY, CentreW, Rows, Muted, Room) + Gap;
	}

	// Keep the existing through-terrain survey markers, clear of every instrument column.
	if (W && T && GetOwningPlayerController())
	{
		const FVector3d Eye = P->EyePosition();
		for (const auto& Beacon : W->GetStructures()->GetSet().All())
		{
			if (Beacon.Type != EStructureType::Beacon) continue;
			const double Angle = FMath::Acos(FMath::Clamp(Eye.GetSafeNormal().Dot(Beacon.Position.GetSafeNormal()), -1., 1.));
			if (Angle > .25) continue;
			FVector2D Screen;
			if (!GetOwningPlayerController()->ProjectWorldLocationToScreen(T->PlanetToWorld(Beacon.Position + Beacon.Up * 7), Screen)) continue;
			if (Screen.X < CentreStart || Screen.X > RightX - 100 * S || Screen.Y < CentreY || Screen.Y > CentreBottom - 44 * S) continue;
			const auto Lines = Wrap(Beacon.Name + TEXT(" / ") + Distance(Angle * T->RadiusMeters), RightX - Gap - float(Screen.X), .9f);
			if (Lines.Num() > 2) continue;
			DrawRect(Warm, float(Screen.X) - 8 * S, float(Screen.Y) + 4 * S, 4 * S, 4 * S);
			for (int32 I = 0; I < Lines.Num(); ++I) Label(Lines[I], float(Screen.X), float(Screen.Y) + I * 18 * S, Warm, .9f);
		}
	}

	TArray<FStellarHudRow> Commands;
	FString Tool = TEXT("SURFACE TOOL");
	FLinearColor ToolColor = Cool;
	if (Programming)
	{
		Tool = TEXT("ROBOT PROGRAM / DRAFT");
		Commands.Add({TEXT("Up/Down select instruction | Left/Right change | Enter apply | Esc cancel"),Ink});
		Commands.Add({TEXT("Edits preserve cargo. Pause finishes the delivery and returns to the source bay."),Muted});
	}
	else if (Survey)
	{
		Tool = TEXT("CUT SURVEY / INSTALLED DRILL");
		Commands.Add({TEXT("Wheel adjust feed end | LMB commit | RMB / Esc cancel"),Ink});
		Commands.Add({TEXT("WASD pan / Q,E turn | K runs after commit | Cyan envelope shows the swept bore through rock"),Muted});
	}
	else if (P->IsBuildMode() && Mode != EViewMode::FreeCam)
	{
		Tool = FString::Printf(TEXT("CONSTRUCTION / %s"), P->IsFloorMode()?TEXT("FLOOR AREA"):P->IsRoadMode() ? TEXT("NAV DECK") : P->IsHaulerMode() ? TEXT("CARGO BOT") : FStructureSet::NameOf(P->GetBuildType()));
		ToolColor = Warm;
		const auto& C = P->GetPlacement();
		Commands.Add({P->HasPlacementTarget() ? (C.bValid ? TEXT("Ready / ") : TEXT("Blocked / ")) + C.Reason : FString(TEXT("Aim at the ground")), C.bValid ? Cool : Warning});
		Commands.Add({P->IsRoadMode()?TEXT("LMB start / extend | RMB cancel | R / wheel raise height | Shift R lower | B grid / free | T close"):TEXT("1 pad  2 depot  3 beacon  4 refinery  5 foundation  6 cargo bot  7 floor | LMB place | RMB/X remove | R/wheel rotate | B snap | T close"), Muted});
	}
	else if (Planning)
	{
		Tool = TEXT("PLANNING / NETWORK OPERATIONS");
		Commands.Add({TEXT("WASD pan | Q/E or middle-drag turn | wheel zoom | LMB select | R robot program | T construct | O/Esc return"), Ink});
		Commands.Add({TEXT("V network overlay / cyan route, amber held zones | Inspect robots and local buffers. H controls"), Muted});
	}
	else if (Mode == EViewMode::Walk)
	{
		Tool = FString::Printf(TEXT("SCULPT / %.2f m RADIUS / %.2g BITES/S"), P->BrushRadius(), P->BrushPace());
		Commands.Add({P->ToolStatus(), Ink});
		Commands.Add({TEXT("RMB sculpt | Ctrl+RMB grade | LMB build | wheel pace | Shift+wheel size | O planning | H controls"), Muted});
	}
	else
	{
		Tool = TEXT("FREE CAMERA / SURVEY");
		Commands.Add({TEXT("WASD move | wheel speed | F return to ground | O planning | H controls"), Ink});
	}
	Card(Tool, Margin, FooterY, Wd - Margin * 2, Commands, ToolColor, Compact ? 2 : 3);

	// Notifications are bounded, leaving both sidebars and the reticle clear.
	if (Activity)
	{
		TArray<FStellarHudRow> Rows;
		if (P->IsSaveLoadPending()) Rows.Add({TEXT("Saving / loading..."), Warm});
		for (int32 I = FMath::Max(0, P->GetToasts().Num() - 2); I < P->GetToasts().Num(); ++I)
			Rows.Add({P->GetToasts()[I].Text, P->GetToasts()[I].Color});
		Card(TEXT("ACTIVITY"), CentreX, FooterY - 110 * S, CentreW, Rows, Cool, 3);
	}

	if (!Planning)
	{
		const float Cx = Wd * .5f, Cy = H * .5f;
		const FLinearColor Cross = P->IsBrushInReach() ? Cool : FLinearColor(.8f, .87f, .86f, .5f);
		DrawLine(Cx - 7, Cy, Cx - 3, Cy, Cross); DrawLine(Cx + 3, Cy, Cx + 7, Cy, Cross);
		DrawLine(Cx, Cy - 7, Cx, Cy - 3, Cross); DrawLine(Cx, Cy + 3, Cx, Cy + 7, Cross);
	}
}
