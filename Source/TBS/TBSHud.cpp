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
#include "TBSPowers.h"
#include "TBSSettings.h"

namespace
{
	FLinearColor Hex(const TCHAR* Code)
	{
		return FLinearColor(FColor::FromHex(Code));
	}

	const FLinearColor Ink = Hex(TEXT("09111edb")), Cyan = Hex(TEXT("55cbff")), Life = Hex(TEXT("41c7ff")), Mint = Hex(TEXT("79f6bb")),
		Amber = Hex(TEXT("ffb146")), Red = Hex(TEXT("ff5359")), Coral = Hex(TEXT("ff827d")), White(1, 1, 1), Grey = Hex(TEXT("9fb0c4")),
		Road = Hex(TEXT("3c5260")), Grass = Hex(TEXT("245949")), River = Hex(TEXT("1f4f78")), Exit = Hex(TEXT("68ffdb")), Agent = Hex(TEXT("84deff")),
		Magic = Hex(TEXT("a98bff")), Night = Hex(TEXT("06101c"));

	struct FUse { const TCHAR* Name; const TCHAR* Colour; };
	const FUse Uses[] = { { TEXT("Offices"), TEXT("8dcaff") }, { TEXT("Hotel"), TEXT("ffca80") }, { TEXT("Restaurant"), TEXT("ff947c") }, { TEXT("Police"), TEXT("8eafff") },
		{ TEXT("Bank"), TEXT("76e6bb") }, { TEXT("Department store"), TEXT("e3a6ff") }, { TEXT("Shopping center"), TEXT("ff9fc9") }, { TEXT("Retail"), TEXT("ffc75e") },
		{ TEXT("Apartments"), TEXT("b4dbc4") }, { TEXT("Condominiums"), TEXT("a6e2ef") }, { TEXT("Warehouse"), TEXT("ffb882") } };

