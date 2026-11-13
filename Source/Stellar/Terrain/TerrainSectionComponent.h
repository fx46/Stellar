#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "PackedNormal.h"
#include "TerrainSectionComponent.generated.h"

class FTerrainSectionRenderData;

/** GPU buffers for a section (one node, or a group of nodes), shared by the component and its scene proxy. */
using FTerrainSectionDataPtr = TSharedPtr<FTerrainSectionRenderData, ESPMode::ThreadSafe>;

/**
 * A meshed node as its section's vertex buffers hold it: positions in Unreal units relative to the
 * node's minimum corner, the packed tangent basis, colours, triangles. Compact (about 24 bytes a
 * vertex plus indices), so the nodes of a merged group can be kept to rebuild it when one changes.
 */
struct FTerrainMeshPart
{
	TArray<FVector3f> Positions;
	TArray<FPackedNormal> TangentX;
	TArray<FPackedNormal> TangentZ;
	TArray<FColor> Colors;
	TArray<int32> Indices;

	/** From node-local metres and unit normals (what the mesher produces). */
	static TSharedPtr<FTerrainMeshPart, ESPMode::ThreadSafe> FromMesh(TArray<FVector3f>&& Vertices, const TArray<FVector3f>& Normals,
		TArray<FColor>&& Colors, TArray<int32>&& Indices, float UnitsPerMeter);

	int32 NumTriangles() const { return Indices.Num() / 3; }
	SIZE_T GetAllocatedSize() const;
};
using FTerrainMeshPartPtr = TSharedPtr<FTerrainMeshPart, ESPMode::ThreadSafe>;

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

	/**
	 * Fills one section's buffers (CPU side only; any thread) from parts, each placed at its offset
	 * (Unreal units) from the section's origin. Null when the parts hold no triangles. The upload
	 * starts when the data is given to a component (SetSectionData, game thread).
	 */
	static FTerrainSectionDataPtr BuildRenderData(TConstArrayView<const FTerrainMeshPart*> Parts, TConstArrayView<FVector3f> Offsets);

	/** Use this mesh (null clears it); starts its upload if needed. The proxy is rebuilt the next time the component is shown. */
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
