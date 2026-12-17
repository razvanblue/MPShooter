#include "Portal.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Scene.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "SceneView.h"
#include "UnrealClient.h"

namespace
{
    constexpr float PlaneEpsilon = 0.1f;
    constexpr float MinimumRenderTargetSize = 128.0f;
    constexpr float Pi = 3.14159265358979323846f;

    const FQuat HalfTurnAroundPortalUp(FVector::UpVector, Pi);
    constexpr int32 ClipEnabledIndex = 0;
    constexpr int32 ClipOriginIndex = 1;
    constexpr int32 ClipNormalIndex = 5;

    void SetMeshClipPlane(UPrimitiveComponent* Mesh, const FVector& Origin, const FVector& Normal)
    {
        if (IsValid(Mesh))
        {
            Mesh->SetCustomPrimitiveDataVector4(ClipOriginIndex, FVector4(Origin.X, Origin.Y, Origin.Z, 0.0));
            Mesh->SetCustomPrimitiveDataVector4(ClipNormalIndex, FVector4(Normal.X, Normal.Y, Normal.Z, 0.0));
            Mesh->SetCustomPrimitiveDataFloat(ClipEnabledIndex, 1.0f);
        }
    }

    void ClearMeshClipPlane(UPrimitiveComponent* Mesh)
    {
        if (IsValid(Mesh))
        {
            Mesh->SetCustomPrimitiveDataFloat(ClipEnabledIndex, 0.0f);
        }
    }
    
}

APortal::APortal()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    SetRootComponent(SceneRoot);

    PortalSurface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PortalSurface"));
    PortalSurface->SetupAttachment(SceneRoot);
    PortalSurface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PortalSurface->SetCastShadow(false);

    SceneCapture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("SceneCapture"));
    SceneCapture->SetupAttachment(SceneRoot);
    SceneCapture->bCaptureEveryFrame = false;
    SceneCapture->bCaptureOnMovement = false;
    SceneCapture->bAlwaysPersistRenderingState = true;
    SceneCapture->bEnableClipPlane = true;
    SceneCapture->bUseCustomProjectionMatrix = true;
    SceneCapture->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDRNoAlpha;

    TraversalVolume = CreateDefaultSubobject<UBoxComponent>(TEXT("TraversalVolume"));
    TraversalVolume->SetupAttachment(SceneRoot);
    TraversalVolume->SetBoxExtent(FVector(60.0f, 85.0f, 115.0f));
    TraversalVolume->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    TraversalVolume->SetCollisionObjectType(ECC_WorldDynamic);
    TraversalVolume->SetCollisionResponseToAllChannels(ECR_Ignore);
    TraversalVolume->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
    TraversalVolume->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Overlap);
    TraversalVolume->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
    TraversalVolume->SetGenerateOverlapEvents(true);
}

void APortal::BeginPlay()
{
    Super::BeginPlay();

    if (!LinkedPortal)
    {
        UE_LOG(LogTemp, Warning, TEXT("Portal %s has no linked portal."), *GetName());
    }
    else if (LinkedPortal == this)
    {
        UE_LOG(LogTemp, Warning, TEXT("Portal %s is linked to itself; traversal is disabled."), *GetName());
    }

    if (!PortalSurfaceMaterial && PortalSurface)
    {
        PortalSurfaceMaterial = PortalSurface->GetMaterial(0);
    }

    if (PortalSurfaceMaterial)
    {
        PortalMaterialInstance = PortalSurface->CreateDynamicMaterialInstance(0, PortalSurfaceMaterial);
        if (PortalMaterialInstance)
        {
            PortalMaterialInstance->SetScalarParameterValue("TwoSided", bTwoSided ? 1.0f : 0.0f);
            
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning,
            TEXT("Portal %s needs a PortalSurface mesh and a portal surface material."), *GetName());
    }

    UpdateRenderTarget(FIntPoint(1280, 720));

    if (SceneCapture)
    {
        SceneCapture->HiddenComponents.AddUnique(PortalSurface);
    }
    
    UpdateCaptureLightingSettings();

    if (!GetActorScale3D().Equals(FVector::OneVector, 0.01f))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("Portal %s has non-unit scale. Portal transforms currently assume unit scale."), *GetName());
    }
}