	/** Cut a plain outline into triangles, ear by ear. */
	TArray<FVector2D> Triangles(TArray<FVector2D> Ring)
	{
		TArray<FVector2D> Out;
		double Area = 0;
		for (int32 Index = 0; Index < Ring.Num(); ++Index) Area += FVector2D::CrossProduct(Ring[Index], Ring[(Index + 1) % Ring.Num()]);
		if (Area < 0) Algo::Reverse(Ring);
		while (Ring.Num() > 3)
		{
			bool bCut = false;
			for (int32 Index = 0; Index < Ring.Num() && !bCut; ++Index)
			{
				const int32 Last = (Index + Ring.Num() - 1) % Ring.Num(), Next = (Index + 1) % Ring.Num();
				const FVector2D A = Ring[Last], B = Ring[Index], C = Ring[Next];
				if (FVector2D::CrossProduct(B - A, C - B) < 1e-6) continue;
				bool bFree = true;
				for (int32 Other = 0; Other < Ring.Num() && bFree; ++Other)
				{
					if (Other == Last || Other == Index || Other == Next) continue;
					const FVector2D P = Ring[Other];
					bFree = !(FVector2D::CrossProduct(B - A, P - A) > 0 && FVector2D::CrossProduct(C - B, P - B) > 0 && FVector2D::CrossProduct(A - C, P - C) > 0);
				}
				if (!bFree) continue;
				Out.Append({ A, B, C });
				Ring.RemoveAt(Index);
				bCut = true;
			}
			// What is left lies on one line or crosses itself.
			if (!bCut) break;
		}
		if (Ring.Num() == 3) Out.Append(Ring);
		return Out;
	}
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
	/** Many triangles at once, three corners each, in the pen's units. Raise puts them above earlier ones. */
	void Mesh(const TArray<FVector2f>& Points, const TArray<FColor>& Tints, int32 Raise)
	{
		const FSlateRenderTransform& Move = Space.GetAccumulatedRenderTransform();
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Plain);
		for (int32 From = 0; From < Points.Num(); From += 30000)
		{
			TArray<FSlateVertex> Corners;
			TArray<SlateIndex> Order;
			for (int32 Index = From; Index < FMath::Min(Points.Num(), From + 30000); ++Index)
			{
				Order.Add(SlateIndex(Corners.Num()));
				Corners.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Move, Points[Index] * Scale, FVector2f::ZeroVector, Tints[Index / 3]));
			}
			FSlateDrawElement::MakeCustomVerts(Out, Layer + Raise, Handle, Corners, Order, nullptr, 0, 0);
		}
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
	Mind->ButtonBox = FBox2D(ForceInit);
	Mind->CardBoxes.Reset();
	if (Mind->Page() == ETBSPage::Map)
	{
		Map(Pen, *Hero, *Game);
		return Pen.Layer + 6;
	}
	const bool bChoosing = Game->State() == ETBSState::Choosing;
	if (!bChoosing)
	{
		Bars(Pen, *Game);
		if (Game->IsPlaying()) Ring(Pen, *Hero);
		Status(Pen, *Hero, *Game);
		Power(Pen, *Hero);
		Radar(Pen, *Hero, *Game);
	}
	Pen.Layer += 5;
	if (Mind->Panel()) Floors(Pen);
	if (bChoosing) Classes(Pen, *Hero, *Game);
	else if (!Game->IsPlaying()) Briefing(Pen, *Game);
	Pen.Layer += 6;
	if (Mind->Page() == ETBSPage::Options) Options(Pen);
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
	if (Held == ETBSWeapon::Smg)
	{
		Pen.Box(X + 6, Y - 4, 34, 6, White);
		Pen.Box(X + 38, Y - 13, 84, 22, White);
		Pen.Fill({ { X + 52, Y + 8 }, { X + 68, Y + 8 }, { X + 62, Y + 40 }, { X + 46, Y + 38 } }, White);
		Pen.Fill({ { X + 96, Y + 8 }, { X + 112, Y + 8 }, { X + 121, Y + 31 }, { X + 107, Y + 32 } }, White);
		Pen.Box(X + 121, Y - 9, 40, 4, White);
		Pen.Box(X + 157, Y - 9, 5, 22, White);
	}
	else if (Held == ETBSWeapon::Rifle)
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
	const FString Name = Held == ETBSWeapon::Pistol ? TEXT("PISTOL  /  SEMI") : Held == ETBSWeapon::Smg ? TEXT("SMG  /  AUTO") : Held == ETBSWeapon::Rifle ? TEXT("RAVEN-9  /  AUTO") : TEXT("HOLSTERED  \u00B7  H / B");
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
		if (P[0].Size() < R || P[1].Size() < R || P[2].Size() < R) Pen.Fill(Shape, Index < City->FirstWater ? Grass : River);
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
		const TCHAR* State = Enemy->IsSedated() ? TEXT("SEDATED") : Enemy->IsFrail() ? TEXT("FRAIL") : Enemy->IsSlowed() ? TEXT("SLOWED") : nullptr;
		if (State) Pen.Text(State, X, Y - 20, 9, Magic, true, 0.5f);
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
	Pen.Text(FString::Printf(TEXT("%s   %s"), bPad ? TEXT("Back") : TEXT("F"), Game.IsRoaming() ? TEXT("Contract") : TEXT("Free roam")), X + 276, Y + 214, 13, White);
	Pen.Text(FString::Printf(TEXT("%s   Class"), bPad ? TEXT("Y") : TEXT("K")), X + 412, Y + 214, 13, White);
	Pen.Text(FString::Printf(TEXT("%s   Options"), bPad ? TEXT("X") : TEXT("O")), X + 506, Y + 214, 13, White);
	Pen.Text(bPad ? TEXT("Sticks move and look  \u00B7  LT aim  \u00B7  RT fire  \u00B7  X reload  \u00B7  Y switch  \u00B7  RB use  \u00B7  Back map")
		: TEXT("WASD move  \u00B7  Mouse look  \u00B7  Right click aim  \u00B7  Click fire  \u00B7  R reload  \u00B7  Shift sprint  \u00B7  E use  \u00B7  Tab map"),
		X + 36, Y + H - 48, 10, Grey);
	if (bCities)
	{
		const int32 City = Owner->City();
		const FString Name = City < ATBSController::Classic() ? FString(ATBSCity::Places()[City].Name) : City == ATBSController::Classic() ? FString(TEXT("Classic district")) : Owner->Seed();
		Pen.Box(X + 36, Y + 268, W - 72, 46, FLinearColor(1, 1, 1, 0.06f), true);
		Pen.Text(TEXT("CITY"), X + 52, Y + 282, 10, Cyan, true);
		Pen.Text(bPad ? TEXT("D-pad  <") : TEXT("<"), X + 104, Y + 280, 12, Grey);
		Pen.Text(Name, X + 178, Y + 278, 14, White, true);
		if (City == ATBSController::Seeded()) Pen.Text(bPad ? TEXT("RB  another seed") : TEXT("T  type a seed   \u00B7   R  another"), X + W - 76, Y + 282, 10, Grey, false, 1);
		Pen.Text(TEXT(">"), X + W - 60, Y + 280, 12, Grey);
	}
	Owner->ButtonBox = Pixels(Pen, X + 36, Y + 200, 220, 50);
}

