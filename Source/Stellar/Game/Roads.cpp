#include "Game/Roads.h"
#include "Game/FoundationPanels.h"
#include <queue>
#include <vector>
#include <functional>
#include "Game/Structures.h"
#include "Serialization/Archive.h"
#include "Algo/Reverse.h"
#include <atomic>

FVector3d FRoad::Axis() const
{
	const FVector3d U = Up();
	const FVector3d D = End - Start;
	const FVector3d H = D - U * D.Dot(U);
	return H.GetSafeNormal();
}

double FRoad::Run() const
{
	const FVector3d U = Up();
	const FVector3d D = End - Start;
	return (D - U * D.Dot(U)).Length();
}

// ---- the set ----

namespace
{
	/** Revisions are unique across every road set (a loaded set replaces the live one), so a hauler
	 * planned against one set never mistakes another for it. */
	uint32 NextRevision()
	{
		static std::atomic<uint32> Counter{1};
		return ++Counter;
	}
}

uint32 FRoadSet::Add(const FRoad& Road)
{
	FRoad R = Road;
	R.Id = NextId++;
	Items.Add(R);
	RebuildNavigation();
	Revision = NextRevision();
	return R.Id;
}

bool FRoadSet::Remove(uint32 Id)
{
	const bool bRemoved = Items.RemoveAll([Id](const FRoad& R) { return R.Id == Id; }) > 0;
	if (bRemoved)
	{RebuildNavigation();Revision = NextRevision();}
	return bRemoved;
}

const FRoad* FRoadSet::Find(uint32 Id) const
{
	return All().FindByPredicate([Id](const FRoad& R) { return R.Id == Id; });
}

const FRoad* FRoadSet::At(const FVector3d& P, double Margin) const
{
	for (const FRoad& R : All())
	{
		const FVector3d D = R.End - R.Start;
		const double L2 = D.SizeSquared();
		if (L2 < 1e-6)
			continue;
		const double T = FMath::Clamp((P - R.Start).Dot(D) / L2, 0.0, 1.0);
		const FVector3d Q = P - (R.Start + D * T);
		const FVector3d U = R.Up();
		const double Along = (P - R.Start).Dot(D) / FMath::Sqrt(L2);
		if (Along < -Margin || Along > FMath::Sqrt(L2) + Margin)
			continue;
		if (FMath::Abs(Q.Dot(R.Right())) <= R.Width * 0.5 + Margin && FMath::Abs(Q.Dot(U)) <= 3.0)
			return &R;
	}
	return nullptr;
}

bool FRoadSet::NearestEnd(const FVector3d& P, double Radius, FVector3d& OutEnd, uint32* OutRoad) const
{
	double Best = Radius;
	bool bFound = false;
	for (const FRoad& R : All())
		for (const FVector3d& E : {R.Start, R.End})
		{
			if(R.bFloorLink && E.Equals(R.Start,.001))continue;
			const double D = FVector3d::Dist(E, P);
			if (D <= Best)
			{
				Best = D;
				OutEnd = E;
				if (OutRoad != nullptr)
					*OutRoad = R.Id;
				bFound = true;
			}
		}
	return bFound;
}