void APortal::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    if (bEnableTraversal)
    {
        UpdateTraversal();
    }
    
    if (GetNetMode() == NM_DedicatedServer)
    {
        return;
    }
    
    if (CaptureFrequency <= 0.0f)
    {
        UpdatePortalView();
        return;
    }

    CaptureElapsedTime += DeltaSeconds;

    const float CaptureInterval = 1.0f / CaptureFrequency;

    if (CaptureElapsedTime >= CaptureInterval)
    {
        CaptureElapsedTime = FMath::Fmod(CaptureElapsedTime, CaptureInterval);

        UpdatePortalView();
    }
    
}

void APortal::UpdatePortalView()
{
    if (!SceneCapture || !RenderTarget || !LinkedPortal || LinkedPortal == this)
    {
        return;
    }

    APlayerController* PlayerController = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PlayerController)
    {
        return;
    }

    FVector ViewLocation;
    FRotator ViewRotation;
    PlayerController->GetPlayerViewPoint(ViewLocation, ViewRotation);

    if (!IsVisibleToView(ViewLocation, ViewRotation))
    {
        return;
    }

    ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer();
    FViewport* Viewport = LocalPlayer && LocalPlayer->ViewportClient
        ? LocalPlayer->ViewportClient->Viewport
        : nullptr;
    
    if (!Viewport)
    {
        return;
    }

    FSceneViewProjectionData ProjectionData;
    if (!LocalPlayer->GetProjectionData(Viewport, ProjectionData, INDEX_NONE))
    {
        return;
    }

    const FIntPoint ConstrainedSize = ProjectionData.GetConstrainedViewRect().Size();

    UpdateRenderTarget(GetCaptureResolution(ProjectionData.GetConstrainedViewRect().Size()));

    // Express the viewer in source-portal local space, rotate 180 degrees around local up,
    // then place that point in the destination portal's world space.
    const FTransform SourceTransform = GetActorTransform();
    const FTransform DestinationTransform = LinkedPortal->GetActorTransform();

    FVector LocalViewLocation = SourceTransform.InverseTransformPosition(ViewLocation);
    LocalViewLocation.X *= -1.0f;
    LocalViewLocation.Y *= -1.0f;

    const FVector CaptureLocation = DestinationTransform.TransformPosition(LocalViewLocation);
    
    const FQuat PortalRotation = GetPortalRotation(this, LinkedPortal);
    const FQuat CaptureRotation = (PortalRotation * ViewRotation.Quaternion()).GetNormalized();
    
    SceneCapture->SetWorldLocationAndRotation(CaptureLocation, CaptureRotation);
    
    SceneCapture->bUseCustomProjectionMatrix = true;
    SceneCapture->CustomProjectionMatrix = ProjectionData.ProjectionMatrix;

    const float SourceSide = FVector::DotProduct(ViewLocation - GetActorLocation(), GetActorForwardVector()) >= 0.0f ? 1.0f : -1.0f;

    // Keep the destination room's half-space and discard geometry on the virtual-camera side.
    SceneCapture->ClipPlaneNormal = LinkedPortal->GetActorForwardVector() * SourceSide;
    SceneCapture->ClipPlaneBase = LinkedPortal->GetActorLocation() + SceneCapture->ClipPlaneNormal * PlaneEpsilon;

    // Do not sample the previous frame of the linked portal as a recursive portal view.
    SceneCapture->HiddenComponents.Reset();
    SceneCapture->HiddenComponents.AddUnique(PortalSurface);
    if (LinkedPortal->PortalSurface)
    {
        SceneCapture->HiddenComponents.AddUnique(LinkedPortal->PortalSurface);
    }

    SceneCapture->CaptureScene();
}

FVector2D APortal::GetPortalSize() const
{
    const FBoxSphereBounds Bounds = PortalSurface->CalcBounds(PortalSurface->GetRelativeTransform());

    return FVector2D(Bounds.BoxExtent.Y, Bounds.BoxExtent.Z);
}

FIntPoint APortal::GetCaptureResolution(
    const FIntPoint& ViewSize) const
{
    uint32 LongestSide = FMath::Max(ViewSize.X, ViewSize.Y);

    if (LongestSide <= 0)
    {
        return FIntPoint(128, 128);
    }

    const double Scale = FMath::Min(
        static_cast<double>(CaptureResolutionScale),
        static_cast<double>(MaxCaptureResolution) / LongestSide);
    
    int DivisorPower = 0;
    while (LongestSide > MaxCaptureResolution)
    {
        LongestSide = LongestSide >> 1;
        DivisorPower++;
    }
    
    return FIntPoint(
        FMath::Max(1, ViewSize.X >> DivisorPower),
        FMath::Max(1, ViewSize.Y >> DivisorPower));
}

