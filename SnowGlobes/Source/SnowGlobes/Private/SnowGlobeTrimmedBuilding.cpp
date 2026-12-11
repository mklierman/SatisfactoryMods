// Trim building meshes at the glass while keeping their original materials, textures, and paint

#include "SnowGlobeMiniatureComponent.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "SnowGlobeClipping.h"
#include "SnowGlobeMeshReadback.h"
#include "SnowGlobeScene.h"
#include "StaticMeshAttributes.h"

namespace
{
	struct FSnowGlobeTexturedSection
	{
		TArray<FSnowGlobeClippingVertex> Vertices;
		TArray<int32> Triangles;

		void AddTriangle(const FSnowGlobeClippingVertex (&source)[3], const SnowGlobeScene::FTriangleWeights& polygon);
		void AppendTo(FMeshDescription& description, FStaticMeshAttributes& attributes, FName slotName) const;
	};

	void FSnowGlobeTexturedSection::AddTriangle(const FSnowGlobeClippingVertex (&source)[3], const SnowGlobeScene::FTriangleWeights& polygon)
	{
		const int32 first = Vertices.Num();
		for (const FVector& weight : polygon)
		{
			FSnowGlobeClippingVertex& vertex = Vertices.AddDefaulted_GetRef();
			vertex.Position = source[0].Position * weight.X + source[1].Position * weight.Y + source[2].Position * weight.Z;
			vertex.Normal = (source[0].Normal * weight.X + source[1].Normal * weight.Y + source[2].Normal * weight.Z).GetSafeNormal();
			const FVector tangent = source[0].Tangent * weight.X + source[1].Tangent * weight.Y + source[2].Tangent * weight.Z;
			vertex.Tangent = FVector::VectorPlaneProject(tangent, vertex.Normal).GetSafeNormal();

			const double tangentSign = source[0].TangentSign * weight.X + source[1].TangentSign * weight.Y + source[2].TangentSign * weight.Z;
			vertex.TangentSign = 1.0f;
			if (tangentSign < 0.0)
			{
				vertex.TangentSign = -1.0f;
			}

			for (int32 channel = 0; channel < UE_ARRAY_COUNT(vertex.UVs); ++channel)
			{
				vertex.UVs[channel] = source[0].UVs[channel] * weight.X + source[1].UVs[channel] * weight.Y + source[2].UVs[channel] * weight.Z;
			}

			vertex.Color = source[0].Color * float(weight.X) + source[1].Color * float(weight.Y) + source[2].Color * float(weight.Z);
		}

		for (int32 index = 1; index + 1 < polygon.Num(); ++index)
		{
			Triangles.Append({first, first + index, first + index + 1});
		}
	}

	void FSnowGlobeTexturedSection::AppendTo(FMeshDescription& description, FStaticMeshAttributes& attributes, FName slotName) const
	{
		const FPolygonGroupID group = description.CreatePolygonGroup();
		attributes.GetPolygonGroupMaterialSlotNames()[group] = slotName;
		auto positions = attributes.GetVertexPositions();
		auto normals = attributes.GetVertexInstanceNormals();
		auto tangents = attributes.GetVertexInstanceTangents();
		auto binormalSigns = attributes.GetVertexInstanceBinormalSigns();
		auto colors = attributes.GetVertexInstanceColors();
		auto uvs = attributes.GetVertexInstanceUVs();

		TArray<FVertexInstanceID> instances;
		instances.Reserve(Vertices.Num());

		for (const FSnowGlobeClippingVertex& output : Vertices)
		{
			const FVertexID vertex = description.CreateVertex();
			const FVertexInstanceID instance = description.CreateVertexInstance(vertex);
			instances.Add(instance);
			positions[vertex] = FVector3f(output.Position);
			normals[instance] = FVector3f(output.Normal);
			tangents[instance] = FVector3f(output.Tangent);
			binormalSigns[instance] = output.TangentSign;
			colors[instance] = FVector4f(output.Color);

			for (int32 channel = 0; channel < UE_ARRAY_COUNT(output.UVs); ++channel)
			{
				uvs.Set(instance, channel, FVector2f(output.UVs[channel]));
			}
		}

		for (int32 index = 0; index < Triangles.Num(); index += 3)
		{
			const FVertexInstanceID triangle[] = {instances[Triangles[index]], instances[Triangles[index + 1]], instances[Triangles[index + 2]]};
			description.CreateTriangle(group, triangle);
		}
	}
}

FSnowGlobeMeshReadback* USnowGlobeMiniatureComponent::GetClippedMeshSource(UStaticMesh& sourceMesh)
{
	if (const auto* cached = clippedMeshSources.Find(&sourceMesh))
	{
		return cached->Get();
	}

	constexpr int32 maxCachedSources = 16;
	if (clippedMeshSources.Num() >= maxCachedSources)
	{
		for (auto entry = clippedMeshSources.CreateIterator(); entry; ++entry)
		{
			if (entry.Value()->CanEvict())
			{
				entry.RemoveCurrent();
				break;
			}
		}

		if (clippedMeshSources.Num() >= maxCachedSources)
		{
			return nullptr;
		}
	}

	TSharedPtr<FSnowGlobeMeshReadback, ESPMode::ThreadSafe> geometry = MakeShared<FSnowGlobeMeshReadback, ESPMode::ThreadSafe>();
	geometry->Request(sourceMesh.GetRenderData(), SnowGlobeScene::UseDetailedFactoryMesh(sourceMesh));

	return clippedMeshSources.Add(&sourceMesh, MoveTemp(geometry)).Get();
}

