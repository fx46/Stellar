#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Game/Excavation.h"
#include "Game/StandIns.h"
#include "ExcavationFrontier.generated.h"

class AStellarWorld;
class APlanetTerrainActor;
class USceneComponent;
class UAudioComponent;
class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UStaticMesh;
class AQuarryDressing;
struct FTestSitePlan;
struct FDeposit;

/** One working quarry: cut -> local loading bins -> road hauler -> existing refinery. */
UCLASS()
class STELLAR_API AExcavationFrontier : public AActor
{
	GENERATED_BODY()
  public:
	AExcavationFrontier();
	/** Bootstraps the demo quarry once; not used to edit a player's plan. */
	void SetupAuthored(AStellarWorld *World);
	/** Bind saved scene geometry without authoring terrain, deposits, roads, bins or stock. */
	void SetupRestored(AStellarWorld *World);
	static FDeposit SurveyedDeposit(const FTestSitePlan& Site);
	bool CheckPlan(const FExcavationPlan& Plan, FString& Why) const;
	bool SetCutPlan(const FExcavationPlan& Plan, FString& Why);
	const FExcavationState &GetState() const
	{
		return State;
	}
	void Restore(const FExcavationState &InState);
	void SetEnabled(bool bOn)
	{
		State.bEnabled = bOn && State.bPresent;
	}
	bool IsPending() const
	{
		return bCutPending;
	}
	FString Status() const;
	FVector3d At(double X, double Y, double Z) const;
	double Distance(const FVector3d &P, double Limit) const;
	bool Trace(const FVector3d &From, const FVector3d &Dir, double Reach, FVector3d &Hit) const;
	int32 NumBatches() const;
	AQuarryDressing* GetDressing() const { return Dressing; }
	virtual void Tick(float DeltaSeconds) override;

  private:
	void SetupFromSite(AStellarWorld* World, bool Bootstrap);
	void AuthorSite();
	void RestoreAuthoredSurvey();
	void ChipQuarryFaces();
	void BuildVisuals();
	void Simulate(double Dt);
	void Animate(double Dt);
	void SetWorking(bool bOn);
	FKit::FMeshes LoadMeshes();
	FStandInPalette Palette();
	USceneComponent *Group(USceneComponent *Parent, const FVector &Offset = FVector::ZeroVector);
	void SolidBox(FKit &K, UMaterialInterface *M, const FVector &Center, const FVector &Size);
	UPROPERTY() TObjectPtr<AStellarWorld> Planet;
	UPROPERTY() TObjectPtr<APlanetTerrainActor> Terrain;
	UPROPERTY() TObjectPtr<AQuarryDressing> Dressing;
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<USceneComponent> Cutter;
	UPROPERTY() TObjectPtr<USceneComponent> HeadSlide;
	UPROPERTY() TObjectPtr<USceneComponent> FeedRam;
	UPROPERTY() TObjectPtr<UAudioComponent> DrillSound;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> WorkingPlumes;
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> Lights;
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> MeshAssets;
	FVector3d Origin = FVector3d::ZeroVector, Up = FVector3d(0, 0, 1), Forward = FVector3d(1, 0, 0), Right = FVector3d(0, 1, 0);
	FExcavationState State;
	TArray<FBox3d> Solids;
	double ShownAdvance = -1;
	double Clock = 0, TransferClock = 0, Spin = 0, SimulationClock = 0;
	uint32 Epoch = 0;
	bool bCutPending = false, bWorking = false;
	float AudioVolume = -1.f;
};
