#include "DebrisRoute.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "DebrisRouteSettings.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInterface.h"
#include "Math/RandomStream.h"

namespace
{
constexpr double FinalDebrisDensity = 0.10;

double SampleRange(FRandomStream& Random, FVector2D Range, double Min, double Max)
{
    return FMath::Lerp(FMath::Clamp(FMath::Min(Range.X, Range.Y), Min, Max),
        FMath::Clamp(FMath::Max(Range.X, Range.Y), Min, Max), double(Random.GetFraction()));
}
}

FDebrisRoute::FProfile FDebrisRoute::ProfileFor(int32 Index) const
{
    FRandomStream Random{ int32(HashCombineFast(uint32(RouteSeed), uint32(Index))) };
    return {
        SampleRange(Random, Settings->CurvatureRange, 0.0, 30.0),
        SampleRange(Random, Settings->CorridorWidthRange, 100.0, 20000.0),
        SampleRange(Random, Settings->DebrisFrequencyRange, 0.0, 120.0)
    };
}

FDebrisRoute::FProfile FDebrisRoute::ProfileAt(double Section) const
{
    const int32 Index = FMath::FloorToInt(Section);
    const FProfile A = ProfileFor(Index);
    const FProfile B = ProfileFor(Index + 1);
    const double Alpha = FMath::SmoothStep(0.0, 1.0, Section - Index);
    return { FMath::Lerp(A.Curvature, B.Curvature, Alpha),
        FMath::Lerp(A.Width, B.Width, Alpha), FMath::Lerp(A.Frequency, B.Frequency, Alpha) };
}

double FDebrisRoute::ProgressionAt(double Distance) const
{
    const double Start = FMath::Max(0.0, double(Settings->ProgressionStart));
    const double Length = FMath::Max(1000.0, double(Settings->ProgressionLength));
    return FMath::SmoothStep(0.0, 1.0, (Distance - Start) / Length);
}

double FDebrisRoute::EffectiveSupportDistance(double Distance) const
{
    const double Start = FMath::Max(0.0, double(Settings->ProgressionStart));
    const double Length = FMath::Max(1000.0, double(Settings->ProgressionLength));
    const double SinceStart = FMath::Max(0.0, Distance - Start);
    const double T = FMath::Min(SinceStart / Length, 1.0);
    // Integral of smoothstep, followed by a constant final density.
    const double IntegratedProgression = Length * T * T * T * (1.0 - 0.5 * T)
        + FMath::Max(0.0, SinceStart - Length);
    return Distance - (1.0 - FinalDebrisDensity) * IntegratedProgression;
}

FDebrisRoute::FRoutePose FDebrisRoute::FRouteSegment::PoseAt(double Distance, double Length) const
{
    const FVector Forward = Start.Rotation.GetForwardVector();
    if (TurnRadians <= UE_SMALL_NUMBER)
    {
        return { Start.Location + Forward * Distance, Start.Rotation };
    }

    const double Radius = Length / TurnRadians;
    const double Angle = Distance / Radius;
    const FVector Offset = Radius * (Forward * FMath::Sin(Angle) + BendDirection * (1.0 - FMath::Cos(Angle)));
    const FVector Axis = FVector::CrossProduct(Forward, BendDirection).GetSafeNormal();
    return { Start.Location + Offset, (FQuat(Axis, Angle) * Start.Rotation).GetNormalized() };
}

double FDebrisRoute::FRouteSegment::ClosestDistance(const FVector& Position, double Length) const
{
    const FVector Relative = Position - Start.Location;
    const double Along = FVector::DotProduct(Relative, Start.Rotation.GetForwardVector());
    if (TurnRadians <= UE_SMALL_NUMBER)
    {
        return FMath::Clamp(Along, 0.0, Length);
    }

    const double Radius = Length / TurnRadians;
    const double Side = FVector::DotProduct(Relative, BendDirection);
    const double Angle = FMath::Atan2(Along, Radius - Side);
    if (Angle >= 0.0 && Angle <= TurnRadians)
    {
        return Angle * Radius;
    }

    const FVector End = PoseAt(Length, Length).Location;
    return FVector::DistSquared(Position, Start.Location) <= FVector::DistSquared(Position, End) ? 0.0 : Length;
}