void FRoadSet::Serialize(FArchive& Ar)
{
	int32 Version = 2;
	Ar << Version << NextId;
	if (Ar.IsLoading())
		Revision = NextRevision();
	int32 Num = Items.Num();
	Ar << Num;
	if (Ar.IsLoading())
	{
		// A road is 4 + 4 + 2 * 24 + 8 + 1 + 1 = 66 bytes.
		if (Ar.IsError() || (Version != 1 && Version != 2) || NextId == 0 || NextId >= 0x80000000u || Num < 0 || Num > 100000 || int64(Num) * 66 > Ar.TotalSize() - Ar.Tell())
		{
			Ar.SetError();
			return;
		}
		Items.SetNum(Num);
	}
	TSet<uint32> Ids;
	for (FRoad& R : Items)
	{
		uint8 OneWay = R.bOneWay ? 1 : 0;
		Ar << R.Id << R.BodyId << R.Start << R.End << R.Width << R.Lanes << OneWay;
		R.bOneWay = OneWay != 0;
		if (Ar.IsLoading())
		{
			if (Ar.IsError() || R.Id == 0 || R.Id >= NextId || Ids.Contains(R.Id) || R.BodyId != 0 || OneWay > 1 || R.Start.ContainsNaN() ||
				R.End.ContainsNaN() || R.Start.Length() > 1e12 || R.End.Length() > 1e12 || !FMath::IsFinite(R.Width) || R.Width < 1.0 ||
				R.Width > 64.0 || R.Lanes < 1 || R.Lanes > 8 || R.Run() < 0.5 || R.Run() > 1000.0)
			{
				Ar.SetError();
				return;
			}
			Ids.Add(R.Id);
		}
	}
	if(Version>=2)
	{
		int32 Count=Floors.Num();Ar<<NextFloorId<<Count;
		if(Ar.IsLoading())
		{
			if(Ar.IsError()||NextFloorId==0||NextFloorId>=0x10000000u||Count<0||Count>4096||int64(Count)*64>Ar.TotalSize()-Ar.Tell()){Ar.SetError();return;}
			Floors.Reset();
		}
		TSet<uint32> FloorIds;
		for(int32 I=0;I<Count;++I)
		{
			FFoundationFloor F;if(Ar.IsSaving())F=Floors[I];
			Ar<<F.Id<<F.BodyId<<F.Center<<F.Forward<<F.CellsX<<F.CellsY;
			if(Ar.IsLoading())
			{
				FString Why;if(Ar.IsError()||F.Id==0||F.Id>=NextFloorId||FloorIds.Contains(F.Id)||!CanAddFloor(F,Why)){Ar.SetError();return;}
				Floors.Add(F);FloorIds.Add(F.Id);
			}
		}
	}
	else if(Ar.IsLoading()){Floors.Reset();NextFloorId=1;}
	if(Ar.IsLoading())RebuildNavigation();

}

// ---- rectangular floors ----

bool FFoundationFloor::IsValid() const
{
	return BodyId==0&&!Center.ContainsNaN()&&!Forward.ContainsNaN()&&Center.Length()>1&&Center.Length()<1e12&&
		FMath::Abs(Forward.Length()-1)<.001&&FMath::Abs(Forward.Dot(Up()))<.001&&CellsX>=3&&CellsX<=8&&CellsY>=3&&CellsY<=8;
}

bool FFoundationFloor::OverlapsSpan(const FRoad& R) const
{
	const double ZA=Local(R.Start).Z,ZB=Local(R.End).Z;
	if(FMath::Min(ZA,ZB)>3||FMath::Max(ZA,ZB)<-3)return false;
	const auto Half=(R.End-R.Start)*.5,Across=R.Right()*(R.Width*.5),D=(R.Start+R.End)*.5-Center;
	for(const auto& Axis:{X(),Y(),R.Axis(),R.Right()})
	{
		const double A=HalfX()*FMath::Abs(X().Dot(Axis))+HalfY()*FMath::Abs(Y().Dot(Axis));
		const double B=FMath::Abs(Half.Dot(Axis))+FMath::Abs(Across.Dot(Axis));
		if(FMath::Abs(D.Dot(Axis))>=A+B-.05)return false;
	}
	return true;
}

bool FRoadSet::CanAddFloor(const FFoundationFloor& F,FString& Why) const
{
	if(!F.IsValid()){Why=TEXT("floor dimensions must be 3-8 panels in each direction");return false;}
	for(const auto& Other:Floors)
	{
		const auto D=F.Local(Other.Center);const double HX=F.HalfX()+Other.HalfX(),HY=F.HalfY()+Other.HalfY();
		if(FMath::Abs(D.X)>HX+.1||FMath::Abs(D.Y)>HY+.1)continue;
		if(FMath::Abs(D.X)<HX-.05&&FMath::Abs(D.Y)<HY-.05){Why=TEXT("floor overlaps an existing area");return false;}
		if(FMath::Abs(D.Z)>.15||F.X().Dot(Other.X())<.9999){Why=TEXT("floor edges need the same height and alignment; use a ramp for different levels");return false;}
		const bool XJoin=FMath::Abs(FMath::Abs(D.X)-HX)<.1&&FMath::Abs(D.Y)<.05;
		const bool YJoin=FMath::Abs(FMath::Abs(D.Y)-HY)<.1&&FMath::Abs(D.X)<.05;
		if(!XJoin&&!YJoin){Why=TEXT("align the centres of adjoining floor edges, or leave room for a connecting span");return false;}
	}
	return true;
}

