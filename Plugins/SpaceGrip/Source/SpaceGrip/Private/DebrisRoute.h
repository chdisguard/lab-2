#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class APawn;
class UDebrisRouteSettings;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UPrimitiveComponent;
class UStaticMesh;

class FDebrisRoute
{
public:
    void Update(APawn& Pawn, const UPrimitiveComponent* LeftGrip, const UPrimitiveComponent* RightGrip);
    void Restart(APawn& Pawn, int32 NewSeed);
    double GetProgress() const { return Progress; }
    int32 GetSeed() const { return RouteSeed; }

private:
    struct FSection
    {
        TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
        bool bCollisionEnabled = false;
    };

    struct FProfile
    {
        double Curvature;
        double Width;
        double Frequency;
    };

    struct FRoutePose
    {
        FVector Location = FVector::ZeroVector;
        FQuat Rotation = FQuat::Identity;
    };

    struct FRouteSegment
    {
        FRoutePose Start;
        FVector BendDirection;
        double TurnRadians;

        FRoutePose PoseAt(double Distance, double Length) const;
        double ClosestDistance(const FVector& Position, double Length) const;
    };

    FProfile ProfileFor(int32 Index) const;
    FProfile ProfileAt(double Section) const;
    double ProgressionAt(double Distance) const;
    double EffectiveSupportDistance(double Distance) const;
    void ExtendRoute(int32 LastIndex);
    void UpdateProgress(const FVector& Position);
    FRoutePose PoseAt(double Distance) const;
    bool CreateSection(UWorld& World, int32 Index, UStaticMesh& Cube, UMaterialInterface* Material);
    void RefreshSection(FSection& Section, const FVector& PlayerLocation, bool bHeld) const;

    TMap<int32, FSection> Sections;
    TArray<TWeakObjectPtr<AActor>> RetiredActors;
    TWeakObjectPtr<UStaticMesh> CubeMesh;
    TWeakObjectPtr<UMaterialInterface> MetalMaterial;
    const UDebrisRouteSettings* Settings = nullptr;
    TArray<FRouteSegment> Route;
    FRoutePose StartPose;
    double SegmentLength = 6000.0;
    double Progress = 0.0;
    int32 RouteSeed = 0;
    bool bInitialized = false;
};
