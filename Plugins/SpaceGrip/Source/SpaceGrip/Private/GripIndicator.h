#pragma once

#include "CoreMinimal.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

class SGripIndicator : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SGripIndicator)
        : _Hand(false), _Mirror(false) {}
        SLATE_ARGUMENT(bool, Hand)
        SLATE_ARGUMENT(bool, Mirror)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        bHand = Args._Hand;
        bMirror = Args._Mirror;
    }

    void SetState(bool bAvailable, bool bHolding = false)
    {
        if (bActive != bAvailable || bHeld != bHolding)
        {
            bActive = bAvailable;
            bHeld = bHolding;
            Invalidate(EInvalidateWidgetReason::Paint);
        }
    }

    FVector2D ComputeDesiredSize(float) const override
    {
        return bHand ? FVector2D(56, 56) : FVector2D(24, 24);
    }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
    {
        const auto Draw = [&](int32 Offset, const TArray<FVector2D>& Points, FLinearColor Color, float Width)
        {
            FSlateDrawElement::MakeLines(Elements, Layer + Offset, Geometry.ToPaintGeometry(),
                Points, ESlateDrawEffect::None, Color, true, Width);
        };

        if (bHand)
        {
            TArray<FVector2D> Outline = bHeld ? TArray<FVector2D>{
                {10, 35}, {10, 29}, {6, 23}, {6, 15}, {9, 11}, {13, 11},
                {15, 7}, {20, 7}, {23, 9}, {27, 9}, {31, 13}, {32, 20},
                {29, 26}, {26, 29}, {26, 35}, {10, 35}
            } : TArray<FVector2D>{
                {12, 35}, {12, 29}, {6, 22}, {5, 17}, {8, 15}, {12, 20},
                {12, 8}, {15, 6}, {17, 8}, {17, 15}, {17, 5}, {20, 4}, {22, 7},
                {22, 15}, {22, 8}, {25, 7}, {27, 9}, {27, 17}, {27, 12}, {30, 11},
                {31, 14}, {30, 25}, {26, 30}, {26, 35}, {12, 35}
            };
            for (FVector2D& Point : Outline)
            {
                Point.X = (bMirror ? 36.0 - Point.X : Point.X) + 10.0;
                Point.Y += 9.0;
            }
            const FLinearColor OutlineColor = bHeld ? FLinearColor(0.72f, 1.f, 0.9f)
                : bActive ? FLinearColor::White : FLinearColor(0.88f, 0.92f, 1.f, 0.9f);
            Draw(0, Outline, FLinearColor(0.015f, 0.022f, 0.035f), 6.f);
            Draw(1, Outline, OutlineColor, 2.7f);
            return Layer + 1;
        }

        const FVector2D Center = Geometry.GetLocalSize() * 0.5;
        const TArray<FVector2D> Dot = { Center - FVector2D(0.45, 0), Center + FVector2D(0.45, 0) };
        Draw(0, Dot, FLinearColor::Black, 5.f);
        Draw(1, Dot, FLinearColor::White, 2.5f);
        if (bActive)
        {
            TArray<FVector2D> Ring;
            for (int32 Index = 0; Index <= 32; ++Index)
            {
                const double Angle = UE_TWO_PI * Index / 32.0;
                Ring.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 8.0);
            }
            Draw(0, Ring, FLinearColor::Black, 3.5f);
            Draw(1, Ring, FLinearColor::White, 1.5f);
        }
        return Layer + 1;
    }

private:
    bool bHand = false;
    bool bMirror = false;
    bool bActive = false;
    bool bHeld = false;
};
