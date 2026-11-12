#include "Player/BuildTool.h"
#include "Player/AstronautPawn.h"
#include "Player/PlayerFrame.h"
#include "Player/PlayerKeys.h"
#include "Game/Factory.h"
#include "Game/StellarWorld.h"
#include "Terrain/PlanetTerrainActor.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using PlayerFrame::Orthonormal;
using PlayerFrame::RotateAbout;

namespace
{
	/** How close the astronaut must be to hand items to, or take them from, a depot or machine. */
	constexpr double InteractReach = 6.0;
}

UAstronautBuildTool::UAstronautBuildTool()
{
	PrimaryComponentTick.bCanEverTick = false; // driven by the pawn, in its order
}

AAstronautPawn *UAstronautBuildTool::Pawn() const
{
	return CastChecked<AAstronautPawn>(GetOwner());
}

void UAstronautBuildTool::ToggleBuildMode()
{
	bBuildMode = !bBuildMode;
	Pawn()->Toast(bBuildMode ? TEXT("Build mode: 1-4 type, R rotate, LMB place, RMB or X remove, T to leave") : TEXT("Build mode off"),
				  FLinearColor(0.85f, 0.75f, 0.4f));
}

void UAstronautBuildTool::HandleBuildKeys(const FPlayerKeys &Keys, bool bShift)
{
	if (Keys.Pressed(EKeys::One))
		BuildType = EStructureType::FoundationPad;
	if (Keys.Pressed(EKeys::Two))
		BuildType = EStructureType::Depot;
	if (Keys.Pressed(EKeys::Three))
		BuildType = EStructureType::Beacon;
	if (Keys.Pressed(EKeys::Four))
		BuildType = EStructureType::Refinery;
	if (Keys.Pressed(EKeys::R))
		BuildYawDeg += bShift ? -15 : 15;
}

void UAstronautBuildTool::ToggleSnap()
{
	bSnap = !bSnap;
	Pawn()->Toast(bSnap ? TEXT("Construction snapping on") : TEXT("Construction snapping off"));
}

void UAstronautBuildTool::HidePreview()
{
	AAstronautPawn *P = Pawn();
	if (P->Planet->GetStructures() != nullptr)
		P->Planet->GetStructures()->HidePreview();
	bPlacementTarget = false;
}

void UAstronautBuildTool::SelectHovered()
{
	Selected = Hovered;
	Pawn()->Planet->GetStructures()->Highlight(Selected);
}

void UAstronautBuildTool::ClearSelection()
{
	Selected = 0;
	AAstronautPawn *P = Pawn();
	if (P->Planet != nullptr && P->Planet->GetStructures() != nullptr)
		P->Planet->GetStructures()->Highlight(0);
}

void UAstronautBuildTool::UpdateBuild(const FPlayerKeys &Keys, const FVector3d &Hit, bool bHit, bool bInReachToPlace)
{
	AAstronautPawn *P = Pawn();
	AStructuresActor *S = P->Planet->GetStructures();
	const bool bPlanning = P->Mode == EViewMode::Planning;
	bPlacementTarget = bHit;
	if (!bHit)
	{
		S->HidePreview();
		return;
	}
	const FVector3d Up = Hit.GetSafeNormal();
	const FVector3d Base = bPlanning ? P->Views->PlanHeading : P->Heading;
	FVector3d Forward = RotateAbout(Orthonormal(Base, Up, Base), Up, FMath::DegreesToRadians(BuildYawDeg));
	const FVector3d Point = bSnap ? S->Snap(BuildType, Hit, Forward) : Hit;
	Placement = S->Check(BuildType, Point, Forward, bSnap);
	bInReachToPlace =
		bInReachToPlace && (bPlanning || P->Suit.bGodMode || FVector3d::Dist(P->State.Position, Placement.Position) <= AAstronautPawn::BuildReach);
	if (Placement.bValid && !bInReachToPlace)
	{
		Placement.bValid = false;
		Placement.Reason = TEXT("too far - walk closer, or plan it from above (O)");
	}
	S->ShowPreview(BuildType, Placement);
	if (P->IsLoading() || P->bAutomated || P->bToolClickConsumed || (!bPlanning && Keys.CursorShown()))
		return;
	if (Keys.Pressed(EKeys::LeftMouseButton))
	{
		if (Placement.bValid)
		{
			const uint32 Id = S->Place(Placement, BuildType);
			P->Toast(FString::Printf(TEXT("Placed %s #%u"), FStructureSet::NameOf(BuildType), Id), FLinearColor(0.6f, 1.f, 0.6f));
		}
		else
			P->Toast(FString::Printf(TEXT("Can't place: %s"), *Placement.Reason), FLinearColor(1.f, 0.5f, 0.3f));
	}
	if ((Keys.Pressed(EKeys::RightMouseButton) || Keys.Pressed(EKeys::X)) && Hovered != 0)
	{
		const FStructure *Found = S->GetSet().Find(Hovered);
		const FString Name = Found != nullptr ? FStructureSet::NameOf(Found->Type) : TEXT("structure");
		if (S->Remove(Hovered))
			P->Toast(FString::Printf(TEXT("Removed %s #%u"), *Name, Hovered), FLinearColor(1.f, 0.8f, 0.5f));
		else if (Found != nullptr)
			P->Toast(FString::Printf(TEXT("%s #%u still holds items - empty it first (Shift+E)"), *Name, Hovered), FLinearColor(1.f, 0.5f, 0.3f));
		Hovered = 0;
	}
}

