#include "TBSHud.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "TBSCity.h"
#include "TBSDoors.h"
#include "TBSEnemy.h"
#include "TBSGame.h"
#include "TBSPlayer.h"

namespace
{
	FLinearColor Hex(const TCHAR* Code)
	{
		return FLinearColor(FColor::FromHex(Code));
	}

	const FLinearColor Ink = Hex(TEXT("09111edb")), Cyan = Hex(TEXT("55cbff")), Life = Hex(TEXT("41c7ff")), Mint = Hex(TEXT("79f6bb")),
		Amber = Hex(TEXT("ffb146")), Red = Hex(TEXT("ff5359")), Coral = Hex(TEXT("ff827d")), White(1, 1, 1), Grey = Hex(TEXT("9fb0c4")),
		Road = Hex(TEXT("3c5260")), Grass = Hex(TEXT("245949")), Exit = Hex(TEXT("68ffdb")), Agent = Hex(TEXT("84deff"));
}

/** Draws in a space 1080 units tall, whatever the window's size. */
struct STBSHud::FPen
{
	const FGeometry& Space;
	FSlateWindowElementList& Out;
	int32 Layer;
	float Scale;
	FVector2f Size;
	const FSlateBrush* Round;
	const FSlateBrush* Plain;

	FPaintGeometry At(float X, float Y, float W, float H) const
	{
		return Space.ToPaintGeometry(FVector2f(W * Scale, H * Scale), FSlateLayoutTransform(FVector2f(X * Scale, Y * Scale)));
	}
	void Box(float X, float Y, float W, float H, const FLinearColor& Colour, bool bRound = false)
	{
		// Slate does not keep the order of different shapes on one layer, so panels lie under everything else.
		FSlateDrawElement::MakeBox(Out, Layer + !bRound, At(X, Y, W, H), bRound ? Round : Plain, ESlateDrawEffect::None, Colour);
	}
	void Line(const TArray<FVector2f>& Points, const FLinearColor& Colour, float Width = 1.5f)
	{
		TArray<FVector2f> Scaled = Points;
		for (FVector2f& Point : Scaled) Point *= Scale;
		FSlateDrawElement::MakeLines(Out, Layer + 2, Space.ToPaintGeometry(), MoveTemp(Scaled), ESlateDrawEffect::None, Colour, true, Width * Scale);
	}
	void Circle(float X, float Y, float R, const FLinearColor& Colour, float Width = 1.5f, float From = 0, float To = 360)
	{
		TArray<FVector2f> Points;
		const int32 Steps = FMath::Max(12, FMath::RoundToInt32((To - From) / 6));
		for (int32 Index = 0; Index <= Steps; ++Index)
		{
			const float Angle = FMath::DegreesToRadians(FMath::Lerp(From, To, float(Index) / Steps));
			Points.Add(FVector2f(X + R * FMath::Cos(Angle), Y + R * FMath::Sin(Angle)));
		}
		Line(Points, Colour, Width);
	}
	/** A filled convex shape. */
	void Fill(const TArray<FVector2f>& Points, const FLinearColor& Colour)
	{
		if (Points.Num() < 3) return;
		const FSlateRenderTransform& Move = Space.GetAccumulatedRenderTransform();
		const FColor Tint = Colour.ToFColor(true);
		TArray<FSlateVertex> Corners;
		TArray<SlateIndex> Order;
		for (const FVector2f& Point : Points)
			Corners.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Move, Point * Scale, FVector2f::ZeroVector, Tint));
		for (int32 Index = 2; Index < Points.Num(); ++Index) Order.Append({ SlateIndex(0), SlateIndex(Index - 1), SlateIndex(Index) });
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Plain);
		FSlateDrawElement::MakeCustomVerts(Out, Layer + 1, Handle, Corners, Order, nullptr, 0, 0);
	}
	FSlateFontInfo Font(int32 Points, bool bBold) const
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::Max(6, FMath::RoundToInt32(Points * Scale)));
	}
	float Width(const FString& Text, int32 Points, bool bBold = false) const
	{
		return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font(Points, bBold)).X / Scale;
	}
	/** Align 0 starts at X, 0.5 centres on it and 1 ends there. */
	void Text(const FString& Line, float X, float Y, int32 Points, const FLinearColor& Colour, bool bBold = false, float Align = 0)
	{
		const float Left = X - (Align > 0 ? Width(Line, Points, bBold) * Align : 0);
		FSlateDrawElement::MakeText(Out, Layer + 2, At(Left, Y, 1200, Points * 2), Line, Font(Points, bBold), ESlateDrawEffect::None, Colour);
	}
	float Paragraph(const FString& Words, float X, float Y, float Wide, int32 Points, const FLinearColor& Colour)
	{
		TArray<FString> Parts;
		Words.ParseIntoArray(Parts, TEXT(" "));
		FString Row;
		for (const FString& Part : Parts)
		{
			const FString Longer = Row.IsEmpty() ? Part : Row + TEXT(" ") + Part;
			if (Width(Longer, Points) <= Wide) { Row = Longer; continue; }
			Text(Row, X, Y, Points, Colour);
			Y += Points * 1.75f;
			Row = Part;
		}
		Text(Row, X, Y, Points, Colour);
		return Y + Points * 1.75f;
	}
};

