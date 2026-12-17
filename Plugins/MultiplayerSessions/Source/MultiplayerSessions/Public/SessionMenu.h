// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "SessionMenu.generated.h"

/**
 * 
 */
UCLASS()
class MULTIPLAYERSESSIONS_API USessionMenu : public UUserWidget
{
	GENERATED_BODY()
	
public:
	UFUNCTION(BlueprintCallable)
	void MenuSetup(int32 PublicConnectionsLimit = 4, FString LobbyMatchType = TEXT("FreeForAll"), FString LobbyPath = FString(TEXT("/Game/ThirdPerson/Lobby")));
	
protected:
	virtual bool Initialize() override;
	
	virtual void NativeDestruct() override;
	
	// Multiplayer Callbacks
	UFUNCTION()
	void OnCreateSession(bool bWasSuccessful);
	
	void OnFindSessions(const TArray<FOnlineSessionSearchResult>& SearchResults, bool bWasSuccessful);
	
	void OnJoinSession(EOnJoinSessionCompleteResult::Type Result);
	
	UFUNCTION()
	void OnStartSession(bool bWasSuccessful);
	
	UFUNCTION()
	void OnDestroySession(bool bWasSuccessful);
	
private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<class UButton> HostButton;
	
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> JoinButton;
	
	class UMultiplayerSessionSubsystem* MultiplayerSessionSubsystem;
	
	UFUNCTION()
	void HostButtonClicked();
	UFUNCTION()
	void JoinButtonClicked();
	
	void MenuTearDown();
	
	int32 PublicConnectionsCount {4};
	FString MatchType {TEXT("FreeForAll")};
	FString PathToLobby{TEXT("/Game/Lobby")};
};
