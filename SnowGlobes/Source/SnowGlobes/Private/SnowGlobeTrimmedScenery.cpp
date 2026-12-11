// Trim large rocks and water surfaces to fit inside the globe

#include "SnowGlobeMiniatureComponent.h"

#include "Chaos/TriangleMeshImplicitObject.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "ProceduralMeshComponent.h"
#include "SnowGlobeClipping.h"
#include "SnowGlobeMeshReadback.h"
#include "SnowGlobeScene.h"
#include "StaticMeshResources.h"

namespace
{
	struct FSnowGlobeTrimmedSurface
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FLinearColor> Colors;
		TArray<int32> Triangles;
		double Radius;
		FLinearColor Color;

		void AddTriangle(const FVector& a, const FVector& b, const FVector& c);
	};

	void FSnowGlobeTrimmedSurface::AddTriangle(const FVector& a, const FVector& b, const FVector& c)
	{
		const FVector normal = FVector::CrossProduct(c - a, b - a).GetSafeNormal();
		const FVector points[] = {a, b, c};
		const auto polygon = SnowGlobeScene::ClipTriangleToSphere(points, normal, Radius, 20, true);

		if (polygon.Num() < 3)
		{
			return;
		}

		const int32 start = Vertices.Num();

		for (const FVector& weight : polygon)
		{
			Vertices.Add(a * weight.X + b * weight.Y + c * weight.Z);
			Normals.Add(normal);
			Colors.Add(Color);
		}

		for (int32 vertex = 1; vertex + 1 < polygon.Num(); ++vertex)
		{
			Triangles.Append({start, start + vertex, start + vertex + 1});
		}
	}

	void AddSceneryRenderTriangles(FSnowGlobeTrimmedSurface& surface, const UStaticMesh& mesh, const FTransform& toGlobe)
	{
		const FStaticMeshRenderData* data = mesh.GetRenderData();
		if (!mesh.bAllowCPUAccess || !data)
		{
			return;
		}

		for (int32 index = data->LODResources.Num() - 1; index >= data->CurrentFirstLODIdx; --index)
		{
			const FStaticMeshLODResources& lod = data->LODResources[index];
			const FPositionVertexBuffer& positions = lod.VertexBuffers.PositionVertexBuffer;

			if (!lod.IndexBuffer.GetAllowCPUAccess() || !positions.GetVertexData())
			{
				continue;
			}

			for (int32 triangle = 0; triangle + 2 < lod.IndexBuffer.GetNumIndices(); triangle += 3)
			{
				const FVector a(positions.VertexPosition(lod.IndexBuffer.GetIndex(triangle)));
				const FVector b(positions.VertexPosition(lod.IndexBuffer.GetIndex(triangle + 1)));
				const FVector c(positions.VertexPosition(lod.IndexBuffer.GetIndex(triangle + 2)));
				surface.AddTriangle(toGlobe.TransformPosition(a), toGlobe.TransformPosition(b), toGlobe.TransformPosition(c));
			}

			return;
		}
	}

}

bool USnowGlobeMiniatureComponent::AddTrimmedScenery(const FSnowGlobeMeshPiece& piece)
{
	UStaticMesh* sourceMesh = piece.Style.Mesh.Get();
	if (!sourceMesh)
	{
		return true;
	}

	FSnowGlobeTrimmedSurface surface;
	surface.Radius = GetMiniatureRadius();
	surface.Color = FLinearColor(0.26f, 0.24f, 0.22f);
	const bool water = SnowGlobeScene::IsWaterSurface(*sourceMesh);
	if (water)
	{
		surface.Color = FLinearColor(0.04f, 0.25f, 0.31f);
	}

	AddSceneryRenderTriangles(surface, *sourceMesh, piece.Transform);

	if (surface.Triangles.IsEmpty() && water)
	{
		FSnowGlobeMeshReadback* geometry = GetClippedMeshSource(*sourceMesh);
		if (!geometry || !geometry->IsReady())
		{
			return false;
		}

		if (!geometry->HasMesh())
		{
			return true;
		}

		for (uint32 triangle = 0; triangle + 2 < geometry->IndexCount; triangle += 3)
		{
			const uint32 a = geometry->GetIndex(triangle);
			const uint32 b = geometry->GetIndex(triangle + 1);
			const uint32 c = geometry->GetIndex(triangle + 2);
			if (a < geometry->VertexCount && b < geometry->VertexCount && c < geometry->VertexCount)
			{
				surface.AddTriangle(piece.Transform.TransformPosition(geometry->GetPosition(a)),
					piece.Transform.TransformPosition(geometry->GetPosition(b)),
					piece.Transform.TransformPosition(geometry->GetPosition(c)));
			}
		}
	}
	else if (surface.Triangles.IsEmpty())
	{
		if (const UBodySetup* body = sourceMesh->GetBodySetup())
		{
			const FBox bounds = FBox(-FVector(surface.Radius), FVector(surface.Radius)).TransformBy(piece.Transform.ToInverseMatrixWithScale());
			for (const Chaos::FTriangleMeshImplicitObjectPtr& collision : body->TriMeshGeometries)
			{
				collision->VisitTriangles(Chaos::FAABB3(bounds.Min, bounds.Max), Chaos::FRigidTransform3::Identity,
					[&surface, &piece](const Chaos::FTriangle& triangle, int32, int32, int32, int32)
					{
						surface.AddTriangle(piece.Transform.TransformPosition(triangle.GetVertex(0)),
							piece.Transform.TransformPosition(triangle.GetVertex(1)), piece.Transform.TransformPosition(triangle.GetVertex(2)));
					});
			}
		}
	}

	if (surface.Triangles.IsEmpty())
	{
		return true;
	}

	UProceduralMeshComponent* mesh = NewObject<UProceduralMeshComponent>(renderActor, NAME_None, RF_Transient);
	mesh->SetupAttachment(miniatureMeshRoot);
	mesh->SetMobility(EComponentMobility::Movable);
	mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	mesh->SetCanEverAffectNavigation(false);
	mesh->SetCastShadow(false);
	mesh->SetVisibility(false);

	if (water)
	{
		mesh->ComponentTags.Add(SnowGlobeScene::NoSnowCoverTag);
	}

	mesh->CreateMeshSection_LinearColor(0, surface.Vertices, surface.Triangles, surface.Normals, {}, surface.Colors, {}, false, false);
	pendingMeshes.Add(mesh);

	return true;
}
