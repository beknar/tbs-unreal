// The parts of the game that can be checked without playing it. Run them with pipeline\test.ps1.
#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "TBSCity.h"
#include "TBSCrowd.h"
#include "TBSPlayer.h"
#include "TBSPowers.h"
#include "TBSSeedPlan.h"
#include "TBSTraffic.h"

namespace
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	bool Lines(const TCHAR* Name, TArray<FString>& Out)
	{
		const bool bRead = FFileHelper::LoadFileToStringArray(Out, *(FPaths::ProjectSavedDir() / TEXT("rules") / Name));
		Out.RemoveAll([](const FString& Line) { return Line.IsEmpty(); });
		return bRead;
	}

	/** What city_layout.py worked out for a city. */
	FString Layout(const FString& City, const TCHAR* File)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *(FPaths::ProjectSavedDir() / TEXT("cities") / City / File));
		return Text;
	}

	bool Sites(const FString& City, TArray<FTBSSite>& Out)
	{
		const FString Text = Layout(City, TEXT("sites.json"));
		if (Text.IsEmpty() || !FJsonObjectConverter::JsonArrayStringToUStruct(Text, &Out, 0, 0)) return false;
		for (FTBSSite& Site : Out) Site.Settle();
		return true;
	}

	/** One test for each city. */
	void Cities(TArray<FString>& Names, TArray<FString>& Commands)
	{
		for (const FTBSPlace& City : ATBSCity::Places())
		{
			Names.Add(City.Id);
			Commands.Add(City.Id);
		}
	}

	FVector2D Spot(const TSharedPtr<FJsonValue>& Value)
	{
		const TArray<TSharedPtr<FJsonValue>>& Pair = Value->AsArray();
		return FVector2D(Pair[0]->AsNumber(), Pair[1]->AsNumber());
	}

	bool Within(const TArray<TSharedPtr<FJsonValue>>& Ring, const FVector2D& P)
	{
		bool bIn = false;
		for (int32 I = 0, J = Ring.Num() - 1; I < Ring.Num(); J = I++)
		{
			const FVector2D A = Spot(Ring[I]), B = Spot(Ring[J]);
			if ((A.Y > P.Y) != (B.Y > P.Y) && P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X) bIn = !bIn;
		}
		return bIn;
	}
}

