#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Game/Roads.h"
#include "Game/Hauler.h"
#include "InstanceDataTypes.h"
#include "Structures.generated.h"

class AStellarWorld;
class APlanetTerrainActor;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UAudioComponent;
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
	/** Transient invalidation for derived geometry: add/remove/relocate/load, not label changes. */
	uint32 GetGeometryRevision() const { return GeometryRevision; }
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
	uint32 GeometryRevision = 1;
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
	/** Replace the structures, factory and roads (after loading). */
	void Restore(FStructureSet&& InSet, FFactory&& InFactory, FRoadSet&& InRoads);
	/** Replace the structures, factory, roads and haulers (after loading). */
	void Restore(FStructureSet&& InSet, FFactory&& InFactory, FRoadSet&& InRoads, FHaulerSet&& InHaulers);

	// ---- haulers (milestone 1, item 10; see Hauler.h; HaulerVisuals.cpp) ----
	FHaulerSet& GetHaulers() { return Haulers; }
	const FHaulerSet& GetHaulers() const { return Haulers; }
	/** Whether a hauler can run from Source to Target (both depots or machines, not the same). */
	bool CheckHauler(uint32 Source, uint32 Target, FString& OutWhy) const;
	/** A hauler starting at the source's stop, free (authored, god mode); 0 if the pair is invalid. */
	uint32 PlaceHauler(uint32 Source, uint32 Target);
	/** Pay FHaulerSet::Cost from Bag (unless bFree) and place it; 0 with a reason if refused. */
	uint32 PlaceHaulerPaid(uint32 Source, uint32 Target, FInventory& Bag, bool bFree, FString& OutWhy);
	/** Dismantle a hauler: its cargo and half its cost go to Bag, refused if they do not fit (nothing is lost). */
	bool RemoveHaulerPaid(uint32 Id, FInventory& Bag, bool bFree, FString& OutWhy);
	/** Give a hauler a new loop (free; it keeps its cargo); false with a reason if the pair is invalid. */
	bool ProgramHauler(uint32 Id, uint32 Source, uint32 Target, const FCargoProgram& Program, FString& Why);
	bool ReassignHauler(uint32 Id, uint32 Source, uint32 Target, FString& OutWhy);
	/**
	 * Test-only: run the factory and haulers this many times faster than real time (the gate run
	 * uses it to fit the milestone's loop into a short session). 1 in play.
	 */
	void SetSimulationSpeed(double Speed) { SimulationSpeed = FMath::Clamp(Speed, 0.0, 20.0); }
	double GetSimulationSpeed() const { return SimulationSpeed; }
	/** The hauler within Radius of P (nearest), or 0. */
	uint32 HaulerAt(const FVector3d& P, double Radius = 4.0) const;
	/** Every item on site, depots, machines and haulers' cargo. View only: nothing consumes from it. */
	FInventory SiteStock() const;
	/** The test site's authored logistics: its roads and a hauler from the pit-head depot to the ore depot. */
	void PlaceSiteLogistics(const struct FTestSitePlan& Plan);

	// ---- paid construction (milestone 1, item 9; see Construction.h) ----
	/** Place and pay from Bag (nothing is taken when the placement fails). bFree: god mode and
	 * authored layouts. OutWhy explains a refusal. Returns the new ID, or 0. */
	uint32 PlacePaid(const FPlacementCheck& Where, EStructureType Type, FInventory& Bag, bool bFree, FString& OutWhy);
	/** Remove and refund half its cost into Bag; refused while it holds items or when the refund
	 * does not fit (so nothing is lost). */
	bool RemovePaid(uint32 Id, FInventory& Bag, bool bFree, FString& OutWhy);

	// ---- roads ----
	const FRoadSet& GetRoads() const { return Roads; }
	/** A road from Start to End (points on the ground), snapped when bSnap: the start to a road end
	 * or a pad edge, the heading to 15 degree steps and the length to 2 m. Fills the cost. */
	FRoadCheck CheckRoad(const FVector3d& Start, const FVector3d& End, bool bSnap) const;
	FVector3d SnapFoundationStart(const FVector3d& Point) const;
	FVector3d SnapFloorCorner(const FVector3d& Point) const;
	FFloorCheck CheckFloorArea(const FVector3d& Start,const FVector3d& Aim) const;
	FFloorCheck CheckFloor(const FFoundationFloor& Floor) const;
	uint32 PlaceFloorPaid(const FFloorCheck& Check,FInventory& Bag,bool Free,FString& Why);
	bool RemoveFloorPaid(uint32 Id,FInventory& Bag,bool Free,FString& Why);
	void ShowFloorPreview(const FFloorCheck& Check);
	void HideFloorPreview();
	bool TraceBuilt(const FVector3d& From,const FVector3d& Dir,double Reach,FVector3d& Hit) const;
	FRoadCheck CheckFoundationPanel(const FVector3d& Start,const FVector3d& Aim,double HeightOffset=0) const;
	/** Snap a road start: an existing road end within 4 m, else the middle of the nearest pad
	 * edge within 6 m, else the point itself. */
	FVector3d SnapRoadStart(const FVector3d& Point) const;
	/** Build a checked road: records it, draws it and queues the grading of its bed. */
	uint32 PlaceRoad(const FRoadCheck& Check);
	uint32 PlaceRoadPaid(const FRoadCheck& Check, FInventory& Bag, bool bFree, FString& OutWhy);
	bool RemoveRoad(uint32 Id);
	bool RemoveRoadPaid(uint32 Id, FInventory& Bag, bool bFree, FString& OutWhy);
	/** Road beds waiting to be graded (they go to the terrain one at a time). */
	bool IsGradingPending() const { return PendingGrades.Num() > 0; }
	/** The road preview: a translucent slab along the checked segment. */
	void ShowRoadPreview(const FRoadCheck& Check);
	void HideRoadPreview();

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

	// ---- diagnostics (tests) ----
	/** Instance batches drawing the placed structures (one per region, material and shadow flag). */
	int32 NumVisualBatches() const { return Batches.Num(); }
	/** Box instances drawing the placed structures (status lamps excluded). */
	int32 NumVisualInstances() const;
	/** Box instances drawing one structure. */
	int32 NumVisualInstances(uint32 Id) const;
	/** Box instances drawing the roads. */
	int32 NumRoadInstances() const;
	/** Components drawing the haulers (each a node and its boxes). */
	int32 NumHaulerComponents() const;
	double GetHaulerWheelMs() const {return HaulerWheelMs;}
	int32 GetHaulerWheelInstances() const {return HaulerWheelInstances;}
	double GetHaulerPresentationMs() const { return HaulerPresentationMs; }
	int32 GetHaulerGroundQueries() const { return HaulerGroundQueries; }
	bool GetHaulerVisualPose(uint32 Id, FTransform& Pose) const;
	/** A machine's status light (a component of its own, so its material can change), or null. */
	UStaticMeshComponent* GetStatusLamp(uint32 Id) const;

