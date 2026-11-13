#include "Terrain/TerrainSectionComponent.h"

#include "DynamicMeshBuilder.h"
#include "Engine/Engine.h"
#include "LocalVertexFactory.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "RayTracingInstance.h"
#include "RenderUtils.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "StaticMeshResources.h"

/** The buffers of one section. Created on the game thread, released and deleted on the render thread. */
class FTerrainSectionRenderData
{
public:
	explicit FTerrainSectionRenderData(ERHIFeatureLevel::Type FeatureLevel)
		: VertexFactory(FeatureLevel, "FTerrainSection")
	{
	}

	FStaticMeshVertexBuffers VertexBuffers;
	FDynamicMeshIndexBuffer32 IndexBuffer;
	FLocalVertexFactory VertexFactory;
#if RHI_RAYTRACING
	FRayTracingGeometry RayTracingGeometry;
#endif
	FBox3f Bounds = FBox3f(ForceInit);
	int32 NumVertices = 0;
	int32 NumIndices = 0;

	void ReleaseResources()
	{
		VertexBuffers.PositionVertexBuffer.ReleaseResource();
		VertexBuffers.StaticMeshVertexBuffer.ReleaseResource();
		VertexBuffers.ColorVertexBuffer.ReleaseResource();
		IndexBuffer.ReleaseResource();
		VertexFactory.ReleaseResource();
#if RHI_RAYTRACING
		RayTracingGeometry.ReleaseResource();
#endif
	}
};

namespace
{
	/** Fills the single mesh batch a section draws with (static and dynamic paths alike). */
	bool FillMeshBatch(const FTerrainSectionRenderData& D, const FMaterialRenderProxy* Material, bool bReverseCulling, FMeshBatch& Mesh)
	{
		if (D.NumIndices == 0 || Material == nullptr)
			return false;
		Mesh.VertexFactory = &D.VertexFactory;
		Mesh.MaterialRenderProxy = Material;
		Mesh.ReverseCulling = bReverseCulling;
		Mesh.Type = PT_TriangleList;
		Mesh.DepthPriorityGroup = SDPG_World;
		Mesh.bCanApplyViewModeOverrides = true;
		Mesh.LODIndex = 0;
		Mesh.CastShadow = true;
		Mesh.bUseForDepthPass = true;
		Mesh.bUseAsOccluder = true;
		FMeshBatchElement& E = Mesh.Elements[0];
		E.IndexBuffer = &D.IndexBuffer;
		E.FirstIndex = 0;
		E.NumPrimitives = D.NumIndices / 3;
		E.MinVertexIndex = 0;
		E.MaxVertexIndex = D.NumVertices - 1;
		return true;
	}
}

