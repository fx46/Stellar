#pragma once

#include "CoreMinimal.h"
#include "Game/Items.h"

enum class EStructureType : uint8;

/** A bill of materials: items and counts. */
using FBuildCost = TArray<TPair<EItemType, int32>>;

/**
 * What construction costs (milestone 1, item 9), engine-free. Building is paid from what the
 * astronaut carries; dismantling returns half of every material, rounded down (the Godot
 * BuildController's rule). Payments and refunds are all-or-nothing, so no item is ever created
 * or lost by a refused action.
 *
 * Balance, following the Godot ship costs where they exist: concrete work (pads, roads, depot
 * shells, beacon footings) is paid in Stone, which every bite of regolith yields; steel parts in
 * Iron Ingots, which the test site's refinery chain makes from mined ore. A refinery costs the
 * 14 ingots the Godot refinery module costs, so the first one is the test site's and more are an
 * expedition's worth of smelting.
 */
namespace Construction
{
	/** Stone per metre of a 6 m road (scales with width). */
	constexpr double RoadStonePerMetre = 1.5;

	STELLAR_API FBuildCost CostOf(EStructureType Type);
	STELLAR_API FBuildCost RoadCost(double Length, double Width);
	/** Half of every material, rounded down. */
	STELLAR_API FBuildCost RefundOf(const FBuildCost& Cost);

	/** Whether the bag holds the whole bill. */
	STELLAR_API bool CanPay(const FInventory& Bag, const FBuildCost& Cost);
	/** Take the whole bill, or nothing. */
	STELLAR_API bool Pay(FInventory& Bag, const FBuildCost& Cost);
	/** Whether the whole bill fits in the bag. */
	STELLAR_API bool CanReceive(const FInventory& Bag, const FBuildCost& Cost);
	/** Put the whole bill in, or nothing. */
	STELLAR_API bool Receive(FInventory& Bag, const FBuildCost& Cost);

	/** "24 Stone + 4 Iron Ingot"; with Have: "24 Stone (have 10) + ...". "free" when empty. */
	STELLAR_API FString Describe(const FBuildCost& Cost, const FInventory* Have = nullptr);
	STELLAR_API int32 Total(const FBuildCost& Cost);
}
