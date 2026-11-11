#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Structures.generated.h"

class AStellarWorld;
class APlanetTerrainActor;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class FFactory;

/** What can be built (milestone 0b: test structures for the placement flow and the art kit). */
enum class EStructureType : uint8
{
	/** 8 x 8 m concrete foundation slab with yellow edge bands. */
	FoundationPad,
	/** 6 x 6 x 4 m concrete depot block with a loading door. */
	Depot,
	/** A survey mast with a lamp: marks deposits and sites. */
	Beacon,
	/** 8 x 5 m smelter (milestone 1): ore in at the back hopper, ingots out of the front chute. */
	Refinery,
	Count
};

/**
 * A placed structure. World position alone is not identity (development plan): every structure
 * has a stable ID, the ID of the body it stands on, and a transform local to that body (here the
 * planet frame: position, up and forward).
 */
struct FStructure
{
	uint32 Id = 0;
	FString Name;
	EStructureType Type = EStructureType::FoundationPad;
	/** The body it stands on (0: the home planet). */
	int32 BodyId = 0;
	FVector3d Position = FVector3d::ZeroVector;
	FVector3d Up = FVector3d(0, 0, 1);
	FVector3d Forward = FVector3d(1, 0, 0);
};

/** Engine-free structure bookkeeping: IDs, footprints, overlap, persistence. */
class STELLAR_API FStructureSet
{
public:
	static const TCHAR* NameOf(EStructureType Type);
	/** Footprint half sizes along forward and across it (metres), and height. */
	static FVector3d HalfSize(EStructureType Type);
	/** How far the structure's origin stands above the ground it is placed on (its plinth). */
	static double Lift(EStructureType Type);

	/** Adds a structure with a fresh ID; returns the ID. */
	uint32 Add(EStructureType Type, const FVector3d& Position, const FVector3d& Up, const FVector3d& Forward, int32 BodyId = 0);
	bool Remove(uint32 Id);
	/** Moves a structure, keeping its ID (and so its factory node). */
	bool Relocate(uint32 Id, const FVector3d& Position, const FVector3d& Up, const FVector3d& Forward);
	bool RenameBeacon(uint32 Id, const FString& Name);
	/** Signed distance to the actual solid parts of the kit; supports custom player motion. */
	double Distance(const FVector3d& P, double Limit = 1e30) const;
	bool Trace(const FVector3d& From, const FVector3d& Dir, double Reach, FVector3d& Hit) const;
	const FStructure* Find(uint32 Id) const;
	/** The structure whose footprint contains P (within its height), if any. */
	const FStructure* At(const FVector3d& P, double Margin = 0.3) const;
	/** Whether a footprint at Position would overlap an existing structure. */
	bool Overlaps(EStructureType Type, const FVector3d& Position, const FVector3d& Forward) const;

	/** Visits, in insertion order, every structure whose origin lies within Radius of Center on
	 * each axis (a box, so a superset of the ball). Callers apply their own exact test. */
	void ForEachNear(const FVector3d& Center, double Radius, TFunctionRef<void(const FStructure&)> Visit) const;
	/** The nearest structure of Type whose origin is closer than Radius to P (the first on ties). */
	const FStructure* Nearest(EStructureType Type, const FVector3d& P, double Radius) const;
	/** Furthest any part of a structure (its solids, or the region At tests) reaches from its origin. */
	static double MaxReach();
	/** Off: every spatial query scans the whole list in order (the brute-force reference tests compare against). */
	void SetSpatialIndex(bool bOn) { bSpatialIndex = bOn; }

	const TArray<FStructure>& All() const { return Items; }
	void Serialize(FArchive& Ar);

private:
	/** Edge of the spatial hash's cubic cells (metres, planet frame). */
	static constexpr double CellSize = 16.0;
	static FIntVector CellOf(const FVector3d& P);
	/** Indices into Items of the structures whose origin is within the box, ascending. */
	void Near(const FVector3d& Center, double Radius, TArray<int32>& Out) const;
	void RebuildIndex();
	void IndexAdd(int32 Index);