void FRoadSet::RebuildNavigation()
{
	Combined=Items;
	for(const auto& F:Floors)
		for(int32 Port=0;Port<4;++Port)
		{
			FRoad R;R.Id=0x80000000u|(F.Id*4+Port);R.BodyId=F.BodyId;R.Start=F.Center;
			R.End=F.Center+(Port<2?F.X()*F.HalfX()*(Port==0?-1:1):F.Y()*F.HalfY()*(Port==2?-1:1));
			R.bFloorLink=true;Combined.Add(R);
		}
}
uint32 FRoadSet::AddFloor(const FFoundationFloor& Floor)
{
	FString Why;if(!CanAddFloor(Floor,Why)||NextFloorId>=0x10000000u)return 0;
	FFoundationFloor F=Floor;F.Id=NextFloorId++;Floors.Add(F);RebuildNavigation();Revision=NextRevision();return F.Id;
}
bool FRoadSet::RemoveFloor(uint32 Id)
{
	if(!Floors.RemoveAll([Id](const auto& F){return F.Id==Id;}))return false;
	RebuildNavigation();Revision=NextRevision();return true;
}
const FFoundationFloor* FRoadSet::FloorAt(const FVector3d& P,double Margin) const
{
	return Floors.FindByPredicate([&](const auto& F){return F.Contains(P,Margin);});
}
double FRoadSet::FloorDistance(const FVector3d& P,double Limit) const
{
	for(const auto& F:Floors)
	{
		const auto L=F.Local(P);const FVector3d Q=FVector3d(L.X,L.Y,L.Z+.1).GetAbs()-FVector3d(F.HalfX(),F.HalfY(),.15);
		const FVector3d Outside(FMath::Max(0.,Q.X),FMath::Max(0.,Q.Y),FMath::Max(0.,Q.Z));
		Limit=FMath::Min(Limit,Outside.Length()+FMath::Min(0.,FMath::Max3(Q.X,Q.Y,Q.Z)));
	}
	return Limit;
}
bool FRoadSet::TraceFloors(const FVector3d& From,const FVector3d& Dir,double Reach,FVector3d& Hit) const
{
	bool Found=false;double Best=Reach;
	for(const auto& F:Floors)
	{
		const auto O=F.Local(From);const FVector3d D(Dir.Dot(F.X()),Dir.Dot(F.Y()),Dir.Dot(F.Up()));
		const FVector3d C(0,0,-.1),H(F.HalfX(),F.HalfY(),.15);double Lo=0,Hi=Best;bool Miss=false;
		for(int32 A=0;A<3;++A)
		{
			if(FMath::Abs(D[A])<1e-12){if(FMath::Abs(O[A]-C[A])>H[A]){Miss=true;break;}}
			else {double A0=(C[A]-H[A]-O[A])/D[A],A1=(C[A]+H[A]-O[A])/D[A];if(A0>A1)Swap(A0,A1);Lo=FMath::Max(Lo,A0);Hi=FMath::Min(Hi,A1);if(Lo>Hi){Miss=true;break;}}
		}
		if(!Miss){Best=Lo;Found=true;}
	}
	if(Found)Hit=From+Dir*Best;return Found;
}

// ---- rules ----

FEditOp Roads::GradeOp(const FRoad& Road)
{
	// Flatten blends inward from its box's edges, so the box reaches a blend width past the road's
	// ends and edges (a 2 m shoulder each side), and its height band keeps full weight out to the
	// largest allowed relief (it fades over the outer 40 %).
	constexpr double Blend = 2.0;
	return FEditOp::Flatten((Road.Start + Road.End) * 0.5, Road.Up(), Road.Axis(), Road.Length() * 0.5 + Blend, Road.Width * 0.5 + Blend,
		MaxRelief / 0.6 + 1.0, Road.Grade(), Blend);
}

