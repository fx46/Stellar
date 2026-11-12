#include "Game/Plumes.h"
#include "Stellar.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

using Stellar::UU;

namespace
{
	/** Shader inputs for one kind of plume at Scale 1 (lengths in metres). */
	struct FPlumeLook
	{
		int32 Puffs;
		float Life;	   // seconds a puff lives
		float Height;  // rise over its life
		float Size0;   // puff diameter at the mouth
		float Size1;   // and when it fades
		float Spread;  // sideways scatter over its life
		float Drift;   // distance carried downwind over its life
		float Density; // peak opacity
		FLinearColor Albedo;
		float Ambient; // sky fill, as a fraction of the sun's illuminance
		float Forward; // forward-scattering glow when looking toward the sun
	};

	FPlumeLook LookOf(FKit::EPlume Kind)
	{
		switch (Kind)
		{
		case FKit::EPlume::Dust:
			return {14, 9.f, 2.5f, 2.5f, 13.f, 7.f, 22.f, 0.22f, FLinearColor(0.34f, 0.25f, 0.16f), 0.12f, 0.012f};
		default:
			return {24, 12.f, 11.f, 1.3f, 7.5f, 1.8f, 9.f, 0.95f, FLinearColor(0.075f, 0.072f, 0.07f), 0.2f, 0.035f};
		}
	}
} // namespace

UInstancedStaticMeshComponent *Plumes::Add(AActor *Owner, USceneComponent *Parent, const FKit::FPlume &Plume, const FVector &WindWorld)
{
	UMaterialInterface *Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Visual/Materials/M_SmokeHQ.M_SmokeHQ"));
	UStaticMesh *Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (Base == nullptr || Plane == nullptr || Parent == nullptr)
		return nullptr;
	const FPlumeLook L = LookOf(Plume.Kind);
	const float S = float(Plume.Scale);

	UMaterialInstanceDynamic *M = UMaterialInstanceDynamic::Create(Base, Owner);
	M->SetScalarParameterValue(TEXT("Life"), L.Life * FMath::Sqrt(S));
	M->SetScalarParameterValue(TEXT("Height"), L.Height * S * float(UU));
	M->SetScalarParameterValue(TEXT("Size0"), L.Size0 * S * float(UU));
	M->SetScalarParameterValue(TEXT("Size1"), L.Size1 * S * float(UU));
	M->SetScalarParameterValue(TEXT("Spread"), L.Spread * S * float(UU));
	M->SetScalarParameterValue(TEXT("Density"), L.Density);
	M->SetScalarParameterValue(TEXT("Ambient"), L.Ambient);
	M->SetScalarParameterValue(TEXT("Forward"), L.Forward);
	M->SetVectorParameterValue(TEXT("Albedo"), L.Albedo);
	const FVector Drift = WindWorld.GetSafeNormal() * (L.Drift * S * UU);
	M->SetVectorParameterValue(TEXT("Wind"), FLinearColor(float(Drift.X), float(Drift.Y), float(Drift.Z), 0.f));

	UInstancedStaticMeshComponent *C = NewObject<UInstancedStaticMeshComponent>(Owner);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Plane);
	C->SetMaterial(0, M);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(false);
	C->bAffectDistanceFieldLighting = false;
	C->bAffectDynamicIndirectLighting = false;
	C->SetVisibleInRayTracing(false);
	// The puffs are moved by the shader: the bounds must cover the whole plume, not the 1 m plane
	// at its mouth (the plane's bounds radius is about 0.7 m).
	const double Reach = (L.Height + L.Drift + L.Size1 + L.Spread) * Plume.Scale;
	C->SetBoundsScale(float(Reach / 0.7));
	C->SetCullDistances(0, 12000 * UU);
	C->SetupAttachment(Parent);
	C->SetRelativeLocation(Plume.Local * UU);
	C->RegisterComponent();
	// Identical puffs at the mouth; each gets its own age and scatter from its instance random.
	for (int32 I = 0; I < L.Puffs; I++)
		C->AddInstance(FTransform::Identity, false);
	return C;
}
