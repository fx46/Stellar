#include "Game/Roads.h"
#include "Game/Structures.h"
#include "Serialization/Archive.h"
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
	Revision = NextRevision();
	return R.Id;
}

bool FRoadSet::Remove(uint32 Id)
{
	const bool bRemoved = Items.RemoveAll([Id](const FRoad& R) { return R.Id == Id; }) > 0;
	if (bRemoved)
		Revision = NextRevision();
	return bRemoved;
}

const FRoad* FRoadSet::Find(uint32 Id) const
{
	return Items.FindByPredicate([Id](const FRoad& R) { return R.Id == Id; });
}

const FRoad* FRoadSet::At(const FVector3d& P, double Margin) const
{
	for (const FRoad& R : Items)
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
	for (const FRoad& R : Items)
		for (const FVector3d& E : {R.Start, R.End})
		{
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
	int32 Version = 1;
	Ar << Version << NextId;
	if (Ar.IsLoading())
		Revision = NextRevision();
	int32 Num = Items.Num();
	Ar << Num;
	if (Ar.IsLoading())
	{
		// A road is 4 + 4 + 2 * 24 + 8 + 1 + 1 = 66 bytes.
		if (Ar.IsError() || Version != 1 || NextId == 0 || Num < 0 || Num > 100000 || int64(Num) * 66 > Ar.TotalSize() - Ar.Tell())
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
