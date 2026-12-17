#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Portal.generated.h"

class ACharacter;
class APlayerController;
class UBoxComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USceneCaptureComponent2D;
class USceneComponent;
class UStaticMeshComponent;
class UTextureRenderTarget2D;

/**
 * A single doorway portal.
 *
 * Coordinate convention:
 *   Local X = portal normal / forward
 *   Local Y = portal right
 *   Local Z = world up (portals are upright)
 *
 * Assign a flat aperture mesh to PortalSurface and a material that samples
 * PortalTexture using ScreenPosition (ViewportUV), not the mesh UVs.
 */
UCLASS()
class MPSHOOTER_API APortal : public AActor
{
    GENERATED_BODY()

public:
    APortal();

    virtual void Tick(float DeltaSeconds) override;

protected:
    virtual void BeginPlay() override;

private:
    UPROPERTY(VisibleAnywhere, Category = "Portal")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, Category = "Portal|Rendering")
    TObjectPtr<UStaticMeshComponent> PortalSurface;

    UPROPERTY(VisibleAnywhere, Category = "Portal|Rendering")
    TObjectPtr<USceneCaptureComponent2D> SceneCapture;

    UPROPERTY(VisibleAnywhere, Category = "Portal|Traversal")
    TObjectPtr<UBoxComponent> TraversalVolume;

    UPROPERTY(EditInstanceOnly, Category = "Portal")
    TObjectPtr<APortal> LinkedPortal;

    UPROPERTY(EditAnywhere, Category = "Portal|Rendering")
    TObjectPtr<UMaterialInterface> PortalSurfaceMaterial;

    UPROPERTY(EditAnywhere, Category = "Portal|Rendering")
    FName PortalTextureParameter = TEXT("PortalTexture");

    UPROPERTY(EditAnywhere, Category = "Portal|Rendering", meta = (ClampMin = "0.25", ClampMax = "1.0"))
    float CaptureResolutionScale = 1.0f;
    
    // Capture frequency measure din captures per second, limited by FPS; 0.0 to capture every frame
    UPROPERTY(EditAnywhere, Category = "Portal|Rendering",
    meta = (ClampMin = "1.0", ClampMax = "240.0"))
    float CaptureFrequency = 60.0f;
    
    // Max longest dimension; resolution gets divided by a multiple of 2 to fall within said limit
    UPROPERTY(EditAnywhere, Category = "Portal|Rendering",
    meta = (ClampMin = "128", ClampMax = "4096"))
    uint32 MaxCaptureResolution = 2560;

    UPROPERTY(EditAnywhere, Category = "Portal|Rendering", meta = (ClampMin = "100.0"))
    float MaxViewDistance = 20000.0f;
    
    UPROPERTY(EditAnywhere, Category = "Portal|Rendering")
    bool bTwoSided  = true;

    UPROPERTY(EditAnywhere, Category = "Portal|Traversal")
    bool bEnableTraversal = true;

    UPROPERTY(EditAnywhere, Category = "Portal|Traversal", meta = (ClampMin = "0.0"))
    float ExitOffset = 8.0f;
    
    float CaptureElapsedTime = 0.0f;
    
    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> RenderTarget;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> PortalMaterialInstance;

    // Actor pivot signed distance from this portal's plane, while inside the trigger.
    TMap<TWeakObjectPtr<AActor>, float> LastSignedDistances;
    
    UPROPERTY(Transient)
    TMap<TWeakObjectPtr<ACharacter>, TObjectPtr<USkeletalMeshComponent>>ProxyMeshes;

    void UpdatePortalView();
    FVector2D GetPortalSize() const;
    FIntPoint GetCaptureResolution(const FIntPoint& ViewSize) const;
    void UpdateCaptureLightingSettings();
    void UpdateTraversal();
    void UpdateRenderTarget(const FIntPoint& RequestedSize);
    bool IsVisibleToView(const FVector& ViewLocation, const FRotator& ViewRotation) const;
    void TeleportActor(AActor* Actor, float SourceExitSign);
    float GetSignedDistance(const FVector& WorldLocation) const;
    void UpdateProxyMesh(ACharacter* Character, float EntrySide);
    void RemoveProxyMesh(ACharacter* Character);
    USkeletalMeshComponent* CreateProxyMesh(USkeletalMeshComponent* OriginalMesh);
    FTransform TransformThroughPortal(const FTransform& WorldTransform) const;

    static FQuat GetPortalRotation(const APortal* SourcePortal, const APortal* DestinationPortal);
};
