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

	TWeakObjectPtr<ATBSController> Owner;
	FSlateRoundedBoxBrush Panel{ FLinearColor::White, 6 };
	FSlateColorBrush Plain{ FLinearColor::White };
};