FBox2D STBSHud::Pixels(const FPen& Pen, float X, float Y, float W, float H) const
{
	int32 Wide = 0, Tall = 0;
	Owner->GetViewportSize(Wide, Tall);
	const float ToPixels = Pen.Size.Y > 0 ? Tall / Pen.Size.Y : 1;
	return FBox2D(FVector2D(X, Y) * ToPixels, FVector2D(X + W, Y + H) * ToPixels);
}

void STBSHud::Power(FPen& Pen, const ATBSPlayer& Hero) const
{
	const UTBSPowers& Powers = *Hero.Powers;
	if (Powers.List().IsEmpty()) return;
	// Below health and stamina: the chosen power, what it costs and what is left to spend.
	const FTBSPower& Is = Powers.List()[Powers.Chosen()];
	const float Y = 130, Wait = Powers.Wait(Powers.Chosen());
	const bool bReady = Wait <= 0 && Powers.Mana() >= Is.Cost;
	Pen.Box(28, Y, 384, 92, Ink, true);
	Pen.Text(Is.Name, 46, Y + 11, 14, bReady ? White : Grey, true);
	Pen.Text(FString::Printf(TEXT("%d / %d"), FMath::FloorToInt32(Powers.Mana()), FMath::RoundToInt32(Powers.MaxMana())), 396, Y + 14, 11, Grey, false, 1);
	Pen.Box(46, Y + 40, 350, 7, FLinearColor(1, 1, 1, 0.12f));
	Pen.Box(46, Y + 40, 350 * Powers.Mana() / FMath::Max(1.f, Powers.MaxMana()), 7, Magic);
	const FString Notice = Powers.Notice();
	FString Line = Is.Cost > 0 ? FString::Printf(TEXT("%d MP"), int32(Is.Cost)) : FString(TEXT("FREE"));
	Line += Wait > 0 ? FString::Printf(TEXT("  \u00B7  %.1f s"), Wait) : FString(TEXT("  \u00B7  READY"));
	if (!Notice.IsEmpty()) Line = Notice.ToUpper();
	else if (Powers.IsActive(ETBSPower::Regen)) Line += FString::Printf(TEXT("  \u00B7  REGEN %d s"), FMath::CeilToInt32(Powers.Left(ETBSPower::Regen)));
	Pen.Text(Line, 46, Y + 58, 10, Notice.IsEmpty() ? (bReady ? Mint : Amber) : Amber, true);
	Pen.Text(Owner->UsesPad() ? TEXT("D-pad  \u2190 \u2192  choose   \u2193  use") : TEXT("Z / X  choose   G  use"), 396, Y + 59, 9, Grey, false, 1);
}

