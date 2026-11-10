#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Async/Future.h"
#include "InstanceDataTypes.h"
#include "Terrain/PlanetTerrain.h"
#include "RockScatter.generated.h"
class APlanetTerrainActor;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
struct FEditResult;
/** Deterministic, editable-ground-aware rock scattering using region-local Nanite instances. */
UCLASS()
class STELLAR_API ARockScatter : public AActor
{
	GENERATED_BODY()
  public:
	ARockScatter();
	void Setup(APlanetTerrainActor *InTerrain, UMaterialInterface *InMaterial);
	static constexpr double TileSize = 24.0;
	static constexpr double Reach = 150.0;
	static constexpr double BatchSize = 256.0;
	void AddClearing(const FVector3d &Centre, double Radius)
	{
		Clearings.Add({Centre, Radius});
	}
	int32 NumTiles() const
	{
		return Tiles.Num();
	}
	int32 NumRocks() const
	{
		return Rocks;
	}
	int32 NumBatches() const
	{
		return Batches.Num();
	}
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

  private:
	friend class FStellarRockInstances;
	struct FInstance
	{
		TObjectPtr<UInstancedStaticMeshComponent> Component;
		FPrimitiveInstanceId Id;
	};
	struct FTile
	{
		TArray<FInstance> Instances;
	};
	struct FPlacement
	{
		FVector3d Position;
		FQuat Rotation;
		FVector Scale;
		FLinearColor Color;
		int32 Shape = 0;
		bool bShadow = false;
	};
	struct FTileResult
	{
		FIntVector Key;
		uint64 Epoch = 0;
		TArray<FPlacement> Placements;
	};
	static FTileResult PlaceTile(const FIntVector &Key, uint64 Epoch, const FPlanetTerrain &Terrain, const FTerrainEdits *Edits,
								 const TArray<TPair<FVector3d, double>> &Clearings);
	void OnTerrainEdited(const FEditResult &Result);
	void ReleaseTile(const FIntVector &Key);
	void Apply(FTileResult &Result);
	UInstancedStaticMeshComponent *Batch(const FIntVector &Region, int32 Shape, bool bShadow);
	UPROPERTY(Transient) TObjectPtr<APlanetTerrainActor> Terrain;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> Material;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> Shapes;
	UPROPERTY(Transient) TArray<TObjectPtr<UInstancedStaticMeshComponent>> AllBatches;
	TMap<FIntVector, TObjectPtr<UInstancedStaticMeshComponent>> Batches;
	TMap<FIntVector, FTile> Tiles;
	TArray<FIntVector> Wanted;
	TSet<FIntVector> Dirty;
	TArray<TPair<FVector3d, double>> Clearings;
	TFuture<TArray<FTileResult>> Job;
	FVector3d WantedFor = FVector3d(TNumericLimits<double>::Max());
	FDelegateHandle EditHandle;
	uint64 Epoch = 0;
	int32 Rocks = 0;
};
