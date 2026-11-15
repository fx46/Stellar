#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Game/Hauler.h"
#include "RobotProgramTool.generated.h"

UCLASS()
class STELLAR_API URobotProgramTool : public UActorComponent
{
	GENERATED_BODY()
public:
	URobotProgramTool();
	bool Begin(uint32 Id = 0);
	void Cancel();
	bool Apply();
	void SelectRow(int32 Delta) { Row = (Row + Delta + 7) % 7; }
	void Adjust(int32 Delta);
	bool IsEditing() const { return bEditing; }
	uint32 GetRobot() const { return Robot; }
	int32 GetRow() const { return Row; }
	TArray<FString> Rows() const;
	FCargoProgram Draft;
	uint32 Source = 0, Target = 0;
private:
	uint32 Robot = 0;
	int32 Row = 0;
	bool bEditing = false;
};
