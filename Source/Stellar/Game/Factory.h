#pragma once

#include "CoreMinimal.h"
#include "Game/Items.h"
#include "Game/Structures.h"

/**
 * Milestone 1's surface factory, engine-free (port of the Godot ShipSim's crafters, minus the
 * ship): machines keep local input and output buffers and only ever touch their own buffers.
 * Items reach a machine through a declared port, either along a link (a port docked against
 * another structure's port) or carried there and delivered by hand or, later, by a hauler. There
 * is no shared pool: aggregate stock is visible for planning (Aggregate) but nothing consumes it.
 *
 * Identity: a node's ID is its structure's ID; a port is (structure ID, port index), both stable.
 * Links are derived from where structures stand (Relink), so they are not saved.
 */

/** What a port does. Storage ports both supply and accept (a depot's loading door). */
enum class EPortKind : uint8
{
	Input,
	Output,
	Storage,
};

/** A port's place on its structure: local frame (X forward, Y right, Z up, metres, from the structure's origin). */
struct FPortSpec
{
	EPortKind Kind = EPortKind::Storage;
	FVector3d Local = FVector3d::ZeroVector;
	/** The way the port faces (local); docked ports face each other. */
	FVector3d Normal = FVector3d(1, 0, 0);
};

struct FPortRef
{
	uint32 Structure = 0;
	uint8 Index = 0;

	bool operator==(const FPortRef& Other) const { return Structure == Other.Structure && Index == Other.Index; }
	friend uint32 GetTypeHash(const FPortRef& P) { return HashCombine(::GetTypeHash(P.Structure), ::GetTypeHash(P.Index)); }
};

/** Items flow From (an output or storage port) To (an input or storage port). */
struct FPortLink
{
	FPortRef From;
	FPortRef To;
};

/** One processing recipe: inputs to outputs on a machine type, over time (Godot Recipes.cs). */
struct FRecipe
{
	const TCHAR* Id = TEXT("");
	const TCHAR* Name = TEXT("");
	EStructureType Machine = EStructureType::Count;
	TArray<TPair<EItemType, int32>> In;
	TArray<TPair<EItemType, int32>> Out;
	double Seconds = 1;
};

namespace Recipes
{
	/** The production graph, in preference order (crushed ore before raw ore, as in Godot). */
	STELLAR_API const TArray<FRecipe>& All();
	STELLAR_API int32 IndexOf(const FString& Id);
	/** Whether any recipe of this machine type consumes Item. */
	STELLAR_API bool Accepts(EStructureType Machine, EItemType Item);
}

enum class EMachineStatus : uint8
{
	/** Not a machine (storage), or nothing to report. */
	Idle,
	Working,
	/** Linked to a supply, but nothing it can use is arriving. */
	Starved,
	/** No supply linked to its input port: only hand deliveries reach it. */
	Disconnected,
	/** A finished run waits for room in the output buffer. */
	Blocked,
};

/** A structure's factory state: a depot's stock, or a machine's buffers and current run. */
struct FFactoryNode
{
	uint32 Id = 0;
	EStructureType Type = EStructureType::Count;
	/** A machine's input buffer, or a depot's stock. */
	FInventory Input;
	/** A machine's output buffer (empty for storage). */
	FInventory Output;
	/** The recipe being run (index into Recipes::All), its inputs already consumed; -1 when idle. */
	int32 Running = -1;
	double Progress = 0;

	// Transient: recomputed by Tick.
	EMachineStatus Status = EMachineStatus::Idle;
	double PullBudget = 0;
	double PushBudget = 0;

	/** Everything the node holds, counting a run's consumed inputs (what removal would lose). */
	int32 Holds() const;
};

class STELLAR_API FFactory
{
public:
	/** Items per second one port can move along a link. */
	static constexpr double LinkRate = 4.0;
	/** How far apart two docked ports may be, across and along the ground. */
	static constexpr double DockAcross = 0.75;
	static constexpr double DockHeight = 1.2;
	static constexpr int32 DepotCapacity = 400;
	static constexpr int32 MachineBufferCapacity = 24;

	static TArray<FPortSpec> PortsOf(EStructureType Type);
	static bool HasNode(EStructureType Type) { return PortsOf(Type).Num() > 0; }
	static bool IsMachine(EStructureType Type) { return Type == EStructureType::Refinery; }
	static const TCHAR* StatusName(EMachineStatus Status);
	/** A port's position and facing in the planet frame. */
	static void PortFrame(const FStructure& S, const FPortSpec& Port, FVector3d& OutPosition, FVector3d& OutNormal);

	/** Add nodes for new structures, drop nodes whose structure is gone, then Relink. */
	void Sync(const FStructureSet& Structures);
	/** Rebuild links from docked ports. */
	void Relink(const FStructureSet& Structures);

	FFactoryNode* Find(uint32 Id);
	const FFactoryNode* Find(uint32 Id) const;
	const TArray<FFactoryNode>& Nodes() const { return Items; }
	const TArray<FPortLink>& Links() const { return LinkList; }
	bool IsLinked(const FPortRef& From, const FPortRef& To) const;
	/** Whether anything is linked to this machine's input port. */
	bool HasSupply(uint32 Machine) const;

	/** Move items along a link; returns how many moved (0 without a link, or for items the target cannot take). */
	int32 Transfer(const FPortRef& From, const FPortRef& To, EItemType Item, int32 Amount);
	/** A carrier standing at the structure hands items in (a depot's stock, or a machine's input if a recipe uses them). */
	int32 Deliver(FInventory& Carrier, uint32 Target, EItemType Item, int32 Amount);
	/** A carrier standing at the structure takes items out (a depot's stock, or a machine's output). */
	int32 Collect(uint32 Source, FInventory& Carrier, EItemType Item, int32 Amount);

	/** Advance: pull along links into input buffers, run recipes, push outputs along links. */
	void Tick(double Dt);

	/** Inspect lines for a node: status, run, buffers and what its ports are linked to. */
	TArray<FString> Describe(uint32 Id, const FStructureSet& Structures) const;

	/** Every item held anywhere in the factory. For planning only: nothing consumes from it. */
	FInventory Aggregate() const;

	void Serialize(FArchive& Ar);
	/** Whether every node matches a structure of the right type (a loaded factory against its structures). */
	bool MatchesStructures(const FStructureSet& Structures) const;

private:
	FInventory* PortInventory(const FPortRef& Port, EPortKind& OutKind);
	int32 MoveInto(FInventory& From, FFactoryNode& To, EPortKind ToKind, EItemType Item, int32 Amount);
	static FFactoryNode MakeNode(uint32 Id, EStructureType Type);
	void RebuildIndex();

	TArray<FFactoryNode> Items;
	TArray<FPortLink> LinkList;
	/** Derived, never saved: node ID to index in Items. */
	TMap<uint32, int32> ById;
};