/** All 62 powers against the browser game's own table. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTBSPowersTest, "TBS.Powers", Flags)
bool FTBSPowersTest::RunTest(const FString&)
{
	static const TCHAR* const Kinds[] = { TEXT("Bolt"), TEXT("Ward"), TEXT("Lash"), TEXT("Skin"), TEXT("Drain"), TEXT("Dispel"), TEXT("Nova"), TEXT("Cloud"), TEXT("Veil"), TEXT("Curse"),
		TEXT("Raise"), TEXT("Rune"), TEXT("Mirror"), TEXT("Corpse"), TEXT("Pillar"), TEXT("Rift"), TEXT("Pact"), TEXT("Knight"), TEXT("Meteors"), TEXT("Sanctum"), TEXT("Apocalypse"), TEXT("Swarm"),
		TEXT("Recharge"), TEXT("Reflect"), TEXT("Teleport"), TEXT("Heal"), TEXT("Regen"), TEXT("Sedate"), TEXT("Chi"), TEXT("Leap"), TEXT("Flash"), TEXT("Parry"), TEXT("Dash"), TEXT("Roll"), TEXT("Water") };
	TArray<FString> Theirs;
	if (!TestTrue(TEXT("run pipeline/export_rules.mjs first"), Lines(TEXT("powers.txt"), Theirs))) return false;
	int32 At = 0;
	for (int32 Class = 0; Class < UTBSPowers::Classes; ++Class)
	{
		const FTBSClass& Who = UTBSPowers::Describe(ETBSClass(Class));
		for (const FTBSPower& One : Who.Powers)
		{
			TArray<FString> Cells;
			if (!TestTrue(TEXT("as many powers"), Theirs.IsValidIndex(At))) return false;
			Theirs[At++].ParseIntoArray(Cells, TEXT("|"), false);
			const FString Name = FString(Who.Id) + TEXT(" ") + One.Name;
			TestEqual(Name + TEXT(" class"), FString(Who.Id), Cells[0]);
			TestEqual(Name + TEXT(" name"), FString(One.Name), Cells[1]);
			TestEqual(Name + TEXT(" kind"), FString(Kinds[int32(One.Kind)]), Cells[2]);
			const float Ours[] = { One.Cost, One.Wait, One.Power, One.Seconds, One.Radius };
			for (int32 Each = 0; Each < 5; ++Each) TestEqual(FString::Printf(TEXT("%s number %d"), *Name, Each), Ours[Each], FCString::Atof(*Cells[3 + Each]), 0.001f);
			TestTrue(Name + TEXT(" can be paid for"), One.Cost <= Who.Mana);
		}
	}
	TestEqual(TEXT("powers"), At, 62);
	TestEqual(TEXT("as many as the browser has"), At, Theirs.Num());
	return true;
}

/** Stamina, step by step, against the browser's. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTBSStaminaTest, "TBS.Stamina", Flags)
bool FTBSStaminaTest::RunTest(const FString&)
{
	TArray<FString> Theirs;
	if (!TestTrue(TEXT("run pipeline/export_rules.mjs first"), Lines(TEXT("stamina.txt"), Theirs))) return false;
	FTBSStamina Ours;
	bool bRanOut = false;
	int32 Apart = 0;
	for (int32 Step = 0; Step < Theirs.Num(); ++Step)
	{
		TArray<FString> Cells;
		Theirs[Step].ParseIntoArray(Cells, TEXT("|"), false);
		Ours.Update(1.f / 60, Cells[0] == TEXT("1"));
		bRanOut |= Ours.bExhausted;
		if (!TestEqual(FString::Printf(TEXT("step %d"), Step), Ours.Value, FCString::Atof(*Cells[1]), 0.35f)) return false;          // one frame's worth: they count in doubles
		Apart = Ours.bExhausted != (Cells[2] == TEXT("1")) ? Apart + 1 : 0;
		if (!TestTrue(FString::Printf(TEXT("tired within a step of each other at %d"), Step), Apart < 2)) return false;
	}
	return TestTrue(TEXT("it ran out once"), bRanOut);
}

/** Streets that cross are never open together, and every light goes from green over amber to red. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTBSSignalsTest, "TBS.Signals", Flags)
bool FTBSSignalsTest::RunTest(const FString&)
{
	int32 Seen[2] = { 0, 0 };
	for (int32 Of = 0; Of < 2; ++Of)
		for (double Time = 0; Time < 120; Time += 0.02)
		{
			const int32 Now = UTBSTraffic::Phase(Of, Time), Next = UTBSTraffic::Phase(Of, Time + 0.02);
			Seen[Of] |= 1 << Now;
			if (Now != Next && Next != (Now + 1) % 3) AddError(FString::Printf(TEXT("group %d jumps from %d to %d at %.2f s"), Of, Now, Next, Time));
			if (Of == 0 && Now != UTBSTraffic::Red && UTBSTraffic::Phase(1, Time) != UTBSTraffic::Red) AddError(FString::Printf(TEXT("both streets are open at %.2f s"), Time));
		}
	TestEqual(TEXT("the first street shows all three"), Seen[0], 7);
	TestEqual(TEXT("so does the second"), Seen[1], 7);
	const FVector2D Axis = FVector2D(1, 0.2).GetSafeNormal();
	TestEqual(TEXT("both ways along a street go together"), UTBSTraffic::Group(Axis, Axis), UTBSTraffic::Group(-Axis, Axis));
	TestNotEqual(TEXT("the street across does not"), UTBSTraffic::Group(Axis, Axis), UTBSTraffic::Group(FVector2D(-Axis.Y, Axis.X), Axis));
	return true;
}

/** Distances along a line, which everyone in the streets goes by. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTBSTrackTest, "TBS.Track", Flags)
bool FTBSTrackTest::RunTest(const FString&)
{
	FTBSTrail Square;
	Square.Points = { FVector2D(0, 0), FVector2D(1000, 0), FVector2D(1000, 1000), FVector2D(0, 1000) };
	FTBSTrack2D Open(Square);
	Square.bLoop = true;
	FTBSTrack2D Loop(Square);
	TestEqual(TEXT("three sides"), Open.Long, 3000., 0.01);
	TestEqual(TEXT("four sides"), Loop.Long, 4000., 0.01);
	TestTrue(TEXT("half way"), Open.At(1500).Equals(FVector2D(1000, 500), 0.01));
	TestTrue(TEXT("a line ends"), Open.At(5000).Equals(FVector2D(0, 1000), 0.01));
	TestTrue(TEXT("a loop goes round"), Loop.At(Loop.Fit(4500)).Equals(FVector2D(500, 0), 0.01));
	TestTrue(TEXT("and round the other way"), Loop.At(Loop.Fit(-500)).Equals(FVector2D(0, 500), 0.01));
	double Away = 0;
	TestEqual(TEXT("the nearest place"), Loop.Nearest(FVector2D(1200, 300), &Away), 1300., 0.01);
	TestEqual(TEXT("and how far it is"), Away, 200., 0.01);
	return true;
}

/** The map's own data, by the checks of seattle.test.js. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FTBSMapTest, "TBS.Map", Flags)
void FTBSMapTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const { Cities(Names, Commands); }
bool FTBSMapTest::RunTest(const FString& City)
{
	FString Text;
	TSharedPtr<FJsonObject> Map;
	if (!TestTrue(TEXT("the map is here"), FFileHelper::LoadFileToString(Text, *(FPaths::ProjectDir() / TEXT("data") / City / TEXT("map.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Map))) return false;
	TestTrue(TEXT("its licence is here too"), FPaths::FileExists(FPaths::ProjectDir() / TEXT("data") / City / TEXT("README.md")));
	const double Half = City == TEXT("seattle") ? 1000 : 2000;
	for (const TCHAR* Key : { TEXT("roads"), TEXT("paths"), TEXT("parks"), TEXT("trees"), TEXT("signals"), TEXT("routes"), TEXT("water"), TEXT("sites") })
		TestTrue(FString(Key) + TEXT(" are there"), Map->GetArrayField(Key).Num() > 0);
	if (City == TEXT("seattle"))
	{
		bool bPark = false;
		for (const TSharedPtr<FJsonValue>& Park : Map->GetArrayField(TEXT("parks")))
			if (Park->AsArray()[0]->AsString() == TEXT("Westlake Park")) bPark |= Within(Park->AsArray()[1]->AsArray()[0]->AsArray(), FVector2D::ZeroVector);
		TestTrue(TEXT("Westlake Park is in the middle"), bPark);
	}
	TSet<FIntPoint> Corners;
	const auto Corner = [&Corners, Half](const FVector2D& P) { if (FMath::Min(FMath::Abs(P.X), FMath::Abs(P.Y)) > 0.55 * Half) Corners.Add(FIntPoint(FMath::Sign(P.X), FMath::Sign(P.Y))); };
	for (const TSharedPtr<FJsonValue>& Road : Map->GetArrayField(TEXT("roads")))
		for (const TSharedPtr<FJsonValue>& Point : Road->AsArray()[1]->AsArray())
		{
			const FVector2D P = Spot(Point);
			if (P.GetAbsMax() > Half + 0.01) AddError(FString::Printf(TEXT("a road leaves the map at %s"), *P.ToString()));
			Corner(P);
		}
	// Seattle's southwestern corner is in Elliott Bay.
	for (const TSharedPtr<FJsonValue>& Shore : Map->GetArrayField(TEXT("water")))
		for (const TSharedPtr<FJsonValue>& Point : Shore->AsArray()[0]->AsArray()) Corner(Spot(Point));
	TestEqual(TEXT("something in all four corners"), Corners.Num(), 4);
	return true;
}

/** Every storey of every building: doors face the street, and everything in the rooms stands inside the walls and leaves the way in free. Floors reach the walls and are open for the lift. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FTBSRoomsTest, "TBS.Rooms", Flags)
void FTBSRoomsTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const { Cities(Names, Commands); }
bool FTBSRoomsTest::RunTest(const FString& City)
{
	TArray<FTBSSite> All;
	if (!TestTrue(TEXT("run pipeline/city_layout.py first"), Sites(City, All))) return false;
	int32 Bare = 0, Shut = 0;
	int32 Storeys = 0, Things = 0, Outside = 0, Blocked = 0, Dark = 0, Doors = 0;
	for (const FTBSSite& Site : All)
	{
		for (const FTBSWay& Way : Site.Ways)
		{
			++Doors;
			if (Site.Contains(Way.At + Way.Out, 0) || !Site.Contains(Way.At - Way.Out, 0)) AddError(Site.Id + TEXT(" has a door that does not face the street"));
		}
		if (Site.bOwn) continue;
		for (const bool bTower : { false, true })
		{
			const TArray<FTBSWall>& Walls = bTower ? Site.TowerWalls : Site.Walls;
			const TArray<float>& Slab = bTower ? Site.TowerSlab : Site.Slab;
			if (Walls.IsEmpty()) continue;
			double Whole = 0, Laid = 0, Round = 0;
			for (const FTBSWall& Wall : Walls)
			{
				Whole += FVector2D::CrossProduct(Wall.P - Site.At, Wall.Q - Site.At) / 2;
				Round += FVector2D::Distance(Wall.P, Wall.Q);
			}
			bool bShut = false;
			for (int32 At = 0; At + 5 < Slab.Num(); At += 6)
			{
				const FVector2D A(Slab[At], Slab[At + 1]), B(Slab[At + 2], Slab[At + 3]), C(Slab[At + 4], Slab[At + 5]);
				Laid += FVector2D::CrossProduct(B - A, C - A) / 2;
				const double U = FVector2D::CrossProduct(B - A, Site.Lift - A), V = FVector2D::CrossProduct(C - B, Site.Lift - B), W = FVector2D::CrossProduct(A - C, Site.Lift - C);
				bShut |= Site.bLift && FMath::Min3(U, V, W) > 0;
			}
			// All but a strip along the walls and the lift's hole.
			if (FMath::Abs(Whole) - Laid > 0.13 * Round + (Site.bLift ? 8.8 : 0) + 1 && ++Bare <= 5) AddError(FString::Printf(TEXT("%s: %.0f of %.0f square metres have a floor"), *Site.Id, Laid, FMath::Abs(Whole)));
			if (bShut && ++Shut <= 5) AddError(Site.Id + TEXT(": a floor closes the lift's shaft"));
		}
		// Storeys above the second repeat, so the street's, the next, a middle one and the last stand for all.
		TSet<int32> Floors = { 0, FMath::Min(1, Site.Floors.Num() - 1), Site.Floors.Num() / 2, Site.Floors.Num() - 1 };
		if (Site.TowerFloor < Site.Floors.Num()) Floors.Add(Site.TowerFloor);
		for (const int32 Floor : Floors)
		{
			const FTBSStorey Storey = FTBSStorey::Make(Site, Floor);
			++Storeys;
			Dark += Storey.Lamps.IsEmpty();
			for (const FTBSStorey::FThing& Thing : Storey.Things)
			{
				++Things;
				const FVector2D At = Site.ToWorld(FVector2D(Thing.At));
				if (!Site.Contains(At, Floor) && ++Outside <= 5) AddError(FString::Printf(TEXT("%s floor %d: a %s stands outside at %s"), *Site.Id, Floor, *Thing.Kind.ToString(), *At.ToString()));
				if (Floor || !Thing.bSolid || Thing.At.Z > 2) continue;
				for (const FTBSWay& Way : Site.Ways)
				{
					const FVector2D In = Way.At - At;
					if ((In | Way.Out) > 0 && (In | Way.Out) < 0.9 && FMath::Abs(In | Way.Out.GetRotated(90)) < 0.6 && ++Blocked <= 5)
						AddError(FString::Printf(TEXT("%s: a %s stands in the way in"), *Site.Id, *Thing.Kind.ToString()));
				}
			}
		}
	}
	TestEqual(TEXT("storeys without a lamp"), Dark, 0);
	UE_LOG(LogTemp, Display, TEXT("tests: %s, %d buildings, %d doors, %d storeys, %d things, %d outside, %d in the way"), *City, All.Num(), Doors, Storeys, Things, Outside, Blocked);
	return TestTrue(TEXT("a whole city"), All.Num() > 1000 && Storeys > 3000);
}

/** Pavements stay clear of buildings, and cars have somewhere to go. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FTBSStreetsTest, "TBS.Streets", Flags)
void FTBSStreetsTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const { Cities(Names, Commands); }
bool FTBSStreetsTest::RunTest(const FString& City)
{
	TArray<FTBSSite> All;
	FTBSStreets Streets;
	if (!TestTrue(TEXT("run pipeline/city_layout.py first"), Sites(City, All) && FJsonObjectConverter::JsonObjectStringToUStruct(Layout(City, TEXT("streets.json")), &Streets))) return false;
	const auto Square = [](const FVector2D& At) { return FIntPoint(FMath::FloorToInt32(At.X / 50), FMath::FloorToInt32(At.Y / 50)); };
	TMap<FIntPoint, TArray<int32>> Near;
	for (int32 Index = 0; Index < All.Num(); ++Index)
		for (int32 X = Square(All[Index].Box.Min).X; X <= Square(All[Index].Box.Max).X; ++X)
			for (int32 Y = Square(All[Index].Box.Min).Y; Y <= Square(All[Index].Box.Max).Y; ++Y) Near.FindOrAdd({ X, Y }).Add(Index);
	double Long = 0;
	int32 Inside = 0;
	for (const FTBSTrail& Walk : Streets.Walks)
	{
		const FTBSTrack2D Track(Walk);
		Long += Track.Long / 100;
		for (double Along = 0; Along < Track.Long; Along += 300)
		{
			const FVector2D At = Track.At(Along) / 100;
			if (const TArray<int32>* Here = Near.Find(Square(At)))
				for (const int32 Index : *Here)
					if (All[Index].Box.IsInside(At) && All[Index].Contains(At, 0) && ++Inside <= 5) AddError(FString::Printf(TEXT("a pavement goes through %s at %s"), *All[Index].Id, *At.ToString()));
		}
	}
	TestTrue(TEXT("kilometres of pavement"), Long > 20000);
	TestTrue(TEXT("routes"), Streets.Routes.Num() > 50);
	for (const FTBSTrail& Route : Streets.Routes)
	{
		TestTrue(TEXT("a route has a length"), FTBSTrack2D(Route).Long > 100);
		TestTrue(TEXT("a route has a width"), Route.Width >= 300 && Route.Width <= 4000);
	}
	// Every pole belongs to a junction.
	int32 Alone = 0;
	for (const FTBSPole& Pole : Streets.Poles)
		Alone += !Streets.Junctions.ContainsByPredicate([&Pole](const FVector2D& Node) { return FVector2D::Distance(Node, FVector2D(Pole.At)) < 4500; });
	TestEqual(TEXT("traffic lights without a junction"), Alone, 0);
	UE_LOG(LogTemp, Display, TEXT("tests: %s, %.1f km of pavement, %d routes, %d junctions, %d poles"), *City, Long / 1000, Streets.Routes.Num(), Streets.Junctions.Num(), Streets.Poles.Num());
	return true;
}

/** Everything stays on: the look was agreed with these, and turning one off needs asking. This takes the place of the browser's lightmap tests. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTBSRenderingTest, "TBS.Rendering", Flags)
bool FTBSRenderingTest::RunTest(const FString&)
{
	const auto Is = [this](const TCHAR* Key, const TCHAR* Value)
	{
		FString Found;
		GConfig->GetString(TEXT("/Script/Engine.RendererSettings"), Key, Found, GEngineIni);
		TestEqual(Key, Found, FString(Value));
	};
	Is(TEXT("r.Nanite.ProjectEnabled"), TEXT("True"));
	Is(TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("1"));
	Is(TEXT("r.ReflectionMethod"), TEXT("1"));
	Is(TEXT("r.Lumen.HardwareRayTracing"), TEXT("True"));
	Is(TEXT("r.Shadow.Virtual.Enable"), TEXT("1"));
	Is(TEXT("r.MegaLights.EnableForProject"), TEXT("True"));
	Is(TEXT("r.Substrate"), TEXT("True"));
	Is(TEXT("r.AntiAliasingMethod"), TEXT("4"));
	return true;
}
#endif
