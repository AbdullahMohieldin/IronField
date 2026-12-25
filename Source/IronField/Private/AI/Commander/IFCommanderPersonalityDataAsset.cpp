#include "AI/Commander/IFCommanderPersonalityDataAsset.h"

#include "AI/Commander/IFCommanderUtilityBrain.h"

FIFCommanderPresetProfile UIFCommanderPersonalityDataAsset::BuildProfile() const
{
	FIFCommanderPresetProfile Profile;
	Profile.Preset = PresetType;
	Profile.Label = DisplayLabel.IsEmpty() ? FString(FIFCommanderUtilityBrain::GetPresetProfile(PresetType).Label) : DisplayLabel;

	Profile.ExpandWeight = ExpandWeight;
	Profile.DefendWeight = DefendWeight;
	Profile.AssaultWeight = AssaultWeight;
	Profile.SiegeWeight = SiegeWeight;
	Profile.SmartRetreatWeight = SmartRetreatWeight;

	Profile.TargetEconomyStructureCount = TargetEconomyStructureCount;
	Profile.MaxEcoStructuresPerTypePerKeep = MaxEcoStructuresPerTypePerKeep;
	Profile.MaxConcurrentUnderConstruction = MaxConcurrentUnderConstruction;
	Profile.MaxBarracksCount = MaxBarracksCount;

	Profile.TargetDefenseStructureCount = TargetDefenseStructureCount;
	Profile.MaxActiveSiegeEngines = MaxActiveSiegeEngines;

	Profile.TargetArmySize = TargetArmySize;
	Profile.MinAssaultArmySize = MinAssaultArmySize;
	Profile.MaxArmySize = MaxArmySize;
	Profile.MeleeRatio = MeleeRatio;
	Profile.BruteRatio = BruteRatio;
	Profile.MarksmanRatio = MarksmanRatio;
	Profile.SiegeRatio = SiegeRatio;
	return Profile;
}

FIFCommanderHysteresisConfig UIFCommanderPersonalityDataAsset::BuildHysteresisConfig() const
{
	FIFCommanderHysteresisConfig Config;
	Config.IntentInertiaBonus = IntentInertiaBonus;
	Config.MinIntentHoldSeconds = MinIntentHoldSeconds;
	Config.UrgentOverrideMargin = UrgentOverrideMargin;
	return Config;
}
