#include "SpaceGripSubsystem.h"
#include "GripIndicator.h"

#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SphereComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, SpaceGrip)

namespace
{
constexpr double Reach = 200.0;
constexpr double EdgeProbeOffset = 8.0;
constexpr double EdgeNormalThreshold = 0.70710678;
constexpr double ClimbSpeed = 150.0;
constexpr double PushOffSpeed = 300.0;

#if !UE_BUILD_SHIPPING
FAutoConsoleCommandWithWorld RestartRunCommand(
    TEXT("SpaceGrip.Restart"),
    TEXT("Restart the run with a new debris seed."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (World)
        {
            if (USpaceGripSubsystem* Grip = World->GetSubsystem<USpaceGripSubsystem>())
            {
                Grip->RequestRestart();
            }
        }
    }));
#endif

bool IsSpacePlayer(const APawn* Pawn)
{
    for (const UClass* Class = Pawn ? Pawn->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
    {
        if (Class->GetFName() == FName(TEXT("BP_Player_C")))
        {
            return true;
        }
    }
    return false;
}
}

bool USpaceGripSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId USpaceGripSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(USpaceGripSubsystem, STATGROUP_Tickables);
}

FVector USpaceGripSubsystem::FGrip::WorldPoint() const
{
    return Component->GetComponentTransform().TransformPosition(LocalPoint);
}

USpaceGripSubsystem::FGrip USpaceGripSubsystem::FindEdge(APawn& Pawn, const UCameraComponent& Camera) const
{
    const FVector Origin = Camera.GetComponentLocation();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SpaceGrip), true, &Pawn);
    FHitResult Center;
    if (!GetWorld()->LineTraceSingleByChannel(Center, Origin, Origin + Camera.GetForwardVector() * Reach, ECC_Visibility, Query)
        || !IsValid(Center.GetComponent()))
    {
        return {};
    }

    const FVector Right = Camera.GetRightVector() * EdgeProbeOffset;
    const FVector Up = Camera.GetUpVector() * EdgeProbeOffset;
    for (const FVector& Offset : { Right, -Right, Up, -Up })
    {
        const FVector Direction = (Center.ImpactPoint + Offset - Origin).GetSafeNormal();
        FHitResult Probe;
        const bool bHit = GetWorld()->LineTraceSingleByChannel(Probe, Origin, Origin + Direction * (Reach + EdgeProbeOffset), ECC_Visibility, Query);
        if (!bHit || Probe.GetComponent() != Center.GetComponent()
            || (Cast<UInstancedStaticMeshComponent>(Center.GetComponent()) && Probe.Item != Center.Item)
            || FVector::DotProduct(Center.ImpactNormal, Probe.ImpactNormal) < EdgeNormalThreshold)
        {
            UPrimitiveComponent* Component = Center.GetComponent();
            return { Component, Component->GetComponentTransform().InverseTransformPosition(Center.ImpactPoint) };
        }
    }
    return {};
}

