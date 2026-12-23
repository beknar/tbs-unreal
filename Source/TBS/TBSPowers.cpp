#include "TBSPowers.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "NiagaraComponent.h"
#include "TimerManager.h"
#include "TBSCity.h"
#include "TBSCrowd.h"
#include "TBSEnemy.h"
#include "TBSGame.h"

namespace
{
	using enum ETBSPower;

	const FTBSPower Magic[] = {
		{ TEXT("Fire Bolt"), Bolt, 7, 0, 23, 0, 0, TEXT("fireball"), TEXT("cast1") },
		{ TEXT("Dark Fire"), Bolt, 12, 0, 34, 4, 0, TEXT("ghostly"), TEXT("cast1") },
		{ TEXT("Frost Shard"), Bolt, 14, 0, 31, 2, 0, TEXT("icicle"), TEXT("cast1") },
		{ TEXT("Ash Ward"), Ward, 15, 10, 0, 8, 0, TEXT("shield_fire"), TEXT("cast3") },
		{ TEXT("Shadow Lash"), Lash, 18, 2, 46, 0, 1.5f, TEXT("slash_shadow"), TEXT("cast1") },
		{ TEXT("Bone Spear"), Bolt, 20, 0, 50, 0, 0, TEXT("arrow"), TEXT("cast1") },
		{ TEXT("Iron Skin"), Skin, 22, 15, 0, 12, 0, TEXT("shield_rock"), TEXT("cast3") },
		{ TEXT("Life Drain"), Drain, 24, 3, 19, 3, 0, TEXT("orb1"), TEXT("cast1") },
		{ TEXT("Dispel Hex"), Dispel, 25, 12, 0, 3, 0, TEXT("shield_light"), TEXT("cast3") },
		{ TEXT("Blood Nova"), Nova, 28, 8, 64, 0, 5, TEXT("wave_blood"), TEXT("cast2") },
		{ TEXT("Chain Lightning"), Bolt, 30, 0, 68, 0, 7, TEXT("lightning"), TEXT("cast1") },
		{ TEXT("Bone Armor"), Ward, 35, 20, 0, 15, 0, TEXT("shield_holy"), TEXT("cast3") },
		{ TEXT("Plague Cloud"), Cloud, 38, 6, 13.5f, 6, 3.5f, TEXT("poison"), TEXT("cast2") },
		{ TEXT("Shadow Veil"), Veil, 40, 25, 0, 4, 0, TEXT("shield_shadow"), TEXT("cast3") },
		{ TEXT("Curse of Frailty"), Curse, 42, 10, 0, 8, 5, TEXT("curse"), TEXT("cast2") },
		{ TEXT("Fireball"), Bolt, 45, 4, 91, 0, 3.5f, TEXT("sun"), TEXT("cast1") },
		{ TEXT("Raise Dead"), Raise, 55, 20, 0, 30, 0, TEXT("raise"), TEXT("cast2") },
		{ TEXT("Rune of Warding"), Rune, 60, 30, 0, 10, 4, TEXT("rune"), TEXT("cast3") },
		{ TEXT("Soul Rend"), Bolt, 65, 6, 121, 0, 0, TEXT("orb2"), TEXT("cast1") },
		{ TEXT("Mirror of Retribution"), Mirror, 70, 35, 0, 5, 0, TEXT("shield_cosmic"), TEXT("cast3") },
		{ TEXT("Corpse Explosion"), Corpse, 75, 3, 134, 0, 4, TEXT("boom_ground"), TEXT("cast2") },
		{ TEXT("Blizzard"), Cloud, 80, 12, 17.6f, 8, 5, TEXT("icicle"), TEXT("cast2") },
		{ TEXT("Spectral Bulwark"), Ward, 100, 60, 0, 10, 0, TEXT("shield_ice"), TEXT("cast3") },
		{ TEXT("Hellfire Pillar"), Pillar, 110, 15, 179, 6, 3.5f, TEXT("pillar"), TEXT("cast2") },
		{ TEXT("Void Rift"), Rift, 120, 20, 47.5f, 4, 6, TEXT("vortex_void"), TEXT("cast2") },
		{ TEXT("Undying Pact"), Pact, 150, 180, 0, 60, 0, TEXT("pact"), TEXT("cast3") },
		{ TEXT("Summon Abyssal Knight"), Knight, 160, 90, 0, 0, 0, TEXT("raise"), TEXT("cast2") },
		{ TEXT("Meteor Storm"), Meteors, 200, 45, 98, 5, 6, TEXT("fireball"), TEXT("cast2") },
		{ TEXT("Null Sanctum"), Sanctum, 220, 120, 0, 4, 4, TEXT("sanctum"), TEXT("cast3") },
		{ TEXT("Apocalypse"), Apocalypse, 300, 300, 380, 0, 0, TEXT("boom_big"), TEXT("cast2") },
		{ TEXT("Starfall"), Meteors, 240, 45, 147, 5, 6, TEXT("star"), TEXT("cast2") },
		{ TEXT("Singularity"), Rift, 144, 20, 76, 4, 6, TEXT("vortex_space"), TEXT("cast2") },
		{ TEXT("Mana Swarm"), Swarm, 20, 15, 8.5f, 0, 0, TEXT("orb1"), TEXT("cast1") },
		{ TEXT("Mana Recharge Shield"), Recharge, 0, 15, 0, 5, 0, TEXT("shield_water"), TEXT("cast3") },
		{ TEXT("Ablation Shield"), Reflect, 0, 15, 0, 5, 0, TEXT("shield_wind"), TEXT("cast3") },
		{ TEXT("Misty Step"), Teleport, 0, 15, 0, 0, 0, TEXT("puff"), TEXT("cast3") },
	};