FRoadCheck Roads::Evaluate(const FRoad& Road, TFunctionRef<bool(const FVector3d& Point, const FVector3d& Up, double& OutRadius)> Ground,
	const FStructureSet& Structures)
{
	FRoadCheck C;
	C.Road = Road;
	const double Run = Road.Run();
	C.Cost = Construction::RoadCost(Road.Length(), Road.Width);
	if (Run < MinLength - 1e-6)
	{
		C.Reason = FString::Printf(TEXT("too short (%.1f m, at least %.0f m)"), Run, MinLength);
		return C;
	}
	if (Run > MaxLength + 1e-6)
	{
		C.Reason = FString::Printf(TEXT("too long (%.0f m, at most %.0f m) - build it in segments"), Run, MaxLength);
		return C;
	}
	const double Grade = Road.Grade();
	if (FMath::Abs(Grade) > MaxGrade + 1e-6)
	{
		C.Reason = FString::Printf(TEXT("too steep: %.0f%% (at most %.0f%%) - make the ramp longer"), FMath::Abs(Grade) * 100, MaxGrade * 100);
		return C;
	}
	// Sample the bed every 2 m along, at the centre and both edges.
	const FVector3d Axis = Road.Axis(), Right = Road.Right(), Up = Road.Up();
	const double Half = Road.Width * 0.5;
	const int32 Steps = FMath::Max(2, FMath::CeilToInt32(Run / 2.0));
	for (int32 I = 0; I <= Steps; I++)
	{
		const double T = double(I) / Steps;
		const FVector3d Line = FMath::Lerp(Road.Start, Road.End, T);
		for (const double S : {-Half, 0.0, Half})
		{
			const FVector3d P = Line + Right * S;
			const FVector3d PUp = P.GetSafeNormal();
			double Radius = 0;
			if (!Ground(P, PUp, Radius))
			{
				C.Reason = TEXT("no ground under the road");
				return C;
			}
			const double Diff = Radius - P.Length(); // > 0: ground above the bed (cut)
			C.Cut = FMath::Max(C.Cut, Diff);
			C.Fill = FMath::Max(C.Fill, -Diff);
			// Structures in the way: inset from the ends, so a road may start at a pad's edge.
			const double Along = T * Run;
			if (Along > 0.6 && Along < Run - 0.6 && FMath::Abs(S) < Half)
			{
				if (const FStructure* Hit = Structures.At(P + Up * 0.5, 0.0))
				{
					C.Reason = FString::Printf(TEXT("crosses %s #%u"), FStructureSet::NameOf(Hit->Type), Hit->Id);
					return C;
				}
			}
		}
		// The edges' samples miss structures narrower than the road: check the quarter lines too.
		for (const double S : {-Half * 0.5, Half * 0.5})
		{
			const double Along = T * Run;
			if (Along > 0.6 && Along < Run - 0.6)
				if (const FStructure* Hit = Structures.At(Line + Right * S + Up * 0.5, 0.0))
				{
					C.Reason = FString::Printf(TEXT("crosses %s #%u"), FStructureSet::NameOf(Hit->Type), Hit->Id);
					return C;
				}
		}
	}
	if (C.Cut > MaxRelief || C.Fill > MaxRelief)
	{
		C.Reason = C.Cut >= C.Fill ? FString::Printf(TEXT("needs %.1f m of cut (at most %.0f m) - shorten it or grade first"), C.Cut, MaxRelief)
								   : FString::Printf(TEXT("needs %.1f m of fill (at most %.0f m) - shorten it or grade first"), C.Fill, MaxRelief);
		return C;
	}
	C.bValid = true;
	C.Reason = FString::Printf(TEXT("ok: %.0f m, grade %+.0f%%"), Run, Grade * 100);
	return C;
}

// ---- lanes, nodes and connectors (milestone 2) ----

int32 FRoute::LegAt(double S) const
{
	if (Legs.Num() == 0)
		return INDEX_NONE;
	for (int32 I = 0; I < Legs.Num(); I++)
		if (S < Legs[I].EndS())
			return I;
	return Legs.Num() - 1;
}

FVector3d FRoute::At(double S, FVector3d* OutDir) const
{
	const int32 L = LegAt(S);
	if (L == INDEX_NONE)
		return FVector3d::ZeroVector;
	const FRouteLeg& Leg = Legs[L];
	if (Leg.Points.Num() < 2)
	{
		if (OutDir != nullptr)
			*OutDir = FVector3d::ZeroVector;
		return Leg.Points.Num() > 0 ? Leg.Points[0] : FVector3d::ZeroVector;
	}
	const double Local = FMath::Clamp(S - Leg.StartS, 0.0, Leg.Length());
	int32 I = 1;
	while (I < Leg.Points.Num() - 1 && Leg.Cum[I] < Local)
		I++;
	const FVector3d A = Leg.Points[I - 1], B = Leg.Points[I];
	const double Span = Leg.Cum[I] - Leg.Cum[I - 1];
	const double T = Span > 1e-9 ? FMath::Clamp((Local - Leg.Cum[I - 1]) / Span, 0.0, 1.0) : 1.0;
	if (OutDir != nullptr)
	{
		// A zero-length span (a vehicle already at its stop) has no direction of its own: use the leg's.
		FVector3d D = B - A;
		if (D.IsNearlyZero(1e-6))
			D = Leg.Points.Last() - Leg.Points[0];
		*OutDir = D.GetSafeNormal();
	}
	return FMath::Lerp(A, B, T);
}

void FRoute::Add(FRouteLeg&& Leg)
{
	Leg.StartS = Length();
	Leg.Cum.SetNum(Leg.Points.Num());
	double Sum = 0;
	for (int32 I = 0; I < Leg.Points.Num(); I++)
	{
		if (I > 0)
			Sum += FVector3d::Dist(Leg.Points[I - 1], Leg.Points[I]);
		Leg.Cum[I] = Sum;
	}
	Legs.Add(MoveTemp(Leg));
}

