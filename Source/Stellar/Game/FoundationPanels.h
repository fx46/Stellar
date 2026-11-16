#pragma once
#include "CoreMinimal.h"

/** A repeatable square industrial deck pitch; saved using the existing road/link records. */
namespace FoundationPanels
{
constexpr double Pitch=6.;
inline FVector3d Axis(const FVector3d& Up,const FVector3d& Forward)
{
	FVector3d X=(Forward-Up*Forward.Dot(Up)).GetSafeNormal();
	if(X.IsNearlyZero())X=Up.Cross(FVector3d(0,1,0)).GetSafeNormal();
	return X;
}
inline FVector3d Snap(const FVector3d& Point,const FVector3d& Origin,const FVector3d& Forward,double Grid=Pitch)
{
	const auto X=Axis(Origin.GetSafeNormal(),Forward),Y=Origin.GetSafeNormal().Cross(X),D=Point-Origin;
	return Point+X*(FMath::RoundToDouble(D.Dot(X)/Grid)*Grid-D.Dot(X))
		+Y*(FMath::RoundToDouble(D.Dot(Y)/Grid)*Grid-D.Dot(Y));
}
inline FVector3d End(const FVector3d& Start,const FVector3d& Aim,const FVector3d& Forward)
{
	const auto X=Axis(Start.GetSafeNormal(),Forward),Y=Start.GetSafeNormal().Cross(X),D=Aim-Start;
	if(FMath::Max(FMath::Abs(D.Dot(X)),FMath::Abs(D.Dot(Y)))<.5)return Start;
	return Start+(FMath::Abs(D.Dot(X))>=FMath::Abs(D.Dot(Y))?X*FMath::Sign(D.Dot(X)):Y*FMath::Sign(D.Dot(Y)))*Pitch;
}
}
