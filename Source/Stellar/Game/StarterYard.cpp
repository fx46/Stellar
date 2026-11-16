#include "Game/StellarWorld.h"
#include "Game/Structures.h"
#include "Game/Factory.h"
#include "Game/StandIns.h"
#include "Game/ExcavationFrontier.h"
#include "Game/QuarryDressing.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Terrain/RockScatter.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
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
	// Every panel end is a real network socket, including the starter's south-facing branch.
	for(int32 X=-12;X<12;X+=6)
	{
		const auto Deck=Structures->CheckRoad(YardAt(X,0),YardAt(X+6,0),false);
		if(Deck.bValid)Structures->PlaceRoad(Deck);
	}
	const auto Branch=Structures->CheckRoad(YardAt(0,0),YardAt(0,-6),false);
	if(Branch.bValid)Structures->PlaceRoad(Branch);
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
	auto* Steel=SolidMaterial(FLinearColor(.17f,.19f,.20f),.43f,.82f);
	auto* Paint=SolidMaterial(FLinearColor(.40f,.29f,.10f),.61f,.25f);
	auto* Dark=Mat(.045f,.055f,.06f,.3f);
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
	// Roof seams, drainage lip and open service truss; no extra scene components per detail.
	for(double X:{-1.8,-.9,0.,.9,1.8}) Kit.Box(Steel,FVector(X,0,2.925),FVector(.025,4.,.035));
	for(double Y:{-1.96,1.96}) Kit.Box(Dark,FVector(0,Y,2.86),FVector(5.35,.055,.20));
	for(double X:{-2.5,2.5})
	{
		Kit.BeamBetween(Steel,FVector(X,-1.8,2.65),FVector(X,-1.1,2.25),.07);
		Kit.BeamBetween(Steel,FVector(X,1.8,2.65),FVector(X,1.1,2.25),.07);
		for(double Y:{-1.8,1.8})Kit.Box(Paint,FVector(X,Y,.12),FVector(.34,.34,.24));
	}
	// Socket plates and tethered service cable behind the battery cases.
	for(double X:{-1.1,0.,1.1})
	{
		Kit.Box(Steel,FVector(X,1.35,1.22),FVector(.32,.04,.25));
		Kit.Box(Dark,FVector(X,1.32,1.22),FVector(.16,.035,.12));
		Kit.PipeBetween(Dark,FVector(X,1.3,1.2),FVector(X,1.08,1.02),.018);
		for(double Y:{.38,1.02})Kit.Box(Steel,FVector(X,Y,1.14),FVector(.055,.06,.23));
	}
	// A replaceable wheel and an exposed square receiver make the bench read as robot assembly.
	Kit.Box(Dark,FVector(.2,-.73,.55),FVector(1.15,.65,.12));
	for(double X:{-.27,.67})for(double Y:{-.96,-.50})Kit.Box(Steel,FVector(X,Y,.25),FVector(.06,.06,.50));
	Kit.Box(Paint,FVector(.2,-.73,.72),FVector(.68,.48,.21));
	for(double X:{-.12,.52})
	{
		Kit.Box(Steel,FVector(X,-1.,.72),FVector(.16,.06,.17));
		Kit.Box(Dark,FVector(X,-1.04,.72),FVector(.08,.025,.08));
	}
	if(auto* Tire=LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Visual/Meshes/SM_Frontier_Tire.SM_Frontier_Tire")))
		Kit.Mesh(Tire,Dark,FVector(1.3,-.8,.31),FVector(.58,.22,.58));
	if(auto* Wheel=LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Visual/Meshes/SM_Frontier_Wheel.SM_Frontier_Wheel")))
		Kit.Mesh(Wheel,Steel,FVector(1.3,-.88,.31),FVector(.52,.07,.52));
	for(int32 I=0;I<5;++I) Kit.Box(Steel,FVector(-1.25+I*.16,.1,.955),FVector(.09,.30,.035));
	Kit.PipeBetween(Dark,FVector(-2.1,-.7,.18),FVector(-2.1,1.35,.18),.025);
	Kit.PipeBetween(Dark,FVector(-2.1,1.35,.18),FVector(1.1,1.35,.18),.025);
	// Bench service rail, removable sensor head and a cable reel; shared static kit batches.
	Kit.Box(Steel,FVector(0,1.45,1.8),FVector(3.1,.08,.10));
	for(int32 I=0;I<4;++I)
	{
		const double X=-1.15+I*.36;
		Kit.Box(Dark,FVector(X,1.40,1.58),FVector(.09,.09,.36));
		Kit.Box(Steel,FVector(X,1.40,1.40),FVector(.16,.08,.07));
		Kit.Cyl(Steel,FVector(X,1.40,1.80),.045,.12,FRotator(90,0,0));
	}
	Kit.Box(Paint,FVector(.72,.70,1.50),FVector(.42,.30,.25));
	Kit.Box(Dark,FVector(.72,.53,1.50),FVector(.34,.04,.16));
	for(double X:{.63,.81})Kit.Box(Glow,FVector(X,.505,1.50),FVector(.055,.012,.055));
	Kit.Cyl(Dark,FVector(1.60,.75,.34),.23,.30,FRotator(90,0,0));
	for(double Y:{.58,.92})Kit.Cyl(Steel,FVector(1.60,Y,.34),.27,.035,FRotator(90,0,0));
	Kit.PipeBetween(Dark,FVector(1.60,.75,.18),FVector(1.85,.2,.12),.022);
	Kit.Box(Steel,FVector(0,1.65,2.65),FVector(4.4,.16,.10));
	for(double X:{-1.8,-.6,.6,1.8})Kit.BeamBetween(Steel,FVector(X,1.65,2.65),FVector(X,1.65,2.83),.04);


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
	const bool Pad=Structures->GetSet().Nearest(EStructureType::FoundationPad,YardAt(0,7),.3)!=nullptr;
	const auto* Floor=Structures->GetRoads().FloorAt(YardAt(0,7));
	const bool Supported=bStarterYard&&(Pad||Floor);
	StarterProps->SetActorHiddenInGame(!Supported);
	if(Supported)
	{
		auto Ground=YardAt(0,7,.6);
		if(!Pad&&Floor){Ground=YardAt(0,7)-Floor->Up()*Floor->Local(YardAt(0,7)).Z+Floor->Up()*.05;}
		StarterProps->SetActorLocation(Terrain->PlanetToWorld(Ground));
	}
}