void APortal::UpdateCaptureLightingSettings()
{
    IConsoleManager& ConsoleManager = IConsoleManager::Get();

    static const IConsoleVariable* GIMethod =
        ConsoleManager.FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod"));
    
    static const IConsoleVariable* ReflectionMethod =
        ConsoleManager.FindConsoleVariable(TEXT("r.ReflectionMethod"));

    FPostProcessSettings& Settings = SceneCapture->PostProcessSettings;
    if (GIMethod)
    {
        Settings.bOverride_DynamicGlobalIlluminationMethod = true;
        Settings.DynamicGlobalIlluminationMethod =
            static_cast<decltype(Settings.DynamicGlobalIlluminationMethod)>(GIMethod->GetInt());
    }
    if (ReflectionMethod)
    {
        Settings.bOverride_ReflectionMethod = true;
        Settings.ReflectionMethod = static_cast<decltype(Settings.ReflectionMethod)>(ReflectionMethod->GetInt());
    }

    SceneCapture->PostProcessBlendWeight = 1.0f;
}

void APortal::UpdateTraversal()
{
    if (!TraversalVolume || !LinkedPortal || LinkedPortal == this)
    {
        return;
    }

    TArray<AActor*> OverlappingActors;
    TraversalVolume->GetOverlappingActors(OverlappingActors);

    TSet<TWeakObjectPtr<AActor>> CurrentOverlaps;
    CurrentOverlaps.Reserve(OverlappingActors.Num());

    for (AActor* Actor : OverlappingActors)
    {
        if (!IsValid(Actor) || Actor == this || Actor == LinkedPortal)
        {
            continue;
        }

        const TWeakObjectPtr<AActor> WeakActor(Actor);
        CurrentOverlaps.Add(WeakActor);

        const float CurrentDistance = GetSignedDistance(Actor->GetActorLocation());
        float* PreviousDistance = LastSignedDistances.Find(WeakActor);
        ACharacter* Character = Cast<ACharacter>(Actor);

        if (!PreviousDistance)
        {
            LastSignedDistances.Add(WeakActor, CurrentDistance);
            
            if (!bTwoSided && CurrentDistance < 0.0f)
            {
                continue;
            }
            
            if (Character && GetNetMode() != NM_DedicatedServer)
            {
                const float EntrySide = CurrentDistance >= 0.0f ? 1.0f : -1.0f;

                UpdateProxyMesh(Character, EntrySide);
            }
            
            continue;
        }

        if (!bTwoSided && *PreviousDistance <= 0.0f)
        {
            *PreviousDistance = CurrentDistance;
            continue;
        }
        
        const bool bCrossedFrontToBack = *PreviousDistance > 0.0f && CurrentDistance <= 0.0f;
        const bool bCrossedBackToFront = *PreviousDistance < 0.0f && CurrentDistance >= 0.0f;

        if (bCrossedFrontToBack || bCrossedBackToFront)
        {
            const float ExitSign = bCrossedFrontToBack ? 1.0f : -1.0f;
            LastSignedDistances.Remove(WeakActor);
            TeleportActor(Actor, ExitSign);
            continue;
        }

        // Character remains on the same side of the portal.
        if (Character && GetNetMode() != NM_DedicatedServer)
        {
            const float EntrySide =
                *PreviousDistance >= 0.0f ? 1.0f : -1.0f;
        
            UpdateProxyMesh(Character, EntrySide);
        }
        
        if (CurrentDistance != 0.0f)
        {
            *PreviousDistance = CurrentDistance;
        }
    }

    for (auto Iterator = LastSignedDistances.CreateIterator(); Iterator; ++Iterator)
    {
        if (!Iterator.Key().IsValid() || !CurrentOverlaps.Contains(Iterator.Key()))
        {
            if (ACharacter* Character = Cast<ACharacter>(Iterator.Key().Get()))
            {
                RemoveProxyMesh(Character);
            }
            
            Iterator.RemoveCurrent();
        }
    }
}

void APortal::UpdateRenderTarget(const FIntPoint& RequestedSize)
{
    const int32 Width = FMath::Max(RequestedSize.X, 128);
    const int32 Height = FMath::Max(RequestedSize.Y, 128);

    if (!RenderTarget)
    {
        RenderTarget = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
        RenderTarget->RenderTargetFormat = ETextureRenderTargetFormat::RTF_RGBA16f;
        RenderTarget->ClearColor = FLinearColor::Black;
        RenderTarget->Filter = TF_Bilinear;
        RenderTarget->bAutoGenerateMips = false;
        RenderTarget->TargetGamma = 1.0f;
        RenderTarget->InitCustomFormat(Width, Height, PF_FloatRGBA, true);
        RenderTarget->UpdateResourceImmediate(true);

        if (SceneCapture)
        {
            SceneCapture->TextureTarget = RenderTarget;
        }

        if (PortalMaterialInstance)
        {
            PortalMaterialInstance->SetTextureParameterValue(PortalTextureParameter, RenderTarget);
        }
        return;
    }

    if (RenderTarget->SizeX != Width || RenderTarget->SizeY != Height)
    {
        RenderTarget->ResizeTarget(Width, Height);
    }
}