void STBSHud::Construct(const FArguments& Args)
{
	Owner = Args._Owner;
	SetVisibility(EVisibility::HitTestInvisible);
	SetCanTick(false);
	// The game changes every frame, so there is nothing worth caching.
	ForceVolatile(true);
}

int32 STBSHud::OnPaint(const FPaintArgs& Args, const FGeometry& Space, const FSlateRect& Clip, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
	ATBSController* Mind = Owner.Get();
	const ATBSPlayer* Hero = Mind ? Cast<ATBSPlayer>(Mind->GetPawn()) : nullptr;
	const ATBSGameMode* Game = Mind ? Mind->GetWorld()->GetAuthGameMode<ATBSGameMode>() : nullptr;
	if (!Hero || !Game || !ATBSCity::Get(Mind)) return Layer;
	const FVector2f Size = FVector2f(Space.GetLocalSize());
	const float Scale = Size.Y / 1080;
	if (Scale <= 0) return Layer;
	FPen Pen{ Space, Out, Layer, Scale, Size / Scale, &Panel, &Plain };

	if (Hero->Hurt > 0)
	{
		// Red edges, strongest at the rim.
		for (int32 Ring = 0; Ring < 14; ++Ring)
		{
			const FLinearColor Edge(1, 0.06f, 0.08f, Hero->Hurt * 0.13f);
			const float Deep = 150 - Ring * 10;
			Pen.Box(0, 0, Pen.Size.X, Deep * 0.6f, Edge);
			Pen.Box(0, Pen.Size.Y - Deep * 0.6f, Pen.Size.X, Deep * 0.6f, Edge);
			Pen.Box(0, 0, Deep, Pen.Size.Y, Edge);
			Pen.Box(Pen.Size.X - Deep, 0, Deep, Pen.Size.Y, Edge);
		}
	}
	++Pen.Layer;
	Bars(Pen, *Game);
	if (Game->IsPlaying()) Ring(Pen, *Hero);
	Status(Pen, *Hero, *Game);
	Radar(Pen, *Hero, *Game);
	Pen.Layer += 5;
	if (Mind->Panel()) Floors(Pen);
	Mind->ButtonBox = FBox2D(ForceInit);
	if (!Game->IsPlaying()) Briefing(Pen, *Game);
	return Pen.Layer + 6;
}

