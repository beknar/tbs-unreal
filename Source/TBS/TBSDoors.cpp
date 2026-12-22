#include "TBSDoors.h"

#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "TBSBuilding.h"
#include "TBSCity.h"
#include "TBSInteriors.h"

ATBSDoor::ATBSDoor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Left = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Left"));
	Right = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Right"));
	for (UStaticMeshComponent* Side : { Left.Get(), Right.Get() })
	{
		Side->SetupAttachment(RootComponent);
		Side->SetMobility(EComponentMobility::Movable);
		Side->SetCanEverAffectNavigation(false);
	}
}

void ATBSDoor::BeginPlay()
{
	Super::BeginPlay();
	Left->SetStaticMesh(Leaf);
	Right->SetStaticMesh(Leaf);
	const FVector Size = Leaf ? Leaf->GetBoundingBox().GetSize() : FVector::OneVector;
	const FVector Fit(1, LeafWidth / FMath::Max(1.0, Size.Y), LeafHeight / FMath::Max(1.f, ModelHeight));
	Left->SetRelativeScale3D(Fit);
	Right->SetRelativeScale3D(Fit);
	if (bStreet && !Title.IsEmpty())
	{
		Sign = NewObject<UTextRenderComponent>(this);
		Sign->SetupAttachment(RootComponent);
		Sign->SetRelativeLocation(FVector(96, 0, LeafHeight + 16));
		Sign->SetText(FText::FromString(Title.ToUpper()));
		Sign->SetHorizontalAlignment(EHTA_Center);
		Sign->SetVerticalAlignment(EVRTA_TextBottom);
		Sign->SetWorldSize(FMath::Clamp(620.f / FMath::Max(8, Title.Len()), 17.f, 34.f));
		Sign->SetTextRenderColor(FColor(255, 246, 224));
		Sign->SetCastShadow(false);
		Sign->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Sign->RegisterComponent();
	}
	Slide();
}

void ATBSDoor::Slide()
{
	const float Apart = LeafWidth * (0.5f + 0.97f * FMath::SmoothStep(0.f, 1.f, Amount));
	Left->SetRelativeLocation(FVector(0, -Apart, 0));
	Right->SetRelativeLocation(FVector(0, Apart, 0));
	// The leaves stop blocking once there is room to walk through.
	const ECollisionEnabled::Type Blocks = Amount > 0.88f ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics;
	Left->SetCollisionEnabled(Blocks);
	Right->SetCollisionEnabled(Blocks);
}

void ATBSDoor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const float Goal = bOpen ? 1 : 0;
	if (Amount == Goal) return;
	Amount = FMath::Clamp(Amount + (bOpen ? DeltaTime : -DeltaTime) * Speed, 0.f, 1.f);
	Slide();
}

void ATBSDoor::Reset()
{
	bOpen = false;
	Amount = 0;
	Slide();
}

ATBSLift::ATBSLift()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ATBSLift::BeginPlay()
{
	Super::BeginPlay();
	// The cabin carries people, so they must move after it.
	if (CabinDoor && Cabin) CabinDoor->AttachToActor(Cabin, FAttachmentTransformRules::KeepWorldTransform);
	if (OfficeDoor && Office) OfficeDoor->AttachToActor(Office, FAttachmentTransformRules::KeepWorldTransform);
	Reset();
}

void ATBSLift::Reset()
{
	bRiding = bWaiting = bEmpty = false;
	Current = Next = Floors.IsValidIndex(Start) ? Start : 0;
	Place(Floors.Num() ? Floors[Current] : 0);
	Show(Current);
	for (ATBSDoor* Door : { CabinDoor.Get(), LobbyDoor.Get(), OfficeDoor.Get(), LandingDoor.Get() }) if (Door) Door->Reset();
}

void ATBSLift::Place(float Height)
{
	if (!Cabin) return;
	FVector Spot = Cabin->GetActorLocation();
	Spot.Z = Height;
	Cabin->SetActorLocation(Spot);
}

void ATBSLift::Show(int32 Target)
{
	for (int32 Index = 0; Index < Fronts.Num(); ++Index)
		if (Fronts[Index]) Fronts[Index]->SetActorHiddenInGame(Index + 1 == Target);
	if (LandingDoor && Floors.IsValidIndex(Target))
	{
		FVector Spot = LandingDoor->GetActorLocation();
		Spot.Z = Floors[Target];
		LandingDoor->SetActorLocation(Spot);
	}
	if (!Office) return;
	Office->SetPresent(Target > 0);
	if (OfficeDoor)
	{
		OfficeDoor->SetActorHiddenInGame(!Target);
		OfficeDoor->SetActorEnableCollision(Target > 0);
	}
	if (Target > 0)
	{
		FVector Spot = Office->GetActorLocation();
		Spot.Z = Floors[Target];
		Office->SetActorLocation(Spot);
	}
}

