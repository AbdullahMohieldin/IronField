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
		FontInfo.OutlineSettings.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.90f);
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