void STBSHud::Status(FPen& Pen, const ATBSPlayer& Hero, const ATBSGameMode& Game) const
{
	// Health and stamina, top left.
	Pen.Box(28, 26, 384, 96, Ink, true);
	Pen.Line({ { 46, 52 }, { 54, 52 }, { 58, 42 }, { 64, 62 }, { 69, 47 }, { 73, 52 }, { 82, 52 } }, White, 2);
	const FString Points = FString::FromInt(FMath::CeilToInt32(Hero.Health));
	Pen.Text(Points, 92, 36, 17, White, true);
	Pen.Text(FString::Printf(TEXT("/%d"), int32(ATBSPlayer::MaxHealth)), 94 + Pen.Width(Points, 17, true), 42, 12, Grey);
	const FString Breath = Hero.bEndlessStamina ? TEXT("STAMINA  \u221E")
		: FString::Printf(TEXT("%s  %d%%"), Hero.Stamina.bExhausted ? TEXT("RECOVERING") : TEXT("STAMINA"), FMath::CeilToInt32(Hero.Stamina.Value));
	Pen.Text(Breath, 396, 43, 10, Hero.Stamina.bExhausted ? Amber : Grey, false, 1);
	Pen.Box(46, 76, 350, 11, FLinearColor(1, 1, 1, 0.12f));
	Pen.Box(46, 76, 350 * Hero.Health / ATBSPlayer::MaxHealth, 11, Life);
	Pen.Box(46, 95, 350, 7, FLinearColor(1, 1, 1, 0.12f));
	Pen.Box(46, 95, 350 * Hero.Stamina.Value / 100, 7, Hero.Stamina.bExhausted ? Amber : Mint);

	const float Low = Pen.Size.Y - 26, Right = Pen.Size.X - 28;
	const ETBSWeapon Held = Hero.Weapon();
	// Rounds, bottom left.
	if (Held != ETBSWeapon::None)
	{
		const ATBSPlayer::FGun& Gun = Hero.Gun(Held);
		Pen.Box(28, Low - 104, 296, 104, Ink, true);
		Pen.Fill({ { 50, Low - 44 }, { 50, Low - 68 }, { 53, Low - 80 }, { 57, Low - 88 }, { 61, Low - 80 }, { 64, Low - 68 }, { 64, Low - 44 } }, White);
		const FString Loaded = Hero.IsReloading() ? TEXT("--") : FString::FromInt(Gun.Loaded);
		Pen.Text(Loaded, 80, Low - 94, 27, Gun.Loaded * 4 <= Gun.Capacity && !Hero.IsReloading() ? Coral : White, true);
		Pen.Text(FString::Printf(TEXT("/ %d"), Gun.Reserve), 88 + Pen.Width(Loaded, 27, true), Low - 79, 15, Grey);
		Pen.Text(Held == ETBSWeapon::Pistol ? TEXT("SEMI") : TEXT("AUTO"), 306, Low - 77, 12, Grey, false, 1);
		for (int32 Index = 0; Index < 14; ++Index)
		{
			const bool bFull = Index < FMath::CeilToInt32(14.f * Gun.Loaded / Gun.Capacity) && !Hero.IsReloading();
			Pen.Box(46 + Index * 18.7f, Low - 28, 14, 11, bFull ? White : FLinearColor(1, 1, 1, 0.14f));
		}
	}

	// Weapon and objective, bottom right.
	Pen.Box(Right - 330, Low - 148, 330, 148, Ink, true);
	const float X = Right - 236, Y = Low - 96;
	if (Held == ETBSWeapon::Rifle)
	{
		Pen.Box(X - 60, Y - 2, 46, 4, White);
		Pen.Box(X - 16, Y - 8, 74, 15, White);
		Pen.Box(X + 56, Y - 12, 62, 22, White);
		Pen.Box(X + 74, Y - 22, 24, 9, White);
		Pen.Fill({ { X + 70, Y + 9 }, { X + 90, Y + 9 }, { X + 82, Y + 36 }, { X + 63, Y + 33 } }, White);
		Pen.Fill({ { X + 100, Y + 9 }, { X + 114, Y + 9 }, { X + 124, Y + 30 }, { X + 112, Y + 31 } }, White);
		Pen.Fill({ { X + 117, Y - 6 }, { X + 180, Y - 9 }, { X + 180, Y + 16 }, { X + 160, Y + 12 }, { X + 117, Y + 4 } }, White);
	}
	else if (Held == ETBSWeapon::Pistol)
	{
		Pen.Box(X + 20, Y - 14, 92, 18, White);
		Pen.Fill({ { X + 84, Y + 3 }, { X + 112, Y + 3 }, { X + 124, Y + 36 }, { X + 98, Y + 38 } }, White);
	}
	const FString Name = Held == ETBSWeapon::Pistol ? TEXT("PISTOL  /  SEMI") : Held == ETBSWeapon::Rifle ? TEXT("RAVEN-9  /  AUTO") : TEXT("HOLSTERED  \u00B7  H / B");
	Pen.Text(Name, Right - 16, Low - 62, 12, White, false, 1);
	Pen.Box(Right - 330, Low - 38, 330, 1, FLinearColor(Cyan.R, Cyan.G, Cyan.B, 0.5f));
	Pen.Line({ { Right - 312, Low - 12 }, { Right - 303, Low - 28 }, { Right - 294, Low - 12 }, { Right - 312, Low - 12 } }, Cyan, 2);
	Pen.Text(Game.Objective(), Right - 282, Low - 29, 12, White);

	if (Game.IsPlaying())
	{
		if (const FString Ask = Owner->Prompt(); !Ask.IsEmpty())
		{
			const float Wide = Pen.Width(Ask, 15, true) + 48;
			Pen.Box(Pen.Size.X / 2 - Wide / 2, Pen.Size.Y * 0.72f, Wide, 42, Ink, true);
			Pen.Text(Ask, Pen.Size.X / 2, Pen.Size.Y * 0.72f + 9, 15, White, true, 0.5f);
		}
	}
	if (ATBSCity::Get(Owner.Get())->bMapped) Pen.Text(TEXT("\u00A9 OpenStreetMap contributors \u00B7 ODbL"), Pen.Size.X / 2, Pen.Size.Y - 22, 8, FLinearColor(1, 1, 1, 0.55f), false, 0.5f);
}