void USpaceGripSubsystem::Tick(float DeltaTime)
{
    APlayerController* Controller = GetWorld()->GetFirstPlayerController();
    APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
    UCameraComponent* Camera = IsSpacePlayer(Pawn) ? Pawn->FindComponentByClass<UCameraComponent>() : nullptr;
    if (!Camera || !Controller->IsLocalController())
    {
        LeftGrip = {};
        RightGrip = {};
        ActivePawn.Reset();
        if (HudWidget)
        {
            HudWidget->SetVisibility(EVisibility::Collapsed);
        }
        return;
    }

    USphereComponent* PlayerSphere = Pawn->FindComponentByClass<USphereComponent>();
    if (ActivePawn.Get() != Pawn)
    {
        ActivePawn = Pawn;
        SpawnTransform = Pawn->GetActorTransform();
        if (PlayerSphere)
        {
            PlayerSphere->SetCollisionProfileName(TEXT("Pawn"));
            PlayerSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
            PlayerSphere->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
        }
        Velocity = FVector::ZeroVector;
        bLeftRequiresRelease = bRightRequiresRelease = bSpaceDown = false;
    }

    DebrisRoute.Update(*Pawn, LeftGrip.Component.Get(), RightGrip.Component.Get());
    if (bRestartRequested || Controller->WasInputKeyJustPressed(EKeys::R))
    {
        bRestartRequested = false;
        int32 NewSeed = FMath::RandRange(1, MAX_int32 - 1);
        if (NewSeed == DebrisRoute.GetSeed())
        {
            ++NewSeed;
        }

        LeftGrip = {};
        RightGrip = {};
        Velocity = FVector::ZeroVector;
        ElapsedSeconds = 0.0;
        bLeftRequiresRelease = Controller->IsInputKeyDown(EKeys::LeftMouseButton);
        bRightRequiresRelease = Controller->IsInputKeyDown(EKeys::RightMouseButton);
        bSpaceDown = Controller->IsInputKeyDown(EKeys::SpaceBar);
        Pawn->SetActorTransform(SpawnTransform, false, nullptr, ETeleportType::TeleportPhysics);
        Controller->SetControlRotation(SpawnTransform.Rotator());
        DebrisRoute.Restart(*Pawn, NewSeed);
        DebrisRoute.Update(*Pawn, nullptr, nullptr);
        UpdateHud(*Controller, false);
        UE_LOG(LogTemp, Log, TEXT("SpaceGrip: run restarted with debris seed %d"), NewSeed);
        return;
    }

    ElapsedSeconds += DeltaTime;

    const bool bLeft = Controller->IsInputKeyDown(EKeys::LeftMouseButton);
    const bool bRight = Controller->IsInputKeyDown(EKeys::RightMouseButton);
    const bool bSpace = Controller->IsInputKeyDown(EKeys::SpaceBar);
    const FVector CameraOrigin = Camera->GetComponentLocation();
    const auto ReleaseUnreachableGrip = [&](FGrip& Grip)
    {
        if (Grip.IsHeld() && FVector::DistSquared(CameraOrigin, Grip.WorldPoint()) > FMath::Square(Reach + 0.5))
        {
            Grip = {};
        }
    };
    ReleaseUnreachableGrip(LeftGrip);
    ReleaseUnreachableGrip(RightGrip);

    const FGrip Candidate = FindEdge(*Pawn, *Camera);
    const auto UpdateGrip = [&Candidate](FGrip& Grip, bool bButtonDown, bool& bRequiresRelease)
    {
        if (!bButtonDown)
        {
            Grip = {};
            bRequiresRelease = false;
        }
        else if (!bRequiresRelease && !Grip.IsHeld() && Candidate.IsHeld())
        {
            Grip = Candidate;
        }
    };
    UpdateGrip(LeftGrip, bLeft, bLeftRequiresRelease);
    UpdateGrip(RightGrip, bRight, bRightRequiresRelease);

    if (bSpace && !bSpaceDown && (LeftGrip.IsHeld() || RightGrip.IsHeld()))
    {
        LeftGrip = {};
        RightGrip = {};
        bLeftRequiresRelease = bLeft;
        bRightRequiresRelease = bRight;
        Velocity = Camera->GetForwardVector() * PushOffSpeed;
    }

    bSpaceDown = bSpace;

    FVector Delta = Velocity * DeltaTime;
    if (LeftGrip.IsHeld() || RightGrip.IsHeld())
    {
        Velocity = FVector::ZeroVector;
        const int32 Forward = int32(Controller->IsInputKeyDown(EKeys::W)) - int32(Controller->IsInputKeyDown(EKeys::S));
        const int32 Right = int32(Controller->IsInputKeyDown(EKeys::D)) - int32(Controller->IsInputKeyDown(EKeys::A));
        const FVector Input = (Camera->GetForwardVector() * Forward + Camera->GetRightVector() * Right).GetClampedToMaxSize(1.0);
        const FVector Origin = Camera->GetComponentLocation();
        const auto WithinReach = [&](const FVector& Offset)
        {
            return (!LeftGrip.IsHeld() || FVector::DistSquared(Origin + Offset, LeftGrip.WorldPoint()) <= FMath::Square(Reach))
                && (!RightGrip.IsHeld() || FVector::DistSquared(Origin + Offset, RightGrip.WorldPoint()) <= FMath::Square(Reach));
        };
        Delta = Input * ClimbSpeed * DeltaTime;
        if (!WithinReach(Delta))
        {
            double Low = 0.0;
            double High = 1.0;
            for (int32 Iteration = 0; Iteration < 12; ++Iteration)
            {
                const double Middle = (Low + High) * 0.5;
                if (WithinReach(Delta * Middle)) { Low = Middle; }
                else { High = Middle; }
            }
            Delta *= Low;
        }
    }

    const auto MoveWithCollision = [&](const FVector& Offset, FHitResult& Hit)
    {
        if (!PlayerSphere || PlayerSphere == Pawn->GetRootComponent())
        {
            Pawn->AddActorWorldOffset(Offset, true, &Hit);
            return;
        }

        const FVector Start = PlayerSphere->GetComponentLocation();
        FCollisionQueryParams Query(SCENE_QUERY_STAT(SpaceGripMovement), false, Pawn);
        GetWorld()->SweepSingleByChannel(Hit, Start, Start + Offset, FQuat::Identity,
            PlayerSphere->GetCollisionObjectType(), FCollisionShape::MakeSphere(PlayerSphere->GetScaledSphereRadius()),
            Query, FCollisionResponseParams(PlayerSphere->GetCollisionResponseToChannels()));
        // Leave a small separation so the next sweep can slide along the surface.
        const double Travel = Hit.bBlockingHit ? FMath::Max(0.0, Hit.Time - 0.1 / Offset.Size()) : 1.0;
        Pawn->AddActorWorldOffset(Offset * Travel);
    };

    if (!Delta.IsNearlyZero())
    {
        FHitResult Hit;
        MoveWithCollision(Delta, Hit);
        if (Hit.bBlockingHit)
        {
            const double IntoSurface = FVector::DotProduct(Velocity, Hit.Normal);
            if (IntoSurface < 0.0)
            {
                Velocity -= IntoSurface * Hit.Normal;
            }
            if (!Velocity.IsNearlyZero())
            {
                FHitResult SlideHit;
                const FVector Slide = Velocity * DeltaTime * (1.0 - Hit.Time);
                if (!Slide.IsNearlyZero())
                {
                    MoveWithCollision(Slide, SlideHit);
                }
                if (SlideHit.bBlockingHit)
                {
                    Velocity -= FMath::Min(0.0, FVector::DotProduct(Velocity, SlideHit.Normal)) * SlideHit.Normal;
                }
            }
        }
    }

    UpdateHud(*Controller, Candidate.IsHeld());
}

