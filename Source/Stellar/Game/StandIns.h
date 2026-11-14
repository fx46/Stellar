#pragma once

#include "CoreMinimal.h"

class AActor;
class USceneComponent;
class UStaticMesh;
class UMaterialInterface;
class UInstancedStaticMeshComponent;

/**
 * A kitbashing helper for scale stand-ins: boxes, cylinders, cones and balls in a machine's local
 * frame (metres; X forward, Y right, Z up, origin on the ground), batched into one instanced
 * component per mesh and material, so a machine of hundreds of parts costs a handful of draws.
 */
class STELLAR_API FKit
{
  public:
	/** What a plume emitter breathes out (Game/Plumes). */
	enum class EPlume : uint8
	{
		/** Exhaust from a stack: dark, rising, drifting downwind. */
		Smoke,
		/** Dust kicked up at ground level: ochre, low, spreading. */
		Dust,
	};
	struct FPlume
	{
		/** Machine-local emitter position (metres). */
		FVector Local = FVector::ZeroVector;
		EPlume Kind = EPlume::Smoke;
		/** Plume size relative to a 1 m stack mouth. */
		double Scale = 1;
	};

	struct FMeshes
	{
		UStaticMesh *Cube = nullptr;
		UStaticMesh *Cylinder = nullptr;
		UStaticMesh *Cone = nullptr;
		UStaticMesh *Sphere = nullptr;
		UStaticMesh *Wheel = nullptr, *Tire = nullptr, *Cutter = nullptr, *Beam = nullptr, *Grating = nullptr, *Tread = nullptr;
	};

	FKit(AActor *InOwner, USceneComponent *InParent, const FMeshes &InMeshes) : Owner(InOwner), Parent(InParent), Meshes(InMeshes)
	{
	}

	~FKit();
	FKit(const FKit &) = delete;
	FKit &operator=(const FKit &) = delete;

	void Box(UMaterialInterface *M, const FVector &Centre, const FVector &Size, const FRotator &Rotation = FRotator::ZeroRotator);
	/** Axis along local Z before Rotation. */
	void Cyl(UMaterialInterface *M, const FVector &Centre, double Radius, double Length, const FRotator &Rotation = FRotator::ZeroRotator);
	/** Tip along local +Z before Rotation. */
	void Cone(UMaterialInterface *M, const FVector &Centre, double Radius, double Length, const FRotator &Rotation = FRotator::ZeroRotator);
	void Mesh(UStaticMesh *Shape, UMaterialInterface *M, const FVector &Centre, const FVector &Size,
			  const FRotator &Rotation = FRotator::ZeroRotator);
	void BeamBetween(UMaterialInterface *M, const FVector &A, const FVector &B, double Width);
	void PipeBetween(UMaterialInterface *M, const FVector &A, const FVector &B, double Radius);
	void Rail(UMaterialInterface *M, const FVector &A, const FVector &B);
	void ServiceDeck(UMaterialInterface *Floor, UMaterialInterface *Frame, const FVector &Centre, double Length, double Width);
	void Ball(UMaterialInterface *M, const FVector &Centre, double Radius);
	/** Small boxes scattered over a face (centre, outward normal along an axis, extent across). */
	void Greeble(UMaterialInterface *M, const FVector &FaceCentre, const FVector &Normal, const FVector &Across1, const FVector &Across2,
				 int32 Count, double MaxSize, FRandomStream &Rng);
	/** Marks a smoke or dust emitter; the caller turns them into plumes (AddPlume). */
	void Plume(const FVector &Local, EPlume Kind, double Scale)
	{
		Plumes.Add({Local, Kind, Scale});
	}
	const FMeshes &GetMeshes() const
	{
		return Meshes;
	}
	const TArray<FPlume> &GetPlumes() const
	{
		return Plumes;
	}

  private:
	void Add(UStaticMesh *Mesh, UMaterialInterface *M, const FTransform &T);

	AActor *Owner;
	USceneComponent *Parent;
	FMeshes Meshes;
	TMap<TPair<UStaticMesh *, UMaterialInterface *>, UInstancedStaticMeshComponent *> Batches, DetailBatches;
	TArray<FPlume> Plumes;
	TMap<UInstancedStaticMeshComponent *, TArray<FTransform>> Pending;
};

/** The palette the stand-ins share: worn industrial paint, steel, concrete, lamps. */
struct FStandInPalette
{
	UMaterialInterface *Paint = nullptr;	 // worn yellow
	UMaterialInterface *PaintDark = nullptr; // faded ochre
	UMaterialInterface *Rust = nullptr;
	UMaterialInterface *Steel = nullptr;
	UMaterialInterface *SteelDark = nullptr;
	UMaterialInterface *Rubber = nullptr;
	UMaterialInterface *Concrete = nullptr;
	UMaterialInterface *ConcreteDark = nullptr;
	UMaterialInterface *Window = nullptr;
	UMaterialInterface *Lamp = nullptr;
	UMaterialInterface *Accent = nullptr; // safety orange
	UMaterialInterface *Suit = nullptr;
	UMaterialInterface *Helmet = nullptr;
	UMaterialInterface *Visor = nullptr;
};

/**
 * The stand-ins at known sizes, after the moodboard's machines: a person (1.8 m), a sensor rover
 * (1.4 m), a tracked drill crawler (34 m), a six-legged walking factory (a mobile factory,
 * 40 m tall), and a brutalist industrial mass (1.6 km long, 340 m tall).
 */
namespace StandIns
{
STELLAR_API void Person(FKit &K, const FStandInPalette &P);
STELLAR_API void Rover(FKit &K, const FStandInPalette &P);
STELLAR_API void DrillCrawler(FKit &K, const FStandInPalette &P);
STELLAR_API void DrillChassis(FKit &K, const FStandInPalette &P);
STELLAR_API void DrillHead(FKit &K, const FStandInPalette &P);
STELLAR_API void WalkingFactory(FKit &K, const FStandInPalette &P);
STELLAR_API void Megastructure(FKit &K, const FStandInPalette &P);
} // namespace StandIns