void STBSHud::Radar(FPen& Pen, const ATBSPlayer& Hero, const ATBSGameMode& Game) const
{
	const ATBSCity* City = ATBSCity::Get(Owner.Get());
	const float R = 112, X = Pen.Size.X - 28 - R, Y = 40 + R;
	constexpr float PerCm = 0.0175f;             // 1.75 units to the metre
	const FVector2D Here(Hero.GetActorLocation());
	// Turn the city so that where she looks is up.
	const float Turn = FMath::DegreesToRadians(-90 - Hero.ViewYaw());
	const float C = FMath::Cos(Turn), S = FMath::Sin(Turn);
	const auto Local = [&](const FVector2D& Point)
	{
		const FVector2D Way = (Point - Here) * PerCm;
		return FVector2f(Way.X * C - Way.Y * S, Way.X * S + Way.Y * C);
	};
	TArray<FVector2f> Disc;
	for (int32 Index = 0; Index < 48; ++Index)
		Disc.Add(FVector2f(X + R * FMath::Cos(Index * PI / 24), Y + R * FMath::Sin(Index * PI / 24)));
	Pen.Fill(Disc, Hex(TEXT("0a111bf0")));

	const TArray<int32>* Roads = nullptr;
	const TArray<int32>* Parks = nullptr;
	City->Around(Here, Roads, Parks);
	for (const int32 Index : *Parks)
	{
		// Small triangles, so drop any with a corner outside instead of cutting it.
		const FVector2f P[3] = { Local(City->Parks[Index]), Local(City->Parks[Index + 1]), Local(City->Parks[Index + 2]) };
		TArray<FVector2f> Shape;
		for (const FVector2f& Point : P) Shape.Add(FVector2f(X, Y) + Point.GetClampedToMaxSize(R - 2));
		if (P[0].Size() < R || P[1].Size() < R || P[2].Size() < R) Pen.Fill(Shape, Grass);
	}
	for (const int32 Index : *Roads)
	{
		const FVector4& Line = City->Roads[Index];
		const FVector2f A = Local(FVector2D(Line.X, Line.Y)), B = Local(FVector2D(Line.Z, Line.W));
		// Cut the line to the disc.
		const FVector2f Way = B - A;
		const float Wide = City->RoadWidths[Index] * PerCm, Rim = R - Wide * 0.4f;
		const float Aa = Way.SizeSquared(), Bb = 2 * (A | Way), Cc = A.SizeSquared() - Rim * Rim, Root = Bb * Bb - 4 * Aa * Cc;
		if (Aa < 0.01f || Root <= 0) continue;
		const float From = FMath::Max(0.f, (-Bb - FMath::Sqrt(Root)) / (2 * Aa)), To = FMath::Min(1.f, (-Bb + FMath::Sqrt(Root)) / (2 * Aa));
		if (From >= To) continue;
		const FVector2f P = FVector2f(X, Y) + A + Way * From, Q = FVector2f(X, Y) + A + Way * To;
		const FVector2f Side = FVector2f(-Way.Y, Way.X).GetSafeNormal() * Wide * 0.5f;
		Pen.Fill({ P + Side, Q + Side, Q - Side, P - Side }, Road);
	}
	++Pen.Layer;
	const auto Dot = [&](const FVector& Place, const FLinearColor& Colour, float Size)
	{
		const FVector2f Spot = FVector2f(X, Y) + Local(FVector2D(Place)).GetClampedToMaxSize(R - 7);
		Pen.Fill({ Spot + FVector2f(0, -Size), Spot + FVector2f(Size, 0), Spot + FVector2f(0, Size), Spot + FVector2f(-Size, 0) }, Colour);
	};
	for (TActorIterator<ATBSDoor> It(Hero.GetWorld()); It; ++It) if (It->bStreet) Dot(It->GetActorLocation(), Exit, 5);
	for (const ATBSEnemy* Enemy : Game.Enemies()) if (Enemy) Dot(Enemy->GetActorLocation(), Red, 7);
	Pen.Fill({ { X, Y - 10 }, { X + 7, Y + 8 }, { X, Y + 4 } }, Agent);
	Pen.Fill({ { X, Y - 10 }, { X, Y + 4 }, { X - 7, Y + 8 } }, Agent);
	Pen.Circle(X, Y, R, FLinearColor(1, 1, 1, 0.75f), 1.8f);
	const float North = FMath::DegreesToRadians(-90.f) + Turn;
	Pen.Text(TEXT("N"), X + (R + 13) * FMath::Cos(North), Y + (R + 13) * FMath::Sin(North) - 9, 11, White, true, 0.5f);
	Pen.Text(City->PlaceName, X, Y + R + 20, 11, White, false, 0.5f);
	--Pen.Layer;
}