	const FTBSPower Strikes[] = {
		{ TEXT("Straight Punch"), Chi, 7, 0.7f, 23, 0, 1.2f, TEXT("slash_wind"), TEXT("straightpunch") },
		{ TEXT("Side Kick"), Chi, 17, 0.7f, 45, 0, 1.2f, TEXT("slash_neon"), TEXT("sidekick") },
		{ TEXT("Smashing Strike"), Chi, 27, 0.7f, 63, 0, 1.6f, TEXT("slash_fire"), TEXT("smashingstrike") },
		{ TEXT("Roundhouse Kick"), Chi, 37, 0.7f, 80, 0, 1.6f, TEXT("slash_neon"), TEXT("roundhousekick") },
		{ TEXT("Chain Punch"), Chi, 47, 0.7f, 96, 0, 2, TEXT("slash_wind"), TEXT("chainpunch") },
		{ TEXT("Rear Kick"), Chi, 57, 0.7f, 111, 0, 2, TEXT("slash_shadow"), TEXT("rearkick") },
		{ TEXT("Piercing Palm"), Chi, 67, 0.7f, 125, 0, 2.5f, TEXT("yinyang"), TEXT("piercingpalm") },
		{ TEXT("Axe Kick"), Chi, 68, 0.7f, 127, 0, 2.5f, TEXT("slash_fire"), TEXT("axekick") },
		{ TEXT("Meteor Fist"), Chi, 78, 0.7f, 140, 0, 3, TEXT("fireball"), TEXT("meteorfist") },
		{ TEXT("Spinning Kick"), Chi, 88, 0.7f, 154, 0, 3, TEXT("slash_lightning"), TEXT("spinningkick") },
		{ TEXT("Crashing Wave"), Chi, 47, 0.7f, 192, 0, 2, TEXT("wave_blue"), TEXT("chainpunch") },
		{ TEXT("Thunder Step"), Chi, 68, 0.7f, 279, 0, 2.5f, TEXT("lightning"), TEXT("axekick") },
		{ TEXT("Dragon Palm"), Chi, 67, 0.7f, 313, 0, 2.5f, TEXT("sun"), TEXT("piercingpalm") },
		{ TEXT("Comet Fist"), Chi, 78, 0.7f, 364, 0, 3, TEXT("star"), TEXT("meteorfist") },
		{ TEXT("Heaven's Gale"), Chi, 88, 0.7f, 447, 0, 3, TEXT("boom_ground"), TEXT("spinningkick") },
		{ TEXT("Fists and Feet"), Chi, 0, 0.44f, 44, 0, 0, TEXT("slash_wind"), TEXT("box") },
		{ TEXT("Wall Run"), Leap, 0, 8, 0, 0, 0, TEXT("puff"), TEXT("dash") },
		{ TEXT("Flash Steps"), Flash, 0, 8, 0, 0, 0, TEXT("puff"), TEXT("dash") },
		{ TEXT("Parry"), Parry, 0, 15, 0, 5, 0, TEXT("shield_wind"), TEXT("smashingstrike") },
		{ TEXT("Iron Skin"), Skin, 0, 20, 0, 8, 0, TEXT("shield_rock"), TEXT("meteorfist") },
		{ TEXT("Dash"), Dash, 0, 0.8f, 44, 0, 0, TEXT("puff"), TEXT("dash") },
		{ TEXT("Dodge"), Roll, 0, 0.9f, 0, 0, 0, TEXT("puff"), TEXT("roll") },
		{ TEXT("Water Walk"), Water, 0, 10, 0, 8, 0, TEXT("shield_water"), TEXT("smashingstrike") },
	};

	const FTBSPower Medical[] = {
		{ TEXT("First Aid"), Heal, 24, 5, 42, 0, 0, TEXT("regen"), TEXT("cast3") },
		{ TEXT("Regeneration"), Regen, 35, 12, 8, 8, 0, TEXT("regen"), TEXT("cast3") },
		{ TEXT("Sedative"), Sedate, 18, 4, 0, 6, 0, TEXT("rod"), TEXT("cast1") },
	};

	const FTBSClass Table[] = {
		{ TEXT("soldier"), TEXT("Soldier"), TEXT("Rifle and pistol  \u00B7  Sustained fire"), ETBSWeapon::Rifle, 0, 0, 1.079f, {} },
		{ TEXT("mage"), TEXT("Mage"), TEXT("Pistol  \u00B7  Elemental spells"), ETBSWeapon::Pistol, 300, 0.025f, 1.047f, Magic },
		{ TEXT("martial"), TEXT("Martial Artist"), TEXT("Pistol  \u00B7  Chi strikes and evasive movement"), ETBSWeapon::Pistol, 100, 0.02f, 1.079f, Strikes },
		{ TEXT("medic"), TEXT("Medic"), TEXT("SMG and pistol  \u00B7  Heal, regenerate and sedate"), ETBSWeapon::Smg, 100, 0.02f, 1.047f, Medical },
	};

