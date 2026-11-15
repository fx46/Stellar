#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Game/StandIns.h"
#include "Game/ExcavationFrontier.h"
#include "Game/QuarryDressing.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Terrain/RockScatter.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Stellar.h"
#include "Game/Ambience.h"
#include "Components/AudioComponent.h"

void AStellarWorld::BuildStarterYard(bool Bootstrap)
{
	if (bStarterBuilt) return;
	bStarterBuilt = true;
	Ambience->Setup(nullptr,nullptr);
	const auto Up = SiteUp, Fwd = SiteForward;
    Rocks->AddClearing(YardAt(0,0),33);
	if (Bootstrap)
	{
	const FEditOp Grade = FEditOp::Flatten(YardAt(0,0),Up,Fwd,34,23,8,0,8.0);
	Terrain->ApplyNow(MakeArrayView(&Grade,1));

	auto Place = [&](EStructureType Type, double X, double Y)
	{
		FPlacementCheck C; C.bValid=true; C.Position=YardAt(X,Y)+Up*FStructureSet::Lift(Type); C.Up=Up; C.Forward=Fwd;
		return Structures->Place(C,Type);
	};
	StarterSource=Place(EStructureType::Depot,-20,0);
	StarterTarget=Place(EStructureType::Depot,20,0);
	Place(EStructureType::FoundationPad,0,7);
	const auto Deck=Structures->CheckRoad(YardAt(-12,0),YardAt(12,0),false);
	if (Deck.bValid) Structures->PlaceRoad(Deck);
	FInventory Stock;
	Stock.Add(EItemType::Stone,160); Stock.Add(EItemType::IronOre,32);
	Structures->GetFactory().Deliver(Stock,StarterSource,EItemType::Stone,160);
	Structures->GetFactory().Deliver(Stock,StarterSource,EItemType::IronOre,32);
	StarterRobot=Structures->PlaceHauler(StarterSource,StarterTarget);
	if (auto* H=Structures->GetHaulers().Find(StarterRobot))
	{
		H->Program.Item=uint8(EItemType::Stone); H->Program.Batch=8;
		H->Program.bWaitForBatch=true; H->Program.bRunning=false;
	}
	}
	FDeposit Ore;
	Ore.Center=YardAt(-9,-18,-1.2); Ore.Radius=2.; Ore.Material=EGeoMaterial::IronOre; Ore.Name=TEXT("Shallow starter iron / dig from the surface");
	StarterDeposits.Add(Ore);
	if (Bootstrap)
	{
		FPlacementCheck Where; Where.bValid=true; Where.Position=YardAt(-9,-18); Where.Up=Up; Where.Forward=Fwd;
		const auto Marker=Structures->Place(Where,EStructureType::Beacon);
		Structures->GetSet().RenameBeacon(Marker,TEXT("Shallow starter iron"));
	}
	if (Bootstrap) Terrain->MutableTerrain().Field.SetDeposits(StarterDeposits);
	// An assembly bench and a small service canopy, sized against the 1.3 m robot.
	StarterProps=GetWorld()->SpawnActor<AActor>();
	auto* Base=NewObject<USceneComponent>(StarterProps); StarterProps->SetRootComponent(Base); Base->RegisterComponent();
	Base->SetWorldLocationAndRotation(Terrain->PlanetToWorld(YardAt(0,7,.6)),FRotationMatrix::MakeFromXZ(Terrain->PlanetDirToWorld(Fwd),Terrain->PlanetDirToWorld(Up)).ToQuat());
	FKit::FMeshes Meshes; Meshes.Cube=CubeMesh; Meshes.Cylinder=CylinderMesh; Meshes.Sphere=SphereMesh;
	FKit Kit(StarterProps,Base,Meshes);
	auto Mat=[&](float R,float G,float B,float Metal=0.f) { return SolidMaterial(FLinearColor(R,G,B),.72f,Metal); };
	auto* Steel=Mat(.16f,.18f,.18f,.65f); auto* Paint=Mat(.38f,.3f,.14f,.2f); auto* Dark=Mat(.055f,.065f,.07f,.2f);
	auto* Glow=SolidMaterial(FLinearColor(.38f,.66f,.7f),.6f,0,2.f);
	for (double X : {-2.5,2.5})
		for (double Y : {-1.8,1.8}) Kit.Box(Steel,FVector(X,Y,1.4),FVector(.14,.14,2.8));
	Kit.Box(Paint,FVector(0,0,2.85),FVector(5.4,4.1,.12));
	for (double X : {-2.2,2.2})
		Kit.BeamBetween(Steel,FVector(X,-1.8,2.7),FVector(X+.25,1.8,2.7),.1);
	Kit.Box(Steel,FVector(0,.7,.85),FVector(3.8,1.2,.16));
	for (double X : {-1.7,1.7}) Kit.Box(Dark,FVector(X,.7,.4),FVector(.14,.8,.8));
	for (double X : {-1.1,0.,1.1})
	{
		Kit.Box(Paint,FVector(X,.7,1.13),FVector(.68,.7,.4));
		Kit.Box(Dark,FVector(X,.7,1.35),FVector(.5,.5,.035));
		Kit.Box(Glow,FVector(X,.335,1.1),FVector(.23,.02,.035));
	}
	Kit.Box(Dark,FVector(-2.1,-.7,.65),FVector(.5,.5,1.3));
	Kit.Box(Glow,FVector(-2.1,-.96,1.1),FVector(.37,.025,.25));
	Kit.PipeBetween(Dark,FVector(-2.1,-.7,.2),FVector(-1.6,.7,.7),.035);
	Kit.Box(Steel,FVector(2.1,-.9,.24),FVector(.75,.8,.48));
	Kit.Box(Paint,FVector(2.1,-.9,.5),FVector(.8,.85,.08));
	Kit.Box(Glow,FVector(0,0,2.75),FVector(1.3,.13,.035));
}

