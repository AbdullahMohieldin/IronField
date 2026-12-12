#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "IFCombatDataAsset.generated.h"

class UAnimMontage;
class UMaterialInterface;
class UNiagaraSystem;
class UParticleSystem;
class USoundBase;

/**
 * Configuration for a single melee swing step in a combo chain or special attack.
 */
USTRUCT(BlueprintType)
struct FIFMeleeAttackStep
{
	GENERATED_BODY()

	/** Animation montage played for this swing (contains AttackCollision and ComboWindow notifies). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat")
	TSoftObjectPtr<UAnimMontage> Montage;

	/** Base health damage dealt when this swing connects (HP). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat", meta = (ClampMin = "0.0", DisplayName = "Damage (HP)"))
	float Damage = 25.f;

	/** Stamina consumed immediately when initiating this swing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat", meta = (ClampMin = "0.0"))
	float StaminaCost = 10.f;

	/** When true, hits from this step force a full directional stagger even on armored or attacking targets. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat")
	bool bCausesHeavyStagger = false;

	/** Skeletal socket at the base/hilt end of the blade sweep trace. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|Hit")
	FName HitStartSocket = NAME_None;

	/** Skeletal socket at the tip end of the blade sweep trace. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|Hit")
	FName HitEndSocket = NAME_None;

	/** Sphere sweep radius used along the blade segment during active attack frames (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Hit", meta = (ClampMin = "0.0", DisplayName = "Hit Sweep Radius (cm)"))
	float HitRadius = 20.f;

	/** Number of sub-step interpolation samples along the blade arc per frame to prevent fast-swing tunneling. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|Hit", meta = (ClampMin = "1", ClampMax = "16"))
	int32 TraceSampleCount = 4;

	/** Normalized montage progress (0-1) when combo buffering opens if the montage lacks a ComboWindow notify. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|Combo", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "Fallback Combo Window Start (0-1)"))
	float FallbackComboWindowStartNormalized = 0.55f;

	/** Optional Niagara impact effect spawned at the hit location. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Feedback")
	TSoftObjectPtr<UNiagaraSystem> HitVFX;

	/** Optional legacy Cascade impact effect spawned at the hit location when HitVFX is unset. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|Feedback")
	TSoftObjectPtr<UParticleSystem> HitCascadeVFX;

	/** Brief local animation pause applied on impact for melee weight (seconds; 0 disables). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Feedback", meta = (ClampMin = "0.0", ClampMax = "0.15", DisplayName = "Hitstop Duration (s)"))
	float HitstopSeconds = 0.f;

	/** Optional impact sound cue played when this swing lands. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Feedback")
	TSoftObjectPtr<USoundBase> HitSound;
};

/**
 * Directional shield blocking, guard break, and counter-attack configuration.
 */
USTRUCT(BlueprintType)
struct FIFShieldBlockConfig
{
	GENERATED_BODY()

	FIFShieldBlockConfig()
	{
		GuardAttack.Damage = 22.f;
		GuardAttack.StaminaCost = 12.f;
		GuardAttack.bCausesHeavyStagger = true;
		GuardAttack.HitstopSeconds = 0.03f;
		GuardAttack.HitStartSocket = TEXT("FX_Sword_Bottom");
		GuardAttack.HitEndSocket = TEXT("FX_Sword_Top");
		GuardAttack.HitRadius = 18.f;
		GuardAttack.TraceSampleCount = 6;
		GuardAttack.FallbackComboWindowStartNormalized = 0.65f;
	}

	/** Montage played when successfully deflecting an incoming melee hit or bolt. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Block")
	TSoftObjectPtr<UAnimMontage> DeflectMontage;

	/** Stagger montage played when stamina hits zero while blocking an incoming strike. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Block")
	TSoftObjectPtr<UAnimMontage> GuardBreakMontage;

	/** Heavy counter-strike executed when attacking directly from a raised shield stance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Block")
	FIFMeleeAttackStep GuardAttack;

	/** Total frontal cone angle within which incoming hits are blocked (degrees; 120 = +-60 deg from forward). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Block", meta = (ClampMin = "0.0", ClampMax = "360.0", DisplayName = "Max Block Cone Angle (deg)"))
	float MaxBlockAngleDegrees = 120.f;

	/** Multiplier converting blocked damage into stamina drain (1.0 = 1 stamina per 1 HP blocked). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Block", meta = (ClampMin = "0.0"))
	float BlockStaminaCostMultiplier = 1.0f;

	/** Minimum stamina required to raise the shield into blocking stance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Block", meta = (ClampMin = "0.0"))
	float MinBlockEntryStamina = 5.f;

	/** Stun duration after guard break if GuardBreakMontage is not assigned (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|Block", meta = (ClampMin = "0.1", DisplayName = "Fallback Guard Break Duration (s)"))
	float FallbackGuardBreakDurationSeconds = 2.0f;

	/** Local actor-space offset where the shield deflect spark VFX spawns (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|Block", meta = (DisplayName = "Block VFX Offset (cm)"))
	FVector BlockVFXOffset = FVector(55.f, 0.f, 35.f);
};

/**
 * Heavy Leap Slam ability parameters (Q key for Player, BT task for Enemy Commander).
 */
USTRUCT(BlueprintType)
struct FIFLeapSlamConfig
{
	GENERATED_BODY()