void STBSHud::Classes(FPen& Pen, const ATBSPlayer& Hero, const ATBSGameMode& Game) const
{
	const bool bPad = Owner->UsesPad();
	const float Mid = Pen.Size.X / 2;
	// Darker towards the bottom, where the cards are.
	for (int32 Band = 0; Band < 8; ++Band) Pen.Box(0, Pen.Size.Y - 60 * (Band + 1), Pen.Size.X, 60 * (Band + 1), FLinearColor(0.005f, 0.01f, 0.02f, 0.09f));
	Pen.Box(40, 36, 640, 134, Hex(TEXT("09111ee0")), true);
	Pen.Layer += 2;
	Pen.Text(TEXT("THE BEAUTIFUL SYNDICATE"), 64, 56, 12, Cyan, true);
	Pen.Text(Game.CanLeaveClasses() ? TEXT("Choose to restart") : TEXT("Choose your class"), 64, 80, 30, White, true);
	Pen.Text(Game.CanLeaveClasses() ? TEXT("Taking a class starts the first contract over.") : TEXT("You can change your mind at any time with K, or by clicking the right stick."), 64, 134, 13, White);
	const float W = FMath::Min(400.f, (Pen.Size.X - 128 - 3 * 20) / 4), H = 196, Y = Pen.Size.Y - H - 96, First = Mid - (4 * W + 60) / 2;
	for (int32 Index = 0; Index < UTBSPowers::Classes; ++Index)
	{
		const FTBSClass& Is = UTBSPowers::Describe(ETBSClass(Index));
		const bool bHere = Hero.Class() == ETBSClass(Index);
		const float X = First + Index * (W + 20);
		if (bHere) Pen.Box(X - 2, Y - 2, W + 4, H + 4, Cyan, true);
		Owner->CardBoxes.Add(Pixels(Pen, X, Y, W, H));
		++Pen.Layer;
		Pen.Box(X, Y, W, H, bHere ? Hex(TEXT("10233af6")) : Hex(TEXT("09111ee0")), true);
		++Pen.Layer;
		Pen.Text(FString::FromInt(Index + 1), X + W - 22, Y + 18, 13, bHere ? Cyan : Grey, true, 1);
		Pen.Text(Is.Title, X + 22, Y + 18, 20, White, true);
		Pen.Paragraph(Is.Features, X + 22, Y + 62, W - 44, 12, Grey);
		const FString Count = Is.Powers.Num() ? FString::Printf(TEXT("%d powers  \u00B7  %d mana"), Is.Powers.Num(), int32(Is.Mana)) : FString(TEXT("No powers. More rounds."));
		Pen.Text(Count, X + 22, Y + H - 40, 11, bHere ? Mint : Grey, true);
		Pen.Layer -= 2;
	}
	Pen.Layer += 3;
	Pen.Text(FString(bPad ? TEXT("D-pad  look     A  take     X  options") : TEXT("1-4  take     Arrows  look     Enter  take     O  options")) + (Game.CanLeaveClasses() ? (bPad ? TEXT("     B  back") : TEXT("     Esc  back")) : TEXT("")),
		Mid, Pen.Size.Y - 62, 12, White, false, 0.5f);
	if (Hero.Class() == ETBSClass::Mage || Hero.Class() == ETBSClass::Martial) Pen.Text(TEXT("Model by beknar  \u00B7  CC BY 4.0"), Pen.Size.X - 40, Pen.Size.Y - 30, 9, FLinearColor(1, 1, 1, 0.55f), false, 1);
}