	const FString Shields = TEXT("shield_");
	/** Good until the contract ends. */
	constexpr float Forever = 1e8f;
}

const FTBSClass& UTBSPowers::Describe(ETBSClass Class)
{
	return Table[int32(Class)];
}

ATBSPlayer* UTBSPowers::Hero() const
{
	return CastChecked<ATBSPlayer>(GetOwner());
}

const ATBSCity* UTBSPowers::City() const
{
	return ATBSCity::Get(this);
}

void UTBSPowers::Reset(ETBSClass Class)
{
	for (const TUniquePtr<FTask>& Task : Tasks) if (Task->End) Task->End();
	Spent.Append(MoveTemp(Tasks));
	Tasks.Reset();
	Buffs.Reset();
	Waits.Reset();
	for (ATBSEnemy* Friend : Friends) if (IsValid(Friend)) Friend->Destroy();
	Friends.Reset();
	const FTBSClass& Is = Describe(Class);
	if (Class != Played) Pick = 0;
	Played = Class;
	Powers = Is.Powers;
	Magic = MaxMagic = Is.Mana;
	Regain = Is.Regain;
	Clock = Lock = NoticeEnd = 0;
	Hero()->GetCharacterMovement()->CurrentRootMotion.Clear();
	bWater = false;
	Hero()->GetCapsuleComponent()->SetCollisionResponseToChannel(TBSWater, ECR_Block);
}

// ---------------------------------------------------------------- helpers

void UTBSPowers::Add(float Seconds, TFunction<void(float, float, float)> Update, TFunction<void()> End)
{
	TUniquePtr<FTask> Task = MakeUnique<FTask>();
	Task->Seconds = FMath::Max(Seconds, 0.01f);
	Task->Update = MoveTemp(Update);
	Task->End = MoveTemp(End);
	Tasks.Add(MoveTemp(Task));
}

void UTBSPowers::Repeat(int32 Count, float Every, TFunction<void(int32)> Do)
{
	Add(Count * Every, [Count, Every, Do = MoveTemp(Do), Next = 0](float, float Age, float) mutable
	{
		while (Next < Count && Age >= Next * Every) Do(Next++);
	});
}

void UTBSPowers::Tell(const TCHAR* Why)
{
	Note = Why;
	NoticeEnd = Clock + 1.2f;
}

bool UTBSPowers::Sees(const FVector& From, const FVector& To) const
{
	FCollisionQueryParams Query(TEXT("Power"), false, GetOwner());
	Ignore(Query);
	FHitResult Wall;
	return !GetWorld()->LineTraceSingleByChannel(Wall, From, To, ECC_Visibility, Query);
}

void UTBSPowers::Ignore(FCollisionQueryParams& Query) const
{
	Query.AddIgnoredActor(GetOwner());
	for (const ATBSEnemy* Friend : Friends) Query.AddIgnoredActor(Friend);
	if (const ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>())
		for (const TArray<TObjectPtr<ATBSEnemy>>* List : { &Game->Enemies(), &Game->Fallen() })
			for (const ATBSEnemy* Enemy : *List) Query.AddIgnoredActor(Enemy);
}

FVector UTBSPowers::Ground(const FVector& Place) const
{
	FHitResult Floor;
	FCollisionQueryParams Query(TEXT("Floor"), false);
	Ignore(Query);
	if (GetWorld()->LineTraceSingleByChannel(Floor, Place + FVector(0, 0, 30), Place - FVector(0, 0, 3000), ECC_Visibility, Query) && !Floor.bStartPenetrating)
		return Floor.ImpactPoint + FVector(0, 0, 4);
	return Place;
}

UTBSPowers::FPlace UTBSPowers::Follow(ATBSEnemy* Enemy, const FVector& Otherwise) const
{
	return [Weak = TWeakObjectPtr<ATBSEnemy>(Enemy), Last = Otherwise]() mutable
	{
		if (Weak.IsValid()) Last = Weak->GetActorLocation();
		return Last;
	};
}

void UTBSPowers::Strike(ATBSEnemy* Enemy, float Power)
{
	if (!IsValid(Enemy) || !Enemy->IsAlive() || Enemy->bFriend) return;
	const FVector Along = (Enemy->GetActorLocation() - Hero()->GetActorLocation()).GetSafeNormal();
	Hero()->Hit = 0.12f;
	Enemy->TakeHit(Power * (Enemy->IsFrail() ? 1.35f : 1) / 12, Enemy->GetActorLocation(), Along);
}

void UTBSPowers::Area(const FVector& Where, float Metres, float Power, const FString& Look, TFunction<void(ATBSEnemy*)> Also)
{
	if (!Look.IsEmpty() && City()) City()->Effect(*Look, Where, FRotator::ZeroRotator, FMath::Clamp(Metres / 3, 0.5f, 2.f));
	const ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (!Game) return;
	const TArray<TObjectPtr<ATBSEnemy>> All = Game->Enemies();
	for (ATBSEnemy* Enemy : All)
	{
		if (!IsValid(Enemy) || FVector::Dist(Enemy->GetActorLocation(), Where) > Metres * 100 || !Sees(Where, Enemy->GetActorLocation())) continue;
		if (Also) Also(Enemy);
		if (Power > 0) Strike(Enemy, Power);
	}
}