	FIFLeapSlamConfig()
	{
		Attack.Damage = 45.f;
		Attack.StaminaCost = 25.f;
		Attack.bCausesHeavyStagger = true;
		Attack.HitStartSocket = TEXT("FX_Sword_Bottom");
		Attack.HitEndSocket = TEXT("FX_Sword_Top");
		Attack.HitRadius = 50.f;
		Attack.TraceSampleCount = 4;
		Attack.HitstopSeconds = 0.04f;
	}

	/** Swing, damage, stamina cost, and VFX definition for the Leap Slam strike. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Leap Slam")
	FIFMeleeAttackStep Attack;

	/** Cooldown timer before Leap Slam can be triggered again (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Leap Slam", meta = (ClampMin = "0.0", DisplayName = "Cooldown (s)"))
	float CooldownSeconds = 4.0f;
};

/**
 * Four-way directional hit-reaction montages selected from the incoming impact direction.
 */
USTRUCT(BlueprintType)
struct FIFDirectionalHitReactConfig
{
	GENERATED_BODY()

	/** Hit-react montage played when struck from the front. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Hit React")
	TSoftObjectPtr<UAnimMontage> HitReactFront;

	/** Hit-react montage played when struck from behind. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Hit React")
	TSoftObjectPtr<UAnimMontage> HitReactBack;

	/** Hit-react montage played when struck from the left flank. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Hit React")
	TSoftObjectPtr<UAnimMontage> HitReactLeft;

	/** Hit-react montage played when struck from the right flank. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Hit React")
	TSoftObjectPtr<UAnimMontage> HitReactRight;
};

/**
 * Data-driven melee combat profile shared by Heroes, Commanders, and Soldiers
 * (combo chains, AI cadence, hit reactions, shield blocking, and Leap Slam).
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFCombatDataAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Ordered list of melee combo attacks executed on successive LMB / AI attack inputs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat", meta = (TitleProperty = "Montage"))
	TArray<FIFMeleeAttackStep> ComboSteps;

	UPROPERTY(EditAnywhere, Category = "IronField|Combat")
	bool bCycleAttackStepsFromIdle = false;

	UPROPERTY(EditAnywhere, Category = "IronField|Combat|Feedback")
	TSoftObjectPtr<UParticleSystem> AttackTrail;

	UPROPERTY(EditAnywhere, Category = "IronField|Combat|Feedback")
	TSoftObjectPtr<UParticleSystem> AttackTrailTeamB;

	UPROPERTY(EditAnywhere, Category = "IronField|Combat|Feedback")
	TSoftObjectPtr<UParticleSystem> AttackTrailTeamC;

	/** Optional ribbon material override applied to Team C (Verdant) sword trails so Verdant slashes glow emerald green. */
	UPROPERTY(EditAnywhere, Category = "IronField|Combat|Feedback")
	TSoftObjectPtr<UMaterialInterface> AttackTrailMaterialTeamC;

	UPROPERTY(EditAnywhere, Category = "IronField|Combat|Feedback")
	FName TrailStartSocket = NAME_None;

	UPROPERTY(EditAnywhere, Category = "IronField|Combat|Feedback")
	FName TrailEndSocket = NAME_None;

	/** Idle time after a swing finishes before the combo counter resets back to step 0 (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat", meta = (ClampMin = "0.0", DisplayName = "Combo Reset Delay (s)"))
	float ComboResetSeconds = 0.8f;

	/** Per-step probability (0-1) that an AI unit chains into the next combo step instead of pausing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|AI")
	TArray<float> AIComboContinuationChances;

	/** Recovery pause taken by AI units after finishing a combo chain (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|AI", meta = (ClampMin = "0.0", DisplayName = "AI Combo Breather (s)"))
	float AIComboBreatherSeconds = 0.f;

	/** When true, AI units pick a random starting step from ComboSteps for visual variety. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|AI")
	bool bRandomizeAIComboOpener = false;

	/** Maximum duration an AI unit waits to regenerate stamina before forcing a recovery reset (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|AI", meta = (ClampMin = "0.0", DisplayName = "Max Stamina Wait (s)"))
	float MaxStaminaWaitSeconds = 3.5f;

	/** Minimum interval between full stagger hit-reactions to prevent stunlocking (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Hit React", meta = (ClampMin = "0.0", DisplayName = "Hit React Cooldown (s)"))
	float HitReactCooldownSeconds = 0.f;

	/** Minimum interval between light additive flinch animations while attacking (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|Hit React", meta = (ClampMin = "0.0", DisplayName = "Additive Flinch Cooldown (s)"))
	float AdditiveFlinchCooldownSeconds = 0.25f;

	/** When true, incoming non-heavy hits can interrupt this character's active attack animation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Combat|Hit React")
	bool bAllowHitReactDuringAttack = true;

	/** Cascade spark effect spawned at BlockVFXOffset when deflecting an attack with a shield. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Combat|VFX")
	TSoftObjectPtr<UParticleSystem> BlockCascadeVFX;

	/** Shield blocking, deflection, guard break, and counter-attack settings. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Combat")
	FIFShieldBlockConfig ShieldBlock;

	/** Leap Slam heavy attack and cooldown settings. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Combat")
	FIFLeapSlamConfig LeapSlam;

	/** Directional hit-reaction montages played when staggered from front, back, left, or right. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Combat")
	FIFDirectionalHitReactConfig DirectionalHitReacts;
};