bool APortal::IsVisibleToView(const FVector& ViewLocation, const FRotator& ViewRotation) const
{
    const FVector ToPortal = GetActorLocation() - ViewLocation;
    const float DistanceSquared = ToPortal.SizeSquared();

    if (DistanceSquared > FMath::Square(MaxViewDistance) || DistanceSquared < 1.0f)
    {
        return false;
    }

    if (FVector::DotProduct(ViewRotation.Vector(), ToPortal.GetSafeNormal()) <= 0.0f)
    {
        return false;
    }

    if (!bTwoSided  && GetSignedDistance(ViewLocation) < 0.0f)
    {
        return false;
    }

    return true;
}

void APortal::TeleportActor(AActor* Actor, float SourceExitSign)
{
    if (!IsValid(Actor) || !IsValid(LinkedPortal))
    {
        return;
    }

    const FTransform SourceTransform = GetActorTransform();
    const FTransform DestinationTransform = LinkedPortal->GetActorTransform();
    const FQuat PortalRotation = GetPortalRotation(this, LinkedPortal);

    FVector LocalActorLocation = SourceTransform.InverseTransformPosition(Actor->GetActorLocation());
    LocalActorLocation.X *= -1.0f;
    LocalActorLocation.Y *= -1.0f;

    FVector DestinationLocation = DestinationTransform.TransformPosition(LocalActorLocation);
    
    if (!Actor->IsA<ACharacter>())
    {
        DestinationLocation += LinkedPortal->GetActorForwardVector() * (ExitOffset * SourceExitSign);
    }

    const FQuat DestinationRotation = (PortalRotation * Actor->GetActorQuat()).GetNormalized();

    UPawnMovementComponent* PawnMovement = nullptr;
    if (ACharacter* Character = Cast<ACharacter>(Actor))
    {
        PawnMovement = Character->GetCharacterMovement();
    }
    else if (APawn* Pawn = Cast<APawn>(Actor))
    {
        PawnMovement = Pawn->GetMovementComponent();
    }

    UPrimitiveComponent* RootPrimitive = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
    const bool bSimulatesPhysics = RootPrimitive && RootPrimitive->IsSimulatingPhysics();

    const FVector OldLinearVelocity = PawnMovement
        ? PawnMovement->Velocity
        : (bSimulatesPhysics ? RootPrimitive->GetPhysicsLinearVelocity() : FVector::ZeroVector);

    const FVector OldAngularVelocity = bSimulatesPhysics
        ? RootPrimitive->GetPhysicsAngularVelocityInRadians()
        : FVector::ZeroVector;

    Actor->SetActorLocationAndRotation(
        DestinationLocation,
        DestinationRotation.Rotator(),
        false,
        nullptr,
        ETeleportType::TeleportPhysics);

    if (PawnMovement)
    {
        PawnMovement->Velocity = PortalRotation.RotateVector(OldLinearVelocity);
    }

    if (bSimulatesPhysics)
    {
        RootPrimitive->SetPhysicsLinearVelocity(PortalRotation.RotateVector(OldLinearVelocity), false);
        RootPrimitive->SetPhysicsAngularVelocityInRadians(PortalRotation.RotateVector(OldAngularVelocity), false);
    }

    if (APawn* Pawn = Cast<APawn>(Actor))
    {
        if (AController* Controller = Pawn->GetController())
        {
            const FQuat NewControlRotation = PortalRotation * Controller->GetControlRotation().Quaternion();
            Controller->SetControlRotation(NewControlRotation.Rotator());
        }
    }

    // Seed the destination portal's crossing history so the Actor is not immediately
    // interpreted as crossing the destination plane a second time.
    const TWeakObjectPtr<AActor> WeakActor(Actor);
    const float DestinationDistance = LinkedPortal->GetSignedDistance(Actor->GetActorLocation());
    LinkedPortal->LastSignedDistances.Add(
        WeakActor,
        SourceExitSign * FMath::Max(FMath::Abs(DestinationDistance), 0.001f));
    
    if (ACharacter* Character = Cast<ACharacter>(Actor); Character && GetNetMode() != NM_DedicatedServer)
    {
        TObjectPtr<USkeletalMeshComponent> ProxyMesh;
        if (ProxyMeshes.RemoveAndCopyValue(Character, ProxyMesh))
        {
            LinkedPortal->ProxyMeshes.Add(Character, ProxyMesh);
        }

        LinkedPortal->UpdateProxyMesh(Character, SourceExitSign);
    }
}

