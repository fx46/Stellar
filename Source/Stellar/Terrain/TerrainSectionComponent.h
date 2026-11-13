#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "TerrainSectionComponent.generated.h"

class FTerrainSectionRenderData;

/** GPU buffers for one meshed terrain node, shared by the component and its scene proxy. */
using FTerrainSectionDataPtr = TSharedPtr<FTerrainSectionRenderData, ESPMode::ThreadSafe>;

/**
 * One terrain section (an octree node's mesh) drawn through the engine's static mesh path.
 *
 * A UProceduralMeshComponent has dynamic relevance: every frame, for every view and shadow view,
 * the renderer asks each of the ~1,100 resident sections for its mesh batches and builds fresh
 * mesh draw commands, and gathers its ray tracing instance. Here the section's buffers are built
 * once (BuildRenderData, off the render thread's critical path, while the cut is staged) and the
 * proxy has static relevance, so its draw commands are cached when it is added to the scene and
 * reused every frame after.
 *
 * Visibility: a hidden component has no proxy at all (the engine does not add hidden primitives
 * to the scene), so the terrain stages a new cut with hidden components whose buffers are already
 * uploading, and showing them at the swap only creates cheap proxies over finished buffers.
 */
UCLASS(ClassGroup = Rendering)
class STELLAR_API UTerrainSectionComponent : public UMeshComponent
{
	GENERATED_BODY()

public:
	UTerrainSectionComponent(const FObjectInitializer& ObjectInitializer);

	/** Builds GPU buffers for a node-local mesh (Unreal units). Starts the upload on the render thread. */
	static FTerrainSectionDataPtr BuildRenderData(TArray<FVector>&& Vertices, TArray<FVector>&& Normals, TArray<FColor>&& Colors,
		TArray<int32>&& Indices);

	/** Use this mesh (null clears it). The proxy is rebuilt the next time the component is shown. */
	void SetSectionData(FTerrainSectionDataPtr InData);
	bool HasSectionData() const { return Data.IsValid(); }
	int32 NumTriangles() const;

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	virtual int32 GetNumMaterials() const override { return 1; }

private:
	FTerrainSectionDataPtr Data;
	FBoxSphereBounds LocalBounds = FBoxSphereBounds(ForceInit);

	friend class FTerrainSectionSceneProxy;
};
