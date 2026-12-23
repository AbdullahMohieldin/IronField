#include "Stats/IFHealthComponent.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"

UIFHealthComponent::UIFHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UIFHealthComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!bHealthInitialized)
	{
		InitializeHealth(MaxHealth);
	}
}

void UIFHealthComponent::InitializeHealth(float NewMaxHealth)
{
	MaxHealth = FMath::Max(1.f, NewMaxHealth);
	CurrentHealth = MaxHealth;
	bIsDead = false;
	bHealthInitialized = true;
	LastDamageTimeSeconds = -1.f;
	OnHealthChanged.Broadcast(GetHealthPercent());
}

float UIFHealthComponent::ApplyDamage(float Amount, AActor* InstigatorActor)
{
	if (bIsDead || Amount <= 0.f)
	{
		return 0.f;
	}

	const float Clamped = FMath::Clamp(CurrentHealth - Amount, 0.f, MaxHealth);
	const float ActualDamage = CurrentHealth - Clamped;
	const bool bHealthChanged = !FMath::IsNearlyEqual(CurrentHealth, Clamped);
	CurrentHealth = Clamped;

	const bool bJustDied = (CurrentHealth <= 0.f);
	if (bJustDied)
	{
		bIsDead = true;
	}

	if (bHealthChanged)
	{
		OnHealthChanged.Broadcast(GetHealthPercent());
	}

	if (ActualDamage > 0.f)
	{
		if (const UWorld* const World = GetWorld())
		{
			LastDamageTimeSeconds = World->GetTimeSeconds();
		}
	}

	if (bJustDied)
	{
		OnDeath.Broadcast(GetOwner());
	}

	return ActualDamage;
}

void UIFHealthComponent::ApplyHealing(float Amount)
{
	if (bIsDead || Amount <= 0.f)
	{
		return;
	}

	SetHealthClamped(CurrentHealth + Amount);
}

void UIFHealthComponent::Revive()
{
	if (!bIsDead)
	{
		return;
	}

	bIsDead = false;
	LastDamageTimeSeconds = -1.f;
	SetHealthClamped(FMath::Clamp(ReviveHealth, 1.f, MaxHealth));
}

float UIFHealthComponent::GetHealthPercent() const
{
	return MaxHealth > 0.f ? CurrentHealth / MaxHealth : 0.f;
}

float UIFHealthComponent::GetTimeSinceLastDamage() const
{
	if (LastDamageTimeSeconds < 0.f)
	{
		return TNumericLimits<float>::Max();
	}

	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return TNumericLimits<float>::Max();
	}
	return FMath::Max(0.f, World->GetTimeSeconds() - LastDamageTimeSeconds);
}

void UIFHealthComponent::SetHealthClamped(float NewHealth)
{
	const float Clamped = FMath::Clamp(NewHealth, 0.f, MaxHealth);
	if (!FMath::IsNearlyEqual(CurrentHealth, Clamped))
	{
		CurrentHealth = Clamped;
		OnHealthChanged.Broadcast(GetHealthPercent());
	}
}