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
	/** Set on the game thread when the render thread was asked to create the GPU resources. */
	bool bUploadStarted = false;

	/** Render thread: create the GPU resources from the CPU data filled on a worker. */
	void InitResources(FRHICommandListBase& RHICmdList)
	{
		VertexBuffers.PositionVertexBuffer.InitResource(RHICmdList);
		VertexBuffers.StaticMeshVertexBuffer.InitResource(RHICmdList);
		VertexBuffers.ColorVertexBuffer.InitResource(RHICmdList);
		IndexBuffer.InitResource(RHICmdList);
		FLocalVertexFactory::FDataType Data;
		VertexBuffers.PositionVertexBuffer.BindPositionVertexBuffer(&VertexFactory, Data);
		VertexBuffers.StaticMeshVertexBuffer.BindTangentVertexBuffer(&VertexFactory, Data);
		VertexBuffers.StaticMeshVertexBuffer.BindPackedTexCoordVertexBuffer(&VertexFactory, Data);
		VertexBuffers.StaticMeshVertexBuffer.BindLightMapVertexBuffer(&VertexFactory, Data, 0);
		VertexBuffers.ColorVertexBuffer.BindColorVertexBuffer(&VertexFactory, Data);
		VertexFactory.SetData(RHICmdList, Data);
		VertexFactory.InitResource(RHICmdList);
	}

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

FTerrainMeshPartPtr FTerrainMeshPart::FromMesh(TArray<FVector3f>&& Vertices, const TArray<FVector3f>& Normals, TArray<FColor>&& InColors,
	TArray<int32>&& InIndices, float UnitsPerMeter)
{
	FTerrainMeshPartPtr P = MakeShared<FTerrainMeshPart, ESPMode::ThreadSafe>();
	const int32 N = Vertices.Num();
	P->Positions = MoveTemp(Vertices);
	P->TangentX.SetNumUninitialized(N);
	P->TangentZ.SetNumUninitialized(N);
	for (int32 I = 0; I < N; I++)
	{
		P->Positions[I] *= UnitsPerMeter;
		FVector3f Z(Normals.IsValidIndex(I) ? Normals[I] : FVector3f::UpVector);
		Z = Z.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		const FVector3f X = (FMath::Abs(Z.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector).Cross(Z).GetSafeNormal();
		// As FDynamicMeshVertex packs them (basis determinant +1).
		P->TangentX[I] = FPackedNormal(X);
		P->TangentZ[I] = FPackedNormal(Z);
		P->TangentZ[I].Vector.W = 127;
	}
	P->Colors = MoveTemp(InColors);
	P->Colors.SetNum(N);
	P->Indices = MoveTemp(InIndices);
	P->Indices.SetNum(P->Indices.Num() - P->Indices.Num() % 3);
	return P;
}

SIZE_T FTerrainMeshPart::GetAllocatedSize() const
{
	return Positions.GetAllocatedSize() + TangentX.GetAllocatedSize() + TangentZ.GetAllocatedSize() + Colors.GetAllocatedSize()
		+ Indices.GetAllocatedSize();
}

FTerrainSectionDataPtr UTerrainSectionComponent::BuildRenderData(TConstArrayView<const FTerrainMeshPart*> Parts, TConstArrayView<FVector3f> Offsets)
{
	check(Parts.Num() == Offsets.Num());
	int32 NumVertices = 0, NumIndices = 0;
	for (const FTerrainMeshPart* P : Parts)
		if (P != nullptr && P->Indices.Num() >= 3)
		{
			NumVertices += P->Positions.Num();
			NumIndices += P->Indices.Num();
		}
	if (NumIndices == 0)
		return nullptr;
	FTerrainSectionRenderData* D = new FTerrainSectionRenderData(GMaxRHIFeatureLevel);
	FPositionVertexBuffer& PB = D->VertexBuffers.PositionVertexBuffer;
	FStaticMeshVertexBuffer& SB = D->VertexBuffers.StaticMeshVertexBuffer;
	FColorVertexBuffer& CB = D->VertexBuffers.ColorVertexBuffer;
	PB.Init(NumVertices);
	SB.Init(NumVertices, 1);
	CB.Init(NumVertices);
	D->IndexBuffer.Indices.SetNumUninitialized(NumIndices);
	int32 V = 0, Ix = 0;
	for (int32 PartIndex = 0; PartIndex < Parts.Num(); PartIndex++)
	{
		const FTerrainMeshPart* P = Parts[PartIndex];
		if (P == nullptr || P->Indices.Num() < 3)
			continue;
		const FVector3f Offset = Offsets[PartIndex];
		const int32 Base = V;
		for (int32 I = 0; I < P->Positions.Num(); I++, V++)
		{
			const FVector3f Pos = P->Positions[I] + Offset;
			PB.VertexPosition(V) = Pos;
			D->Bounds += Pos;
			// The basis FStaticMeshVertexBuffers::InitFromDynamicVertex writes for an FDynamicMeshVertex.
			const FPackedNormal& X = P->TangentX[I];
			const FPackedNormal& Z = P->TangentZ[I];
			SB.SetVertexTangents(V, X.ToFVector3f(), FVector3f(GenerateYAxis(X, Z)), Z.ToFVector3f());
			SB.SetVertexUV(V, 0, FVector2f::ZeroVector);
			CB.VertexColor(V) = P->Colors[I];
		}
		for (const int32 Index : P->Indices)
			D->IndexBuffer.Indices[Ix++] = uint32(Base + Index);
	}
	D->NumVertices = NumVertices;
	D->NumIndices = NumIndices;
	// The last reference may drop on any thread; uploaded resources are released on the render thread.
	return FTerrainSectionDataPtr(D, [](FTerrainSectionRenderData* P) {
		if (!P->bUploadStarted)
		{
			delete P; // never reached the GPU
			return;
		}
		ENQUEUE_RENDER_COMMAND(ReleaseTerrainSection)([P](FRHICommandListImmediate&) {
			P->ReleaseResources();
			delete P;
		});
	});
}

void UTerrainSectionComponent::SetSectionData(FTerrainSectionDataPtr InData)
{
	if (InData.IsValid() && !InData->bUploadStarted)
	{
		InData->bUploadStarted = true;
		FTerrainSectionRenderData* D = InData.Get(); // released by the deleter, which runs after this command
		ENQUEUE_RENDER_COMMAND(InitTerrainSection)([D](FRHICommandListImmediate& RHICmdList) {
			D->InitResources(RHICmdList);
#if RHI_RAYTRACING
			if (IsRayTracingEnabled())
			{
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
			}
#endif
		});
	}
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