void FRoute::Flatten(TArray<FVector3d>& Out) const
{
	Out.Reset();
	for (const FRouteLeg& Leg : Legs)
		for (const FVector3d& P : Leg.Points)
			if (Out.Num() == 0 || FVector3d::Dist(Out.Last(), P) > 1e-4)
				Out.Add(P);
}

namespace
{
	/** A cubic curve from A (heading DA) to B (heading DB), sampled. */
	void Curve(const FVector3d& A, const FVector3d& DA, const FVector3d& B, const FVector3d& DB, TArray<FVector3d>& Out)
	{
		if(A.Equals(B,.001))
		{Out={A,B};return;} // A straight panel seam has no artificial excursion or turn.
		const double K = FMath::Max(2.0, FVector3d::Dist(A, B) * 0.45);
		const FVector3d C1 = A + DA * K, C2 = B - DB * K;
		constexpr int32 Samples = 8;
		Out.Reset();
		for (int32 I = 0; I <= Samples; I++)
		{
			const double T = double(I) / Samples, U = 1.0 - T;
			Out.Add(A * (U * U * U) + C1 * (3 * U * U * T) + C2 * (3 * U * T * T) + B * (T * T * T));
		}
	}

	double PolyLength(const TArray<FVector3d>& P)
	{
		double L = 0;
		for (int32 I = 1; I < P.Num(); I++)
			L += FVector3d::Dist(P[I - 1], P[I]);
		return L;
	}
}

