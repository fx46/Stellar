#include "Game/Structures.h"
#include "Game/StellarWorld.h"
#include "Game/FoundationPanels.h"
#include "Terrain/PlanetTerrainActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Player/AstronautPawn.h"
#include "GameFramework/PlayerController.h"
#include "Stellar.h"

bool AStructuresActor::TraceBuilt(const FVector3d& From,const FVector3d& Dir,double Reach,FVector3d& Hit) const
{
	bool Found=Set.Trace(From,Dir,Reach,Hit);FVector3d FloorHit;
	if(Roads.TraceFloors(From,Dir,Found?FVector3d::Dist(From,Hit):Reach,FloorHit)){Hit=FloorHit;Found=true;}
	return Found;
}
FVector3d AStructuresActor::SnapFloorCorner(const FVector3d& Point) const
{
	double Best=1.5;FVector3d Joined=FVector3d::ZeroVector;bool Found=false;
	for(const auto& F:Roads.AllFloors())for(double X:{-1.,1.})for(double Y:{-1.,1.})
	{
		const auto P=F.Center+F.X()*X*F.HalfX()+F.Y()*Y*F.HalfY();const double D=FVector3d::Dist(P,Point);
		if(D<=Best){Best=D;Joined=P;Found=true;}
	}
	if(Found)return Joined;
	const auto Origin=Planet->IsStarterYard()?Planet->YardAt(0,0):Planet->SiteSurface;
	auto P=FoundationPanels::Snap(Point,Origin,Planet->SiteForward,FoundationPanels::Pitch*.5);FVector3d Hit;
	if(Terrain->GetTerrain().Trace(P+P.GetSafeNormal()*12,-P.GetSafeNormal(),30,Terrain->GetEdits(),Hit))P=Hit;
	return P;
}
FFloorCheck AStructuresActor::CheckFloorArea(const FVector3d& Start,const FVector3d& Aim) const
{
	FFoundationFloor F;const auto Up=Start.GetSafeNormal(),X=FoundationPanels::Axis(Up,Planet->SiteForward),Y=Up.Cross(X),D=Aim-Start;
	F.CellsX=FMath::Clamp(FMath::CeilToInt(FMath::Abs(D.Dot(X))/6-1e-6),3,8);F.CellsY=FMath::Clamp(FMath::CeilToInt(FMath::Abs(D.Dot(Y))/6-1e-6),3,8);
	F.Center=Start+X*(D.Dot(X)<0?-1:1)*F.HalfX()+Y*(D.Dot(Y)<0?-1:1)*F.HalfY();
	F.Forward=FoundationPanels::Axis(F.Up(),Planet->SiteForward);return CheckFloor(F);
}
FFloorCheck AStructuresActor::CheckFloor(const FFoundationFloor& F) const
{
	FFloorCheck C;C.Floor=F;C.Cost={{EItemType::Stone,F.CellsX*F.CellsY*9}};
	if(!Roads.CanAddFloor(F,C.Reason))return C;
	for(const auto& S:Set.All())
	{
		const auto L=F.Local(S.Position);const auto H=FStructureSet::HalfSize(S.Type);
		const auto Side=S.Up.Cross(S.Forward);
		const double HX=H.X*FMath::Abs(S.Forward.Dot(F.X()))+H.Y*FMath::Abs(Side.Dot(F.X()));
		const double HY=H.X*FMath::Abs(S.Forward.Dot(F.Y()))+H.Y*FMath::Abs(Side.Dot(F.Y()));
		if(FMath::Abs(L.X)<F.HalfX()+HX&&FMath::Abs(L.Y)<F.HalfY()+HY&&FMath::Abs(L.Z)<H.Z+3)
		{C.Reason=FString::Printf(TEXT("overlaps %s #%u; clear the footprint first"),FStructureSet::NameOf(S.Type),S.Id);return C;}
	}
	for(const auto& R:Roads.All())if(!R.bFloorLink&&F.OverlapsSpan(R))
	{C.Reason=TEXT("overlaps a navigation span; connect at the floor edge");return C;}
	// 5 x 5 support probes, cached by the construction tool; commit always revalidates.
	for(int32 I=0;I<5;++I)for(int32 J=0;J<5;++J)
	{
		const auto P=F.Center+F.X()*F.HalfX()*(I*.5-1)+F.Y()*F.HalfY()*(J*.5-1);FVector3d Hit;
		if(!Terrain->GetTerrain().Trace(P+F.Up()*12,-F.Up(),30,Terrain->GetEdits(),Hit))
		{C.Reason=TEXT("no ground support under this floor");return C;}
		const double Delta=(Hit-P).Dot(F.Up())+.25;C.Cut=FMath::Max(C.Cut,Delta);C.Fill=FMath::Max(C.Fill,-Delta);
	}
	if(C.Cut>Roads::MaxRelief||C.Fill>Roads::MaxRelief){C.Reason=TEXT("floor needs more than 6 m of grading; choose a smaller area or grade first");return C;}
	C.bValid=true;C.Reason=FString::Printf(TEXT("%d x %d panels / %.0f x %.0f m / cut %.1f, fill %.1f m"),F.CellsX,F.CellsY,F.HalfX()*2,F.HalfY()*2,C.Cut,C.Fill);return C;
}
uint32 AStructuresActor::PlaceFloorPaid(const FFloorCheck& Draft,FInventory& Bag,bool Free,FString& Why)
{
	const auto C=CheckFloor(Draft.Floor);if(!Draft.bValid||!C.bValid){Why=C.Reason;return 0;}
	if(!Construction::Pay(Bag,Free?FBuildCost():C.Cost)){Why=TEXT("floor needs ")+Construction::Describe(C.Cost,&Bag);return 0;}
	const auto Id=Roads.AddFloor(C.Floor);
	if(!Id){if(!Free)Construction::Receive(Bag,C.Cost);Why=TEXT("floor could not be placed");return 0;}
	const auto& F=C.Floor;
	PendingGrades.Add(FEditOp::Flatten(F.Center-F.Up()*.25,F.Up(),F.X(),F.HalfX()+2,F.HalfY()+2,8,0,2));
	RefreshFloorVisuals();Planet->RefreshStarterPresentation();return Id;
}
bool AStructuresActor::RemoveFloorPaid(uint32 Id,FInventory& Bag,bool Free,FString& Why)
{
	const auto* F=Roads.AllFloors().FindByPredicate([Id](const auto& P){return P.Id==Id;});if(!F){Why=TEXT("floor no longer exists");return false;}
	for(const auto& H:Haulers.All())if(F->Contains(H.Position,FMath::Sqrt(FMath::Square(FHaulerSet::Length)+FMath::Square(FHaulerSet::Width))*.5))
	{Why=TEXT("floor is occupied by a robot");return false;}
	for(const auto& S:Set.All())if(F->Contains(S.Position,FStructureSet::HalfSize(S.Type).GetMax()))
	{Why=TEXT("remove the supported structures first");return false;}
	if(auto* PC=GetWorld()->GetFirstPlayerController())if(auto* P=Cast<AAstronautPawn>(PC->GetPawn()))if(F->Contains(P->GetMotionState().Position,.4))
	{Why=TEXT("step off the floor before dismantling it");return false;}
	const FBuildCost Cost={{EItemType::Stone,F->CellsX*F->CellsY*9}};const auto Refund=Free?FBuildCost():Construction::RefundOf(Cost);
	if(!Construction::CanReceive(Bag,Refund)){Why=TEXT("pockets are too full for the floor refund");return false;}
	Roads.RemoveFloor(Id);Construction::Receive(Bag,Refund);RefreshFloorVisuals();Planet->RefreshStarterPresentation();return true;
}
void AStructuresActor::RefreshFloorVisuals()
{
	for(const auto& I:FloorVisuals)I.Batch->RemoveInstanceById(I.Id);FloorVisuals.Reset();
	for(const auto& F:Roads.AllFloors())
	{
		TArray<FBoxSpec> Boxes;
		Boxes.Add({ConcreteDark,FVector(0,0,-.15),FVector(F.HalfX()*2,F.HalfY()*2,.26),false});
		for(int32 X=0;X<F.CellsX;++X)for(int32 Y=0;Y<F.CellsY;++Y)
		{
			const double CX=-F.HalfX()+3+X*6,CY=-F.HalfY()+3+Y*6;
			Boxes.Add({RoadSurface,FVector(CX,CY,.015),FVector(5.975,5.975,.07),false});
			// Low relief and repeated material batches: service floor detail, with no painted lanes.
			for(double SX:{-1.,1.})for(double SY:{-1.,1.})
				Boxes.Add({Steel,FVector(CX+SX*2.77,CY+SY*2.77,.052),FVector(.11,.11,.012),false});
			if(X%2==0&&Y%2==0)
			{
				Boxes.Add({Steel,FVector(CX+2.1,CY+2.1,.053),FVector(.50,.65,.012),false});
				Boxes.Add({ConcreteDark,FVector(CX+2.1,CY+2.1,.061),FVector(.45,.60,.006),false});
				for(int32 I=0;I<5;++I)Boxes.Add({Steel,FVector(CX+2.1,CY+1.9+I*.1,.066),FVector(.31,.025,.005),false});
			}
		}
		for(double Side:{-1.,1.})
		{
			Boxes.Add({ConcreteDark,FVector(0,Side*(F.HalfY()-.08),-.55),FVector(F.HalfX()*2,.14,1.1),false});
			Boxes.Add({ConcreteDark,FVector(Side*(F.HalfX()-.08),0,-.55),FVector(.14,F.HalfY()*2,1.1),false});
			Boxes.Add({Steel,FVector(0,Side*(F.HalfY()-.07),.025),FVector(F.HalfX()*2-.08,.10,.05),false});
			Boxes.Add({Steel,FVector(Side*(F.HalfX()-.07),0,.025),FVector(.10,F.HalfY()*2-.08,.05),false});
			Boxes.Add({RoadMarking,FVector(0,Side*(F.HalfY()-.12),.055),FVector(1.2,.18,.02),false});
			Boxes.Add({RoadMarking,FVector(Side*(F.HalfX()-.12),0,.055),FVector(.18,1.2,.02),false});
		}
		AddInstances(Frame(F.Center,F.Up(),F.X()),Boxes,FloorVisuals);
	}
}
void AStructuresActor::ShowFloorPreview(const FFloorCheck& C)
{
	if(FloorPreviews.IsEmpty())for(auto* M:{GhostValid.Get(),GhostInvalid.Get()})
	{
		auto* N=NewObject<USceneComponent>(this);N->SetMobility(EComponentMobility::Movable);N->SetupAttachment(Root);N->RegisterComponent();
		Box(N,M,FVector(0,0,0),FVector(1,1,.10));
		for(double Side:{-1.,1.})
		{Box(N,M,FVector(Side*.5,0,.08),FVector(.006,.08,.025));Box(N,M,FVector(0,Side*.5,.08),FVector(.08,.006,.025));}
		FloorPreviews.Add(N);
	}
	for(int32 I=0;I<FloorPreviews.Num();++I)
	{
		FloorPreviews[I]->SetVisibility((I==0)==C.bValid,true);
		FloorPreviews[I]->SetWorldTransform(Frame(C.Floor.Center+C.Floor.Up()*.08,C.Floor.Up(),C.Floor.X()));
		FloorPreviews[I]->SetRelativeScale3D(FVector(C.Floor.HalfX()*2,C.Floor.HalfY()*2,1));
	}
}
void AStructuresActor::HideFloorPreview(){for(auto P:FloorPreviews)P->SetVisibility(false,true);}
