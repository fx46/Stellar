#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "QuarryDressing.generated.h"

class AStellarWorld;
class AExcavationFrontier;
class APlanetTerrainActor;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
struct FEditResult;

/** Derived, editable-ground-aware rock dressing. Owns no inventory or saved terrain. */
UCLASS()
class STELLAR_API AQuarryDressing : public AActor
{
	GENERATED_BODY()
public:
	AQuarryDressing();
	void Setup(AStellarWorld* World, AExcavationFrontier* Frontier);
	void RefreshPresentation();
	void InvalidateGround() { StructureCount = -1; RefreshPresentation(); }
	int32 NumBatches() const { return Batches.Num(); }
	int32 NumFragments() const { return Fragments.Num(); }
	int32 VisibleFragments() const;
	int32 DisplayedSpoilUnits() const { return ShownStone; }
	bool IsStockpileVisible() const;
	FVector3d SampleAnchor() const;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	struct FFragment
	{
		UInstancedStaticMeshComponent* Batch = nullptr;
		int32 Index = 0;
		FVector3d Anchor = FVector3d::ZeroVector;
		FTransform Transform;
		bool bVisible = true;
	};
	UInstancedStaticMeshComponent* Batch(int32 Shape, bool bLarge, bool bPile = false);
	void AddFragment(const FVector3d& Hit, const FVector3d& Normal, const FVector& Size, int32 Shape);
	void BuildGround();
	void BuildSpoil();
	void OnEdited(const FEditResult& Result);
	UPROPERTY() TObjectPtr<AStellarWorld> Planet;
	UPROPERTY() TObjectPtr<AExcavationFrontier> Frontier;
	UPROPERTY() TObjectPtr<APlanetTerrainActor> Terrain;
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<USceneComponent> SpoilRoot;
	UPROPERTY() TObjectPtr<UMaterialInterface> Material;
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Shapes;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Batches;
	TMap<int32, UInstancedStaticMeshComponent*> ByKind;
	TArray<FFragment> Fragments;
	FDelegateHandle EditHandle;
	FBox3d Dirty = FBox3d(ForceInit);
	int32 ShownStone = -1;
	uint32 RoadRevision = 0;
	int32 StructureCount = -1;
};