void STBSHud::Options(FPen& Pen) const
{
	const FTBSSettings& Now = FTBSSettings::Get();
	const bool bPad = Owner->UsesPad();
	const float W = 560, H = 392, X = Pen.Size.X / 2 - W / 2, Y = Pen.Size.Y / 2 - H / 2;
	Pen.Box(0, 0, Pen.Size.X, Pen.Size.Y, FLinearColor(0.005f, 0.01f, 0.02f, 0.45f));
	Pen.Layer += 2;
	Pen.Box(X - 1.5f, Y - 1.5f, W + 3, H + 3, FLinearColor(Cyan.R, Cyan.G, Cyan.B, 0.55f), true);
	Pen.Layer += 2;
	Pen.Box(X, Y, W, H, Hex(TEXT("09111ef8")), true);
	Pen.Layer += 2;
	Pen.Text(TEXT("OPTIONS"), X + 32, Y + 26, 12, Cyan, true);
	const auto Row = [&](int32 Index, const TCHAR* Name, const FString& Value, float Share)
	{
		const float At = Y + 62 + Index * 62;
		const bool bHere = Owner->Option() == Index;
		if (bHere) Pen.Box(X + 18, At, W - 36, 54, FLinearColor(Cyan.R, Cyan.G, Cyan.B, 0.16f), true);
		Pen.Text(Name, X + 34, At + 14, 14, bHere ? White : Grey, bHere);
		Pen.Text(Value, X + W - 36, At + 14, 14, White, true, 1);
		if (Share < 0) return;
		Pen.Box(X + 236, At + 25, 200, 5, FLinearColor(1, 1, 1, 0.14f));
		Pen.Box(X + 236, At + 25, 200 * Share, 5, Cyan);
	};
	Row(0, TEXT("Mouse speed"), FString::Printf(TEXT("%d%%"), Now.Mouse), (Now.Mouse - 10) / 290.f);
	Row(1, TEXT("Vertical sync"), Now.bVSync ? TEXT("On") : TEXT("Off"), -1);
	Row(2, TEXT("Sound"), Now.bSound ? TEXT("On") : TEXT("Muted"), -1);
	Row(3, TEXT("Music"), FString::Printf(TEXT("%d%%"), Now.Music), Now.Music / 100.f);
	Pen.Text(bPad ? TEXT("D-pad  choose and change     Y  VSync     A / B  close") : TEXT("Arrows  choose and change     M  mute anywhere     O  close"), X + W / 2, Y + H - 40, 11, Grey, false, 0.5f);
}

