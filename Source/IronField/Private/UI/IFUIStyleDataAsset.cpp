#include "UI/IFUIStyleDataAsset.h"

#include "Engine/Font.h"
#include "Engine/Texture2D.h"

FSlateBrush UIFUIStyleDataAsset::MakeFrameBrush(const FLinearColor& Tint) const
{
	FSlateBrush Brush;
	Brush.SetResourceObject(Frame9SliceTexture);
	Brush.DrawAs = Frame9SliceTexture ? ESlateBrushDrawType::Box : ESlateBrushDrawType::Image;
	Brush.Margin = FMargin(0.25f);
	Brush.ImageSize = FVector2D(64.f, 64.f);
	Brush.TintColor = FSlateColor(Tint);
	return Brush;
}

FSlateBrush UIFUIStyleDataAsset::MakeBorderBrush(const FLinearColor& Tint) const
{
	FSlateBrush Brush;
	Brush.SetResourceObject(Border9SliceTexture);
	Brush.DrawAs = Border9SliceTexture ? ESlateBrushDrawType::Box : ESlateBrushDrawType::Image;
	Brush.Margin = FMargin(0.25f);
	Brush.ImageSize = FVector2D(64.f, 64.f);
	Brush.TintColor = FSlateColor(Tint);
	return Brush;
}

FSlateBrush UIFUIStyleDataAsset::MakeRoundedBrush(const FLinearColor& Fill, const FLinearColor& Outline) const
{
	FSlateBrush Brush;
	Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
	Brush.TintColor = FSlateColor(Fill);
	Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
	Brush.OutlineSettings.CornerRadii = FVector4(4.f, 4.f, 4.f, 4.f);
	Brush.OutlineSettings.Color = FSlateColor(Outline);
	Brush.OutlineSettings.Width = 1.f;
	return Brush;
}

FButtonStyle UIFUIStyleDataAsset::MakeInvisibleButtonStyle() const
{
	FButtonStyle Style;
	FSlateBrush EmptyBrush;
	EmptyBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
	Style.SetNormal(EmptyBrush);
	Style.SetHovered(EmptyBrush);
	Style.SetPressed(EmptyBrush);
	Style.SetDisabled(EmptyBrush);
	Style.SetNormalPadding(FMargin(0.f));
	Style.SetPressedPadding(FMargin(0.f));
	return Style;
}

FSlateFontInfo UIFUIStyleDataAsset::MakeSerifFont(FName TypefaceName, float Size, int32 LetterSpacing) const
{
	FSlateFontInfo FontInfo;
	FontInfo.FontObject = SerifFont;
	FontInfo.TypefaceFontName = TypefaceName;
	FontInfo.Size = Size;
	FontInfo.LetterSpacing = LetterSpacing;
	return FontInfo;
}

FSlateFontInfo UIFUIStyleDataAsset::MakeSansFont(FName TypefaceName, float Size, int32 LetterSpacing, int32 OutlineSize) const
{
	FSlateFontInfo FontInfo;
	FontInfo.FontObject = SansFont;
	FontInfo.TypefaceFontName = TypefaceName;
	FontInfo.Size = Size;
	FontInfo.LetterSpacing = LetterSpacing;
	if (OutlineSize > 0)
	{
		FontInfo.OutlineSettings.OutlineSize = OutlineSize;
		FontInfo.OutlineSettings.OutlineColor = TextOutlineColor;
	}
	return FontInfo;
}

UTexture2D* UIFUIStyleDataAsset::GetStructureIcon(EIFStructureType StructureType) const
{
	if (const TObjectPtr<UTexture2D>* const Found = StructureIcons.Find(StructureType))
	{
		return Found->Get();
	}
	return nullptr;
}

UTexture2D* UIFUIStyleDataAsset::GetRoleIcon(EIFUnitRole UnitRole) const
{
	switch (UnitRole)
	{
	case EIFUnitRole::Melee:      return IconRoleMelee;
	case EIFUnitRole::Ranged:     return IconRoleRanged;
	case EIFUnitRole::HeavyMelee: return IconRoleHeavyMelee;
	case EIFUnitRole::Siege:        return IconRoleSiege;
	case EIFUnitRole::BatteringRam: return IconRoleSiege;
	case EIFUnitRole::SiegeTower:   return IconRoleSiege;
	case EIFUnitRole::Worker:       return IconRoleWorker ? IconRoleWorker.Get() : IconBuild.Get();
	default:                      return nullptr;
	}
}