void STBSHud::Ring(FPen& Pen, const ATBSPlayer& Hero) const
{
	if (Hero.IsOrbiting() || Hero.Weapon() == ETBSWeapon::None || Owner->Panel()) return;
	const float X = Pen.Size.X / 2, Y = Pen.Size.Y / 2;
	const FLinearColor Colour = Hero.Hit > 0 ? White : Coral;
	const float R = FMath::Lerp(26.f, 17.f, Hero.Focus);
	Pen.Circle(X, Y, R + 2, FLinearColor(Colour.R, Colour.G, Colour.B, 0.22f), 5);
	Pen.Circle(X, Y, R, Colour, 2);
	const float In = R * 0.55f, Far = R + 8;
	for (const FVector2f& Way : { FVector2f(1, 0), FVector2f(-1, 0), FVector2f(0, 1), FVector2f(0, -1) })
		Pen.Line({ FVector2f(X, Y) + Way * In, FVector2f(X, Y) + Way * Far }, Colour, 1.6f);
	Pen.Box(X - 1.5f, Y - 1.5f, 3, 3, Colour);
}

void STBSHud::Bars(FPen& Pen, const ATBSGameMode& Game) const
{
	FVector Eye;
	FRotator Turn;
	Owner->GetPlayerViewPoint(Eye, Turn);
	for (const ATBSEnemy* Enemy : Game.Enemies())
	{
		if (!Enemy) continue;
		const FVector Place = Enemy->BarPlace();
		FVector2D Spot;
		if (FVector::Dist(Place, Eye) > 4000 || !Owner->ProjectWorldLocationToScreen(Place, Spot, true)) continue;
		FHitResult Wall;
		FCollisionQueryParams Query(TEXT("Bar"), false, Owner->GetPawn());
		Query.AddIgnoredActor(Enemy);
		if (Enemy->GetWorld()->LineTraceSingleByChannel(Wall, Eye, Place, ECC_Visibility, Query) && !Cast<ATBSEnemy>(Wall.GetActor())) continue;
		int32 W = 0, H = 0;
		Owner->GetViewportSize(W, H);
		const float X = Spot.X / FMath::Max(1, H) * 1080, Y = Spot.Y / FMath::Max(1, H) * 1080;
		const float Wide = FMath::Clamp(90 * 900.f / float(FVector::Dist(Place, Eye)), 34.f, 120.f);
		Pen.Box(X - Wide / 2 - 2, Y - 2, Wide + 4, 13, Ink);
		Pen.Box(X - Wide / 2, Y, Wide * Enemy->Health / ATBSEnemy::Describe(Enemy->Kind).Health, 5, Red);
		Pen.Box(X - Wide / 2, Y + 7, Wide * Enemy->Stamina.Value / 100, 2, Enemy->Stamina.bExhausted ? Amber : Mint);
	}
}