void UAstronautBuildTool::UpdateInspect(const FVector3d &Hit, bool bHit)
{
	AAstronautPawn *P = Pawn();
	Inspect.Reset();
	Hovered = 0;
	if (!bHit || (P->Mode != EViewMode::Planning && !bBuildMode))
		return;
	const FPlanetTerrain &T = P->Terrain->GetTerrain();
	const FTerrainEdits *Edits = P->Terrain->GetEdits();
	const double R = T.Field.GetRadius();
	const FVector3d Up = Hit.GetSafeNormal();
	const FVector3d N = T.Normal(Hit, Edits, 0.5);
	double Original = 0;
	T.SurfaceAt(Hit, &Original);
	const double Depth = (R + Original) - Hit.Length();
	const FGeoSample Rock = T.RockAt(Hit - N * 0.3, Edits);

	AStructuresActor *Structures = P->Planet->GetStructures();
	if (const FStructure *S = Structures->GetSet().At(Hit))
	{
		Hovered = S->Id;
		Inspect.Add(FString::Printf(TEXT("%s #%u  (body %d)"), FStructureSet::NameOf(S->Type), S->Id, S->BodyId));
		if (S->Type == EStructureType::Beacon)
			Inspect.Add(S->Name + TEXT("  (select, then N to rename)"));
		Inspect.Append(Structures->GetFactory().Describe(S->Id, Structures->GetSet()));
	}
	Inspect.Add(FString::Printf(TEXT("%s, hardness x%.1f"), FPlanetField::MaterialName(Rock.Material), Rock.Hardness));
	if (const FDeposit *D = T.Field.DepositAt(Hit - N * 1.0))
		Inspect.Add(D->Name);
	Inspect.Add(FString::Printf(TEXT("ground %+.1f m, slope %.0f deg"), Hit.Length() - R,
								FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(N.Dot(Up), -1.0, 1.0)))));
	if (Depth > 0.3)
		Inspect.Add(FString::Printf(TEXT("cut %.1f m below the original ground"), Depth));
	else if (Depth < -0.3)
		Inspect.Add(FString::Printf(TEXT("built %.1f m above the original ground"), -Depth));
	Inspect.Add(FString::Printf(TEXT("%.0f m from the astronaut"), FVector3d::Dist(Hit, P->State.Position)));
}

void UAstronautBuildTool::UpdateInteract(const FPlayerKeys &Keys)
{
	AAstronautPawn *P = Pawn();
	AStructuresActor *S = P->Planet->GetStructures();
	FFactory &Factory = S->GetFactory();
	FVector3d Hit;
	if (!S->GetSet().Trace(P->EyePosition(), P->ViewForward(), InteractReach, Hit))
		return;
	const FStructure *Target = S->GetSet().At(Hit);
	if (Target == nullptr || Factory.Find(Target->Id) == nullptr)
		return;
	const bool bMachine = FFactory::IsMachine(Target->Type);
	Inspect.Add(FString::Printf(TEXT("%s #%u"), FStructureSet::NameOf(Target->Type), Target->Id));
	Inspect.Append(Factory.Describe(Target->Id, S->GetSet()));
	Inspect.Add(bMachine ? TEXT("E load ore from pockets   Shift+E take output") : TEXT("E unload pockets   Shift+E take everything"));
	if (P->bAutomated || P->IsLoading() || Keys.CursorShown() || !Keys.Pressed(EKeys::E))
		return;
	FInventory &Inventory = P->Inventory;
	// Hand delivery: what the astronaut carries is physically here, so it may go in.
	int32 Moved = 0;
	TArray<EItemType> Kinds;
	if (Keys.Shift())
	{
		const FFactoryNode *N = Factory.Find(Target->Id);
		(bMachine ? N->Output : N->Input).Contents().GetKeys(Kinds);
		for (EItemType Item : Kinds)
			Moved += Factory.Collect(Target->Id, Inventory, Item, MAX_int32);
		P->Toast(Moved > 0 ? FString::Printf(TEXT("Took %d items"), Moved) : FString(Inventory.IsFull() ? TEXT("Pockets full") : TEXT("Nothing to take")),
				 Moved > 0 ? FLinearColor(0.6f, 1.f, 0.6f) : FLinearColor(1.f, 0.8f, 0.5f));
	}
	else
	{
		Inventory.Contents().GetKeys(Kinds);
		for (EItemType Item : Kinds)
			Moved += Factory.Deliver(Inventory, Target->Id, Item, MAX_int32);
		P->Toast(Moved > 0 ? FString::Printf(TEXT("Delivered %d items"), Moved)
						   : FString(bMachine ? TEXT("Nothing it can use (or its input is full)") : TEXT("Nothing to unload (or the depot is full)")),
				 Moved > 0 ? FLinearColor(0.6f, 1.f, 0.6f) : FLinearColor(1.f, 0.8f, 0.5f));
	}
}