protected:
	virtual void Tick(float DeltaSeconds) override;

private:
	/** One box of a structure's kit, in its local frame (X forward, Y right, Z up, metres, origin
	 * at the ground). */
	struct FBoxSpec
	{
		UMaterialInterface* Material = nullptr;
		FVector Center = FVector::ZeroVector;
		FVector Size = FVector::OneVector;
		/** The machine status light: drawn as its own component so its colour can change. */
		bool bStatusLamp = false;
	};
	/** The boxes a structure type is built from (the brutalist kit). */
	void Describe(EStructureType Type, TArray<FBoxSpec>& Out) const;

	/** One placed box instance, so a structure's instances can be retired exactly. */
	struct FBoxInstance
	{
		UInstancedStaticMeshComponent* Batch = nullptr;
		FPrimitiveInstanceId Id;
	};
	/** Draw a placed structure into the shared instance batches (and its status light, if any). */
	void AddVisuals(const FStructure& S);
	void RemoveVisuals(uint32 Id);
	/** The boxes a road is drawn with, in its local frame (X along it, origin at the middle of its
	 * surface): the slab and the edge markings. */
	void DescribeRoad(const FRoad& Road, TArray<FBoxSpec>& Out) const;
	/** The world transform of a road's local frame (tilted with its grade). */
	FTransform RoadFrame(const FRoad& Road) const;
	void AddRoadVisuals(const FRoad& Road);
	void RefreshFloorVisuals();
	TArray<FBoxInstance> FloorVisuals;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> FloorPreviews;
	void RemoveRoadVisuals(uint32 Id);
	bool RoadIsOccupied(const FRoad& Road) const;
	/** Junction pads and stop lines (milestone 2), redrawn whenever the roads change. */
	void UpdateJunctionVisuals();
	/** Add box instances in the batches of the region around a frame. */
	void AddInstances(const FTransform& Frame, const TArray<FBoxSpec>& Boxes, TArray<FBoxInstance>& Out);
	UInstancedStaticMeshComponent* Batch(const FIntVector& Region, UMaterialInterface* Material, bool bShadow);
	/** The world transform of a structure's local frame. */
	FTransform Frame(const FVector3d& Position, const FVector3d& Up, const FVector3d& Forward) const;

	void UpdateStatusLamps();
	/** Audio: a refinery hums while it works (Game/Ambience). */
	void UpdateMachineHums();
	/** A structure as components (placement previews and the selection outline, which are few and
	 * need their own visibility, scale and translucent material). Override replaces every material. */
	USceneComponent* Build(EStructureType Type, UMaterialInterface* Override);
	UStaticMeshComponent* Box(USceneComponent* Parent, UMaterialInterface* M, const FVector& Center, const FVector& Size);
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
	TObjectPtr<UStaticMesh> RobotBody;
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

	static constexpr double RegionSize = 1000.0;
	/** Instance batches, keyed by region (1 km cells of world space: instance transforms stay
	 * small and precise), material and whether they cast shadows. */
	struct FBatchKey
	{
		FIntVector Region;
		UMaterialInterface* Material = nullptr;
		bool bShadow = true;
		bool operator==(const FBatchKey& O) const { return Region == O.Region && Material == O.Material && bShadow == O.bShadow; }
		friend uint32 GetTypeHash(const FBatchKey& K)
		{
			return HashCombine(HashCombine(GetTypeHash(K.Region), ::GetTypeHash(K.Material)), ::GetTypeHash(K.bShadow));
		}
	};
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> AllBatches;
	TMap<FBatchKey, UInstancedStaticMeshComponent*> Batches;
	/** Each placed structure's box instances. */
	TMap<uint32, TArray<FBoxInstance>> Visuals;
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
	/** Each refinery's working hum (only with sound on). */
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<UAudioComponent>> MachineHums;
	TSet<uint32> HumsOn;

	FStructureSet Set;
	FRoadSet Roads;
	/** Each road's box instances. */
	TMap<uint32, TArray<FBoxInstance>> RoadVisuals;
	TArray<FBoxInstance> JunctionVisuals;
	uint32 JunctionRevision = 0;
	/** Road bed gradings not yet handed to the terrain (it takes one edit at a time). */
	TArray<FEditOp> PendingGrades;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> RoadSurface;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Rubber;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> RoadMarking;
	/** The road preview: valid and invalid slabs, each a node with three boxes. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> RoadPreviews;
	FHaulerSet Haulers;
	double SimulationSpeed = 1.0;
	/** Each hauler drawn as a small set of components under one node (it moves every frame). */
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<USceneComponent>> HaulerVisuals;
	/** Each hauler's cargo heap and roof light (scaled and recoloured as it works). */
	TMap<uint32, TPair<UStaticMeshComponent*, UStaticMeshComponent*>> HaulerParts;
	TMap<uint32,TArray<UInstancedStaticMeshComponent*>> HaulerWheelBatches;
	TMap<uint32,double> HaulerWheelAngles;
	TMap<UInstancedStaticMeshComponent*,TArray<FTransform>> WheelTransforms;
	void AddHaulerVisuals(const FHauler& H);
	void RemoveHaulerVisuals(uint32 Id);
	struct FHaulerPoseInput
	{
		FVector3d Position=FVector3d::ZeroVector, Heading=FVector3d::ZeroVector;
		uint32 TerrainVersion=MAX_uint32, RoadVersion=MAX_uint32;
	};
	TMap<uint32,FHaulerPoseInput> HaulerPoseInputs;
	FTransform HaulerPlanetFrame=FTransform::Identity;
	double HaulerPresentationMs = 0,HaulerWheelMs=0;
	int32 HaulerWheelInstances=0;
	int32 HaulerGroundQueries = 0;
	void UpdateHaulerVisuals();
	TSharedPtr<FFactory> Factory;
	/** The factory runs at a fixed step, so it behaves the same at any frame rate. */
	double FactoryClock = 0;
	uint32 HighlightId = 0;
};