void STBSHud::Briefing(FPen& Pen, const ATBSGameMode& Game) const
{
	Pen.Box(0, 0, Pen.Size.X, Pen.Size.Y, FLinearColor(0.005f, 0.01f, 0.02f, 0.38f));
	Pen.Layer += 2;
	const bool bCities = Game.State() != ETBSState::Paused;
	const float W = 640, H = bCities ? 392 : 330, X = Pen.Size.X / 2 - W / 2 + 180, Y = Pen.Size.Y / 2 - H / 2;
	Pen.Box(X - 1.5f, Y - 1.5f, W + 3, H + 3, FLinearColor(Cyan.R, Cyan.G, Cyan.B, 0.55f), true);
	Pen.Layer += 2;
	Pen.Box(X, Y, W, H, Hex(TEXT("09111ef4")), true);
	Pen.Layer += 2;
	Pen.Text(Game.Kicker(), X + 36, Y + 30, 11, Cyan, true);
	Pen.Text(Game.Title(), X + 36, Y + 56, 23, White, true);
	Pen.Paragraph(Game.Brief(), X + 36, Y + 112, W - 72, 14, Grey);
	Pen.Box(X + 36, Y + 200, 220, 50, Cyan, true);
	const bool bPad = Owner->UsesPad();
	Pen.Text(FString::Printf(TEXT("%s   %s"), bPad ? TEXT("A") : TEXT("Enter"), Owner->IsLeaving() && bCities ? TEXT("TRAVEL") : *Game.Button()), X + 146, Y + 213, 14, Hex(TEXT("06101c")), true, 0.5f);
	Pen.Text(FString::Printf(TEXT("%s   %s"), bPad ? TEXT("Back") : TEXT("F"), Game.IsRoaming() ? TEXT("Back to the contract") : TEXT("Free roam")),
		X + 280, Y + 214, 13, White);
	Pen.Text(bPad ? TEXT("Sticks move and look  \u00B7  LT aim  \u00B7  RT fire  \u00B7  X reload  \u00B7  Y switch  \u00B7  RB use")
		: TEXT("WASD move  \u00B7  Mouse look  \u00B7  Right click aim  \u00B7  Click fire  \u00B7  R reload  \u00B7  Shift sprint  \u00B7  E use"),
		X + 36, Y + H - 48, 10, Grey);
	if (bCities)
	{
		const int32 City = Owner->City();
		const FString Name = City == 0 ? FString(TEXT("Seattle")) : City == 1 ? FString(TEXT("Classic district")) : Owner->Seed();
		Pen.Box(X + 36, Y + 268, W - 72, 46, FLinearColor(1, 1, 1, 0.06f), true);
		Pen.Text(TEXT("CITY"), X + 52, Y + 282, 10, Cyan, true);
		Pen.Text(bPad ? TEXT("D-pad  <") : TEXT("<"), X + 104, Y + 280, 12, Grey);
		Pen.Text(Name, X + 178, Y + 278, 14, White, true);
		if (City == 2) Pen.Text(bPad ? TEXT("X  another seed") : TEXT("T  type a seed   \u00B7   R  another"), X + W - 76, Y + 282, 10, Grey, false, 1);
		Pen.Text(TEXT(">"), X + W - 60, Y + 280, 12, Grey);
	}
	const FVector2f Low = FVector2f(X + 36, Y + 200) * Pen.Scale, High = FVector2f(X + 256, Y + 250) * Pen.Scale;
	int32 Wide = 0, Tall = 0;
	Owner->GetViewportSize(Wide, Tall);
	// The mouse is reported in pixels, and this widget may be drawn in scaled units.
	const float ToPixels = Pen.Size.Y > 0 ? Tall / (Pen.Size.Y * Pen.Scale) : 1;
	Owner->ButtonBox = FBox2D(FVector2D(Low * ToPixels), FVector2D(High * ToPixels));
}