void AStellarWorld::PrepareSavedScenario(bool Starter, bool Site, bool HasFrontier, bool Bootstrap)
{
	// Author missing scene frames/presentation BEFORE the saved terrain and inventories replace startup data.
	if (Starter && !bStarterBuilt) BuildStarterYard(Bootstrap);
	if (!Starter && (Site || HasFrontier) && !bLegacySiteBuilt)
	{
		if (Bootstrap) BuildTestSite();
		else { TestSite=FTestSitePlan::Build(Terrain->GetTerrain(),SiteSurface,SiteUp,SiteForward); bLegacySiteBuilt=true; }
	}
	if (!Starter && !bLegacyPropsBuilt) { PlaceStandIns(); bLegacyPropsBuilt=true; }
	if (Bootstrap && HasFrontier && !IsValid(Frontier))
	{
		Frontier=GetWorld()->SpawnActor<AExcavationFrontier>(); Frontier->SetupAuthored(this);
	}
	bTestSite=Site;
	bStarterYard=Starter;
}

void AStellarWorld::PrepareSavedFrontier(bool Present, bool Starter)
{
	TArray<FDeposit> Deposits=Starter?StarterDeposits:TestSite.Deposits;
	if (!Starter && Present) Deposits.Add(AExcavationFrontier::SurveyedDeposit(TestSite));
	Terrain->MutableTerrain().Field.SetDeposits(Deposits);
	if (Present && !IsValid(Frontier))
	{
		Frontier=GetWorld()->SpawnActor<AExcavationFrontier>(); Frontier->SetupRestored(this);
	}
}

void AStellarWorld::FinishSavedScenario(bool Starter)
{
	bStarterYard=Starter;
	if (LegacyRoot)
	{
		LegacyRoot->SetVisibility(!Starter,true);
		TArray<USceneComponent*> LegacyParts; LegacyRoot->GetChildrenComponents(true,LegacyParts);
		for (auto* C : LegacyParts) if (auto* Audio=Cast<UAudioComponent>(C))
		{ if (Starter) Audio->Stop(); else if (!Audio->IsPlaying()) Audio->Play(); }
	}
	RefreshStarterPresentation();
	if (IsValid(Frontier))
	{
		const bool Hide=Starter || !Frontier->GetState().bPresent;
		Frontier->SetActorHiddenInGame(Hide);
		if (auto* Dressing=Frontier->GetDressing()) Dressing->SetActorHiddenInGame(Hide);
	}
	if (Starter)
	{
		Terrain->MutableTerrain().Field.SetDeposits(StarterDeposits);
		const auto* From=Structures->GetSet().Nearest(EStructureType::Depot,YardAt(-20,0),3.);
		const auto* To=Structures->GetSet().Nearest(EStructureType::Depot,YardAt(20,0),3.);
		StarterSource=From?From->Id:0; StarterTarget=To?To->Id:0; StarterRobot=0;
		for (const auto& H : Structures->GetHaulers().All()) if (H.Source==StarterSource) { StarterRobot=H.Id; break; }
	}
}

AExcavationFrontier* AStellarWorld::GetFrontier() const { return IsValid(Frontier.Get()) ? Frontier.Get() : nullptr; }

void AStellarWorld::RefreshStarterPresentation()
{
	if (!StarterProps || !Structures) return;
	StarterSupportRevision=Structures->GetSet().GetGeometryRevision();
	const bool Supported=bStarterYard && Structures->GetSet().Nearest(EStructureType::FoundationPad,YardAt(0,7),.3);
	StarterProps->SetActorHiddenInGame(!Supported);
}
