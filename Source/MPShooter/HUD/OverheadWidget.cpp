// Fill out your copyright notice in the Description page of Project Settings.


#include "OverheadWidget.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerState.h"

void UOverheadWidget::SetDisplayText(const FText& Text)
{
	if (DisplayText)
	{
		DisplayText->SetText(Text);
	}
}

void UOverheadWidget::ShowPlayerNetRole(APawn* Pawn)
{
	ENetRole LocalRole = Pawn->GetLocalRole();
	FString RoleName = StaticEnum<ENetRole>()->GetDisplayNameTextByValue(static_cast<int64>(LocalRole)).ToString();
	FString PlayerName;
	
	if (auto PC = Cast<APlayerController>(Pawn->GetController()))
	{
		if (APlayerState* PlayerState = PC->GetPlayerState<APlayerState>())
		{
			PlayerName = PlayerState->GetPlayerName();
		}
	}
	FString RoleDisplayString = FString::Printf(TEXT("%s\nLocal Role: %s"), *PlayerName, *RoleName);
	SetDisplayText(FText::FromString(RoleDisplayString));
}
