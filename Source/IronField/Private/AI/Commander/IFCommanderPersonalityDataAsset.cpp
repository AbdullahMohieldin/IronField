#include "AI/Commander/IFCommanderPersonalityDataAsset.h"

UIFCommanderPersonalityDataAsset::UIFCommanderPersonalityDataAsset()
{
	ApplyPresetDefaults(EIFCommanderPersonalityPreset::Balanced);
}

FPrimaryAssetId UIFCommanderPersonalityDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FPrimaryAssetType(TEXT("IFCommanderPersonality")), GetFName());
}

FString UIFCommanderPersonalityDataAsset::GetPresetLabel() const
{
	switch (PersonalityPreset)
	{
	case EIFCommanderPersonalityPreset::Aggressive:
		return TEXT("Aggressive");
	case EIFCommanderPersonalityPreset::Defensive:
		return TEXT("Defensive");
	case EIFCommanderPersonalityPreset::Balanced:
	default:
		return TEXT("Balanced");
	}
}

void UIFCommanderPersonalityDataAsset::ApplyPresetDefaults(EIFCommanderPersonalityPreset InPreset)
{
	PersonalityPreset = InPreset;

	switch (InPreset)
	{
	case EIFCommanderPersonalityPreset::Aggressive:
		ExpandWeight = 0.90f;
		FortifyWeight = 0.60f;
		RecruitWeight = 1.25f;
		DefendWeight = 1.05f;
		EscortWeight = 0.95f;
		AssaultWeight = 1.35f;
		MaxArmySize = 40;
		TargetArmySize = 14;
		MinAssaultArmySize = 6;
		TargetDefenseStructureCount = 15;
		MaxBarracksCount = 2;
		SuppliesReserve = 15;
		PowerReserve = 10;
		OpeningGracePeriodSeconds = 15.0f;
		EscortUnitCount = 3;
		PreferredMainFormation = EIFTacticalFormationType::Line;
		PreferredEscortFormation = EIFTacticalFormationType::Line;
		RetreatHealthPercent = 0.22f;
		ResumeHealthPercent = 0.60f;
		LastStandKeepHealthPercent = 0.35f;
		HeroEngageRadiusCm = 1050.f;
		SoldierTargetRatio = 0.45f;
		BruteTargetRatio = 0.25f;
		MarksmanTargetRatio = 0.20f;
		SiegeTargetRatio = 0.10f;
		break;

	case EIFCommanderPersonalityPreset::Defensive:
		ExpandWeight = 1.05f;
		FortifyWeight = 1.30f;
		RecruitWeight = 1.05f;
		DefendWeight = 1.40f;
		EscortWeight = 0.90f;
		AssaultWeight = 0.75f;
		MaxArmySize = 40;
		TargetArmySize = 14;
		MinAssaultArmySize = 8;
		TargetDefenseStructureCount = 40;
		MaxBarracksCount = 2;
		SuppliesReserve = 25;
		PowerReserve = 20;
		OpeningGracePeriodSeconds = 25.0f;
		EscortUnitCount = 2;
		PreferredMainFormation = EIFTacticalFormationType::Square;
		PreferredEscortFormation = EIFTacticalFormationType::Square;
		RetreatHealthPercent = 0.38f;
		ResumeHealthPercent = 0.78f;
		LastStandKeepHealthPercent = 0.40f;
		HeroEngageRadiusCm = 800.f;
		SoldierTargetRatio = 0.30f;
		BruteTargetRatio = 0.15f;
		MarksmanTargetRatio = 0.40f;
		SiegeTargetRatio = 0.15f;
		break;

	case EIFCommanderPersonalityPreset::Balanced:
	default:
		ExpandWeight = 1.0f;
		FortifyWeight = 1.0f;
		RecruitWeight = 1.15f;
		DefendWeight = 1.25f;
		EscortWeight = 0.85f;
		AssaultWeight = 1.0f;
		MaxArmySize = 40;
		TargetArmySize = 14;
		MinAssaultArmySize = 6;
		TargetDefenseStructureCount = 30;
		MaxBarracksCount = 2;
		SuppliesReserve = 20;
		PowerReserve = 15;
		OpeningGracePeriodSeconds = 20.0f;
		EscortUnitCount = 2;
		PreferredMainFormation = EIFTacticalFormationType::Line;
		PreferredEscortFormation = EIFTacticalFormationType::Line;
		RetreatHealthPercent = 0.30f;
		ResumeHealthPercent = 0.70f;
		LastStandKeepHealthPercent = 0.35f;
		HeroEngageRadiusCm = 900.f;
		SoldierTargetRatio = 0.35f;
		BruteTargetRatio = 0.20f;
		MarksmanTargetRatio = 0.30f;
		SiegeTargetRatio = 0.15f;
		break;
	}
}
