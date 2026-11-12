#pragma once

#include "CoreMinimal.h"

/** Small frame helpers shared by the astronaut's views and tools (planet frame, unit vectors). */
namespace PlayerFrame
{
	/** V made tangent to the plane with normal Up; Fallback (and then any tangent) when V is along Up. */
	inline FVector3d Orthonormal(const FVector3d &V, const FVector3d &Up, const FVector3d &Fallback)
	{
		const FVector3d T = V - Up * V.Dot(Up);
		if (T.SizeSquared() > 1e-10)
			return T.GetSafeNormal();
		const FVector3d F = Fallback - Up * Fallback.Dot(Up);
		return F.SizeSquared() > 1e-10 ? F.GetSafeNormal() : Up.Cross(FVector3d(0, 1, 0)).GetSafeNormal();
	}

	/** V turned by Angle (radians) about the unit Axis. */
	inline FVector3d RotateAbout(const FVector3d &V, const FVector3d &Axis, double Angle)
	{
		const double C = FMath::Cos(Angle), S = FMath::Sin(Angle);
		return V * C + Axis.Cross(V) * S + Axis * (Axis.Dot(V) * (1 - C));
	}
} // namespace PlayerFrame