void UTBSPowers::Bolt(const FVector& From, FPlace To, const FString& Look, TFunction<void(const FVector&)> Land, float Scale)
{
	const FVector First = To();
	const float Seconds = FMath::Max(0.08f, FVector::Dist(From, First) / 3000);
	const FRotator Along = (First - From).Rotation();
	TWeakObjectPtr<UNiagaraComponent> Shown;
	if (City())
	{
		City()->Effect(*(TEXT("muzzle_") + Look), From, Along, 0.5f);
		Shown = City()->Effect(*(TEXT("bolt_") + Look), From, Along, 0.7f * Scale);
	}
	Add(Seconds, [this, From, To = MoveTemp(To), Look, Land = MoveTemp(Land), Shown, Scale](float T, float, float) mutable
	{
		const FVector End = To(), Now = FMath::Lerp(From, End, T);
		if (Shown.IsValid()) Shown->SetWorldLocationAndRotation(Now, (End - From).Rotation());
		if (T < 1) return;
		if (City()) City()->Effect(*(TEXT("hit_") + Look), End, (From - End).Rotation(), 0.8f * Scale);
		Land(End);
	}, [Shown]
	{
		if (Shown.IsValid()) Shown->DestroyComponent();
	});
}

void UTBSPowers::Stay(const FString& Look, float Seconds, const FVector* Where, float Scale)
{
	if (!City()) return;
	// The packs' bubbles would hold a car. Hers fits a person.
	const bool bShield = Look.StartsWith(Shields);
	if (bShield) Scale *= 0.48f;
	TWeakObjectPtr<UNiagaraComponent> Shown = Where ? City()->Leave(*Look, *Where, Scale)
		: City()->Wear(*Look, Hero()->GetCapsuleComponent(), FVector(0, 0, bShield ? 22 : 0), Scale);
	// Some of the packs' effects end by themselves, so start those again.
	Add(Seconds, [Shown](float, float, float) { if (Shown.IsValid() && !Shown->IsActive()) Shown->Activate(true); },
		[Shown]
		{
			if (!Shown.IsValid()) return;
			// Many of them never let go of their last particles, so take the rest away soon after.
			Shown->Deactivate();
			FTimerHandle Ignored;
			Shown->GetWorld()->GetTimerManager().SetTimer(Ignored, [Shown] { if (Shown.IsValid()) Shown->DestroyComponent(); }, 0.5f, false);
		});
}

void UTBSPowers::Dart(const FVector& Way, float Metres, float Seconds)
{
	const TSharedPtr<FRootMotionSource_ConstantForce> Push = MakeShared<FRootMotionSource_ConstantForce>();
	Push->InstanceName = TEXT("Power");
	Push->AccumulateMode = ERootMotionAccumulateMode::Override;
	Push->Priority = 500;
	Push->Force = Way.GetSafeNormal2D() * Metres * 100 / Seconds;
	Push->Duration = Seconds;
	Push->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
	Push->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Push->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	Hero()->GetCharacterMovement()->ApplyRootMotionSource(Push);
}

void UTBSPowers::Begin(ETBSPower Kind, float Seconds, int32 Layers)
{
	Buffs.Add(Kind, { Clock + Seconds, Hero()->GetActorLocation(), Layers });
}

bool UTBSPowers::IsActive(ETBSPower Kind) const
{
	const FBuff* Buff = Buffs.Find(Kind);
	return Buff && Buff->End > Clock;
}

float UTBSPowers::Left(ETBSPower Kind) const
{
	const FBuff* Buff = Buffs.Find(Kind);
	return Buff ? FMath::Max(0.f, Buff->End - Clock) : 0;
}

float UTBSPowers::Wait(int32 Which) const
{
	return FMath::Max(0.f, Waits.FindRef(Which) - Clock);
}

void UTBSPowers::Cycle(int32 Step)
{
	if (Powers.Num()) Pick = (Pick + Step % Powers.Num() + Powers.Num()) % Powers.Num();
}

void UTBSPowers::Summon(const FVector& Where, float Seconds, bool bKnight)
{
	FActorSpawnParameters How;
	How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const ETBSEnemy Kind = bKnight ? ETBSEnemy::Construct : ETBSEnemy::Thug;
	const FVector Spot = Ground(Where) + FVector(0, 0, ATBSEnemy::Describe(Kind).Half * 100 + 3);
	ATBSEnemy* Friend = GetWorld()->SpawnActor<ATBSEnemy>(Spot, FRotator(0, Hero()->GetActorRotation().Yaw, 0), How);
	if (!Friend) return;
	Friend->bFriend = true;
	Friend->Become(Kind, 0);
	Friends.Add(Friend);
	if (City())
	{
		City()->Effect(TEXT("raise"), Spot, FRotator::ZeroRotator, 1);
		City()->Wear(TEXT("friend"), Friend->GetCapsuleComponent(), FVector(0, 0, -Friend->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), 1);
	}
	TWeakObjectPtr<ATBSEnemy> Weak = Friend;
	Add(Seconds, [this, Weak, Next = Clock](float, float, float) mutable
	{
		if (!Weak.IsValid()) return;
		const ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
		ATBSEnemy* Closest = nullptr;
		for (ATBSEnemy* Enemy : Game->Enemies())
			if (Enemy && (!Closest || Enemy->GetDistanceTo(Weak.Get()) < Closest->GetDistanceTo(Weak.Get()))) Closest = Enemy;
		const AActor* Goal = Closest ? static_cast<AActor*>(Closest) : Hero();
		Weak->Serve(Goal->GetActorLocation());
		if (!Closest || Clock < Next || Closest->GetDistanceTo(Weak.Get()) > 600 || !Sees(Weak->GetActorLocation(), Closest->GetActorLocation())) return;
		Next = Clock + 1.1f;
		Weak->Swing();
		TWeakObjectPtr<ATBSEnemy> Prey = Closest;
		Bolt(Weak->GetActorLocation() + FVector(0, 0, 30), Follow(Closest, Closest->GetActorLocation()), TEXT("ghostly"), [this, Prey](const FVector&) { Strike(Prey.Get(), 22); }, 0.7f);
	}, [this, Weak]
	{
		if (!Weak.IsValid()) return;
		if (City()) City()->Effect(TEXT("puff"), Weak->GetActorLocation());
		Weak->Destroy();
	});
}

