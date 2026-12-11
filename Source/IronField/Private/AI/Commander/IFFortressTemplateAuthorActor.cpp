#include "AI/Commander/IFFortressTemplateAuthorActor.h"

#include "AI/Commander/IFCommanderBuildCatalog.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFLog.h"
#include "Engine/StaticMesh.h"

#if WITH_EDITOR
#include "UObject/Package.h"
#endif

namespace IFFortressAuthorInternal
{
	const UIFStructureDataAsset* LoadStructureDataSync(const UIFCommanderBuildCatalog& Catalog, EIFStructureType Type)
	{
		const TSoftObjectPtr<UIFStructureDataAsset>* const Ref = Catalog.Structures.Find(Type);
		return Ref ? Ref->LoadSynchronous() : nullptr;
	}

	TOptional<EIFStructureType> FindTypeForMesh(const UIFCommanderBuildCatalog& Catalog, const UStaticMesh* Mesh)
	{
		TOptional<EIFStructureType> Match;
		for (const auto& Entry : Catalog.Structures)
		{
			if (IsValid(Mesh) && IFStructureBounds::GetPrimaryMesh(Entry.Value.LoadSynchronous()) == Mesh)
			{
				if (Match.IsSet())
				{
					return {};
				}
				Match = Entry.Key;
			}
		}
		return Match;
	}
}

AIFFortressTemplateAuthorActor::AIFFortressTemplateAuthorActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bIsEditorOnlyActor = true;
	bNetLoadOnClient = false;

	AuthorRoot = CreateDefaultSubobject<USceneComponent>(TEXT("AuthorRoot"));
	SetRootComponent(AuthorRoot);
	AuthorRoot->SetMobility(EComponentMobility::Static);

#if WITH_EDITORONLY_DATA
	TerritoryBoundsGuide = CreateDefaultSubobject<UBoxComponent>(TEXT("TerritoryBoundsGuide"));
	TerritoryBoundsGuide->SetupAttachment(AuthorRoot);
	TerritoryBoundsGuide->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TerritoryBoundsGuide->SetCanEverAffectNavigation(false);
	TerritoryBoundsGuide->SetBoxExtent(FVector(1350.f, 1350.f, 120.f));
	TerritoryBoundsGuide->ShapeColor = FColor(40, 180, 255, 255);
	TerritoryBoundsGuide->bIsEditorOnly = true;

	KeepClearZoneGuide = CreateDefaultSubobject<UBoxComponent>(TEXT("KeepClearZoneGuide"));
	KeepClearZoneGuide->SetupAttachment(AuthorRoot);
	KeepClearZoneGuide->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	KeepClearZoneGuide->SetCanEverAffectNavigation(false);
	KeepClearZoneGuide->SetBoxExtent(FVector(320.f, 320.f, 160.f));
	KeepClearZoneGuide->ShapeColor = FColor(255, 190, 40, 255);
	KeepClearZoneGuide->bIsEditorOnly = true;
#endif
}

#if WITH_EDITOR
void AIFFortressTemplateAuthorActor::ClearPreviewMeshes()
{
	for (UStaticMeshComponent* const MeshComp : SpawnedPreviewMeshes)
	{
		if (IsValid(MeshComp))
		{
			MeshComp->DestroyComponent();
		}
	}
	SpawnedPreviewMeshes.Reset();
	PreviewMetadata.Reset();
}

