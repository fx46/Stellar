#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Game/Excavation.h"
#include "ExcavationTool.generated.h"

/** Transient survey draft; only Confirm changes the installed rig's saved plan. No independent tick. */
UCLASS()
class STELLAR_API UAstronautExcavationTool : public UActorComponent
{
	GENERATED_BODY()
public:
	UAstronautExcavationTool();
	bool Begin();
	void Scroll(int32 Steps);
	bool Confirm();
	void Cancel();
	bool IsEditing() const { return bEditing; }
	const FExcavationPlan& GetDraft() const { return Draft; }
	bool Check(FString& Why) const;
private:
	bool bEditing = false, bWasEnabled = false;
	FExcavationPlan Draft;
};
