#include "Castle/IFTowerProjectile.h"

#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFGameTypes.h"
#include "EngineUtils.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
	constexpr TCHAR DefaultBoltCoreMaterialPath[] = TEXT("/Game/IronField/VFX/M_IF_TowerBolt.M_IF_TowerBolt");
	constexpr TCHAR DefaultTrailVFXPath[] = TEXT("/Game/IronField/VFX/NS_TowerBolt_Trail.NS_TowerBolt_Trail");
	constexpr TCHAR DefaultTrailVFXTeamBPath[] = TEXT("/Game/IronField/VFX/NS_TowerBolt_Trail_TeamB.NS_TowerBolt_Trail_TeamB");
	constexpr TCHAR DefaultImpactVFXPath[] = TEXT("/Game/IronField/VFX/NS_TowerBolt_Impact.NS_TowerBolt_Impact");
	constexpr TCHAR DefaultImpactVFXTeamBPath[] = TEXT("/Game/IronField/VFX/NS_TowerBolt_Impact_TeamB.NS_TowerBolt_Impact_TeamB");
}

AIFTowerProjectile::AIFTowerProjectile()
{
	PrimaryActorTick.bCanEverTick = false;

	CollisionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionSphere"));
	CollisionSphere->InitSphereRadius(18.f);
	CollisionSphere->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CollisionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	CollisionSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	CollisionSphere->SetCollisionResponseToChannel(IFCollision::PawnTeamA, ECR_Overlap);
	CollisionSphere->SetCollisionResponseToChannel(IFCollision::PawnTeamB, ECR_Overlap);
	CollisionSphere->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	CollisionSphere->SetCollisionResponseToChannel(IFCollision::Damageable, ECR_Block);
	CollisionSphere->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	CollisionSphere->SetGenerateOverlapEvents(true);
	CollisionSphere->SetCanEverAffectNavigation(false);
	SetRootComponent(CollisionSphere);

	ProjectileMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ProjectileMesh"));
	ProjectileMesh->SetupAttachment(CollisionSphere);
	ProjectileMesh->SetRelativeScale3D(FVector(1.6f, 0.20f, 0.20f));
	ProjectileMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProjectileMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	ProjectileMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	ProjectileMesh->SetCanEverAffectNavigation(false);
	ProjectileMesh->SetCastShadow(false);

	TrailEffectComponent = CreateDefaultSubobject<UNiagaraComponent>(TEXT("TrailEffect"));
	TrailEffectComponent->SetupAttachment(CollisionSphere);
	TrailEffectComponent->SetAutoActivate(false);
	TrailEffectComponent->SetCanEverAffectNavigation(false);

	BoltCoreMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(DefaultBoltCoreMaterialPath));
	TrailVFXSystem = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(DefaultTrailVFXPath));
	TrailVFXSystemTeamB = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(DefaultTrailVFXTeamBPath));
	ImpactVFXSystem = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(DefaultImpactVFXPath));
	ImpactVFXSystemTeamB = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(DefaultImpactVFXTeamBPath));

	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
	ProjectileMovement->InitialSpeed = ProjectileSpeed;
	ProjectileMovement->MaxSpeed = ProjectileSpeed;
	ProjectileMovement->ProjectileGravityScale = 0.f;
	ProjectileMovement->bInitialVelocityInLocalSpace = false;
	ProjectileMovement->bRotationFollowsVelocity = true;
	ProjectileMovement->bShouldBounce = false;

	InitialLifeSpan = MaxLifeSpanSeconds;
}

void AIFTowerProjectile::InitializeProjectile(
	AIFStructure* InOwningTower,
	FGenericTeamId InTeamID,
	float InDamage,
	const FVector& InLaunchDirection)
{
	OwningTower = InOwningTower;
	TeamID = InTeamID;
	Damage = FMath::Max(0.f, InDamage);

	if (IsValid(CollisionSphere))
	{
		if (IsValid(InOwningTower))
		{
			CollisionSphere->IgnoreActorWhenMoving(InOwningTower, true);
		}
		if (UWorld* const World = GetWorld())
		{
			for (TActorIterator<AIFStructure> It(World); It; ++It)
			{
				if (AIFStructure* const Struct = *It; IsValid(Struct) && IFTeamUtils::AreFriendly(this, Struct))
				{
					CollisionSphere->IgnoreActorWhenMoving(Struct, true);
				}
			}
		}
	}

	const FVector Dir = InLaunchDirection.GetSafeNormal();
	if (IsValid(ProjectileMovement) && !Dir.IsNearlyZero())
	{
		ProjectileMovement->InitialSpeed = ProjectileSpeed;
		ProjectileMovement->MaxSpeed = ProjectileSpeed;
		ProjectileMovement->Velocity = Dir * ProjectileSpeed;
	}

	ApplyProjectileVisuals();
}

void AIFTowerProjectile::BeginPlay()
{
	Super::BeginPlay();

	SetLifeSpan(MaxLifeSpanSeconds);
	ApplyProjectileVisuals();

	if (IsValid(CollisionSphere))
	{
		CollisionSphere->OnComponentBeginOverlap.AddUniqueDynamic(this, &AIFTowerProjectile::HandleSphereOverlap);
		CollisionSphere->OnComponentHit.AddUniqueDynamic(this, &AIFTowerProjectile::HandleSphereHit);
	}
}

void AIFTowerProjectile::GatherProjectileAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const
{
	auto AddPath = [&OutAssetPaths](const auto& SoftPtr)
	{
		if (!SoftPtr.IsNull())
		{
			OutAssetPaths.AddUnique(SoftPtr.ToSoftObjectPath());
		}
	};
	AddPath(BoltCoreMaterial);
	AddPath(TrailVFXSystem);
	AddPath(TrailVFXSystemTeamB);
	AddPath(ImpactVFXSystem);
	AddPath(ImpactVFXSystemTeamB);
}

