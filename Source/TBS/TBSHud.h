#pragma once

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SLeafWidget.h"

class ATBSController;
class ATBSGameMode;
class ATBSPlayer;

/** The whole heads-up display and the briefing, drawn in one widget from the game's state. */
class STBSHud : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STBSHud) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ATBSController>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1920, 1080); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Space, const FSlateRect& Clip, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;

private:
	struct FPen;
	void Status(FPen& Pen, const ATBSPlayer& Hero, const ATBSGameMode& Game) const;
	void Radar(FPen& Pen, const ATBSPlayer& Hero, const ATBSGameMode& Game) const;
	void Ring(FPen& Pen, const ATBSPlayer& Hero) const;
	void Bars(FPen& Pen, const ATBSGameMode& Game) const;
	void Briefing(FPen& Pen, const ATBSGameMode& Game) const;
	void Floors(FPen& Pen) const;
	void Power(FPen& Pen, const ATBSPlayer& Hero) const;
	void Classes(FPen& Pen, const ATBSPlayer& Hero, const ATBSGameMode& Game) const;
	void Options(FPen& Pen) const;
	void Map(FPen& Pen, const ATBSPlayer& Hero, const ATBSGameMode& Game) const;
	/** A box in the pen's units as pixels, which is how the mouse is reported. */
	FBox2D Pixels(const FPen& Pen, float X, float Y, float W, float H) const;

	/** Each building's footprint as triangles, worked out when the map is first opened. */
	struct FPlot { TArray<FVector2D> Corners; FBox2D Box; };
	mutable TArray<FPlot> Plots;
	mutable TWeakObjectPtr<const class ATBSCity> Drawn;

	TWeakObjectPtr<ATBSController> Owner;
	FSlateRoundedBoxBrush Panel{ FLinearColor::White, 6 };
	FSlateColorBrush Plain{ FLinearColor::White };
};
