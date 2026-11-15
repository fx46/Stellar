#include "Player/ExcavationTool.h"
#include "Player/AstronautPawn.h"
#include "Game/ExcavationFrontier.h"
#include "Game/StellarWorld.h"
#include "GameFramework/PlayerController.h"

UAstronautExcavationTool::UAstronautExcavationTool() { PrimaryComponentTick.bCanEverTick = false; }

bool UAstronautExcavationTool::Begin()
{
	auto* P = CastChecked<AAstronautPawn>(GetOwner());
	auto* F = P->Planet ? P->Planet->GetFrontier() : nullptr;
	if (bEditing) return true;
	if (!F || !F->GetState().bPresent || P->IsSaveLoadPending()) return false;
	if (F->GetState().Advance >= FExcavationPlan::ReachMetres - 1e-6)
	{
		P->Toast(TEXT("Drill at full reach"));
		return false;
	}
	bWasEnabled = F->GetState().bEnabled;
	F->SetEnabled(false); // a previously submitted cut is allowed to finish
	Draft = F->GetState().Plan;
	P->SetMode(EViewMode::Planning, Cast<APlayerController>(P->GetController()));
	P->Build->bBuildMode = false;
	P->Build->ClearSelection();
	P->Build->HidePreview();
	P->Build->Inspect.Reset();
	P->DirectPlanning(F->At(22,0,5), 85, -42, (F->At(1,.7,0)-F->At(0,0,0)).GetSafeNormal());
	bEditing = true;
	return true;
}

void UAstronautExcavationTool::Scroll(int32 Steps)
{
	if (!bEditing) return;
	const auto* P = CastChecked<AAstronautPawn>(GetOwner());
	const auto* F = P->Planet->GetFrontier();
	const double Min = FMath::Min(FExcavationPlan::ReachMetres, F->GetState().Advance + FExcavationState::StepMetres);
	Draft.EndMetres = FMath::Clamp(Draft.EndMetres + Steps * .5, Min, FExcavationPlan::ReachMetres);
}

bool UAstronautExcavationTool::Check(FString& Why) const
{
	const auto* P = CastChecked<AAstronautPawn>(GetOwner());
	const auto* F = P->Planet ? P->Planet->GetFrontier() : nullptr;
	if (!bEditing || !F) { Why = TEXT("No cut survey open"); return false; }
	return F->CheckPlan(Draft, Why);
}

bool UAstronautExcavationTool::Confirm()
{
	auto* P = CastChecked<AAstronautPawn>(GetOwner());
	FString Why;
	if (!Check(Why) || !P->Planet->GetFrontier()->SetCutPlan(Draft, Why))
	{
		P->Toast(Why, FLinearColor(1,.5f,.3f));
		return false;
	}
	bEditing = false;
	P->bToolClickConsumed = true;
	P->Toast(TEXT("Cut plan committed. [K] run the drill"));
	return true;
}

void UAstronautExcavationTool::Cancel()
{
	if (!bEditing) return;
	bEditing = false;
	auto* P = CastChecked<AAstronautPawn>(GetOwner());
	if (auto* F = P->Planet->GetFrontier()) F->SetEnabled(bWasEnabled);
	P->bToolClickConsumed = true;
}
