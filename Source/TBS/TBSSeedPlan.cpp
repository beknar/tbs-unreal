#include "TBSSeedPlan.h"

#include "Algo/StableSort.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winnls.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace TBSSeed
{
const TCHAR* const Uses[11] = { TEXT("Office"), TEXT("Hotel"), TEXT("Restaurant"), TEXT("Police"), TEXT("Bank"), TEXT("Department Store"),
	TEXT("Shopping Center"), TEXT("Street Retail"), TEXT("Apartments"), TEXT("Condominiums"), TEXT("Warehouse") };

namespace
{
	const TCHAR* const First[11] = { TEXT("Westcoast Realty"), TEXT("The Meridian"), TEXT("Steak King"), TEXT("Central Precinct"), TEXT("Bank of Terminro"),
		TEXT("Harrison's"), TEXT("Harbor Galleria"), TEXT("Corner Market"), TEXT("Alder Court"), TEXT("The Pinnacle"), TEXT("Breakwater Freight") };
	const TCHAR* const Districts[16] = { TEXT("Bayside"), TEXT("Maple"), TEXT("Hudson"), TEXT("Granite"), TEXT("Sunset"), TEXT("Fairview"), TEXT("Riverside"),
		TEXT("Linden"), TEXT("Eastgate"), TEXT("Oakwood"), TEXT("Pacific"), TEXT("Beacon"), TEXT("Sterling"), TEXT("Ashford"), TEXT("Hillcrest"), TEXT("Vista") };
	const TArray<const TCHAR*> Brands[11] = {
		{ TEXT("Realty"), TEXT("Design"), TEXT("Legal"), TEXT("Partners"), TEXT("Media"), TEXT("Engineering") },
		{ TEXT("Grand"), TEXT("Suites"), TEXT("Inn"), TEXT("Hotel"), TEXT("Lodge") },
		{ TEXT("Grill"), TEXT("Bistro"), TEXT("Noodles"), TEXT("Trattoria"), TEXT("Sushi"), TEXT("Steakhouse"), TEXT("Kitchen") },
		{ TEXT("Precinct"), TEXT("Police HQ"), TEXT("Patrol"), TEXT("Station") },
		{ TEXT("Credit Union"), TEXT("Trust"), TEXT("Bank"), TEXT("Savings"), TEXT("Capital") },
		{ TEXT("Outfitters"), TEXT("Emporium"), TEXT("Home"), TEXT("Dept. Store"), TEXT("Exchange") },
		{ TEXT("Arcade"), TEXT("Plaza"), TEXT("Mall"), TEXT("Shops"), TEXT("Center") },
		{ TEXT("Flowers"), TEXT("Books"), TEXT("Pharmacy"), TEXT("Bikes"), TEXT("Electronics"), TEXT("Market"), TEXT("Fashion") },
		{ TEXT("Gardens"), TEXT("Heights"), TEXT("Court"), TEXT("Flats"), TEXT("Terrace") },
		{ TEXT("Residences"), TEXT("Towers"), TEXT("Lofts"), TEXT("House"), TEXT("Point") },
		{ TEXT("Cargo"), TEXT("Storage"), TEXT("Logistics"), TEXT("Freight"), TEXT("Supply"), TEXT("Shipping") } };
	const int32 Heights[11][2] = { { 5, 8 }, { 5, 7 }, { 2, 3 }, { 2, 4 }, { 3, 6 }, { 3, 5 }, { 2, 4 }, { 2, 3 }, { 4, 6 }, { 5, 8 }, { 2, 3 } };
	struct FZone { const TCHAR* Name; TArray<int32> Types; };
	const FZone Zones[4] = { { TEXT("Financial Quarter"), { 0, 0, 1, 4, 4, 5, 6 } }, { TEXT("Garden Heights"), { 8, 8, 9, 9, 2, 7 } },
		{ TEXT("Market District"), { 2, 5, 6, 7, 7, 1 } }, { TEXT("Port District"), { 10, 10, 10, 0, 3, 7 } } };

	/** JavaScript's idea of white space. */
	bool IsBlank(TCHAR Letter)
	{
		const uint32 C = uint32(Letter);
		return (C >= 9 && C <= 13) || C == 32 || C == 0xA0 || C == 0x1680 || (C >= 0x2000 && C <= 0x200A) || C == 0x2028 || C == 0x2029 || C == 0x202F || C == 0x205F
			|| C == 0x3000 || C == 0xFEFF;
	}
	FString Trim(const FString& Text)
	{
		int32 From = 0, To = Text.Len();
		while (From < To && IsBlank(Text[From])) ++From;
		while (To > From && IsBlank(Text[To - 1])) --To;
		return Text.Mid(From, To - From);
	}

	TArray<FLot> Parcels(int32 X, int32 Y, uint32 Salt)
	{
		uint32 State = uint32((X + 500) * 1009 + Y + 501) ^ Salt;
		// Each call must happen in the browser's order, so no two share an expression.
		const auto Roll = [&State](int32 Count)
		{
			State = State * 1664525u + 1013904223u;
			return FMath::FloorToInt32(State / 4294967296.0 * Count);
		};
		TArray<FLot> Lots;
		const auto Plot = [&](int32 Cx, int32 Cy, int32 W, int32 D, int32 A, int32 B)
		{
			static const TArray<int32> Large = { 0, 1, 3, 4, 5, 6, 8, 9 }, Wide = { 0, 1, 2, 5, 6, 8 }, Small = { 0, 1, 2, 2, 3, 4, 5, 7, 7, 8, 9 };
			const TArray<int32>& Choice = W > 23 && D > 22 ? Large : W > 23 ? Wide : Small;
			FLot& Lot = Lots.AddDefaulted_GetRef();
			Lot.X = X + Cx;
			Lot.Y = Y + Cy;
			Lot.W = W;
			Lot.D = D;
			Lot.A = A;
			Lot.B = B;
			Lot.Type = Choice[Roll(Choice.Num())];
		};
		const int32 Pattern = Roll(10);
		if (Pattern == 0)
		{
			const int32 W = 26 + Roll(8), D = 24 + Roll(8);
			Plot(0, 0, W, D, 1, 1);
		}
		else if (Pattern == 1)
		{
			for (const int32 A : { -1, 1 })
			{
				const int32 W = 14 + Roll(3), D = 23 + Roll(9);
				Plot(A * 18, 0, W, D, A, A);
			}
		}
		else
		{
			const int32 Lane = Roll(3) - 1;
			for (const int32 B : { -1, 1 })
			{
				const int32 Less = Roll(2);
				const int32 D = 14 - B * Lane - (Less && !Lane ? 1 : 0), Cy = B * (32 - D);
				if (Pattern == 2 || (Pattern <= 6 && B == (Pattern % 2 ? 1 : -1)))
				{
					const int32 Cx = Roll(5) - 2, W = 24 + Roll(9);
					Plot(Cx, Cy, W, D, 1, B);
				}
				else
				{
					const int32 Split = Roll(7) - 3;
					for (const int32 A : { -1, 1 })
					{
						const int32 W = 15 - A * FMath::Sign(Split) + Roll(2);
						Plot(A * (34 - W), Cy, W, D, A, B);
					}
				}
			}
		}
		return Lots;
	}

	void Design(FLot& Lot, uint32 Salt)
	{
		const uint32 Mix = (uint32(Lot.X + 513) * 73856093u) ^ (uint32(Lot.Y + 507) * 19349663u) ^ Salt;
		Lot.Seed = Mix ^ (Mix >> 16);
		const int32 Low = Heights[Lot.Type][0], High = Heights[Lot.Type][1], W = Lot.W, D = Lot.D;
		Lot.Levels = Low + int32((Lot.Seed % 97) % uint32(High - Low + 1));
		const uint32 Form = (Lot.Seed >> 9) % 4;
		Lot.Shape = Lot.Type == 2 || Lot.Type == 10 ? TEXT("block") : Form == 1 ? TEXT("ell") : Form == 2 && W >= 17 ? TEXT("court") : TEXT("block");
		Lot.Rects = { FIntRect(-W, -D, 8, D) };
		if (Lot.Shape == TEXT("court")) Lot.Rects.Append({ FIntRect(8, -D, W, -5), FIntRect(8, 5, W, D), FIntRect(15, -5, W, 5) });
		else Lot.Rects.Add(FIntRect(8, Lot.Shape == TEXT("ell") ? 0 : -D, W, D));
	}

	/** V8 scales by the larger number and corrects its sum, which decides ties between plots equally far from the middle. */
	double Hypot(double A, double B)
	{
		A = FMath::Abs(A);
		B = FMath::Abs(B);
		const double Most = FMath::Max(A, B);
		if (Most == 0) return 0;
		double Sum = 0, Fix = 0;
		for (const double Value : { A / Most, B / Most })
		{
			const double Term = Value * Value - Fix, Next = Sum + Term;
			Fix = (Next - Sum) - Term;
			Sum = Next;
		}
		return FMath::Sqrt(Sum) * Most;
	}

	void NameLots(FPlan& Plan)
	{
		TArray<FLot*> Lots;
		for (FTile& Tile : Plan.Tiles) for (FLot& Lot : Tile.Lots) Lots.Add(&Lot);
		Algo::StableSort(Lots, [](const FLot* A, const FLot* B) { return Hypot(A->X, A->Y) < Hypot(B->X, B->Y); });
		int32 Counts[11] = {};
		for (FLot* Lot : Lots)
		{
			const int32 Index = Counts[Lot->Type]++;
			const TArray<const TCHAR*>& Suffix = Brands[Lot->Type];
			const int32 N = Index - 1, Cycle = 16 * Suffix.Num();
			if (!Index) Lot->Name = First[Lot->Type];
			else
			{
				Lot->Name = FString(Districts[N % 16]) + TEXT(" ") + Suffix[(N + N / 16) % Suffix.Num()];
				if (N >= Cycle) Lot->Name += FString::Printf(TEXT(" %d"), 1 + N / Cycle);
			}
		}
	}
}

uint32 Hash(const FString& Text)
{
	uint32 H = 2166136261u;
	for (int32 Index = 0; Index < Text.Len(); ++Index)
	{
		uint32 Code = uint32(Text[Index]);
		// Pairs of surrogates are one character.
		if (Code >= 0xD800 && Code < 0xDC00 && Index + 1 < Text.Len())
			if (const uint32 Low = uint32(Text[Index + 1]); Low >= 0xDC00 && Low < 0xE000)
			{
				Code = 0x10000 + ((Code - 0xD800) << 10) + (Low - 0xDC00);
				++Index;
			}
		H = (H ^ Code) * 16777619u;
	}
	H = (H ^ (H >> 16)) * 0x7feb352du;
	H = (H ^ (H >> 15)) * 0x846ca68bu;
	return H ^ (H >> 16);
}

FStream::FStream(const FString& Key) : State(Hash(Key)) {}

double FStream::Next()
{
	State = State * 1664525u + 1013904223u;
	return State / 4294967296.0;
}

FString Normalize(const FString& Raw)
{
	FString Text = Trim(Raw);
#if PLATFORM_WINDOWS
	if (Text.Len())
	{
		TArray<WCHAR> Room;
		Room.SetNumZeroed(Text.Len() * 4 + 16);
		const int32 Count = ::NormalizeString(NormalizationC, *Text, Text.Len(), Room.GetData(), Room.Num());
		if (Count > 0) Text = FString::ConstructFromPtrSize(Room.GetData(), Count);
	}
#endif
	Text = Trim(Text.Left(48));
	return Text.IsEmpty() ? FString(TEXT("classic")) : Text;
}

FPlan Make(const FString& Raw)
{
	FPlan Plan;
	Plan.Seed = Normalize(Raw);
	Plan.bClassic = Plan.Seed.Equals(TEXT("classic"), ESearchCase::CaseSensitive);
	const FString& Seed = Plan.Seed;
	const auto Roads = [&](const TCHAR* Axis)
	{
		FStream Random(Seed + TEXT("/roads/") + Axis);
		const int32 Low = -100 * (1 + FMath::FloorToInt32(Random.Next() * 4)), High = 100 * (1 + FMath::FloorToInt32(Random.Next() * 4));
		TArray<int32> Lines;
		for (int32 At = -500; At <= 500; At += 100) if (Plan.bClassic || (At != Low && At != High)) Lines.Add(At);
		return Lines;
	};
	Plan.RoadsX = Roads(TEXT("x"));
	Plan.RoadsY = Roads(TEXT("z"));
	for (int32 I = 0; I + 1 < Plan.RoadsX.Num(); ++I)
		for (int32 J = 0; J + 1 < Plan.RoadsY.Num(); ++J)
		{
			const int32 L = Plan.RoadsX[I], R = Plan.RoadsX[I + 1], T = Plan.RoadsY[J], B = Plan.RoadsY[J + 1];
			Plan.Blocks.Add({ (L + R) / 2, (T + B) / 2, R - L - 20, B - T - 20 });
		}
	TArray<int32> Order = { 0, 1, 2, 3 };
	uint32 Ranks[4];
	for (int32 I = 0; I < 4; ++I) Ranks[I] = Hash(FString::Printf(TEXT("%s/zone/%d"), *Seed, I));
	Algo::StableSort(Order, [&Ranks](int32 A, int32 B) { return Ranks[A] < Ranks[B]; });
	for (int32 X = -450; X <= 450; X += 100)
		for (int32 Y = -450; Y <= 450; Y += 100)
		{
			const FZone& Zone = Zones[Order[int32(X > 0) * 2 + int32(Y > 0)]];
			FTile& Tile = Plan.Tiles.AddDefaulted_GetRef();
			Tile.X = X;
			Tile.Y = Y;
			Tile.Salt = Plan.bClassic ? 0 : Hash(FString::Printf(TEXT("%s/lot/%d/%d"), *Seed, X, Y));
			const bool bCentral = Plan.bClassic || FMath::Max(FMath::Abs(X), FMath::Abs(Y)) < 150;
			Tile.Label = bCentral ? TEXT("Central District") : Zone.Name;
			Tile.Lots = Parcels(X, Y, Tile.Salt);
			if (bCentral) continue;
			FStream Roll(FString::Printf(TEXT("%s/uses/%d/%d"), *Seed, X, Y));
			for (FLot& Lot : Tile.Lots)
				if (Roll.Next() < 0.56) Lot.Type = Zone.Types[FMath::FloorToInt32(Roll.Next() * Zone.Types.Num())];
		}
	if (!Plan.bClassic)
		for (int32 Index = 0; Index < 4; ++Index)
		{
			TArray<FTile*> Chosen;
			for (FTile& Tile : Plan.Tiles) if (Tile.Label == Zones[Index].Name) Chosen.Add(&Tile);
			Algo::StableSort(Chosen, [](const FTile* A, const FTile* B) { return A->Salt < B->Salt; });
			for (int32 N = 0; N < 2 && N < Chosen.Num(); ++N)
			{
				Chosen[N]->Land = Index == 3 ? TEXT("harbor") : TEXT("park");
				Chosen[N]->Lots.Reset();
			}
		}
	for (FTile& Tile : Plan.Tiles) for (FLot& Lot : Tile.Lots) Design(Lot, Tile.Salt);
	NameLots(Plan);
	return Plan;
}

FString Describe(const FPlan& Plan)
{
	const auto Join = [](const TArray<int32>& Numbers) { return FString::JoinBy(Numbers, TEXT(","), [](int32 N) { return FString::FromInt(N); }); };
	// Half of a pair of surrogates cannot be written to a file, so show it as the browser's toWellFormed does.
	FString Seed = Plan.Seed;
	for (int32 Index = 0; Index < Seed.Len(); ++Index)
	{
		const uint32 Code = uint32(Seed[Index]);
		if (Code < 0xD800 || Code > 0xDFFF) continue;
		if (Code < 0xDC00 && Index + 1 < Seed.Len() && uint32(Seed[Index + 1]) >= 0xDC00 && uint32(Seed[Index + 1]) <= 0xDFFF) ++Index;
		else Seed[Index] = TCHAR(0xFFFD);
	}
	FString Text = FString::Printf(TEXT("S|%s|%s|%s\n"), *Seed, *Join(Plan.RoadsX), *Join(Plan.RoadsY));
	for (const FBlock& Block : Plan.Blocks) Text += FString::Printf(TEXT("B|%d|%d|%d|%d\n"), Block.X, Block.Y, Block.W, Block.D);
	for (const FTile& Tile : Plan.Tiles)
	{
		Text += FString::Printf(TEXT("T|%d|%d|%u|%s|%s\n"), Tile.X, Tile.Y, Tile.Salt, *Tile.Label, *Tile.Land);
		for (const FLot& Lot : Tile.Lots)
			Text += FString::Printf(TEXT("L|%d|%d|%d|%d|%d|%d|%d|%u|%s|%d|%s|%s\n"), Lot.X, Lot.Y, Lot.W, Lot.D, Lot.A, Lot.B, Lot.Type, Lot.Seed, *Lot.Shape, Lot.Levels,
				*FString::JoinBy(Lot.Rects, TEXT(";"), [](const FIntRect& R) { return FString::Printf(TEXT("%d,%d,%d,%d"), R.Min.X, R.Min.Y, R.Max.X, R.Max.Y); }), *Lot.Name);
	}
	return Text;
}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTBSSeedTest, "TBS.Seeds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** Compare with the plans that pipeline/export_plans.mjs wrote from the browser game's own code. */
bool FTBSSeedTest::RunTest(const FString&)
{
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("plans");
	TArray<FString> Raw;
	if (!TestTrue(TEXT("run pipeline/export_plans.mjs first"), FFileHelper::LoadFileToStringArray(Raw, *(Folder / TEXT("seeds.txt"))))) return false;
	int32 Same = 0, Lines = 0;
	for (int32 Index = 0; Index < Raw.Num(); ++Index)
	{
		// Seeds are written as numbers, one for each UTF-16 unit, so that no editor or codec can change them.
		FString Seed;
		TArray<FString> Units;
		Raw[Index].ParseIntoArray(Units, TEXT(" "));
		for (const FString& Unit : Units) Seed.AppendChar(TCHAR(FCString::Atoi(*Unit)));
		TArray<FString> Theirs, Ours;
		if (!TestTrue(TEXT("plan file"), FFileHelper::LoadFileToStringArray(Theirs, *(Folder / FString::Printf(TEXT("%d.txt"), Index))))) return false;
		TBSSeed::Describe(TBSSeed::Make(Seed)).ParseIntoArrayLines(Ours);
		Theirs.RemoveAll([](const FString& Line) { return Line.IsEmpty(); });
		bool bSame = Theirs.Num() == Ours.Num();
		for (int32 Line = 0; Line < FMath::Min(Theirs.Num(), Ours.Num()); ++Line)
			if (!Theirs[Line].Equals(Ours[Line], ESearchCase::CaseSensitive))
			{
				bSame = false;
				AddError(FString::Printf(TEXT("plan %d line %d: browser %s, here %s"), Index, Line, *Theirs[Line], *Ours[Line]));
				break;
			}
		if (Theirs.Num() != Ours.Num()) AddError(FString::Printf(TEXT("plan %d: browser %d lines, here %d"), Index, Theirs.Num(), Ours.Num()));
		Same += bSame;
		Lines += Theirs.Num();
	}
	AddInfo(FString::Printf(TEXT("%d of %d plans the same, %d lines compared"), Same, Raw.Num(), Lines));
	UE_LOG(LogTemp, Display, TEXT("seeds: %d of %d plans the same, %d lines compared"), Same, Raw.Num(), Lines);
	return Same == Raw.Num() && Raw.Num() > 100;
}
#endif