bool USnowGlobeMiniatureComponent::AddTrimmedBuilding(const FSnowGlobeMeshPiece& piece)
{
	UStaticMesh* sourceMesh = piece.Style.Mesh.Get();
	if (!sourceMesh)
	{
		return true;
	}

	FSnowGlobeMeshReadback* geometry = GetClippedMeshSource(*sourceMesh);
	if (!geometry || !geometry->IsReady())
	{
		return false;
	}

	if (!geometry->HasMesh())
	{
		return true;
	}

	const double radius = GetMiniatureRadius();
	FMeshDescription description;
	FStaticMeshAttributes attributes(description);
	attributes.Register();
	attributes.GetVertexInstanceUVs().SetNumChannels(4);
	TArray<FStaticMaterial> materials;

	for (const FSnowGlobeClippingSection& section : geometry->Sections)
	{
		FSnowGlobeTexturedSection output;
		const uint64 lastIndex = uint64(section.FirstIndex) + uint64(section.TriangleCount) * 3;
		if (lastIndex > geometry->IndexCount)
		{
			continue;
		}

		for (uint32 index = section.FirstIndex; index < lastIndex; index += 3)
		{
			const uint32 a = geometry->GetIndex(index);
			const uint32 b = geometry->GetIndex(index + 1);
			const uint32 c = geometry->GetIndex(index + 2);
			if (FMath::Max3(a, b, c) >= geometry->VertexCount)
			{
				continue;
			}
			const FSnowGlobeClippingVertex vertices[] = {geometry->GetVertex(a), geometry->GetVertex(b), geometry->GetVertex(c)};
			const FVector points[] = {piece.Transform.TransformPosition(vertices[0].Position), piece.Transform.TransformPosition(vertices[1].Position), piece.Transform.TransformPosition(vertices[2].Position)};
			const FVector normal = FVector::CrossProduct(points[1] - points[0], points[2] - points[0]).GetSafeNormal();
			const auto polygon = SnowGlobeScene::ClipTriangleToSphere(points, normal, radius, 32);
			if (polygon.Num() >= 3)
			{
				output.AddTriangle(vertices, polygon);
			}
		}

		if (output.Triangles.IsEmpty())
		{
			continue;
		}

		UMaterialInterface* material = sourceMesh->GetMaterial(section.MaterialIndex);
		if (piece.Style.Materials.IsValidIndex(section.MaterialIndex) && piece.Style.Materials[section.MaterialIndex].IsValid())
		{
			material = piece.Style.Materials[section.MaterialIndex].Get();
		}

		const FName slotName(*FString::Printf(TEXT("ClippedSection%d"), materials.Num()));
		materials.Emplace(material, slotName);
		output.AppendTo(description, attributes, slotName);
	}

	if (materials.IsEmpty())
	{
		return true;
	}

	// Use a regular mesh for ficsmas lights
	UStaticMeshComponent* component = nullptr;
	if (piece.Style.HasFicsmasStringLights())
	{
		component = NewObject<UStaticMeshComponent>(renderActor, NAME_None, RF_Transient);
		component->SetRelativeTransform(piece.Transform);
		component->ComponentTags.Add(SnowGlobeScene::NoSnowCoverTag);
	}
	else
	{
		component = NewObject<UInstancedStaticMeshComponent>(renderActor, NAME_None, RF_Transient);
	}

	UStaticMesh* clippedMesh = NewObject<UStaticMesh>(component, NAME_None, RF_Transient);
	clippedMesh->SetStaticMaterials(materials);
	UStaticMesh::FBuildMeshDescriptionsParams build;
	build.bFastBuild = true;
	build.bMarkPackageDirty = false;
	build.bCommitMeshDescription = false;
	build.PerLODOverrides.AddDefaulted_GetRef().bUseFullPrecisionUVs = true;

	if (!clippedMesh->BuildFromMeshDescriptions({&description}, build))
	{
		component->DestroyComponent();

		return true;
	}

	component->SetupAttachment(miniatureMeshRoot);
	component->SetMobility(EComponentMobility::Movable);
	component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	component->SetCanEverAffectNavigation(false);
	component->SetCastShadow(false);
	component->SetReceivesDecals(false);
	component->SetEvaluateWorldPositionOffset(false);
	component->SetEvaluateWorldPositionOffsetInRayTracing(false);
	component->SetVisibility(false);
	component->SetStaticMesh(clippedMesh);
	component->SetCustomPrimitiveDataFloatArray(0, piece.Style.PrimitiveData);

	if (UInstancedStaticMeshComponent* instances = Cast<UInstancedStaticMeshComponent>(component))
	{
		instances->SetNumCustomDataFloats(piece.InstanceData.Num());
		const int32 instance = instances->AddInstance(piece.Transform);

		if (!piece.InstanceData.IsEmpty())
		{
			instances->SetCustomData(instance, piece.InstanceData);
		}
	}

	pendingMeshes.Add(component);

	return true;
}