// ---------------------------------------------------------------- casting

bool UTBSPowers::CastKind(ETBSPower Kind)
{
	const int32 Found = Powers.IndexOfByPredicate([Kind](const FTBSPower& One) { return One.Kind == Kind; });
	return Found != INDEX_NONE && Cast(Found);
}

bool UTBSPowers::Cast(int32 Which)
{
	const int32 Index = Which == INDEX_NONE ? Pick : Which;
	ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (!Powers.IsValidIndex(Index) || Lock > Clock || !Game || !City()) return false;
	const FTBSPower& Is = Powers[Index];
	if (Magic < Is.Cost || Wait(Index) > 0)
	{
		Tell(Magic < Is.Cost ? TEXT("Recovering mana") : TEXT("Cooling down"));
		return false;
	}
	const bool bMage = Played == ETBSClass::Mage, bMedic = Played == ETBSClass::Medic;
	ATBSPlayer& Self = *Hero();
	const FVector Eye = Self.GetActorLocation() + FVector(0, 0, 11), Forward = Self.ViewTurn().Vector(), Flat = FRotator(0, Self.ViewTurn().Yaw, 0).Vector();
	const float Range = Is.Kind == Chi ? (Is.Cost > 0 ? 4 : 1.6f) : Is.Kind == Swarm ? 20 : Is.Kind == Dash ? 9 : 25;
	const auto Straight = [&](const ATBSEnemy* Enemy) { return float((Enemy->GetActorLocation() - Eye).GetSafeNormal() | Forward); };

	TArray<ATBSEnemy*> Near;
	for (ATBSEnemy* Enemy : Game->Enemies())
		if (IsValid(Enemy) && FVector::Dist(Enemy->GetActorLocation(), Eye) <= Range * 100 && Sees(Eye, Enemy->GetActorLocation())) Near.Add(Enemy);
	ATBSEnemy* Target = nullptr;
	for (ATBSEnemy* Enemy : Near)
	{
		if (Is.Kind == Chi) { if (!Target || Enemy->GetDistanceTo(&Self) < Target->GetDistanceTo(&Self)) Target = Enemy; }
		else if (Straight(Enemy) > 0.5f && (!Target || Straight(Enemy) > Straight(Target))) Target = Enemy;
	}
	FVector Point = Target ? Target->GetActorLocation() : Eye + Forward * FMath::Min(Range, 14.f) * 100;
	{
		FCollisionQueryParams Query(TEXT("Point"), false, &Self);
		Ignore(Query);
		FHitResult Wall;
		if (GetWorld()->LineTraceSingleByChannel(Wall, Eye, Point, ECC_Visibility, Query)) Point = Wall.ImpactPoint - Forward * 10;
	}

	TArray<ATBSEnemy*> Dead;
	for (ATBSEnemy* Body : Game->Fallen()) if (IsValid(Body) && FVector::Dist(Body->GetMesh()->Bounds.Origin, Self.GetActorLocation()) < 2200) Dead.Add(Body);
	if ((Is.Kind == Corpse || Is.Kind == Raise) && Dead.IsEmpty())
	{
		Tell(TEXT("No nearby corpses"));
		return false;
	}
	if (Is.Kind == Sedate && (!Target || Target->IsMachine()))
	{
		Tell(Target ? TEXT("Mechanical target immune") : TEXT("Aim at a biological target"));
		return false;
	}

	Magic -= Is.Cost;
	Waits.Add(Index, Clock + Is.Wait);
	Lock = Clock + (bMage ? 0.42f : 0.55f);
	Self.Perform(Is.Clip, Played == ETBSClass::Martial);
	City()->Play(bMage || bMedic ? TEXT("cast") : TEXT("jump"), 0.52f, bMage || bMedic ? 1 : 0.84f);
	if (!bMedic) if (UTBSCrowd* Crowd = UTBSCrowd::Get(this)) Crowd->Alarm(Self.GetActorLocation());

	const FString Look = Is.Look;
	const FVector Hand = Eye + Flat * 54 + FVector(0, 0, 20);
	const TWeakObjectPtr<ATBSEnemy> Prey = Target;
	// Copies for the lambdas: the table lives for ever, but the view of it changes with the class.
	const float Power = Is.Power, Seconds = Is.Seconds, Radius = Is.Radius;
	const FString Name = Is.Name;

	switch (Is.Kind)
	{
	case Heal:
		Self.Heal(Power);
		Stay(Look, 1.2f);
		break;

	case Regen:
		Begin(Regen, Seconds);
		Stay(Look, Seconds);
		Add(Seconds, [this, Power](float, float, float Step) { Hero()->Heal(Power * Step); });
		break;

	case Sedate:
		Bolt(Hand, Follow(Target, Point), Look, [this, Prey, Seconds](const FVector&)
		{
			if (!Prey.IsValid() || !Prey->IsAlive()) return;
			Prey->Sedate(Seconds);
			Repeat(int32(Seconds), 1, [this, Prey](int32) { if (Prey.IsValid() && Prey->IsAlive() && City()) City()->Effect(TEXT("doze"), Prey->GetActorLocation(), FRotator::ZeroRotator, 0.6f); });
		});
		break;

	case Chi:
		// The blow lands a moment into the clip.
		Add(0.2f, [this, Prey, Point, Power, Radius, Look](float T, float, float)
		{
			if (T < 1) return;
			const FVector At = Prey.IsValid() ? Prey->GetActorLocation() : Point;
			const bool bBolt = !Look.Contains(TEXT("_"));
			if (City()) City()->Effect(*(bBolt ? TEXT("hit_") + Look : Look), At, (At - Hero()->GetActorLocation()).Rotation(), FMath::Clamp(0.6f + Radius / 4, 0.6f, 1.4f));
			Strike(Prey.Get(), Power);
			Area(At, FMath::Max(0.4f, Radius), 0, FString(), [this, Prey, Power](ATBSEnemy* Other) { if (Other != Prey) Strike(Other, Power / 2); });
		});
		break;

	case Dash: case Roll: case Flash: case Leap:
	{
		FVector Way = Is.Kind == Roll && Self.GetVelocity().Size2D() > 50 ? Self.GetVelocity().GetSafeNormal2D() : Flat;
		if (Is.Kind == Dash && Target) Way = (Target->GetActorLocation() - Self.GetActorLocation()).GetSafeNormal2D();
		const float Metres = Is.Kind == Roll ? 4.2f : Is.Kind == Dash ? FMath::Min(5.f, Target ? FMath::Max(0.f, FVector::Dist2D(Target->GetActorLocation(), Self.GetActorLocation()) / 100 - 1) : 5) : 10;
		if (Is.Kind == Roll) Begin(Roll, 0.45f);
		if (Is.Kind == Leap) Self.LaunchCharacter(FVector(0, 0, 480), false, true);
		City()->Effect(*Look, Self.GetFeet());
		Dart(Way, Metres, 0.38f);
		Add(0.38f, [this, Look, Power, bDash = Is.Kind == Dash](float T, float, float)
		{
			if (T < 1 || !City()) return;
			City()->Effect(*Look, Hero()->GetFeet());
			if (bDash) Area(Hero()->GetActorLocation(), 2, Power, TEXT("slash_wind"));
		});
		break;
	}

	case Teleport:
	{
		// Of sixteen ways out, the one that ends farthest from everyone.
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(34, 60);
		FCollisionQueryParams Query(TEXT("Step"), false, &Self);
		const FVector From = Self.GetActorLocation() + FVector(0, 0, 32);
		FVector Best = Self.GetActorLocation();
		float Top = -1;
		for (int32 Turn = 0; Turn < 16; ++Turn)
		{
			const FVector To = From + Flat.RotateAngleAxis(Turn * 22.5f, FVector::UpVector) * 1000;
			FHitResult Wall;
			const FVector End = GetWorld()->SweepSingleByChannel(Wall, From, To, FQuat::Identity, ECC_Pawn, Shape, Query) ? Wall.Location : To;
			const FVector Stand = Ground(End) + FVector(0, 0, 89);
			if (FMath::Abs(Stand.Z - Self.GetActorLocation().Z) > 60) continue;
			float Score = 35;
			for (const ATBSEnemy* Enemy : Game->Enemies()) Score = FMath::Min(Score, float(FVector::Dist(Enemy->GetActorLocation(), Stand)) / 100);
			Score += FVector::Dist2D(Stand, From) / 100 * 0.2f;
			if (Score > Top) { Top = Score; Best = Stand; }
		}
		City()->Effect(*Look, Self.GetActorLocation(), FRotator::ZeroRotator, 1.3f);
		Self.TeleportTo(Best, Self.GetActorRotation());
		City()->Effect(*Look, Self.GetActorLocation(), FRotator::ZeroRotator, 1.3f);
		break;
	}

	case ETBSPower::Bolt: case Swarm:
	{
		int32 Count = 1;
		if (Is.Kind == Swarm)
		{
			// Everything left goes into it, one orb for each 20.
			Count += FMath::FloorToInt32(Magic / 20);
			Magic = FMath::Fmod(Magic, 20);
		}
		const float Strong = bMage && Index < 2 ? 1.2f : 1;
		TArray<TWeakObjectPtr<ATBSEnemy>> Others;
		for (ATBSEnemy* Enemy : Near) if (Enemy != Target) Others.Add(Enemy);
		Repeat(Count, 0.07f, [=, this](int32)
		{
			Bolt(Hand, Follow(Prey.Get(), Point), Look, [=, this](const FVector& At)
			{
				if (!Sees(Eye, At)) return;
				Strike(Prey.Get(), Power * Strong);
				if (Name == TEXT("Dark Fire") && Prey.IsValid())
					Repeat(4, 1, [this, Prey, Power](int32)
					{
						if (!Prey.IsValid() || !Prey->IsAlive()) return;
						Strike(Prey.Get(), Power * 0.15f);
						Hero()->Heal(Power * 0.045f);
						if (City() && Prey.IsValid()) City()->Effect(TEXT("hit_ghostly"), Prey->GetActorLocation(), FRotator::ZeroRotator, 0.4f);
					});
				if (Name == TEXT("Frost Shard") && Prey.IsValid()) Prey->Slow(2);
				if (Name == TEXT("Chain Lightning"))
				{
					FVector From = At;
					int32 Jumps = 0;
					for (const TWeakObjectPtr<ATBSEnemy>& Other : Others)
					{
						if (Jumps++ >= 4) break;
						if (!Other.IsValid() || FVector::Dist(From, Other->GetActorLocation()) > 700 || !Sees(From, Other->GetActorLocation())) continue;
						Bolt(From, Follow(Other.Get(), From), Look, [this, Other, Power](const FVector&) { Strike(Other.Get(), Power); });
						From = Other->GetActorLocation();
					}
				}
				else if (Name == TEXT("Bone Spear"))
				{
					// It goes through everyone on the way.
					for (const TWeakObjectPtr<ATBSEnemy>& Other : Others)
						if (Other.IsValid() && FMath::PointDistToSegment(Other->GetActorLocation(), Eye, Point) < 90) Strike(Other.Get(), Power);
				}
				else if (Radius > 0 || Name == TEXT("Fire Bolt"))
				{
					if (Radius > 0 && City()) City()->Effect(TEXT("boom"), At, FRotator::ZeroRotator, 1);
					Area(At, Radius > 0 ? Radius : 1.7f, 0, FString(), [this, Prey, Power](ATBSEnemy* Other) { if (Other != Prey) Strike(Other, Power / 2); });
				}
			});
		});
		break;
	}

	case Apocalypse:
		for (ATBSEnemy* Enemy : Near)
		{
			if (Straight(Enemy) <= 0.65f) continue;
			City()->Effect(*Look, Enemy->GetActorLocation());
			Strike(Enemy, Power);
		}
		if (Near.IsEmpty()) City()->Effect(*Look, Point);
		break;

	case Drain:
		Repeat(6, 0.5f, [this, Prey, Power, Look](int32)
		{
			if (!Prey.IsValid() || !Prey->IsAlive() || !Sees(Hero()->GetActorLocation(), Prey->GetActorLocation())) return;
			Bolt(Prey->GetActorLocation(), [this] { return Hero()->GetActorLocation(); }, Look, [this, Prey, Power](const FVector&)
			{
				Strike(Prey.Get(), Power / 2);
				Hero()->Heal(Power * 0.3f);
			});
		});
		break;

	case Lash: case Nova: case Curse:
		if (Is.Kind == Nova) Self.Heal(-18);
		Area(Is.Kind == Nova ? Eye : Point, Radius, Power, Look, [Kind = Is.Kind, Seconds, Flat](ATBSEnemy* Enemy)
		{
			if (Kind == Curse) Enemy->Weaken(Seconds);
			if (Kind == Lash) Enemy->Shove(Flat, 1.8f);
		});
		break;

	case Knight:
		Summon(Self.GetActorLocation() + Flat * 160, Forever, true);
		break;

	case Raise: case Corpse:
	{
		const int32 Most = Is.Kind == Raise ? 3 : 4;
		for (int32 Body = 0; Body < FMath::Min(Most, Dead.Num()); ++Body)
		{
			const FVector At = Dead[Body]->GetMesh()->Bounds.Origin;
			Game->Take(Dead[Body]);
			if (Is.Kind == Raise) Summon(At, Seconds, false);
			else Area(At + FVector(0, 0, 60), Radius, Power, Look);
		}
		break;
	}

	case Rift: case Cloud: case Meteors: case Pillar:
	{
		const FVector Floor = Ground(Point);
		const int32 Count = Is.Kind == Meteors ? 12 : FMath::RoundToInt32(Seconds * 2);
		if (Is.Kind == Rift)
		{
			const FVector Middle = Floor + FVector(0, 0, 110);
			Stay(Look, Seconds, &Middle, 1.2f);
		}
		if (Is.Kind == Cloud) Stay(Name == TEXT("Blizzard") ? TEXT("frost") : TEXT("plague"), Seconds, &Floor, Radius / 3);
		Repeat(Count, Seconds / Count, [=, this, Kind = Is.Kind](int32 Number)
		{
			if (Kind == Meteors)
			{
				const FVector To = Floor + FVector(FMath::Cos(Number * 2.4f), FMath::Sin(Number * 2.4f), 0) * Number / 3 * 100;
				Bolt(To + FVector(-300, 200, 1200), [To] { return To; }, Look, [this, Power](const FVector& At) { Area(At + FVector(0, 0, 40), 3, Power, TEXT("boom")); }, 1.6f);
				return;
			}
			if (Kind == Pillar && City()) City()->Effect(*Look, Floor, FRotator::ZeroRotator, 1.4f);
			if (Kind == Cloud && City())
				for (int32 Drop = 0; Drop < 2; ++Drop)
				{
					const FVector2D Off = FMath::RandPointInCircle(Radius * 100);
					City()->Effect(*(TEXT("hit_") + Look), Floor + FVector(Off, 30), FRotator(90, 0, 0), 0.7f);
				}
			const FVector Heart = Floor + FVector(0, 0, 90);
			Area(Heart, Radius, Kind == Pillar && Number ? Power / 20 : Power / 2, FString(), [=](ATBSEnemy* Enemy)
			{
				if (Kind == Rift) Enemy->Shove((Heart - Enemy->GetActorLocation()).GetSafeNormal2D(), 0.8f);
				if (Name == TEXT("Blizzard")) Enemy->Slow(1);
			});
		});
		break;
	}

	case Water:
		bWater = true;
		Begin(Water, Seconds);
		Self.GetCapsuleComponent()->SetCollisionResponseToChannel(TBSWater, ECR_Ignore);
		Stay(Look, Seconds);
		break;

	default:
		// Everything else protects her for a while.
		Begin(Is.Kind, Seconds, Name == TEXT("Bone Armor") ? 5 : Name == TEXT("Spectral Bulwark") ? MAX_int32 : 3);
		if (Is.Kind == Rune || Is.Kind == Sanctum)
		{
			const FVector Feet = Self.GetFeet() + FVector(0, 0, 4);
			Stay(Look, Seconds, &Feet, Radius / 2);
		}
		else Stay(Look, Seconds);
	}
	if (Is.Kind != Chi && !Look.StartsWith(Shields)) City()->Effect(TEXT("spark"), Hand, Flat.Rotation(), 0.4f);
	return true;
}