FLinearColor AIFTowerProjectile::ResolveTeamBoltColor() const
{
	const uint8 RawTeamId = TeamID.GetId();
	if (RawTeamId == IFTeamIds::TeamA)
	{
		return TeamABoltColor;
	}
	if (RawTeamId == IFTeamIds::TeamB)
	{
		return TeamBBoltColor;
	}
	return NeutralBoltColor;
}

UNiagaraSystem* AIFTowerProjectile::ResolveTeamVFXSystem(
	const TSoftObjectPtr<UNiagaraSystem>& DefaultSystem,
	const TSoftObjectPtr<UNiagaraSystem>& TeamBSystem) const
{
	const TSoftObjectPtr<UNiagaraSystem>& ChosenRef = (TeamID.GetId() == IFTeamIds::TeamB && !TeamBSystem.IsNull())
		? TeamBSystem
		: DefaultSystem;

	UNiagaraSystem* Asset = ChosenRef.Get();
	if (!IsValid(Asset) && !ChosenRef.IsNull())
	{
		Asset = ChosenRef.LoadSynchronous();
	}
	return Asset;
}

void AIFTowerProjectile::ApplyProjectileVisuals()
{
	const FLinearColor BoltColor = ResolveTeamBoltColor();

	if (IsValid(ProjectileMesh))
	{
		UMaterialInterface* BaseMat = BoltCoreMaterial.Get();
		if (!IsValid(BaseMat) && !BoltCoreMaterial.IsNull())
		{
			BaseMat = BoltCoreMaterial.LoadSynchronous();
		}

		if (IsValid(BaseMat))
		{
			if (!IsValid(BoltMID) || BoltMID->Parent != BaseMat)
			{
				BoltMID = UMaterialInstanceDynamic::Create(BaseMat, this);
				if (IsValid(BoltMID))
				{
					ProjectileMesh->SetMaterial(0, BoltMID);
				}
			}
		}
		else if (!IsValid(BoltMID))
		{
			BoltMID = ProjectileMesh->CreateAndSetMaterialInstanceDynamic(0);
		}

		if (IsValid(BoltMID))
		{
			BoltMID->SetVectorParameterValue(TEXT("BoltColor"), BoltColor);
			BoltMID->SetScalarParameterValue(TEXT("EmissiveIntensity"), BoltEmissiveIntensity);
		}
	}

	if (IsValid(TrailEffectComponent))
	{
		if (UNiagaraSystem* const TrailAsset = ResolveTeamVFXSystem(TrailVFXSystem, TrailVFXSystemTeamB))
		{
			if (TrailEffectComponent->GetAsset() != TrailAsset)
			{
				TrailEffectComponent->SetAsset(TrailAsset);
			}
			TrailEffectComponent->SetColorParameter(TEXT("TeamColor"), BoltColor);
			if (!TrailEffectComponent->IsActive())
			{
				TrailEffectComponent->Activate(true);
			}
		}
	}
}

void AIFTowerProjectile::SpawnImpactVFX(const FVector& Location, const FVector& Normal) const
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	UNiagaraSystem* const ImpactAsset = ResolveTeamVFXSystem(ImpactVFXSystem, ImpactVFXSystemTeamB);
	if (!IsValid(ImpactAsset))
	{
		return;
	}

	const FRotator SpawnRot = Normal.IsNearlyZero() ? GetActorRotation() : Normal.Rotation();
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ImpactAsset, Location + Normal.GetSafeNormal() * 10.f, SpawnRot);
}

ETeamAttitude::Type AIFTowerProjectile::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(TeamID, IFTeamUtils::GetActorTeamId(&Other));
}

void AIFTowerProjectile::HandleSphereOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32,
	bool,
	const FHitResult&)
{
	if (bHasImpacted || !IsValid(OtherActor) || OtherActor == this || OtherActor == OwningTower.Get())
	{
		return;
	}

	if (!IFTeamUtils::AreHostile(this, OtherActor))
	{
		return;
	}

	if (const AIFBaseCharacter* const HitChar = Cast<AIFBaseCharacter>(OtherActor))
	{
		if (HitChar->IsDead())
		{
			return;
		}
	}

	bHasImpacted = true;

	// Pass the projectile itself as DamageCauser so Shield Block and directional hit-reacts resolve from the incoming bolt's direction.
	AController* const InstigatorController = OwningTower.IsValid() ? OwningTower->GetInstigatorController() : nullptr;
	UGameplayStatics::ApplyDamage(OtherActor, Damage, InstigatorController, this, UDamageType::StaticClass());
	SpawnImpactVFX(GetActorLocation(), -GetActorForwardVector());
	Destroy();
}

void AIFTowerProjectile::HandleSphereHit(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	FVector,
	const FHitResult& Hit)
{
	if (bHasImpacted || OtherActor == OwningTower.Get())
	{
		return;
	}

	if (IsValid(OtherActor) && IFTeamUtils::AreFriendly(this, OtherActor))
	{
		if (IsValid(CollisionSphere))
		{
			CollisionSphere->IgnoreActorWhenMoving(OtherActor, true);
		}
		return;
	}

	bHasImpacted = true;
	const FVector ImpactLoc = Hit.bBlockingHit ? FVector(Hit.ImpactPoint) : GetActorLocation();
	const FVector ImpactNorm = Hit.bBlockingHit ? FVector(Hit.ImpactNormal) : -GetActorForwardVector();
	SpawnImpactVFX(ImpactLoc, ImpactNorm);
	Destroy();
}