void UAstronautBuildTool::RenameBeacon()
{
	AAstronautPawn *P = Pawn();
	const uint32 Id = Selected != 0 ? Selected : Hovered;
	const FStructure *S = P->Planet->GetStructures()->GetSet().Find(Id);
	if (S == nullptr || S->Type != EStructureType::Beacon)
	{
		P->Toast(TEXT("Select a survey beacon in planning view, then press N"));
		return;
	}
	if (GEngine == nullptr || GEngine->GameViewport == nullptr)
		return;
	TSharedPtr<SEditableTextBox> Entry;
	TWeakObjectPtr<UAstronautBuildTool> Self(this);
	const auto FinishNaming = [Self, Id](const FText &Text, ETextCommit::Type Commit) {
		UAstronautBuildTool *Tool = Self.Get();
		if (Tool == nullptr || !Tool->RenameOverlay.IsValid())
			return;
		AAstronautPawn *Owner = Tool->Pawn();
		if (Commit == ETextCommit::OnEnter)
			Owner->Planet->GetStructures()->GetSet().RenameBeacon(Id, Text.ToString());
		const TSharedPtr<SWidget> Overlay = MoveTemp(Tool->RenameOverlay);
		if (GEngine && GEngine->GameViewport)
			GEngine->GameViewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
		if (APlayerController *PC = Cast<APlayerController>(Owner->GetController()))
		{
			PC->bShowMouseCursor = Owner->Mode == EViewMode::Planning;
			if (PC->bShowMouseCursor)
			{
				FInputModeGameAndUI Input;
				Input.SetHideCursorDuringCapture(false);
				PC->SetInputMode(Input);
			}
			else
				PC->SetInputMode(FInputModeGameOnly());
		}
	};
	Entry = SNew(SEditableTextBox)
				.Text(FText::FromString(S->Name))
				.SelectAllTextWhenFocused(true)
				.ClearKeyboardFocusOnCommit(false) // FinishNaming restores focus; do not clear it afterward.
				.OnTextCommitted_Lambda(FinishNaming)
				.OnKeyDownHandler_Lambda([FinishNaming](const FGeometry &, const FKeyEvent &Key) {
					if (Key.GetKey() == EKeys::Escape)
					{
						FinishNaming(FText::GetEmpty(), ETextCommit::OnCleared);
						return FReply::Handled();
					}
					return FReply::Unhandled();
				});
	// clang-format off
	const TSharedRef<SVerticalBox> Fields = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
		[ SNew(STextBlock).Text(FText::FromString(TEXT("Beacon name (Enter to save, Escape to cancel)"))) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Entry.ToSharedRef() ];
	RenameOverlay = SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[ SNew(SBox).WidthOverride(440)
			[ SNew(SBorder).Padding(20) [ Fields ] ]
		];
	// clang-format on

	GEngine->GameViewport->AddViewportWidgetContent(RenameOverlay.ToSharedRef(), 100);
	if (APlayerController *PC = Cast<APlayerController>(P->GetController()))
	{
		FInputModeUIOnly Input;
		Input.SetWidgetToFocus(Entry);
		PC->SetInputMode(Input);
		PC->bShowMouseCursor = true;
	}
	FSlateApplication::Get().SetKeyboardFocus(Entry);
}

void UAstronautBuildTool::CloseRename()
{
	if (RenameOverlay.IsValid() && GEngine && GEngine->GameViewport)
		GEngine->GameViewport->RemoveViewportWidgetContent(RenameOverlay.ToSharedRef());
	RenameOverlay.Reset();
}
