// Structure visuals: placed structures draw as instances in shared batches, not one component per
// box; removal and rebuilding retire exactly a structure's own instances.
// Run with the rest: Automation RunTests Stellar

#include "Misc/AutomationTest.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Game/StellarWorld.h"
#include "Game/ExcavationFrontier.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Terrain/PlanetTerrainActor.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags StructureVisualFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStellarStructureInstances, "Stellar.Visual.StructureInstances", StructureVisualFlags)
bool FStellarStructureInstances::RunTest(const FString&)
{
	const UWorld::InitializationValues Init =
		UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	if (!TestNotNull(TEXT("test world"), World))
		return false;
	AStellarWorld* Planet = AStellarWorld::Get(World); // builds the test site
	AStructuresActor* Actor = Planet->GetStructures();
	const FStructureSet& Set = Actor->GetSet();
	const int32 Structures = Set.All().Num();
	TestTrue(TEXT("the test site has structures"), Structures >= 5);

	int32 Machines = 0;
	for (const FStructure& S : Set.All())
	{
		TestTrue(*FString::Printf(TEXT("%s #%u is drawn"), FStructureSet::NameOf(S.Type), S.Id), Actor->NumVisualInstances(S.Id) > 0);
		const bool bMachine = S.Type == EStructureType::Refinery;
		TestEqual(*FString::Printf(TEXT("%s #%u status light"), FStructureSet::NameOf(S.Type), S.Id), Actor->GetStatusLamp(S.Id) != nullptr, bMachine);
		Machines += bMachine ? 1 : 0;
	}
	const int32 Components = Actor->GetComponents().Num();
	const int32 Instances = Actor->NumVisualInstances();
	// Before batching, each structure was a scene node plus one component per box (lights included).
	const int32 OldComponents = 1 + Structures + Instances + Machines;
	UE_LOG(LogTemp, Display, TEXT("StructureInstances: %d structures, %d box instances in %d batches, %d components on the actor (was %d)"),
		Structures, Instances, Actor->NumVisualBatches(), Components, OldComponents);
	// Root + batches + one light per machine: nothing per box. (Haulers move every frame and are
	// drawn as a few components each, apart from the batches.)
	TestEqual(TEXT("components are batches, lights, haulers and the root"), Components,
		1 + Actor->NumVisualBatches() + Machines + Actor->NumHaulerComponents());
	TestTrue(TEXT("batches are fewer than boxes"), Actor->NumVisualBatches() < Instances);


	// Save/teleport footing must see the service deck, not just the rock underneath.
	if (const auto* Frontier=Planet->GetFrontier())
	{
		FVector3d Hit;
		TestTrue(TEXT("service deck is traceable for save/load footing"),Frontier->Trace(Frontier->At(5,10,6),-Planet->GetTestSite().Up,8,Hit));
		TestTrue(TEXT("trace lands on the gallery deck"),FVector3d::Dist(Hit,Frontier->At(5,10,3.06))<.03);
	}
	// Paid spawn rejection is resource-neutral, and an occupied road remains intact.
	if(Actor->GetHaulers().All().Num()>0 && Actor->GetRoads().All().Num()>0)
	{
		const FHauler Original=Actor->GetHaulers().All()[0];
		FInventory Bag;Bag.Add(EItemType::IronIngot,100);Bag.Add(EItemType::Stone,100);FString Why;
		TestEqual(TEXT("a second hauler cannot spawn on the occupied loading bay"),Actor->PlaceHaulerPaid(Original.Source,Original.Target,Bag,false,Why),uint32(0));
		TestEqual(TEXT("rejected spawn refunds its iron"),Bag.Count(EItemType::IronIngot),100);
		TestEqual(TEXT("rejected spawn refunds its stone"),Bag.Count(EItemType::Stone),100);
		const FRoad Road=Actor->GetRoads().All()[0];auto* H=Actor->GetHaulers().Find(Original.Id);
		H->Position=(Road.Start+Road.End)*.5;H->Heading=Road.Axis();
		TestFalse(TEXT("occupied road cannot be dismantled"),Actor->RemoveRoadPaid(Road.Id,Bag,false,Why));
		TestNotNull(TEXT("occupied road remains in the network"),Actor->GetRoads().Find(Road.Id));
		TestEqual(TEXT("refused road removal issues no refund"),Bag.Count(EItemType::Stone),100);
		*H=Original;
	}
	// More of the same kind adds instances, not components: a 7 x 7 field of foundations.
	{
		const FStructure& First = Set.All()[0];
		const FVector3d Side = First.Up.Cross(First.Forward);
		// The first pad may open batches for materials the site did not use yet; the rest add none.
		int32 AfterFirst = -1;
		for (int32 I = 0; I < 7; I++)
			for (int32 J = 0; J < 7; J++)
			{
				FPlacementCheck Where;
				Where.bValid = true;
				Where.Up = First.Up;
				Where.Forward = First.Forward;
				Where.Position = First.Position + First.Up * 60 + First.Forward * (I * 8.0) + Side * (J * 8.0);
				Actor->Place(Where, EStructureType::FoundationPad);
				if (AfterFirst < 0)
					AfterFirst = Actor->GetComponents().Num();
			}
		TestTrue(TEXT("the first pad opens at most two batches"), AfterFirst <= Components + 2);
		TestEqual(TEXT("48 more pads add no component"), Actor->GetComponents().Num(), AfterFirst);
		TestEqual(TEXT("49 pads add their instances"), Actor->NumVisualInstances(), Instances + 49 * 5);
		UE_LOG(LogTemp, Display, TEXT("StructureInstances: with 49 more pads, %d structures in %d components (was %d)"), Set.All().Num(),
			Actor->GetComponents().Num(), 1 + Set.All().Num() + Actor->NumVisualInstances() + Machines);
	}
	const int32 InstancesNow = Actor->NumVisualInstances();

	// Removing an empty depot retires exactly its instances.
	uint32 Depot = 0;
	for (const FStructure& S : Set.All())
		if (S.Type == EStructureType::Depot && Actor->GetFactory().Find(S.Id) != nullptr && Actor->GetFactory().Find(S.Id)->Holds() == 0)
			Depot = S.Id;
	if (TestTrue(TEXT("an empty depot to remove"), Depot != 0))
	{
		const int32 Own = Actor->NumVisualInstances(Depot);
		TestTrue(TEXT("depot removed"), Actor->Remove(Depot));
		TestEqual(TEXT("removal retires exactly the depot's instances"), Actor->NumVisualInstances(), InstancesNow - Own);
		TestEqual(TEXT("removed depot has none left"), Actor->NumVisualInstances(Depot), 0);
	}
	int32 Drawn = 0;
	for (const UActorComponent* C : Actor->GetComponents())
		if (const UInstancedStaticMeshComponent* Batch = Cast<UInstancedStaticMeshComponent>(C))
			if (Batch->GetAttachParent() == Actor->GetRootComponent()) Drawn += Batch->GetInstanceCount();
	TestEqual(TEXT("batches hold exactly the live instances"), Drawn, Actor->NumVisualInstances() + Actor->NumRoadInstances());

	// Rebuilding (what loading does) draws the same again, without growing.
	const int32 Before = Actor->NumVisualInstances(), BatchesBefore = Actor->NumVisualBatches();
	Actor->Rebuild();
	Actor->Rebuild();
	TestEqual(TEXT("rebuild keeps the instance count"), Actor->NumVisualInstances(), Before);
	TestEqual(TEXT("rebuild reuses the batches"), Actor->NumVisualBatches(), BatchesBefore);
	for (const FStructure& S : Set.All())
		if (S.Type == EStructureType::Refinery)
			TestNotNull(TEXT("rebuilt refinery has its status light"), Actor->GetStatusLamp(S.Id));

	// Previews and selection still build (as components of their own).
	FPlacementCheck Where;
	Where.bValid = true;
	Where.Position = Set.All()[0].Position + Set.All()[0].Up * 30;
	Where.Up = Set.All()[0].Up;
	Where.Forward = Set.All()[0].Forward;
	Actor->ShowPreview(EStructureType::Refinery, Where);
	Actor->Highlight(Set.All()[0].Id);
	Actor->Highlight(0);
	Actor->HidePreview();

	World->DestroyWorld(false);
	return true;
}

#endif