void STBSHud::Floors(FPen& Pen) const
{
	const ATBSLift* Lift = Owner->Panel();
	const int32 Top = Lift->Floors.Num(), Chosen = Owner->Choice();
	const float W = 340, H = 420, X = Pen.Size.X / 2 - W / 2, Y = Pen.Size.Y / 2 - H / 2;
	Pen.Box(X - 1.5f, Y - 1.5f, W + 3, H + 3, FLinearColor(Cyan.R, Cyan.G, Cyan.B, 0.55f), true);
	Pen.Layer += 2;
	Pen.Box(X, Y, W, H, Hex(TEXT("09111ef4")), true);
	Pen.Layer += 2;
	Pen.Text(Lift->Title.ToUpper() + TEXT("  /  LIFT"), X + 28, Y + 24, 11, Cyan, true);
	const int32 First = FMath::Clamp(Chosen + 3, FMath::Min(6, Top - 1), Top - 1);
	for (int32 Row = 0; Row < 7 && First - Row >= 0; ++Row)
	{
		const int32 Floor = First - Row;
		const float At = Y + 58 + Row * 42;
		const bool bHere = Floor == Chosen;
		if (bHere) Pen.Box(X + 20, At, W - 40, 38, Cyan, true);
		const FLinearColor Colour = bHere ? Hex(TEXT("06101c")) : White;
		Pen.Text(FString::FromInt(Floor + 1), X + 36, At + 7, 15, Colour, true);
		Pen.Text(!Floor ? TEXT("Lobby") : Lift->Office ? TEXT("Offices") : TEXT("Upper floor"), X + 88, At + 8, 14, Colour);
		if (Floor == Lift->Floor()) Pen.Text(TEXT("you are here"), X + W - 34, At + 11, 10, Colour, false, 1);
	}
	Pen.Text(Owner->UsesPad() ? TEXT("D-pad  choose     A  go     B  close") : TEXT("Arrows or digits  choose     Enter  go     Esc  close"),
		X + W / 2, Y + H - 40, 10, Grey, false, 0.5f);
}