/** Static relevance: draw commands are cached when the proxy is added, not rebuilt every frame. */
class FTerrainSectionSceneProxy final : public FPrimitiveSceneProxy
{
public:
	FTerrainSectionSceneProxy(UTerrainSectionComponent* Component)
		: FPrimitiveSceneProxy(Component)
		, Data(Component->Data)
		, MaterialRelevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform()))
	{
		UMaterialInterface* M = Component->GetMaterial(0);
		Material = M != nullptr ? M : UMaterial::GetDefaultMaterial(MD_Surface);
		bStaticElementsAlwaysUseProxyPrimitiveUniformBuffer = true;
		EnableGPUSceneSupportFlags();
	}

	virtual SIZE_T GetTypeHash() const override
	{
		static size_t UniquePointer;
		return reinterpret_cast<size_t>(&UniquePointer);
	}

	virtual void DrawStaticElements(FStaticPrimitiveDrawInterface* PDI) override
	{
		FMeshBatch Mesh;
		if (FillMeshBatch(*Data, Material->GetRenderProxy(), IsLocalToWorldDeterminantNegative(), Mesh))
			PDI->DrawMesh(Mesh, FLT_MAX);
	}

	/** Only for views that need it (wireframe, rich editor views); the game uses the static path. */
	virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap,
		FMeshElementCollector& Collector) const override
	{
		const bool bWireframe = AllowDebugViewmodes() && ViewFamily.EngineShowFlags.Wireframe;
		FColoredMaterialRenderProxy* WireframeMaterial = nullptr;
		if (bWireframe)
		{
			WireframeMaterial = new FColoredMaterialRenderProxy(GEngine->WireframeMaterial ? GEngine->WireframeMaterial->GetRenderProxy() : nullptr,
				FLinearColor(0.f, 0.5f, 1.f));
			Collector.RegisterOneFrameMaterialProxy(WireframeMaterial);
		}
		const FMaterialRenderProxy* UseMaterial = bWireframe ? WireframeMaterial : Material->GetRenderProxy();
		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ViewIndex++)
		{
			if (!(VisibilityMap & (1 << ViewIndex)))
				continue;
			FMeshBatch& Mesh = Collector.AllocateMesh();
			if (!FillMeshBatch(*Data, UseMaterial, IsLocalToWorldDeterminantNegative(), Mesh))
				continue;
			Mesh.bWireframe = bWireframe;
			Mesh.Elements[0].PrimitiveUniformBuffer = GetUniformBuffer();
			Collector.AddMesh(ViewIndex, Mesh);
		}
	}

	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
	{
		FPrimitiveViewRelevance Result;
		Result.bDrawRelevance = IsShown(View);
		Result.bShadowRelevance = IsShadowCast(View);
		const bool bDynamic = (AllowDebugViewmodes() && View->Family->EngineShowFlags.Wireframe) || IsRichView(*View->Family);
		Result.bDynamicRelevance = bDynamic;
		Result.bStaticRelevance = !bDynamic;
		Result.bRenderInMainPass = ShouldRenderInMainPass();
		Result.bRenderInDepthPass = ShouldRenderInDepthPass();
		Result.bUsesLightingChannels = GetLightingChannelMask() != GetDefaultLightingChannelMask();
		Result.bRenderCustomDepth = ShouldRenderCustomDepth();
		Result.bTranslucentSelfShadow = bCastVolumetricTranslucentShadow;
		MaterialRelevance.SetPrimitiveViewRelevance(Result);
		Result.bVelocityRelevance = DrawsVelocity() && Result.bOpaque && Result.bRenderInMainPass;
		return Result;
	}

	virtual bool CanBeOccluded() const override { return !MaterialRelevance.bDisableDepthTest; }
	virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

#if RHI_RAYTRACING
	// Ray tracing keeps the dynamic path the procedural mesh used: caching static ray tracing
	// instances needs a ray tracing geometry group per section (left for later).
	virtual bool IsRayTracingRelevant() const override { return true; }
	virtual bool HasRayTracingRepresentation() const override { return true; }

	virtual void GetDynamicRayTracingInstances(FRayTracingInstanceCollector& Collector) override
	{
		static const auto CVarProcMeshes = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.RayTracing.Geometry.ProceduralMeshes"));
		if (CVarProcMeshes != nullptr && CVarProcMeshes->GetValueOnRenderThread() == 0)
			return;
		if (!Data->RayTracingGeometry.IsValid())
			return;
		TConstArrayView<const FSceneView*> Views = Collector.GetViews();
		const uint32 VisibilityMap = Collector.GetVisibilityMap();
		const int32 FirstView = FMath::CountTrailingZeros(VisibilityMap);
		if (!Views.IsValidIndex(FirstView))
			return;
		FMeshBatch Mesh;
		if (!FillMeshBatch(*Data, Material->GetRenderProxy(), IsLocalToWorldDeterminantNegative(), Mesh))
			return;
		Mesh.SegmentIndex = 0;
		Mesh.bCanApplyViewModeOverrides = false;
		Mesh.CastRayTracedShadow = IsShadowCast(Views[FirstView]);
		// The proxy's own primitive uniform buffer (static path): no per-frame buffer per section,
		// which the procedural mesh proxy allocated for every section every frame.
		Mesh.Elements[0].PrimitiveUniformBuffer = GetUniformBuffer();
		FRayTracingInstance Instance;
		Instance.Geometry = &Data->RayTracingGeometry;
		Instance.InstanceTransforms.Add(GetLocalToWorld());
		Instance.Materials.Add(Mesh);
		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ViewIndex++)
			if (VisibilityMap & (1 << ViewIndex))
				Collector.AddRayTracingInstance(ViewIndex, Instance);
	}
#endif

private:
	FTerrainSectionDataPtr Data;
	UMaterialInterface* Material = nullptr;
	FMaterialRelevance MaterialRelevance;
};

UTerrainSectionComponent::UTerrainSectionComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	bUseAsOccluder = true;
}