void FDebrisRoute::ExtendRoute(int32 LastIndex)
{
    while (Route.Num() <= LastIndex)
    {
        const int32 Index = Route.Num();
        const FRoutePose Start = Index == 0 ? StartPose : Route.Last().PoseAt(SegmentLength, SegmentLength);
        FRandomStream Random{ int32(HashCombineFast(uint32(RouteSeed) ^ 0x25b1u, uint32(Index))) };
        const double Azimuth = Random.GetFraction() * UE_TWO_PI;
        const FVector LocalBend(0.0, FMath::Cos(Azimuth), FMath::Sin(Azimuth));
        Route.Add({ Start, Start.Rotation.RotateVector(LocalBend), FMath::DegreesToRadians(ProfileFor(Index).Curvature) });
    }
}

FDebrisRoute::FRoutePose FDebrisRoute::PoseAt(double Distance) const
{
    const int32 Index = FMath::Clamp(FMath::FloorToInt(Distance / SegmentLength), 0, Route.Num() - 1);
    const double LocalDistance = FMath::Clamp(Distance - Index * SegmentLength, 0.0, SegmentLength);
    return Route[Index].PoseAt(LocalDistance, SegmentLength);
}

void FDebrisRoute::UpdateProgress(const FVector& Position)
{
    // Search around the previous position so two close bends do not cause a route jump.
    const int32 Current = FMath::FloorToInt(Progress / SegmentLength);
    double BestDistanceSquared = TNumericLimits<double>::Max();
    for (int32 Index = FMath::Max(0, Current - 1); Index <= FMath::Min(Route.Num() - 1, Current + 1); ++Index)
    {
        const FRouteSegment& Segment = Route[Index];
        const double LocalDistance = Segment.ClosestDistance(Position, SegmentLength);
        const double DistanceSquared = FVector::DistSquared(Position, Segment.PoseAt(LocalDistance, SegmentLength).Location);
        if (DistanceSquared < BestDistanceSquared)
        {
            BestDistanceSquared = DistanceSquared;
            Progress = Index * SegmentLength + LocalDistance;
        }
    }
}