float UTBSPowers::Incoming(float Amount, ATBSEnemy* From, float Health)
{
	if (From && From->IsFrail()) Amount *= 0.65f;
	if (IsActive(Roll) || IsActive(Dispel) || (IsActive(Veil) && FMath::FRand() < 0.75f)) return 0;
	const ATBSPlayer& Self = *Hero();
	if (IsActive(Parry) && From && ((From->GetActorLocation() - Self.GetActorLocation()) | Self.ViewTurn().Vector()) > 0)
	{
		From->Stagger(1.5f);
		return 0;
	}
	if (IsActive(Recharge))
	{
		Magic = FMath::Min(MaxMagic, Magic + Amount);
		return 0;
	}
	if (IsActive(Reflect) || IsActive(Mirror))
	{
		Buffs.Remove(Reflect);
		const TWeakObjectPtr<ATBSEnemy> Back = From;
		Add(0.02f, [this, Back, Amount](float T, float, float) { if (T >= 1) Strike(Back.Get(), Amount); });
		return 0;
	}
	if (IsActive(Ward) && Buffs[Ward].Layers-- > 0) return 0;
	const auto Within = [&](ETBSPower Kind) { return IsActive(Kind) && FVector::Dist2D(Buffs[Kind].Origin, Self.GetActorLocation()) < 400; };
	if (Within(Sanctum)) return 0;
	if (Within(Rune)) Amount *= 0.5f;
	if (IsActive(Skin)) Amount *= Played == ETBSClass::Mage ? 0.6f : 0.9f;
	if (IsActive(Pact) && Amount >= Health)
	{
		Buffs.Remove(Pact);
		return Health - 48;
	}
	return Amount;
}