bool ATBSLift::Holds(const FVector& Place) const
{
	if (!Cabin) return false;
	const FVector Inside = Cabin->GetActorTransform().InverseTransformPosition(Place);
	return FMath::Abs(Inside.X) < 123 && FMath::Abs(Inside.Y) < 118 && Inside.Z > -60 && Inside.Z < 260;
}

bool ATBSLift::Waits(const FVector& Place) const
{
	if (!Cabin) return false;
	const FVector Inside = Cabin->GetActorTransform().InverseTransformPosition(Place);
	const float Up = LandingDoor ? Place.Z - Floors[FloorAt(Place)] : Inside.Z;
	return Inside.X >= 123 && Inside.X < 380 && FMath::Abs(Inside.Y) < 200 && Up > -60 && Up < 260;
}

int32 ATBSLift::FloorAt(const FVector& Place) const
{
	int32 Best = 0;
	for (int32 Floor = 0; Floor < Floors.Num(); ++Floor) if (Place.Z > Floors[Floor] - 60) Best = Floor;
	return Best;
}

void ATBSLift::Call(int32 Target)
{
	if (bRiding || bWaiting || !Floors.IsValidIndex(Target)) return;
	bEmpty = Target != Current;
	Go(Target);
}

void ATBSLift::Close(int32 AtFloor)
{
	if (bRiding || bWaiting || !LandingDoor || !Floors.IsValidIndex(AtFloor)) return;
	if (CabinDoor) CabinDoor->SetOpen(false);
	LandingDoor->Reset();
	Show(AtFloor);
}

void ATBSLift::OpenDoors()
{
	if (bRiding || bWaiting) return;
	if (CabinDoor) CabinDoor->SetOpen(true);
	if (Landing()) Landing()->SetOpen(true);
}

void ATBSLift::Go(int32 Target)
{
	if (bRiding || bWaiting || !Floors.IsValidIndex(Target)) return;
	if (Target == Current)
	{
		OpenDoors();
		return;
	}
	Next = Target;
	bWaiting = true;
	if (CabinDoor) CabinDoor->SetOpen(false);
	if (Landing()) Landing()->SetOpen(false);
}

void ATBSLift::Jump(int32 Target)
{
	if (!Floors.IsValidIndex(Target)) return;
	bRiding = bWaiting = false;
	Current = Next = Target;
	Place(Floors[Target]);
	Show(Target);
	OpenDoors();
}

void ATBSLift::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (bWaiting && DoorProgress() <= 0)
	{
		bWaiting = false;
		bRiding = true;
		Clock = 0;
		From = Floors[Current];
		Length = 1.25f + FMath::Abs(Floors[Next] - From) / 900;
		Current = Next;
		Show(Next);
		if (UTBSInteriors* Rooms = Site == INDEX_NONE ? nullptr : UTBSInteriors::Get(this)) if (!bEmpty) Rooms->Ride(Site, Next, true);
	}
	if (!bRiding) return;
	Clock += DeltaTime;
	const float Done = FMath::Clamp(Clock / Length, 0.f, 1.f);
	Place(FMath::Lerp(From, Floors[Next], FMath::SmoothStep(0.f, 1.f, Done)));
	if (Done < 1) return;
	bRiding = false;
	if (UTBSInteriors* Rooms = Site == INDEX_NONE ? nullptr : UTBSInteriors::Get(this)) if (!bEmpty) Rooms->Ride(Site, Current, false);
	bEmpty = false;
	if (const ATBSCity* City = ATBSCity::Get(this)) City->PlayAt(TEXT("chime"), Cabin->GetActorLocation(), 0.6f);
	OpenDoors();
}

#if WITH_EDITOR
void ATBSDoor::GetStreamingBounds(FBox& Runtime, FBox& Editor) const
{
	Super::GetStreamingBounds(Runtime, Editor);
	if (StreamBox.IsValid) Runtime = Editor = StreamBox;
}

void ATBSLift::GetStreamingBounds(FBox& Runtime, FBox& Editor) const
{
	Super::GetStreamingBounds(Runtime, Editor);
	if (StreamBox.IsValid) Runtime = Editor = StreamBox;
}
#endif
