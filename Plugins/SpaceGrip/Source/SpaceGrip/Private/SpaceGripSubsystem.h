#pragma once

#include "CoreMinimal.h"
#include "DebrisRoute.h"
#include "Subsystems/WorldSubsystem.h"
#include "SpaceGripSubsystem.generated.h"

class UCameraComponent;
class UPrimitiveComponent;
class SWidget;
class SGripIndicator;
class STextBlock;

UCLASS()
class USpaceGripSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    void Tick(float DeltaTime) override;
    TStatId GetStatId() const override;
    void Deinitialize() override;
    void RequestRestart() { bRestartRequested = true; }

protected:
    bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
    struct FGrip
    {
        TWeakObjectPtr<UPrimitiveComponent> Component;
        FVector LocalPoint = FVector::ZeroVector;

        bool IsHeld() const { return Component.IsValid(); }
        FVector WorldPoint() const;
    };

    FGrip FindEdge(APawn& Pawn, const UCameraComponent& Camera) const;
    void UpdateHud(APlayerController& Controller, bool bEdgeAvailable);

    TWeakObjectPtr<APawn> ActivePawn;
    FDebrisRoute DebrisRoute;
    FGrip LeftGrip;
    FGrip RightGrip;
    FTransform SpawnTransform;
    double ElapsedSeconds = 0.0;
    bool bRestartRequested = false;
    FVector Velocity = FVector::ZeroVector;
    bool bLeftRequiresRelease = false;
    bool bRightRequiresRelease = false;
    bool bSpaceDown = false;
    TSharedPtr<SWidget> HudWidget;
    TSharedPtr<STextBlock> TimerLabel;
    TSharedPtr<STextBlock> DistanceLabel;
    TSharedPtr<SGripIndicator> Reticle;
    FVector2D LeftHandAnchor = FVector2D(0.5, 0.5);
    FVector2D RightHandAnchor = FVector2D(0.5, 0.5);
    TSharedPtr<SGripIndicator> LeftHand;
    TSharedPtr<SGripIndicator> RightHand;
};