void UTBSPowers::Shore()
{
	ATBSPlayer& Self = *Hero();
	// Water lies below the street in the map's cities and behind an unseen fence in the seeded ones.
	const bool bOver = Self.GetFeet().Z < -30 || GetWorld()->OverlapAnyTestByObjectType(Self.GetActorLocation(), FQuat::Identity, FCollisionObjectQueryParams(TBSWater), FCollisionShape::MakeCapsule(34, 80));
	if (!bOver && Self.GetCharacterMovement()->IsMovingOnGround()) Dry = Self.GetActorLocation();
	if (!bWater || IsActive(Water)) return;
	bWater = false;
	if (bOver && !Dry.IsZero()) Self.SetActorLocation(Dry, false, nullptr, ETeleportType::TeleportPhysics);
	Self.GetCapsuleComponent()->SetCollisionResponseToChannel(TBSWater, ECR_Block);
}

void UTBSPowers::Advance(float DeltaTime)
{
	Spent.Reset();
	Clock += DeltaTime;
	Magic = FMath::Min(MaxMagic, Magic + DeltaTime * MaxMagic * Regain);
	if (Played == ETBSClass::Martial) Shore();
	// Backwards, because an update may add more at the end.
	for (int32 Index = Tasks.Num() - 1; Index >= 0; --Index)
	{
		FTask* Task = Tasks[Index].Get();
		const float Step = FMath::Min(DeltaTime, Task->Seconds - Task->Age);
		Task->Age += Step;
		const bool bLast = Task->Age >= Task->Seconds - 1e-4f;
		if (Task->Update) Task->Update(bLast ? 1 : Task->Age / Task->Seconds, bLast ? Task->Seconds : Task->Age, Step);
		// A kill can end the contract, which empties the list.
		if (!Tasks.IsValidIndex(Index) || Tasks[Index].Get() != Task) return;
		if (!bLast) continue;
		if (Task->End) Task->End();
		Tasks.RemoveAt(Index);
	}
}
