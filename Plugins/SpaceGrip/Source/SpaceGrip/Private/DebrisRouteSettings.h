#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DebrisRouteSettings.generated.h"

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Debris Route"))
class UDebrisRouteSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UPROPERTY(Config, EditAnywhere, Category="Route")
    int32 Seed = 7139;

    UPROPERTY(Config, EditAnywhere, Category="Route", meta=(ClampMin="1000", ClampMax="20000", Units="cm"))
    float SectionLength = 6000.f;

    // Turn angle per segment, in degrees.
    UPROPERTY(Config, EditAnywhere, Category="Variation", meta=(ClampMin="0", ClampMax="30"))
    FVector2D CurvatureRange = FVector2D(2.f, 10.f);

    // Full cross-section width of the debris corridor.
    UPROPERTY(Config, EditAnywhere, Category="Variation", meta=(ClampMin="100", ClampMax="20000", Units="cm"))
    FVector2D CorridorWidthRange = FVector2D(1000.f, 4000.f);

    // Scatter plates per 100 m, in addition to regularly spaced playable supports.
    UPROPERTY(Config, EditAnywhere, Category="Variation", meta=(ClampMin="0", ClampMax="120"))
    FVector2D DebrisFrequencyRange = FVector2D(10.f, 35.f);

    UPROPERTY(Config, EditAnywhere, Category="Route", meta=(ClampMin="200", ClampMax="1200", Units="cm"))
    float SupportSpacing = 430.f;

    UPROPERTY(Config, EditAnywhere, Category="Progression", meta=(ClampMin="0", Units="cm"))
    float ProgressionStart = 90000.f;

    UPROPERTY(Config, EditAnywhere, Category="Progression", meta=(ClampMin="1000", Units="cm"))
    float ProgressionLength = 910000.f;

    UPROPERTY(Config, EditAnywhere, Category="Progression", meta=(ClampMin="1", ClampMax="5"))
    float FinalCorridorWidthMultiplier = 2.5f;

    UPROPERTY(Config, EditAnywhere, Category="Streaming", meta=(ClampMin="10000", ClampMax="1000000", Units="cm"))
    float DistanceAhead = 180000.f;

    UPROPERTY(Config, EditAnywhere, Category="Streaming", meta=(ClampMin="10000", ClampMax="1000000", Units="cm"))
    float DistanceBehind = 120000.f;

    UPROPERTY(Config, EditAnywhere, Category="Streaming", meta=(ClampMin="2000", ClampMax="100000", Units="cm"))
    float CollisionDistance = 14000.f;

    UPROPERTY(Config, EditAnywhere, Category="Streaming", meta=(ClampMin="1", ClampMax="8"))
    int32 SectionsPerFrame = 3;

    UPROPERTY(Config, EditAnywhere, Category="Appearance", meta=(AllowedClasses="/Script/Engine.MaterialInterface"))
    FSoftObjectPath PlateMaterial = FSoftObjectPath(TEXT("/Game/Окружение/Обломки/M_DebrisMetal.M_DebrisMetal"));

    virtual FName GetCategoryName() const override { return TEXT("Game"); }
};