void AIFFortressTemplateAuthorActor::LoadTemplateToViewport()
{
	ClearPreviewMeshes();

	if (!IsValid(TargetTemplate) || !IsValid(TargetTemplate->AuthoringCatalog))
	{
		UE_LOG(LogIFCommander, Warning, TEXT("[AuthorActor] Assign a template with a construction catalog before loading its preview."));
		return;
	}

	if (IsValid(TerritoryBoundsGuide))
	{
		TerritoryBoundsGuide->SetVisibility(bShowTerritoryGuides);
		TerritoryBoundsGuide->SetBoxExtent(FVector(
			FMath::Max(200.f, TargetTemplate->AuthoringTerritoryHalfExtentCm.X),
			FMath::Max(200.f, TargetTemplate->AuthoringTerritoryHalfExtentCm.Y),
			120.f));
	}
	if (IsValid(KeepClearZoneGuide))
	{
		KeepClearZoneGuide->SetVisibility(bShowTerritoryGuides);
		KeepClearZoneGuide->SetRelativeLocation(TargetTemplate->AuthoringKeepHintOffsetCm + FVector(0.f, 0.f, 160.f));
	}

	for (int32 Index = 0; Index < TargetTemplate->Pieces.Num(); ++Index)
	{
		const FIFFortressTemplatePiece& Piece = TargetTemplate->Pieces[Index];
		const FName CompName(*FString::Printf(TEXT("Piece_%02d_%s"),
			Index,
			*StaticEnum<EIFStructureType>()->GetNameStringByValue(static_cast<int64>(Piece.StructureType))));

		UStaticMeshComponent* const MeshComp = NewObject<UStaticMeshComponent>(this, CompName, RF_Transactional | RF_Transient);
		if (!IsValid(MeshComp))
		{
			continue;
		}

		MeshComp->SetupAttachment(AuthorRoot);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->SetCanEverAffectNavigation(false);
		MeshComp->bIsEditorOnly = true;

		const UIFStructureDataAsset* const StructData = IFFortressAuthorInternal::LoadStructureDataSync(*TargetTemplate->AuthoringCatalog, Piece.StructureType);
		if (IsValid(StructData))
		{
			if (UStaticMesh* const PreviewMesh = IFStructureBounds::GetPrimaryMesh(StructData))
			{
				MeshComp->SetStaticMesh(PreviewMesh);
			}
		}

		MeshComp->SetRelativeLocation(Piece.RelativeLocationCm);
		MeshComp->SetRelativeRotation(FRotator(0.f, Piece.RelativeYawDegrees, 0.f));
		MeshComp->RegisterComponent();
		AddInstanceComponent(MeshComp);
		SpawnedPreviewMeshes.Add(MeshComp);

		FIFFortressAuthorPreviewPiece Entry;
		Entry.ComponentName = CompName;
		Entry.StructureType = Piece.StructureType;
		Entry.BuildPriority = Piece.BuildPriority;
		Entry.Sector = Piece.Sector;
		Entry.bOverrideSector = Piece.bOverrideSector;
		Entry.ReservedRadiusCm = UIFFortressTemplateDataAsset::ResolveDefaultReservedRadius(
			Piece, StructData);
		PreviewMetadata.Add(Entry);
	}

	UE_LOG(LogIFCommander, Log, TEXT("[AuthorActor] Loaded %d preview pieces from %s."),
		SpawnedPreviewMeshes.Num(), *GetNameSafe(TargetTemplate));
}