float APortal::GetSignedDistance(const FVector& WorldLocation) const
{
    return FVector::DotProduct(WorldLocation - GetActorLocation(), GetActorForwardVector());
}

USkeletalMeshComponent* APortal::CreateProxyMesh(USkeletalMeshComponent* OriginalMesh)
{
    if (!IsValid(OriginalMesh))
    {
        return nullptr;
    }

    USkeletalMeshComponent* ProxyMesh = NewObject<USkeletalMeshComponent>(this);
    ProxyMesh->SetMobility(EComponentMobility::Movable);
    ProxyMesh->SetSkeletalMesh(OriginalMesh->GetSkeletalMeshAsset());
    ProxyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ProxyMesh->SetGenerateOverlapEvents(false);
    ProxyMesh->SetSimulatePhysics(false);
    ProxyMesh->SetIsReplicated(false);

    for (int32 Index = 0; Index < OriginalMesh->GetNumMaterials(); ++Index)
    {
        ProxyMesh->SetMaterial(Index, OriginalMesh->GetMaterial(Index));
    }

    AddInstanceComponent(ProxyMesh);
    ProxyMesh->RegisterComponent();
    ProxyMesh->SetLeaderPoseComponent(OriginalMesh, true, false);

    return ProxyMesh;
}

FTransform APortal::TransformThroughPortal(const FTransform& WorldTransform) const
{
    const FTransform SourceTransform = GetActorTransform();
    const FTransform DestinationTransform = LinkedPortal->GetActorTransform();
    FVector LocalLocation = SourceTransform.InverseTransformPosition(WorldTransform.GetLocation());
    LocalLocation.X *= -1.0;
    LocalLocation.Y *= -1.0;

    const FVector Location = DestinationTransform.TransformPosition(LocalLocation);
    const FQuat Rotation =
        GetPortalRotation(this, LinkedPortal) * WorldTransform.GetRotation();

    return FTransform(Rotation.GetNormalized(), Location, WorldTransform.GetScale3D());
}

FQuat APortal::GetPortalRotation(const APortal* SourcePortal, const APortal* DestinationPortal)
{
    if (!SourcePortal || !DestinationPortal)
    {
        return FQuat::Identity;
    }

    return (DestinationPortal->GetActorQuat() * HalfTurnAroundPortalUp * SourcePortal->GetActorQuat().Inverse()).GetNormalized();
}

void APortal::UpdateProxyMesh(ACharacter* Character, float EntrySide)
{
    if (!IsValid(Character) || !IsValid(LinkedPortal))
    {
        return;
    }

    USkeletalMeshComponent* OriginalMesh = Character->GetMesh();
    if (!IsValid(OriginalMesh))
    {
        return;
    }

    TObjectPtr<USkeletalMeshComponent>& ProxyMesh = ProxyMeshes.FindOrAdd(Character);
    if (!IsValid(ProxyMesh))
    {
        ProxyMesh = CreateProxyMesh(OriginalMesh);
        if (!IsValid(ProxyMesh))
        {
            ProxyMeshes.Remove(Character);
            return;
        }
    }

    ProxyMesh->SetWorldTransform(TransformThroughPortal(OriginalMesh->GetComponentTransform()));
    
    SetMeshClipPlane(OriginalMesh,GetActorLocation(), GetActorForwardVector() * EntrySide);
    SetMeshClipPlane(
        ProxyMesh, LinkedPortal->GetActorLocation(), LinkedPortal->GetActorForwardVector() * EntrySide);
}

void APortal::RemoveProxyMesh(ACharacter* Character)
{
    TObjectPtr<USkeletalMeshComponent> ProxyMesh;
    if (!ProxyMeshes.RemoveAndCopyValue(Character, ProxyMesh))
    {
        return;
    }

    if (IsValid(Character))
    {
        ClearMeshClipPlane(Character->GetMesh());
    }
    
    if (IsValid(ProxyMesh))
    {
        ProxyMesh->DestroyComponent();
    }
}