void STBSHud::Map(FPen& Pen, const ATBSPlayer& Hero, const ATBSGameMode& Game) const
{
	const ATBSCity* City = ATBSCity::Get(Owner.Get());
	if (Drawn != City || Plots.Num() != City->Sites.Num())
	{
		Drawn = City;
		Plots.Reset();
		for (const FTBSSite& Site : City->Sites)
		{
			FPlot& Plot = Plots.AddDefaulted_GetRef();
			// The walls run round the outline one after another. The longest way round is the outside.
			TArray<FVector2D> Ring, Best;
			double Most = 0;
			for (int32 Index = 0; Index <= Site.Walls.Num(); ++Index)
			{
				if (Index == Site.Walls.Num() || (Ring.Num() && !Ring.Last().Equals(Site.Walls[Index].P, 0.05)))
				{
					double Area = 0;
					for (int32 Corner = 0; Corner < Ring.Num(); ++Corner) Area += FVector2D::CrossProduct(Ring[Corner], Ring[(Corner + 1) % Ring.Num()]);
					if (FMath::Abs(Area) > Most) { Most = FMath::Abs(Area); Best = Ring; }
					Ring.Reset();
				}
				if (Index == Site.Walls.Num()) break;
				if (Ring.IsEmpty()) Ring.Add(Site.Walls[Index].P);
				Ring.Add(Site.Walls[Index].Q);
			}
			if (Best.Num() > 1 && Best[0].Equals(Best.Last(), 0.05)) Best.Pop();
			for (FVector2D& Corner : Best) Corner *= 100;
			Plot.Box = FBox2D(Best);
			if (Best.Num() > 2) Plot.Corners = Triangles(Best);
		}
	}
	const float Side = 372, Wide = Pen.Size.X - Side, High = Pen.Size.Y;
	const FVector2D Middle = Owner->MapMiddle();
	const float PerCm = High / (Owner->MapSpan() * 100);
	const auto To = [&](const FVector2D& Place) { return FVector2f((Place - Middle) * PerCm) + FVector2f(Wide / 2, High / 2); };
	const FVector2D Half(Wide / 2 / PerCm, High / 2 / PerCm);
	const FBox2D View(Middle - Half, Middle + Half);
	Pen.Box(0, 0, Pen.Size.X, Pen.Size.Y, Hex(TEXT("0a111b")));
	Pen.Layer += 2;

	TArray<FVector2f> Points;
	TArray<FColor> Tints;
	const FColor Lawn = Grass.ToFColor(true), Wet = River.ToFColor(true), Street = Road.ToFColor(true);
	for (int32 Index = 0; Index + 2 < City->Parks.Num(); Index += 3)
	{
		const FBox2D Box({ City->Parks[Index], City->Parks[Index + 1], City->Parks[Index + 2] });
		if (!View.Intersect(Box)) continue;
		for (int32 Corner = 0; Corner < 3; ++Corner) Points.Add(To(City->Parks[Index + Corner]));
		Tints.Add(Index < City->FirstWater ? Lawn : Wet);
	}
	Pen.Mesh(Points, Tints, 0);
	Points.Reset();
	Tints.Reset();
	for (int32 Index = 0; Index < City->Roads.Num(); ++Index)
	{
		const FVector4& Line = City->Roads[Index];
		const FVector2D A(Line.X, Line.Y), B(Line.Z, Line.W);
		if (!View.Intersect(FBox2D({ A, B }).ExpandBy(City->RoadWidths[Index]))) continue;
		const FVector2f P = To(A), Q = To(B), Across = FVector2f(-(Q - P).Y, (Q - P).X).GetSafeNormal() * FMath::Max(0.6f, City->RoadWidths[Index] * PerCm / 2), Along = (Q - P).GetSafeNormal() * City->RoadWidths[Index] * PerCm * 0.2f;
		Points.Append({ P + Across - Along, Q + Across + Along, Q - Across + Along, P + Across - Along, Q - Across + Along, P - Across - Along });
		Tints.Append({ Street, Street });
	}
	Pen.Mesh(Points, Tints, 1);
	Points.Reset();
	Tints.Reset();
	struct FLabel { float Size; int32 Site; };
	TArray<FLabel> Labels;
	for (int32 Index = 0; Index < Plots.Num(); ++Index)
	{
		const FPlot& Plot = Plots[Index];
		// Specks would only slow down the view of a whole city.
		if (Plot.Corners.IsEmpty() || !View.Intersect(Plot.Box) || Plot.Box.GetSize().GetMax() * PerCm < 2.5f) continue;
		const FColor Tint = (Hex(Uses[FMath::Clamp(City->Sites[Index].Type, 0, 10)].Colour) * 0.8f).CopyWithNewOpacity(1).ToFColor(true);
		for (const FVector2D& Corner : Plot.Corners) Points.Add(To(Corner));
		for (int32 Corner = 0; Corner < Plot.Corners.Num(); Corner += 3) Tints.Add(Tint);
		const float Across = Plot.Box.GetSize().X * PerCm;
		if (Across > 62) Labels.Add({ Across, Index });
	}
	Pen.Mesh(Points, Tints, 2);
	Pen.Layer += 3;
	for (const FLabel& Label : Labels)
	{
		const FTBSSite& Site = City->Sites[Label.Site];
		const FVector2f At = To(Plots[Label.Site].Box.GetCenter());
		FString Name = Site.Title.IsEmpty() ? FString(Uses[FMath::Clamp(Site.Type, 0, 10)].Name) : Site.Title;
		if (Pen.Width(Name, 9, true) > Label.Size - 6)
		{
			// Two rows if that is enough, or the first words of it.
			TArray<FString> Words;
			Name.ParseIntoArray(Words, TEXT(" "));
			FString Row;
			for (const FString& Word : Words)
			{
				const FString Longer = Row.IsEmpty() ? Word : Row + TEXT(" ") + Word;
				if (Pen.Width(Longer, 9, true) > Label.Size - 6) break;
				Row = Longer;
			}
			Name = Row;
		}
		if (!Name.IsEmpty()) Pen.Text(Name, At.X, At.Y - 13, 9, Night, true, 0.5f);
		Pen.Text(FString::Printf(TEXT("%d FL"), Site.Floors.Num()), At.X, At.Y + 1, 8, Night, false, 0.5f);
	}
	if (Owner->MapSpan() < 1700) for (const FTBSSite& Site : City->Sites)
		for (const FTBSWay& Way : Site.Ways)
		{
			if (!View.IsInside(Way.At * 100)) continue;
			const FVector2f At = To(Way.At * 100);
			const float Size = FMath::Clamp(PerCm * 110, 1.6f, 6.f);
			Pen.Box(At.X - Size, At.Y - Size, 2 * Size, 2 * Size, Exit);
		}
	Pen.Layer += 2;
	for (const ATBSEnemy* Enemy : Game.Enemies())
	{
		if (!Enemy) continue;
		const FVector2f At = To(FVector2D(Enemy->GetActorLocation()));
		Pen.Fill({ At + FVector2f(0, -9), At + FVector2f(9, 0), At + FVector2f(0, 9), At + FVector2f(-9, 0) }, Red);
	}
	{
		const FVector2f At = To(FVector2D(Hero.GetActorLocation()));
		const float Yaw = FMath::DegreesToRadians(Hero.GetActorRotation().Yaw);
		const FVector2f Front(FMath::Cos(Yaw), FMath::Sin(Yaw)), Out(-Front.Y, Front.X);
		Pen.Circle(At.X, At.Y, 17, FLinearColor(1, 1, 1, 0.6f), 1.5f);
		Pen.Fill({ At + Front * 13, At + Out * 8 - Front * 9, At - Front * 4 }, White);
		Pen.Fill({ At + Front * 13, At - Front * 4, At - Out * 8 - Front * 9 }, White);
	}

	// A scale and the panel on the right.
	const float Long = Owner->MapSpan() > 900 ? 200 : Owner->MapSpan() > 350 ? 100 : 25;
	Pen.Box(36, High - 44, Long * 100 * PerCm, 4, White);
	Pen.Text(FString::Printf(TEXT("%d m"), int32(Long)), 36, High - 72, 11, White, true);
	Pen.Layer += 2;
	Pen.Box(Wide, 0, Side, High, Hex(TEXT("09111e")));
	Pen.Box(Wide, 0, 1.5f, High, FLinearColor(Cyan.R, Cyan.G, Cyan.B, 0.5f));
	Pen.Layer += 2;
	const float X = Wide + 34;
	Pen.Text(TEXT("DISTRICT MAP"), X, 40, 12, Cyan, true);
	Pen.Text(City->PlaceName, X, 62, 19, White, true);
	float Y = 116;
	for (const FUse& Use : Uses)
	{
		Pen.Box(X, Y + 3, 15, 15, Hex(Use.Colour), true);
		Pen.Text(Use.Name, X + 28, Y, 12, White);
		Y += 29;
	}
	Y += 12;
	Pen.Fill({ { X + 7, Y }, { X + 14, Y + 17 }, { X + 7, Y + 12 }, { X, Y + 17 } }, White);
	Pen.Text(TEXT("You"), X + 28, Y - 1, 12, White);
	Pen.Box(X + 2, Y + 32, 11, 11, Exit);
	Pen.Text(TEXT("Entrance"), X + 28, Y + 27, 12, White);
	Pen.Fill({ { X + 7, Y + 57 }, { X + 15, Y + 65 }, { X + 7, Y + 73 }, { X, Y + 65 } }, Red);
	Pen.Text(TEXT("Hostile"), X + 28, Y + 55, 12, White);
	Y += 104;
	const bool bPad = Owner->UsesPad();
	Y = Pen.Paragraph(TEXT("Mint squares are front doors. Every building with one can be entered, and the lift reaches each floor on its list."), X, Y, Side - 68, 11, Grey) + 14;
	for (const TCHAR* Help : { bPad ? TEXT("D-pad / left stick   pan") : TEXT("WASD   pan"), bPad ? TEXT("Right stick   zoom") : TEXT("Wheel   zoom"), bPad ? TEXT("Back / B   close") : TEXT("Tab   close") })
	{
		Pen.Text(Help, X, Y, 12, White);
		Y += 25;
	}
	if (City->bMapped)
	{
		Pen.Text(TEXT("\u00A9 OpenStreetMap contributors"), X, High - 100, 10, White);
		Pen.Paragraph(FString::Printf(TEXT("Open Database License 1.0. The map data comes with the game, in data/%s/map.json."), *City->Id), X, High - 80, Side - 68, 10, Grey);
	}
	else Pen.Text(TEXT("A made-up district"), X, High - 60, 10, Grey);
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