void FLaneGraph::Build(const FRoadSet& Roads)
{
	Source = Roads;
	NodeList.Reset();
	LaneList.Reset();
	ConnectorList.Reset();
	Out.Reset();
	// Nodes: the first end seen anchors a node; later ends within tolerance join it.
	TArray<FVector3d> Anchors;
	TArray<FVector3d> Sums;
	auto NodeOf = [&](const FVector3d& P)
	{
		for (int32 I = 0; I < Anchors.Num(); I++)
			if (FVector3d::Dist(Anchors[I], P) <= JoinTolerance)
				return I;
		Anchors.Add(P);
		Sums.Add(FVector3d::ZeroVector);
		NodeList.AddDefaulted();
		return Anchors.Num() - 1;
	};
	struct FEnds
	{
		int32 A, B;
	};
	TArray<FEnds> RoadNodes;
	for (const FRoad& R : Roads.All())
	{
		const int32 A = NodeOf(R.Start);
		const int32 B = NodeOf(R.End);
		RoadNodes.Add({A, B});
		NodeList[A].Ends++;
		Sums[A] += R.Start;
		NodeList[B].Ends++;
		NodeList[A].bFloorOnly=NodeList[A].Ends==1?R.bFloorLink:(NodeList[A].bFloorOnly&&R.bFloorLink);
		NodeList[B].bFloorOnly=NodeList[B].Ends==1?R.bFloorLink:(NodeList[B].bFloorOnly&&R.bFloorLink);
		Sums[B] += R.End;
	}
	for (int32 I = 0; I < NodeList.Num(); I++)
	{
		FLaneNode& N = NodeList[I];
		N.Position = Sums[I] / FMath::Max(1, N.Ends);
		N.Radius = N.Ends <= 1 ? 0.0 : N.Ends == 2 ? JointRadius : JunctionRadius;
	}
	// At a junction, two neighbouring arms an angle T apart keep vehicles (reaching VehicleReach
	// from their lane axes) clear of each other beyond VehicleReach / tan(T / 2) from the centre;
	// the stop lines sit a further 1.5 m out.
	{
		TArray<TArray<FVector3d>> Arms;
		Arms.SetNum(NodeList.Num());
		TArray<TArray<const FRoad*>> Incident;
		Incident.SetNum(NodeList.Num());
		for (int32 R = 0; R < Roads.All().Num(); R++)
		{
			const FRoad& Road = Roads.All()[R];
			Arms[RoadNodes[R].A].Add(Road.End - Road.Start);
			Arms[RoadNodes[R].B].Add(Road.Start - Road.End);
			Incident[RoadNodes[R].A].Add(&Road);
			Incident[RoadNodes[R].B].Add(&Road);
		}
		for (int32 I = 0; I < NodeList.Num(); I++)
		{
			FLaneNode& N = NodeList[I];
			const auto UpAtNode=N.Position.GetSafeNormal();
			if(N.Ends==2 && (Arms[I][0]-UpAtNode*Arms[I][0].Dot(UpAtNode)).GetSafeNormal().Dot(
				(Arms[I][1]-UpAtNode*Arms[I][1].Dot(UpAtNode)).GetSafeNormal())<-.999999)
			{
				const FRoad* First=Incident[I][0];const FRoad* Second=Incident[I][1];
				if((First->bFloorLink||Second->bFloorLink||(First->Length()<=FoundationPanels::Pitch+.2&&Second->Length()<=FoundationPanels::Pitch+.2))&&FMath::IsNearlyEqual(First->Width,Second->Width,.001)&&First->Lanes==Second->Lanes&&First->bOneWay==Second->bOneWay)
					N.Radius=0.; // Equal straight panels form a continuous lane, not a series of short locks.
			}
			if (!N.IsJunction())
				continue;
			const FVector3d Up = N.Position.GetSafeNormal();
			const FVector3d Ref = (Arms[I][0] - Up * Arms[I][0].Dot(Up)).GetSafeNormal();
			const FVector3d Side = Up.Cross(Ref);
			TArray<double> Angles;
			for (const FVector3d& A : Arms[I])
				Angles.Add(FMath::Atan2(A.Dot(Side), A.Dot(Ref)));
			Angles.Sort();
			double Narrowest = UE_DOUBLE_TWO_PI - (Angles.Last() - Angles[0]);
			for (int32 K = 1; K < Angles.Num(); K++)
				Narrowest = FMath::Min(Narrowest, Angles[K] - Angles[K - 1]);
			const double Needed = VehicleReach / FMath::Tan(FMath::Max(Narrowest, 0.05) * 0.5) + 1.5;
			N.Radius = FMath::Clamp(Needed, JunctionRadius, MaxJunctionRadius);
		}
	}
	// A node's radius never takes more than 40 % of any road meeting there.
	for (int32 R = 0; R < Roads.All().Num(); R++)
	{
		const double Cap = Roads.All()[R].Length() * 0.4;
		NodeList[RoadNodes[R].A].Radius = FMath::Min(NodeList[RoadNodes[R].A].Radius, Cap);
		NodeList[RoadNodes[R].B].Radius = FMath::Min(NodeList[RoadNodes[R].B].Radius, Cap);
	}

	TArray<TArray<int32>> In, OutOf;
	In.SetNum(NodeList.Num());
	OutOf.SetNum(NodeList.Num());
	for (int32 R = 0; R < Roads.All().Num(); R++)
	{
		const FRoad& Road = Roads.All()[R];
		const double Len = Road.Length();
		if (Len < 1e-3)
			continue;
		const FVector3d D = (Road.End - Road.Start) / Len;
		const FVector3d Right = Road.Right();
		const double Quarter = Road.Width * 0.25;
		// (offset right of the road's axis, whether the lane runs Start -> End)
		TArray<TPair<double, bool>, TInlineAllocator<2>> Kinds;
		if (Road.bOneWay && Road.Lanes >= 2)
		{
			Kinds.Add({-Quarter, true});
			Kinds.Add({Quarter, true});
		}
		else if (Road.bOneWay)
			Kinds.Add({0.0, true});
		else
		{
			Kinds.Add({Quarter, true});
			Kinds.Add({-Quarter, false});
		}
		const int32 NA = RoadNodes[R].A, NB = RoadNodes[R].B;
		const FVector3d A = Road.Start + D * NodeList[NA].Radius, B = Road.End - D * NodeList[NB].Radius;
		for (const TPair<double, bool>& K : Kinds)
		{
			FLane L;
			L.Road = Road.Id;
			L.Offset = K.Key;
			const FVector3d PA = A + Right * K.Key, PB = B + Right * K.Key;
			L.From = K.Value ? NA : NB;
			L.To = K.Value ? NB : NA;
			L.Start = K.Value ? PA : PB;
			L.End = K.Value ? PB : PA;
			L.Length = FVector3d::Dist(L.Start, L.End);
			L.bShort = L.Length < MinWaitingLane;
			const int32 Index = LaneList.Add(L);
			OutOf[L.From].Add(Index);
			In[L.To].Add(Index);
		}
	}
	Out.SetNum(LaneList.Num());
	for (int32 N = 0; N < NodeList.Num(); N++)
		for (const int32 I : In[N])
			for (const int32 O : OutOf[N])
			{
				// Through a node onto another road; turning back only at a dead end.
				if (LaneList[I].Road == LaneList[O].Road && NodeList[N].Ends > 1)
					continue;
				FLaneConnector C;
				C.Node = N;
				C.From = I;
				C.To = O;
				Curve(LaneList[I].End, LaneList[I].Dir(), LaneList[O].Start, LaneList[O].Dir(), C.Points);
				C.Length = PolyLength(C.Points);
				Out[I].Add(ConnectorList.Add(MoveTemp(C)));
			}
}