	TArray<FStructure> Items;
	uint32 NextId = 1;
	/** Derived, never saved: structure ID to index in Items, and hash cell to the indices of the
	 * structures whose origin lies in it. */
	TMap<uint32, int32> ById;
	TMap<FIntVector, TArray<int32>> Cells;
	bool bSpatialIndex = true;
};

/** Why a placement is (in)valid, for the preview and the HUD. */
struct FPlacementCheck
{
	bool bValid = false;
	FString Reason;
	/** Where the structure would stand (planet frame) and its frame. */
	FVector3d Position = FVector3d::ZeroVector;
	FVector3d Up = FVector3d(0, 0, 1);
	FVector3d Forward = FVector3d(1, 0, 0);
};

/** Renders the structure set and the placement preview. */
UCLASS()
class STELLAR_API AStructuresActor : public AActor
{
	GENERATED_BODY()

public:
	AStructuresActor();

	void Setup(AStellarWorld* InWorld, APlanetTerrainActor* InTerrain);

	FStructureSet& GetSet() { return Set; }
	const FStructureSet& GetSet() const { return Set; }
	/** Machine buffers and depot stock, keyed by structure ID (milestone 1). */
	FFactory& GetFactory() { return *Factory; }
	const FFactory& GetFactory() const { return *Factory; }
	/** Replace the structures and factory (after loading); rebuilds visuals and links. */
	void Restore(FStructureSet&& InSet, FFactory&& InFactory);

	/** Ground check for a structure at a planet-frame point, turned to Forward. */
	FPlacementCheck Check(EStructureType Type, const FVector3d& Point, const FVector3d& Forward, bool bSnap = false) const;

	uint32 Place(const FPlacementCheck& Where, EStructureType Type);
	/** Grid and 15 degree rotation snapping in the nearest foundation's frame. */
	FVector3d Snap(EStructureType Type, const FVector3d& Point, FVector3d& Forward) const;
	/** Removes a structure; refused (false) while its factory node holds items, which would be lost. */
	bool Remove(uint32 Id);
	/** Rebuild every structure's visuals (after loading). */
	void Rebuild();

	/** The translucent preview: hidden when Type is Count. */
	void ShowPreview(EStructureType Type, const FPlacementCheck& Where);
	void HidePreview();
	/** Outline a structure (selection); 0 clears. */
	void Highlight(uint32 Id);

protected:
	virtual void Tick(float DeltaSeconds) override;

private:
	void UpdateStatusLamps();
	USceneComponent* Build(EStructureType Type, UMaterialInterface* Override);
	UStaticMeshComponent* Box(USceneComponent* Parent, UMaterialInterface* M, const FVector& Center, const FVector& Size);
	/** The status light of the machine Build last made, if it has one. */
	UStaticMeshComponent* BuiltLamp = nullptr;
	void PlaceComponent(USceneComponent* C, const FVector3d& Position, const FVector3d& Up, const FVector3d& Forward);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TObjectPtr<AStellarWorld> Planet;
	UPROPERTY(Transient)
	TObjectPtr<APlanetTerrainActor> Terrain;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Cube;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Concrete;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> ConcreteDark;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Accent;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Steel;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Lamp;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> GhostValid;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> GhostInvalid;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Selected;

	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<USceneComponent>> Visuals;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Previews;
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Selection;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> LampWorking;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> LampStarved;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> LampDisconnected;
	/** Each machine's status light, and the status it shows. */
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<UStaticMeshComponent>> StatusLamps;
	TMap<uint32, uint8> ShownStatus;

	FStructureSet Set;
	TSharedPtr<FFactory> Factory;
	/** The factory runs at a fixed step, so it behaves the same at any frame rate. */
	double FactoryClock = 0;
	uint32 HighlightId = 0;
};
