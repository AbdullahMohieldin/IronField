#pragma once

#include "CoreMinimal.h"
#include "AI/IFOrderTypes.h"
#include "AIController.h"
#include "TimerManager.h"
#include "IFOrderableAIController.generated.h"

class UIFUnitCrowdSubsystem;
struct FVisualLogEntry;

/**
 * Shared zero-tick AIController base for orderable units, workers, and siege engines.
 * Owns ActiveOrder, staggered timer scheduling, navigation-revision tracking,
 * team forwarding from the possessed pawn, and optional Visual Logger / debug-text hooks.
 */
UCLASS(Abstract)
class IRONFIELD_API AIFOrderableAIController : public AAIController, public IIFOrderableAgent
{
	GENERATED_BODY()

public:
	AIFOrderableAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual FGenericTeamId GetGenericTeamId() const override;
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	virtual bool CanAcceptOrder(const FIFTacticalOrder& Order) const override;
	virtual void ReceiveOrder(const FIFTacticalOrder& Order) override;
	virtual const FIFTacticalOrder& GetActiveOrder() const override { return ActiveOrder; }
	virtual FName GetCurrentAIStateName() const override;

#if ENABLE_VISUAL_LOG
	virtual void GrabDebugSnapshot(FVisualLogEntry* Snapshot) const override;
#endif

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	void SetStaggeredTimer(FTimerHandle& Handle, FTimerDelegate Delegate, float IntervalSeconds) const;

	template <typename UserClass>
	void SetStaggeredTimer(FTimerHandle& Handle, UserClass* Object, typename FTimerDelegate::TMethodPtr<UserClass> Method, float IntervalSeconds) const
	{
		SetStaggeredTimer(Handle, FTimerDelegate::CreateUObject(Object, Method), IntervalSeconds);
	}

	uint32 GetCurrentNavigationRevision() const;
	bool HasNavigationRevisionChanged() const;
	void SyncNavigationRevision();
	uint32 GetActiveNavigationRevision() const { return ActiveNavRevision; }
	void DrawUnitDebugText(const FString& ExtraText = FString()) const;
	void ResetActiveOrder();

	UIFUnitCrowdSubsystem* GetCrowdSubsystem() const { return CrowdSubsystem.Get(); }

	FIFTacticalOrder ActiveOrder;
	uint32 ActiveNavRevision = 0;

private:
	TWeakObjectPtr<UIFUnitCrowdSubsystem> CrowdSubsystem;
};
