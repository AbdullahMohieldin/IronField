#pragma once

#include "CoreMinimal.h"
#include "AI/IFFormationTraitsDataAsset.h"
#include "AI/IFFormationTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "IFFormationSubsystem.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFSoldierCharacter;
class AIFStructure;

/**
 * Centralized world subsystem owning temporary selection-driven formation order groups,
 * single-path anchor marching with straggler cohesion and chokepoint/gate/stair column narrowing,
 * target distribution, melee driving, friendly separation with velocity-projected hero parting,
 * and formation debug visualization (if.DebugFormations).
 * Runs strictly on dilated world time so 0.35x Tactical Mode scales cleanly.
 */
UCLASS()
class IRONFIELD_API UIFFormationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr float HeroPartingLaneRadiusCm = 120.f;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool IsTickable() const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	UFUNCTION(BlueprintPure, Category = "IronField|Formation")
	FIFFormationTraitEntry GetTraitsForFormation(EIFTacticalFormationType FormationType) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Formation")
	float ComputeIncomingDamageMultiplier(const AIFSoldierCharacter* Defender, const AActor* AttackerOrCauser) const;

	void RegisterCharacter(AIFBaseCharacter* Character);
	void UnregisterCharacter(AIFBaseCharacter* Character);

	static bool IsValidCombatTarget(const AActor* SourceActor, const AActor* Target);

	int32 GetOrderGroupIdForSoldier(const AIFSoldierCharacter* Soldier) const;
	void GetOrderGroupMembers(int32 GroupId, TArray<AIFSoldierCharacter*>& OutMembers) const;
	void GetTeamOrderGroupIds(FGenericTeamId TeamId, TArray<int32>& OutGroupIds) const;
	bool HasOrderGroup(int32 GroupId) const;
	EIFFormationMarchState GetGroupMarchState(int32 GroupId) const;
	EIFFormationOrderType GetGroupOrderType(int32 GroupId) const;

	/**
	 * Detaches Soldiers from any prior active order groups, creates a temporary FIFOrderGroup
	 * for the new order, and prunes empty groups automatically.
	 */
	int32 CreateOrderGroupForSelection(
		FGenericTeamId TeamId,
		const TArray<AIFSoldierCharacter*>& Soldiers,
		EIFTacticalFormationType FormationType = EIFTacticalFormationType::Line);

	bool AddSoldierToOrderGroup(int32 GroupId, AIFSoldierCharacter* Soldier);

	UFUNCTION(BlueprintCallable, Category = "IronField|Formation")
	bool IssueGroupMoveOrder(
		int32 GroupId,
		const FVector& AnchorPoint,
		const FVector& DragEndPoint,
		bool bIsDrag,
		const FVector& FallbackForward,
		EIFTacticalFormationType FormationType,
		FVector& OutFormationCenter);

	UFUNCTION(BlueprintCallable, Category = "IronField|Formation")
	bool IssueGroupAttackOrder(
		int32 GroupId,
		AActor* TargetActor,
		EIFTacticalFormationType FormationType);

	UFUNCTION(BlueprintCallable, Category = "IronField|Formation")
	bool IssueGroupHoldOrder(int32 GroupId);

	bool IssueGroupFollowOrder(
		int32 GroupId,
		AActor* TargetActor,
		float FollowDistance = 260.f);

	UFUNCTION(BlueprintCallable, Category = "IronField|Formation")
	bool SetGroupFormation(int32 GroupId, EIFTacticalFormationType FormationType);

private:
	struct FUnitSnapshot
	{
		AIFBaseCharacter* Character = nullptr;
		FVector Location = FVector::ZeroVector;
		FVector Velocity2D = FVector::ZeroVector;
		float CapsuleRadius = 28.f;
		uint8 TeamId = 255;
		uint8 SeparationParity = 0;
		bool bIsHero = false;
		bool bHeroMoving = false;
		bool bReceivesUnitSeparation = false;
		bool bReceivesHeroParting = false;
	};

	FIFOrderGroup* FindGroup(int32 GroupId);
	const FIFOrderGroup* FindGroup(int32 GroupId) const;

	void ClusterInitialUnassignedSoldiers();
	void PruneDeadMembersAndEmptyGroups();
	void RebuildLocalSlotsForGroup(FIFOrderGroup& Group, bool bReassignWithHungarian);
	void PromoteBackRankIntoDeadSlots(FIFOrderGroup& Group);

	FVector ComputeSlotWorldPosition(const FIFOrderGroup& Group, int32 SlotIndex) const;
	float ComputeSlotWorldFacingYaw(const FIFOrderGroup& Group, int32 SlotIndex) const;
	float ComputeFullFormationHalfWidth(const FIFOrderGroup& Group) const;

	bool ComputeGroupAnchorPath(const FVector& Start, const FVector& Goal, TArray<FVector>& OutPathPoints) const;
	void EvaluateChokepointNarrowing(FIFOrderGroup& Group, const FVector& ForwardDir, float DecisionDt);
	float ComputeCohesionSpeedScale(const FIFOrderGroup& Group) const;

	bool SolveStructureFaceSlots(const FIFOrderGroup& Group, const AIFStructure& Structure, TArray<FIFFormationSlot>& OutSlots) const;
	bool IsStructureReachableForMelee(const FVector& FromLocation, const AIFStructure& Structure) const;

	void BuildSpatialHash(bool& bOutAnyUnitSep, bool& bOutAnyHero, bool& bOutAnyIdleUnit);
	void UpdateGroupDecisions(float Now, float DecisionDt);
	void UpdateGroupMarchAndOrders(FIFOrderGroup& Group, float Now, float DecisionDt);
	void UpdateGroupMemberCombatAndMove(FIFOrderGroup& Group, float Now, float DecisionDt);
	void TickActiveMeleeAttacks(float Now, float DeltaTime);
	void RunFriendlySeparationAndHeroParting(float DeltaTime, bool bAnyUnitSep, bool bAnyHero, bool bAnyIdleUnit);

	AActor* AcquireBestTargetForMember(
		const FIFOrderGroup& Group,
		const FIFOrderGroupMember& Member,
		const FVector& SlotWorldPos,
		float EngageRadius,
		float MaxSlotLeash,
		float Now);

	bool HasFrontRankHostileContact(const FIFOrderGroup& Group, float ContactRadiusCm) const;

	void DrawFormationDebug() const;

	UPROPERTY(Transient)
	TObjectPtr<UIFFormationTraitsDataAsset> FormationTraitsAsset;

	TArray<TWeakObjectPtr<AIFBaseCharacter>> RegisteredCharacters;
	TArray<FIFOrderGroup> OrderGroups;
	int32 NextGroupId = 1;
	bool bPendingInitialCluster = true;

	// Decision cadence accumulator (dilated world time) so path/target updates never run every frame.
	float DecisionAccumulatorSeconds = 0.f;

	// Persistent zero-allocation scratch buffers reused across frames.
	TArray<FUnitSnapshot> CachedUnits;
	TMap<FIntPoint, int32> SpatialCellHead;
	TArray<int32> NextUnitInCell;
	TMap<TObjectKey<AActor>, uint8> ActiveAttackerCounts;
};