int32 FLaneGraph::NodeAt(const FVector3d& P) const
{
	for (int32 I = 0; I < NodeList.Num(); I++)
		if (FVector3d::Dist(NodeList[I].Position, P) <= JoinTolerance)
			return I;
	return INDEX_NONE;
}

TArray<int32> FLaneGraph::LanesOf(uint32 Road) const
{
	TArray<int32> Result;
	for (int32 I = 0; I < LaneList.Num(); I++)
		if (LaneList[I].Road == Road)
			Result.Add(I);
	return Result;
}

bool FLaneGraph::FindRoute(const FVector3d& From, const FVector3d& Heading, const FVector3d& To, double Reach, uint32 FromBay, uint32 ToBay,
	FRoute& OutRoute, FString& OutWhy) const
{
	OutRoute.Legs.Reset();
	auto BayZone = [](FRouteLeg& Leg, uint32 Bay)
	{
		if (Bay != 0)
			Leg.Zones.AddUnique(LaneZones::Make(LaneZones::Bay, Bay));
	};
	auto Straight = [&]()
	{
		FRouteLeg Leg;
		Leg.Kind = ERouteLeg::Access;
		Leg.Points = {From, To};
		BayZone(Leg, FromBay);
		BayZone(Leg, ToBay);
		OutRoute.Add(MoveTemp(Leg));
		return true;
	};
	if (FVector3d::Dist(From, To) < 0.05)
		return Straight(); // already there

	// Dijkstra over lane ends: Best[L] is the cost of reaching the end of lane L.
	constexpr double Inf = TNumericLimits<double>::Max();
	const int32 N = LaneList.Num();
	TArray<double> Best;
	Best.Init(Inf, N);
	TArray<int32> PrevConnector;
	PrevConnector.Init(INDEX_NONE, N);
	// A first lane is entered from a point on it (standing on the road) or by an off-road leg to its start.
	TArray<double> EntryAt;
	EntryAt.Init(0.0, N);
	TArray<bool> bOnRoadEntry;
	bOnRoadEntry.Init(false, N);

	// Leaving a stop (FromBay) always takes the off-road leg, even when the stop is by a road end.
	if (const FRoad* On = FromBay == 0 ? Source.At(From, 0.5) : nullptr)
	{
		const TArray<int32> Mine = LanesOf(On->Id);
		const FVector3d H = Heading.GetSafeNormal();
		bool bAny = false;
		for (const int32 L : Mine)
			bAny |= !H.IsNearlyZero() && LaneList[L].Dir().Dot(H) > 0.2;
		for (const int32 L : Mine)
		{
			const FLane& Lane = LaneList[L];
			if (bAny && Lane.Dir().Dot(H) <= 0.2)
				continue;
			const double T = FMath::Clamp((From - Lane.Start).Dot(Lane.Dir()), 0.0, Lane.Length);
			const double Cost = FVector3d::Dist(From, Lane.Start + Lane.Dir() * T) + (Lane.Length - T);
			if (Cost < Best[L])
			{
				Best[L] = Cost;
				EntryAt[L] = T;
				bOnRoadEntry[L] = true;
			}
		}
	}
	else
	{
		for (int32 L = 0; L < N; L++)
		{
			const FLane& Lane = LaneList[L];
			if (!NodeList[Lane.From].IsAccessible() || FVector3d::Dist(From, NodeList[Lane.From].Position) > Reach)
				continue;
			Best[L] = FMath::Min(Best[L], FVector3d::Dist(From, Lane.Start) + Lane.Length);
		}
	}
	TArray<bool> Done;
	Done.Init(false, N);
	using FPendingLane=std::pair<double,int32>;
	std::priority_queue<FPendingLane,std::vector<FPendingLane>,std::greater<FPendingLane>> PendingLanes;
	for(int32 I=0;I<N;++I) if(Best[I]<Inf) PendingLanes.emplace(Best[I],I);
	while(!PendingLanes.empty())
	{
		const auto [PendingCost,U]=PendingLanes.top();PendingLanes.pop();
		if(Done[U] || PendingCost>Best[U]) continue;
		Done[U] = true;
		for (const int32 C : Out[U])
		{
			const FLaneConnector& Con = ConnectorList[C];
			const double Cost = Best[U] + Con.Length + LaneList[Con.To].Length;
			if (!Done[Con.To] && Cost < Best[Con.To])
			{
				Best[Con.To] = Cost;
				PendingLanes.emplace(Cost,Con.To);
				PrevConnector[Con.To] = C;
				bOnRoadEntry[Con.To] = false;
			}
		}
	}
	// Leaving: from the end of a lane at an accessible node near To, or straight there.
	const bool CrossesFloor=Source.FloorAt(From)||Source.FloorAt(To)||Source.FloorAt((From+To)*.5);
	double Total = !CrossesFloor && FVector3d::Dist(From, To) <= Reach ? FVector3d::Dist(From, To) : Inf;
	int32 Last = INDEX_NONE;
	for (int32 L = 0; L < N; L++)
	{
		const FLane& Lane = LaneList[L];
		if (Best[L] == Inf || !NodeList[Lane.To].IsAccessible() || FVector3d::Dist(To, NodeList[Lane.To].Position) > Reach)
			continue;
		const double Cost = Best[L] + FVector3d::Dist(Lane.End, To);
		if (Cost < Total)
		{
			Total = Cost;
			Last = L;
		}
	}
	if (Total == Inf)
	{
		OutWhy = Source.All().Num() == 0 ? TEXT("no roads") : TEXT("no road connects it");
		return false;
	}
	if (Last == INDEX_NONE)
		return Straight();

	// Walk back through the connectors to the first lane.
	TArray<int32> Chain; // lanes, last first
	TArray<int32> Via;   // the connector into each lane (INDEX_NONE for the first)
	for (int32 L = Last; L != INDEX_NONE;)
	{
		Chain.Add(L);
		Via.Add(PrevConnector[L]);
		L = PrevConnector[L] != INDEX_NONE ? ConnectorList[PrevConnector[L]].From : INDEX_NONE;
		if (Chain.Num() > N)
		{
			OutWhy = TEXT("route loops");
			return false;
		}
	}
	Algo::Reverse(Chain);
	Algo::Reverse(Via);
	auto LaneLeg = [this](int32 L, double FromT)
	{
		FRouteLeg Leg;
		Leg.Kind = ERouteLeg::Lane;
		Leg.Lane = L;
		Leg.LaneFrom = FromT;
		const FLane& Lane = LaneList[L];
		Leg.Points = {Lane.Start + Lane.Dir() * FromT, Lane.End};
		if (Lane.bShort)
			Leg.Zones.Add(LaneZones::Make(LaneZones::Lane, uint32(L)));
		return Leg;
	};
	const FLane& First = LaneList[Chain[0]];
	if (bOnRoadEntry[Chain[0]])
	{
		const FVector3d P = First.Start + First.Dir() * EntryAt[Chain[0]];
		if (FVector3d::Dist(From, P) > 0.05)
		{
			FRouteLeg Join;
			Join.Kind = ERouteLeg::Join;
			Join.Points = {From, P};
			OutRoute.Add(MoveTemp(Join));
		}
		OutRoute.Add(LaneLeg(Chain[0], EntryAt[Chain[0]]));
	}
	else
	{
		FRouteLeg Access;
		Access.Kind = ERouteLeg::Access;
		Access.Points = {From, First.Start};
		Access.Zones.Add(LaneZones::Make(LaneZones::Node, uint32(First.From)));
		BayZone(Access, FromBay);
		OutRoute.Add(MoveTemp(Access));
		OutRoute.Add(LaneLeg(Chain[0], 0.0));
	}
	for (int32 I = 1; I < Chain.Num(); I++)
	{
		const FLaneConnector& Con = ConnectorList[Via[I]];
		FRouteLeg Leg;
		Leg.Kind = ERouteLeg::Connector;
		Leg.Node = Con.Node;
		Leg.Points = Con.Points;
		Leg.Zones.Add(LaneZones::Make(LaneZones::Node, uint32(Con.Node)));
		OutRoute.Add(MoveTemp(Leg));
		OutRoute.Add(LaneLeg(Chain[I], 0.0));
	}
	FRouteLeg Exit;
	Exit.Kind = ERouteLeg::Access;
	Exit.Points = {LaneList[Last].End, To};
	Exit.Zones.Add(LaneZones::Make(LaneZones::Node, uint32(LaneList[Last].To)));
	BayZone(Exit, ToBay);
	OutRoute.Add(MoveTemp(Exit));
	return true;
}

void FRoadSet::CommitConnections(){RebuildNavigation();Revision=NextRevision();}
