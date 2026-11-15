#include "Player/RobotProgramTool.h"
#include "Player/AstronautPawn.h"
#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "GameFramework/PlayerController.h"

URobotProgramTool::URobotProgramTool() { PrimaryComponentTick.bCanEverTick = false; }

bool URobotProgramTool::Begin(uint32 Id)
{
	auto* P = CastChecked<AAstronautPawn>(GetOwner());
	if (!P->Planet || P->IsSaveLoadPending()) return false;
	auto* St = P->Planet->GetStructures();
	if (!Id) Id = P->Build->SelectedBot ? P->Build->SelectedBot : P->Build->AimedBot;
	if (!Id)
	{
		double Closest = P->Mode == EViewMode::Planning ? 60. : 12.;
		const auto Focus = P->Mode == EViewMode::Planning ? P->Views->PlanFocus : P->EyePosition();
		for (const auto& H : St->GetHaulers().All())
			if (const double D = FVector3d::Dist(Focus,H.Position); D < Closest) { Closest = D; Id = H.Id; }
	}
	const auto* H = St->GetHaulers().Find(Id);
	if (!H) { P->Toast(TEXT("Aim at a robot, select one in planning, or walk within 12 m")); return false; }
	Draft = H->Program; Source = H->Source; Target = H->Target; Robot = Id; Row = 0;
	P->Excavation->Cancel();
	P->SetMode(EViewMode::Planning,Cast<APlayerController>(P->GetController()));
	P->Build->bBuildMode = false; P->Build->HidePreview();
	P->Build->SelectedBot = Id; P->Build->Inspect.Reset();
	if (P->Planet->IsStarterYard() && FVector3d::Dist(H->Position,P->Planet->YardAt(0,0))<35)
        P->DirectPlanning(P->Planet->YardAt(0,1),65,-48,(P->Planet->SiteForward+P->Planet->SiteUp.Cross(P->Planet->SiteForward)).GetSafeNormal());
    else P->DirectPlanning(H->Position,45,-48,H->Heading);
	bEditing = true;
	return true;
}

void URobotProgramTool::Cancel()
{
	if (!bEditing) return;
	bEditing = false;
	CastChecked<AAstronautPawn>(GetOwner())->bToolClickConsumed = true;
}

void URobotProgramTool::Adjust(int32 Delta)
{
	if (!bEditing) return;
	auto* P = CastChecked<AAstronautPawn>(GetOwner());
	if (Row == 0 || Row == 4)
	{
		TArray<uint32> Stops;
		for (const auto& N : P->Planet->GetStructures()->GetFactory().Nodes()) Stops.Add(N.Id);
		Stops.Sort();
		if (Stops.IsEmpty()) return;
		auto& Id = Row == 0 ? Source : Target;
		int32 At = Stops.Find(Id); if (At == INDEX_NONE) At = 0;
		Id = Stops[(At+Delta+Stops.Num())%Stops.Num()];
	}
	else if (Row == 1)
	{
		const TArray<uint8> Items = {255,0,1,2,3,4,5,6,7,8,10,11,12,13,14,15,16,30,31,40,41,42};
		const int32 At = Items.Find(Draft.Item);
		Draft.Item = Items[(FMath::Max(0,At)+Delta+Items.Num())%Items.Num()];
	}
	else if (Row == 2) Draft.Batch = FMath::Clamp(Draft.Batch+Delta,1,FHaulerSet::Capacity);
	else if (Row == 3) Draft.bWaitForBatch = !Draft.bWaitForBatch;
	else if (Row == 5) Draft.bRepeat = !Draft.bRepeat;
	else if (Row == 6) Draft.bRunning = !Draft.bRunning;
}

bool URobotProgramTool::Apply()
{
	auto* P = CastChecked<AAstronautPawn>(GetOwner());
	if (!bEditing || P->IsSaveLoadPending()) return false;
	FString Why;
	if (!P->Planet->GetStructures()->ProgramHauler(Robot,Source,Target,Draft,Why))
	{ P->Toast(Why,FLinearColor(1,.5f,.3f)); return false; }
	Cancel();
	P->Toast(TEXT("Robot program applied / carried cargo preserved"));
	return true;
}

TArray<FString> URobotProgramTool::Rows() const
{
	const auto* P = CastChecked<AAstronautPawn>(GetOwner());
	const auto& Set = P->Planet->GetStructures()->GetSet();
	auto Name = [&](uint32 Id) { const auto* S = Set.Find(Id); return S ? FString::Printf(TEXT("%s #%u"),FStructureSet::NameOf(S->Type),Id) : TEXT("Missing stop"); };
	return {
		TEXT("1  LOAD FROM  ")+Name(Source),
		FString::Printf(TEXT("   ITEM  %s"),Draft.Item==255?TEXT("any accepted"):Items::NameOf(EItemType(Draft.Item))),
		FString::Printf(TEXT("   BATCH  %d / 40 units"),Draft.Batch),
		Draft.bWaitForBatch?TEXT("   WAIT  until batch is loaded"):TEXT("   WAIT  take available, up to batch"),
		TEXT("2  DELIVER TO  ")+Name(Target)+TEXT(" / unload all"),
		Draft.bRepeat?TEXT("3  RETURN + REPEAT"):TEXT("3  RETURN + STOP after one delivery"),
		Draft.bRunning?TEXT("   RUN  enabled"):TEXT("   RUN  paused at source after delivery")};
}