bool FDebrisRoute::CreateSection(UWorld& World, int32 Index, UStaticMesh& Cube, UMaterialInterface* Material)
{
    const double Length = SegmentLength;
    const double Start = Index * Length;
    const FVector SectionOrigin = Route[Index].Start.Location;
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags |= RF_Transient;
    AActor* Actor = World.SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
    if (!Actor)
    {
        return false;
    }

    auto* Instances = NewObject<UInstancedStaticMeshComponent>(Actor, TEXT("Plates"));
    Actor->SetRootComponent(Instances);
    Actor->AddInstanceComponent(Instances);
    Instances->SetMobility(EComponentMobility::Movable);
    Instances->SetStaticMesh(&Cube);
    if (Material)
    {
        Instances->SetMaterial(0, Material);
    }
    Instances->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Instances->SetCollisionObjectType(ECC_WorldDynamic);
    Instances->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Instances->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Instances->SetGenerateOverlapEvents(false);
    Instances->SetCanEverAffectNavigation(false);
    Instances->SetCastShadow(false);
    Instances->SetWorldLocation(SectionOrigin);
    Instances->RegisterComponent();

    FRandomStream Random{ int32(HashCombineFast(uint32(RouteSeed) ^ 0x4255u, uint32(Index))) };
    TArray<FTransform> Plates;
    const auto AddPlate = [&](const FVector& WorldPosition, bool bSupport)
    {
        const double SizeX = bSupport ? Random.FRandRange(120.f, 220.f) : Random.FRandRange(65.f, 420.f);
        const double SizeY = bSupport ? Random.FRandRange(110.f, 190.f) : Random.FRandRange(45.f, 260.f);
        const FQuat Rotation = FRotator(Random.FRandRange(-180.f, 180.f), Random.FRandRange(-180.f, 180.f),
                Random.FRandRange(-180.f, 180.f)).Quaternion();
        Plates.Emplace(Rotation, WorldPosition - SectionOrigin, FVector(SizeX / 100.0, SizeY / 100.0, 0.055));
    };

    const double Spacing = FMath::Clamp(double(Settings->SupportSpacing), 200.0, 1200.0);
    const double FirstSupport = 150.0;
    const double End = Start + Length;
    const double EffectiveStart = EffectiveSupportDistance(Start);
    const double EffectiveEnd = EffectiveSupportDistance(End);
    const int64 First = FMath::Max<int64>(0, FMath::CeilToInt64((EffectiveStart - FirstSupport) / Spacing));
    const double FinalWidth = FMath::Clamp(double(Settings->FinalCorridorWidthMultiplier), 1.0, 5.0);
    for (double Target = FirstSupport + First * Spacing; Target < EffectiveEnd; Target += Spacing)
    {
        double Distance = Target;
        if (Target > FMath::Max(0.0, double(Settings->ProgressionStart)))
        {
            double Low = Start;
            double High = End;
            for (int32 Iteration = 0; Iteration < 18; ++Iteration)
            {
                const double Middle = (Low + High) * 0.5;
                if (EffectiveSupportDistance(Middle) < Target) { Low = Middle; }
                else { High = Middle; }
            }
            Distance = (Low + High) * 0.5;
        }

        const FRoutePose Pose = PoseAt(Distance);
        const FVector Right = Pose.Rotation.GetRightVector();
        const FVector Up = Pose.Rotation.GetUpVector();
        if (Target == FirstSupport)
        {
            Plates.Emplace(FRotationMatrix::MakeFromZX(Pose.Rotation.GetForwardVector(), Right).ToQuat(),
                Pose.Location + Right * 61.0 - SectionOrigin, FVector(1.3, 1.3, 0.055));
        }
        else
        {
            const double Spread = FMath::Lerp(1.0, FinalWidth, ProgressionAt(Distance));
            AddPlate(Pose.Location + Spread * (Right * Random.FRandRange(-180.f, 180.f)
                + Up * Random.FRandRange(-150.f, 150.f)), true);
        }
    }

    // Stratify candidate positions, then accept according to the local density.
    const int32 Samples = FMath::CeilToInt(120.0 * Length / 10000.0);
    for (int32 Slot = 0; Slot < Samples; ++Slot)
    {
        const double Distance = Start + Length * (Slot + Random.GetFraction()) / Samples;
        const FProfile Profile = ProfileAt(Distance / Length);
        const double Progression = ProgressionAt(Distance);
        const double Density = FMath::Lerp(1.0, FinalDebrisDensity, Progression);
        if (Distance < 300.0 || Random.GetFraction() >= Profile.Frequency * Density * Length / (10000.0 * Samples))
        {
            continue;
        }
        const double Angle = Random.GetFraction() * UE_TWO_PI;
        const double Width = Profile.Width * FMath::Lerp(1.0, FinalWidth, Progression);
        const double Radius = FMath::Sqrt(Random.GetFraction()) * Width * 0.5;
        const FRoutePose Pose = PoseAt(Distance);
        const FVector CrossSectionOffset(0.0, Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle));
        AddPlate(Pose.Location + Pose.Rotation.RotateVector(CrossSectionOffset), false);
    }

    Instances->AddInstances(Plates, false, false, false);
    Sections.Add(Index, { Instances, false });
    return true;
}