void USpaceGripSubsystem::UpdateHud(APlayerController& Controller, bool bEdgeAvailable)
{
    if (!HudWidget)
    {
        UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
        if (!Viewport || !Controller.GetLocalPlayer()) { return; }

        const FSlateFontInfo StatFont = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13);
        const FLinearColor StatColor(0.75f, 0.75f, 0.75f, 0.65f);
        SAssignNew(HudWidget, SConstraintCanvas)
        + SConstraintCanvas::Slot()
        .Anchors(FAnchors(0.f, 0.f))
        .Offset(FMargin(48.f, 26.f, 0.f, 0.f))
        .AutoSize(true)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [ SAssignNew(TimerLabel, STextBlock).Font(StatFont).ColorAndOpacity(StatColor) ]
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)
            [ SAssignNew(DistanceLabel, STextBlock).Font(StatFont).ColorAndOpacity(StatColor) ]
        ]
        + SConstraintCanvas::Slot()
        .Anchors(FAnchors(0.5, 0.5))
        .Alignment(FVector2D(0.5, 0.5))
        .AutoSize(true)
        [
            SAssignNew(Reticle, SGripIndicator).Hand(false).Mirror(false)
        ]
        + SConstraintCanvas::Slot()
        .Anchors_Lambda([this] { return FAnchors(float(LeftHandAnchor.X), float(LeftHandAnchor.Y)); })
        .Offset_Lambda([this] { return LeftGrip.IsHeld() ? FMargin(0.f) : FMargin(-39.f, 29.f, 0.f, 0.f); })
        .Alignment(FVector2D(0.5, 0.5))
        .AutoSize(true)
        [ SAssignNew(LeftHand, SGripIndicator).Hand(true).Mirror(false) ]
        + SConstraintCanvas::Slot()
        .Anchors_Lambda([this] { return FAnchors(float(RightHandAnchor.X), float(RightHandAnchor.Y)); })
        .Offset_Lambda([this] { return RightGrip.IsHeld() ? FMargin(0.f) : FMargin(39.f, 29.f, 0.f, 0.f); })
        .Alignment(FVector2D(0.5, 0.5))
        .AutoSize(true)
        [ SAssignNew(RightHand, SGripIndicator).Hand(true).Mirror(true) ];
        Viewport->AddViewportWidgetForPlayer(Controller.GetLocalPlayer(), HudWidget.ToSharedRef(), 10);
    }

    HudWidget->SetVisibility(EVisibility::HitTestInvisible);
    const int64 Milliseconds = FMath::FloorToInt64(ElapsedSeconds * 1000.0);
    TimerLabel->SetText(FText::FromString(FString::Printf(TEXT("%02d:%02d.%03d"),
        int32(Milliseconds / 60000), int32(Milliseconds / 1000 % 60), int32(Milliseconds % 1000))));
    DistanceLabel->SetText(FText::FromString(FString::Printf(TEXT("%.1f м"), DebrisRoute.GetProgress() / 100.0)));
    Reticle->SetState(bEdgeAvailable);
    int32 ViewWidth = 0;
    int32 ViewHeight = 0;
    Controller.GetViewportSize(ViewWidth, ViewHeight);
    const auto PlaceHand = [&](const FGrip& Grip, SGripIndicator& Widget, FVector2D& Anchor, FVector2D RestPosition)
    {
        bool bVisible = true;
        if (Grip.IsHeld())
        {
            FVector2D ScreenPosition;
            bVisible = ViewWidth > 0 && ViewHeight > 0
                && Controller.ProjectWorldLocationToScreen(Grip.WorldPoint(), ScreenPosition, true);
            if (bVisible)
            {
                Anchor = ScreenPosition / FVector2D(ViewWidth, ViewHeight);
                bVisible = Anchor.X >= 0.0 && Anchor.X <= 1.0 && Anchor.Y >= 0.0 && Anchor.Y <= 1.0;
            }
        }
        else
        {
            Anchor = RestPosition;
        }
        Widget.SetVisibility(bVisible ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
        Widget.SetState(bEdgeAvailable, Grip.IsHeld());
    };
    PlaceHand(LeftGrip, *LeftHand, LeftHandAnchor, FVector2D(0.5, 0.5));
    PlaceHand(RightGrip, *RightHand, RightHandAnchor, FVector2D(0.5, 0.5));
}

void USpaceGripSubsystem::Deinitialize()
{
    if (HudWidget)
    {
        if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
        {
            if (APlayerController* Controller = GetWorld()->GetFirstPlayerController())
            {
                if (Controller->GetLocalPlayer())
                {
                    Viewport->RemoveViewportWidgetForPlayer(Controller->GetLocalPlayer(), HudWidget.ToSharedRef());
                }
            }
        }
        HudWidget.Reset();
        TimerLabel.Reset();
        DistanceLabel.Reset();
        Reticle.Reset();
        LeftHand.Reset();
        RightHand.Reset();
    }
    Super::Deinitialize();
}