FTerrainSectionDataPtr UTerrainSectionComponent::BuildRenderData(TArray<FVector>&& Vertices, TArray<FVector>&& Normals, TArray<FColor>&& Colors,
	TArray<int32>&& Indices)
{
	const int32 N = Vertices.Num();
	if (N == 0 || Indices.Num() < 3)
		return nullptr;
	FTerrainSectionRenderData* D = new FTerrainSectionRenderData(GMaxRHIFeatureLevel);
	TArray<FDynamicMeshVertex> V;
	V.SetNumUninitialized(N);
	for (int32 I = 0; I < N; I++)
	{
		const FVector3f P(Vertices[I]);
		FVector3f Z(Normals.IsValidIndex(I) ? FVector3f(Normals[I]) : FVector3f::UpVector);
		Z = Z.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		const FVector3f X = (FMath::Abs(Z.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector).Cross(Z).GetSafeNormal();
		V[I] = FDynamicMeshVertex(P, X, Z, FVector2f::ZeroVector, Colors.IsValidIndex(I) ? Colors[I] : FColor::White);
		D->Bounds += P;
	}
	D->NumVertices = N;
	D->NumIndices = Indices.Num() - Indices.Num() % 3;
	D->IndexBuffer.Indices.SetNumUninitialized(D->NumIndices);
	for (int32 I = 0; I < D->NumIndices; I++)
		D->IndexBuffer.Indices[I] = uint32(Indices[I]);
	Vertices.Empty();
	Normals.Empty();
	Colors.Empty();
	Indices.Empty();

	D->VertexBuffers.InitFromDynamicVertex(&D->VertexFactory, V, 1);
	BeginInitResource(&D->VertexBuffers.PositionVertexBuffer);
	BeginInitResource(&D->VertexBuffers.StaticMeshVertexBuffer);
	BeginInitResource(&D->VertexBuffers.ColorVertexBuffer);
	BeginInitResource(&D->IndexBuffer);
	BeginInitResource(&D->VertexFactory);
#if RHI_RAYTRACING
	if (IsRayTracingEnabled())
	{
		ENQUEUE_RENDER_COMMAND(InitTerrainSectionRayTracing)([D](FRHICommandListImmediate& RHICmdList) {
			FRayTracingGeometryInitializer Initializer;
			Initializer.DebugName = FName(TEXT("TerrainSection"));
			Initializer.IndexBuffer = D->IndexBuffer.IndexBufferRHI;
			Initializer.TotalPrimitiveCount = D->NumIndices / 3;
			Initializer.GeometryType = RTGT_Triangles;
			Initializer.bFastBuild = true;
			Initializer.bAllowUpdate = false;
			FRayTracingGeometrySegment Segment;
			Segment.VertexBuffer = D->VertexBuffers.PositionVertexBuffer.VertexBufferRHI;
			Segment.MaxVertices = D->VertexBuffers.PositionVertexBuffer.GetNumVertices();
			Segment.NumPrimitives = Initializer.TotalPrimitiveCount;
			Initializer.Segments.Add(Segment);
			D->RayTracingGeometry.SetInitializer(Initializer);
			D->RayTracingGeometry.InitResource(RHICmdList);
		});
	}
#endif
	// The last reference may drop on either thread; resources are always released on the render thread.
	return FTerrainSectionDataPtr(D, [](FTerrainSectionRenderData* P) {
		ENQUEUE_RENDER_COMMAND(ReleaseTerrainSection)([P](FRHICommandListImmediate&) {
			P->ReleaseResources();
			delete P;
		});
	});
}

void UTerrainSectionComponent::SetSectionData(FTerrainSectionDataPtr InData)
{
	Data = MoveTemp(InData);
	LocalBounds = Data.IsValid() ? FBoxSphereBounds(FBox(Data->Bounds)) : FBoxSphereBounds(ForceInit);
	UpdateBounds();
	MarkRenderStateDirty();
}

int32 UTerrainSectionComponent::NumTriangles() const
{
	return Data.IsValid() ? Data->NumIndices / 3 : 0;
}

FPrimitiveSceneProxy* UTerrainSectionComponent::CreateSceneProxy()
{
	return Data.IsValid() && Data->NumIndices > 0 ? new FTerrainSectionSceneProxy(this) : nullptr;
}

FBoxSphereBounds UTerrainSectionComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	return LocalBounds.TransformBy(LocalToWorld);
}