void FDebrisRoute::RefreshSection(FSection& Section, const FVector& PlayerLocation, bool bHeld) const
{
    if (UInstancedStaticMeshComponent* Mesh = Section.Mesh.Get())
    {
        const double Radius = FMath::Clamp(double(Settings->CollisionDistance), 2000.0, 100000.0);
        const double Threshold = Radius + (Section.bCollisionEnabled ? 2000.0 : 0.0);
        const bool bEnable = bHeld || Mesh->Bounds.GetBox().ComputeSquaredDistanceToPoint(PlayerLocation) <= FMath::Square(Threshold);
        if (bEnable != Section.bCollisionEnabled)
        {
            Mesh->SetCollisionEnabled(bEnable ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
            if (bEnable && !Mesh->IsPhysicsStateCreated())
            {
                Mesh->RecreatePhysicsState();
            }
            Section.bCollisionEnabled = bEnable;
        }
    }
}

void FDebrisRoute::Update(APawn& Pawn, const UPrimitiveComponent* LeftGrip, const UPrimitiveComponent* RightGrip)
{
    if (!bInitialized)
    {
        Settings = GetDefault<UDebrisRouteSettings>();
        RouteSeed = Settings->Seed;
        if (const TCHAR* SeedOption = Pawn.GetWorld()->URL.GetOption(TEXT("DebrisSeed="), nullptr))
        {
            LexTryParseString(RouteSeed, SeedOption);
        }
        CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        MetalMaterial = Cast<UMaterialInterface>(Settings->PlateMaterial.TryLoad());
        StartPose = { Pawn.GetPawnViewLocation(), Pawn.GetActorQuat() };
        SegmentLength = FMath::Clamp(double(Settings->SectionLength), 1000.0, 20000.0);
        ExtendRoute(1);
        bInitialized = true;
    }
    for (int32 Budget = 6; Budget > 0 && !RetiredActors.IsEmpty(); --Budget)
    {
        if (AActor* Actor = RetiredActors.Pop(EAllowShrinking::No).Get())
        {
            Actor->Destroy();
        }
    }

    UStaticMesh* Cube = CubeMesh.Get();
    if (!Cube)
    {
        return;
    }

    const FVector Position = Pawn.GetActorLocation();
    const double Length = SegmentLength;
    UpdateProgress(Position);
    const double Ahead = FMath::Clamp(double(Settings->DistanceAhead), 10000.0, 1000000.0);
    const double Behind = FMath::Clamp(double(Settings->DistanceBehind), 10000.0, 1000000.0);
    const int32 First = FMath::Max(0, FMath::FloorToInt((Progress - Behind) / Length));
    const int32 Last = FMath::FloorToInt((Progress + Ahead) / Length);
    const int32 Current = FMath::FloorToInt(Progress / Length);
    ExtendRoute(Last);

    for (auto It = Sections.CreateIterator(); It; ++It)
    {
        UInstancedStaticMeshComponent* Mesh = It.Value().Mesh.Get();
        if (!Mesh)
        {
            It.RemoveCurrent();
            continue;
        }

        const bool bHeld = Mesh == LeftGrip || Mesh == RightGrip;
        const bool bOutside = It.Key() < First || It.Key() > Last;
        const double RetainDistance = (It.Key() < First ? Behind : Ahead) + Length;
        if (!bHeld && bOutside && Mesh->Bounds.GetBox().ComputeSquaredDistanceToPoint(Position) > FMath::Square(RetainDistance))
        {
            Mesh->GetOwner()->Destroy();
            It.RemoveCurrent();
        }
        else
        {
            RefreshSection(It.Value(), Position, bHeld);
        }
    }

    int32 Budget = FMath::Clamp(Settings->SectionsPerFrame, 1, 8);
    const auto Fill = [&](int32 Index)
    {
        if (Budget > 0 && Index >= First && Index <= Last && !Sections.Contains(Index)
            && CreateSection(*Pawn.GetWorld(), Index, *Cube, MetalMaterial.Get()))
        {
            RefreshSection(Sections.FindChecked(Index), Position, false);
            --Budget;
        }
    };
    for (int32 Offset = 0; Budget > 0 && (Current + Offset <= Last || Current - Offset >= First); ++Offset)
    {
        Fill(Current + Offset);
        if (Offset != 0)
        {
            Fill(Current - Offset);
        }
    }
}

void FDebrisRoute::Restart(APawn& Pawn, int32 NewSeed)
{
    for (auto& Entry : Sections)
    {
        if (UInstancedStaticMeshComponent* Mesh = Entry.Value.Mesh.Get())
        {
            Mesh->SetVisibility(false);
            if (Entry.Value.bCollisionEnabled)
            {
                Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            }
            RetiredActors.Add(Mesh->GetOwner());
        }
    }
    Sections.Reset();
    Route.Reset();
    RouteSeed = NewSeed;
    StartPose = { Pawn.GetPawnViewLocation(), Pawn.GetActorQuat() };
    Progress = 0.0;
    ExtendRoute(1);
}