void AIFFortressTemplateAuthorActor::BakeViewportToTemplateAsset()
{
	if (!IsValid(TargetTemplate) || !IsValid(TargetTemplate->AuthoringCatalog))
	{
		UE_LOG(LogIFCommander, Warning, TEXT("[AuthorActor] Assign a template with a construction catalog before baking."));
		return;
	}

	TMap<FName, const FIFFortressAuthorPreviewPiece*> MetaByName;
	for (const FIFFortressAuthorPreviewPiece& Entry : PreviewMetadata)
	{
		MetaByName.Add(Entry.ComponentName, &Entry);
	}

	TInlineComponentArray<UStaticMeshComponent*> AllMeshes;
	GetComponents(AllMeshes);

	TArray<FIFFortressTemplatePiece> BakedPieces;
	BakedPieces.Reserve(AllMeshes.Num());

	struct FBakedConnector
	{
		int32 PieceIndex = INDEX_NONE;
		FVector2D WorldPos2D = FVector2D::ZeroVector;
	};
	TArray<FBakedConnector> AllConnectors;

	for (UStaticMeshComponent* const MeshComp : AllMeshes)
	{
		if (!IsValid(MeshComp) || MeshComp == AuthorRoot)
		{
			continue;
		}

		const FName CompName = MeshComp->GetFName();
		const FIFFortressAuthorPreviewPiece* const* FoundMeta = MetaByName.Find(CompName);

		FIFFortressTemplatePiece Piece;
		Piece.RelativeLocationCm = MeshComp->GetRelativeLocation();
		Piece.RelativeLocationCm.Z = 0.f;
		Piece.RelativeYawDegrees = FRotator::NormalizeAxis(MeshComp->GetRelativeRotation().Yaw);

		if (FoundMeta && *FoundMeta)
		{
			Piece.StructureType = (*FoundMeta)->StructureType;
			Piece.BuildPriority = FMath::Max(1, (*FoundMeta)->BuildPriority);
			Piece.bOverrideSector = (*FoundMeta)->bOverrideSector;
			Piece.Sector = Piece.bOverrideSector
				? (*FoundMeta)->Sector
				: UIFFortressTemplateDataAsset::InferSectorFromCanonicalOffset(Piece.RelativeLocationCm, Piece.StructureType);
			Piece.ReservedRadiusCm = (*FoundMeta)->ReservedRadiusCm;
		}
		else
		{
			const TOptional<EIFStructureType> StructureType = IFFortressAuthorInternal::FindTypeForMesh(*TargetTemplate->AuthoringCatalog, MeshComp->GetStaticMesh());
			if (!StructureType.IsSet())
			{
				UE_LOG(LogIFCommander, Warning, TEXT("[AuthorActor] Cannot match %s to a unique structure in the construction catalog."), *CompName.ToString());
				return;
			}
			Piece.StructureType = StructureType.GetValue();
			Piece.Sector = UIFFortressTemplateDataAsset::InferSectorFromCanonicalOffset(Piece.RelativeLocationCm, Piece.StructureType);
			Piece.BuildPriority = UIFFortressTemplateDataAsset::InferDefaultPriority(Piece.StructureType, Piece.Sector);
		}

		const UIFStructureDataAsset* const StructData = IFFortressAuthorInternal::LoadStructureDataSync(*TargetTemplate->AuthoringCatalog, Piece.StructureType);
		Piece.ReservedRadiusCm = UIFFortressTemplateDataAsset::ResolveDefaultReservedRadius(Piece, StructData);

		const int32 PieceIdx = BakedPieces.Add(Piece);
		if (IsValid(StructData))
		{
			const FIFStructureBlueprintLayout& Layout = IFStructureBounds::GetBlueprintLayout(StructData);
			const FRotator PieceRot(0.f, Piece.RelativeYawDegrees, 0.f);
			for (const FIFModularConnector& Conn : Layout.LocalConnectors)
			{
				const FVector RotLocal = PieceRot.RotateVector(FVector(Conn.LocalPosition.X, Conn.LocalPosition.Y, 0.f));
				AllConnectors.Add({
					PieceIdx,
					FVector2D(Piece.RelativeLocationCm.X + RotLocal.X, Piece.RelativeLocationCm.Y + RotLocal.Y)
				});
			}
		}

		const FVector2D HalfExt = TargetTemplate->AuthoringTerritoryHalfExtentCm;
		if (FMath::Abs(Piece.RelativeLocationCm.X) > HalfExt.X - 60.f
			|| FMath::Abs(Piece.RelativeLocationCm.Y) > HalfExt.Y - 60.f)
		{
			UE_LOG(LogIFCommander, Warning,
				TEXT("[AuthorActor] Piece %s at (%.0f, %.0f) is within 60 cm of Territory edge (%.0f x %.0f)!"),
				*CompName.ToString(), Piece.RelativeLocationCm.X, Piece.RelativeLocationCm.Y, HalfExt.X, HalfExt.Y);
		}
	}

	// Validate modular seam alignment against UIFStructureDataAsset connector spacing.
	int32 UnpairedConnectors = 0;
	for (int32 i = 0; i < AllConnectors.Num(); ++i)
	{
		bool bHasMatch = false;
		for (int32 j = 0; j < AllConnectors.Num(); ++j)
		{
			if (AllConnectors[i].PieceIndex == AllConnectors[j].PieceIndex)
			{
				continue;
			}
			if (FVector2D::DistSquared(AllConnectors[i].WorldPos2D, AllConnectors[j].WorldPos2D) <= FMath::Square(15.f))
			{
				bHasMatch = true;
				break;
			}
		}
		if (!bHasMatch)
		{
			++UnpairedConnectors;
		}
	}

	BakedPieces.Sort([](const FIFFortressTemplatePiece& A, const FIFFortressTemplatePiece& B)
	{
		return A.BuildPriority < B.BuildPriority;
	});

	TargetTemplate->Modify();
	TargetTemplate->Pieces = MoveTemp(BakedPieces);
	TargetTemplate->MarkPackageDirty();

	UE_LOG(LogIFCommander, Log,
		TEXT("[AuthorActor] Baked %d pieces into %s (open connectors=%d)."),
		TargetTemplate->Pieces.Num(), *GetNameSafe(TargetTemplate), UnpairedConnectors);
}
#endif
