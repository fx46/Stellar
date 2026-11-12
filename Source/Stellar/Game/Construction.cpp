#include "Game/Construction.h"
#include "Game/Structures.h"

FBuildCost Construction::CostOf(EStructureType Type)
{
	switch (Type)
	{
	case EStructureType::FoundationPad: return {{EItemType::Stone, 24}};
	case EStructureType::Depot: return {{EItemType::Stone, 30}, {EItemType::IronIngot, 4}};
	case EStructureType::Beacon: return {{EItemType::Stone, 6}};
	case EStructureType::Refinery: return {{EItemType::Stone, 20}, {EItemType::IronIngot, 14}};
	default: return {};
	}
}

FBuildCost Construction::RoadCost(double Length, double Width)
{
	const int32 Stone = FMath::Max(1, FMath::CeilToInt32(FMath::Max(0.0, Length) * RoadStonePerMetre * FMath::Max(0.0, Width) / 6.0 - 1e-6));
	return {{EItemType::Stone, Stone}};
}

FBuildCost Construction::RefundOf(const FBuildCost& Cost)
{
	FBuildCost Out;
	for (const TPair<EItemType, int32>& Line : Cost)
		if (Line.Value / 2 > 0)
			Out.Add({Line.Key, Line.Value / 2});
	return Out;
}

bool Construction::CanPay(const FInventory& Bag, const FBuildCost& Cost)
{
	for (const TPair<EItemType, int32>& Line : Cost)
		if (Bag.Count(Line.Key) < Line.Value)
			return false;
	return true;
}

bool Construction::Pay(FInventory& Bag, const FBuildCost& Cost)
{
	if (!CanPay(Bag, Cost))
		return false;
	for (const TPair<EItemType, int32>& Line : Cost)
		Bag.Remove(Line.Key, Line.Value);
	return true;
}

bool Construction::CanReceive(const FInventory& Bag, const FBuildCost& Cost)
{
	return Total(Cost) <= Bag.FreeSpace();
}

bool Construction::Receive(FInventory& Bag, const FBuildCost& Cost)
{
	if (!CanReceive(Bag, Cost))
		return false;
	for (const TPair<EItemType, int32>& Line : Cost)
		Bag.Add(Line.Key, Line.Value);
	return true;
}

FString Construction::Describe(const FBuildCost& Cost, const FInventory* Have)
{
	if (Cost.Num() == 0)
		return TEXT("free");
	TArray<FString> Parts;
	for (const TPair<EItemType, int32>& Line : Cost)
		Parts.Add(Have != nullptr ? FString::Printf(TEXT("%d %s (have %d)"), Line.Value, Items::NameOf(Line.Key), Have->Count(Line.Key))
								  : FString::Printf(TEXT("%d %s"), Line.Value, Items::NameOf(Line.Key)));
	return FString::Join(Parts, TEXT(" + "));
}

int32 Construction::Total(const FBuildCost& Cost)
{
	int32 N = 0;
	for (const TPair<EItemType, int32>& Line : Cost)
		N += Line.Value;
	return N;
}
