#include "Game/Excavation.h"

bool FExcavationPlan::IsValid(double Advance) const
{
	return FMath::IsFinite(EndMetres) && FMath::IsFinite(Advance) && Advance >= 0 &&
		EndMetres >= FExcavationState::StepMetres && EndMetres <= ReachMetres && EndMetres >= Advance;
}

void FExcavationPlan::Serialize(FArchive& Ar)
{
	int32 Version = 1;
	Ar << Version << EndMetres;
	if (Ar.IsLoading() && (Version != 1 || !IsValid())) Ar.SetError();
}

void FExcavationState::Commit(const FEditResult &Result, double Step)
{
	for (int32 M = 0; M < int32(EGeoMaterial::Count); ++M)
	{
		const double Volume = FMath::Max(0.0, Result.Volume[M]);
		RemovedVolume += Volume;
		const int32 Count = Credit.Credit(EGeoMaterial(M), Volume);
		const int32 Added = Buffer.Add(Items::ForMaterial(EGeoMaterial(M)), Count);
		checkf(Added == Count, TEXT("A reserved excavation cut must fit its complete output"));
		Produced += Added;
	}
	Advance = FMath::Min(Plan.EndMetres, Advance + FMath::Clamp(Step, 0.0, StepMetres));
}

void FExcavationState::Serialize(FArchive &Ar)
{
	Ar << bPresent << bEnabled << OreDepot << SpoilDepot << Advance << RemovedVolume << Produced;
	Buffer.Serialize(Ar);
	Credit.Serialize(Ar);
	if (Ar.IsLoading() && (!FMath::IsFinite(Advance) || Advance < 0 || Advance > PlanMetres || !FMath::IsFinite(RemovedVolume) ||
						   RemovedVolume < 0 || RemovedVolume > 1e7 || Produced < 0 || Produced > 20000000 ||
						   Buffer.Capacity != BufferCapacity || (bPresent && (OreDepot == 0 || SpoilDepot == 0 || OreDepot == SpoilDepot))))
		Ar.SetError();
}
