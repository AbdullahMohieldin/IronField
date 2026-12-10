#include "AI/Commander/IFArmyFormationTemplateDataAsset.h"

UIFArmyFormationTemplateDataAsset::UIFArmyFormationTemplateDataAsset()
{
	ApplyArchetypeDefaults(EIFArmyFormationArchetype::SiegeLine);
}

FPrimaryAssetId UIFArmyFormationTemplateDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FPrimaryAssetType(TEXT("IFArmyFormationTemplate")), GetFName());
}

void UIFArmyFormationTemplateDataAsset::ApplyArchetypeDefaults(EIFArmyFormationArchetype InArchetype)
{
	Archetype = InArchetype;
	BuildDefaultBandsForArchetype(InArchetype, RoleBands);
}

void UIFArmyFormationTemplateDataAsset::BuildDefaultBandsForArchetype(
	EIFArmyFormationArchetype InArchetype,
	TArray<FIFArmyFormationRoleBand>& OutBands)
{
	OutBands.Reset();

	switch (InArchetype)
	{
	case EIFArmyFormationArchetype::VanguardPush:
	{
		// Brute center spearhead, Soldier wings, Marksman fire support, trailing Siege.
		FIFArmyFormationRoleBand BruteBand;
		BruteBand.Role = EIFUnitRole::HeavyMelee;
		BruteBand.ForwardOffsetCm = 170.f;
		BruteBand.LateralSpacingCm = 125.f;
		BruteBand.RankSpacingCm = 125.f;
		BruteBand.MaxColumns = 4;
		OutBands.Add(BruteBand);

		FIFArmyFormationRoleBand SoldierBand;
		SoldierBand.Role = EIFUnitRole::Melee;
		SoldierBand.ForwardOffsetCm = 100.f;
		SoldierBand.LateralSpacingCm = 105.f;
		SoldierBand.RankSpacingCm = 110.f;
		SoldierBand.MaxColumns = 8;
		SoldierBand.bSplitWings = true;
		SoldierBand.WingCenterGapCm = 175.f;
		OutBands.Add(SoldierBand);

		FIFArmyFormationRoleBand MarksmanBand;
		MarksmanBand.Role = EIFUnitRole::Ranged;
		MarksmanBand.ForwardOffsetCm = -85.f;
		MarksmanBand.LateralSpacingCm = 110.f;
		MarksmanBand.RankSpacingCm = 115.f;
		MarksmanBand.MaxColumns = 8;
		OutBands.Add(MarksmanBand);

		FIFArmyFormationRoleBand SiegeBand;
		SiegeBand.Role = EIFUnitRole::Siege;
		SiegeBand.ForwardOffsetCm = -245.f;
		SiegeBand.LateralSpacingCm = 155.f;
		SiegeBand.RankSpacingCm = 155.f;
		SiegeBand.MaxColumns = 4;
		OutBands.Add(SiegeBand);
		break;
	}

	case EIFArmyFormationArchetype::DefensiveHold:
	{
		// Compact protective screen anchoring gates/towers with Marksmen and Siege firing from behind.
		FIFArmyFormationRoleBand BruteBand;
		BruteBand.Role = EIFUnitRole::HeavyMelee;
		BruteBand.ForwardOffsetCm = 115.f;
		BruteBand.LateralSpacingCm = 120.f;
		BruteBand.RankSpacingCm = 120.f;
		BruteBand.MaxColumns = 5;
		OutBands.Add(BruteBand);

		FIFArmyFormationRoleBand SoldierBand;
		SoldierBand.Role = EIFUnitRole::Melee;
		SoldierBand.ForwardOffsetCm = 55.f;
		SoldierBand.LateralSpacingCm = 100.f;
		SoldierBand.RankSpacingCm = 105.f;
		SoldierBand.MaxColumns = 7;
		OutBands.Add(SoldierBand);

		FIFArmyFormationRoleBand MarksmanBand;
		MarksmanBand.Role = EIFUnitRole::Ranged;
		MarksmanBand.ForwardOffsetCm = -95.f;
		MarksmanBand.LateralSpacingCm = 105.f;
		MarksmanBand.RankSpacingCm = 110.f;
		MarksmanBand.MaxColumns = 8;
		OutBands.Add(MarksmanBand);

		FIFArmyFormationRoleBand SiegeBand;
		SiegeBand.Role = EIFUnitRole::Siege;
		SiegeBand.ForwardOffsetCm = -220.f;
		SiegeBand.LateralSpacingCm = 150.f;
		SiegeBand.RankSpacingCm = 150.f;
		SiegeBand.MaxColumns = 4;
		OutBands.Add(SiegeBand);
		break;
	}

	case EIFArmyFormationArchetype::SiegeLine:
	default:
	{
		// Brute + Soldier frontline screen, Marksman mid-rank, protected Siege rear battery.
		FIFArmyFormationRoleBand BruteBand;
		BruteBand.Role = EIFUnitRole::HeavyMelee;
		BruteBand.ForwardOffsetCm = 160.f;
		BruteBand.LateralSpacingCm = 125.f;
		BruteBand.RankSpacingCm = 125.f;
		BruteBand.MaxColumns = 6;
		OutBands.Add(BruteBand);

		FIFArmyFormationRoleBand SoldierBand;
		SoldierBand.Role = EIFUnitRole::Melee;
		SoldierBand.ForwardOffsetCm = 60.f;
		SoldierBand.LateralSpacingCm = 105.f;
		SoldierBand.RankSpacingCm = 110.f;
		SoldierBand.MaxColumns = 10;
		OutBands.Add(SoldierBand);

		FIFArmyFormationRoleBand MarksmanBand;
		MarksmanBand.Role = EIFUnitRole::Ranged;
		MarksmanBand.ForwardOffsetCm = -100.f;
		MarksmanBand.LateralSpacingCm = 110.f;
		MarksmanBand.RankSpacingCm = 115.f;
		MarksmanBand.MaxColumns = 10;
		OutBands.Add(MarksmanBand);

		FIFArmyFormationRoleBand SiegeBand;
		SiegeBand.Role = EIFUnitRole::Siege;
		SiegeBand.ForwardOffsetCm = -265.f;
		SiegeBand.LateralSpacingCm = 160.f;
		SiegeBand.RankSpacingCm = 160.f;
		SiegeBand.MaxColumns = 5;
		OutBands.Add(SiegeBand);
		break;
	}
	}
}
