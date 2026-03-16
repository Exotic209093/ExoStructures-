#pragma once

#include "StructureOverrideService.h"

namespace ExoStructures
{
class ExoStructuresPlugin
{
public:
	static ExoStructuresPlugin& Get();

	void Load();
	void Unload();
	void OnStructurePlaced(APrimalStructure* structure);
	void HandleReloadConsoleCommand(APlayerController* player_controller, FString* command);
	void HandleReloadRconCommand(RCONClientConnection* rcon_connection, RCONPacket* packet);
	void HandleValidateConsoleCommand(APlayerController* player_controller, FString* command);
	void HandleValidateRconCommand(RCONClientConnection* rcon_connection, RCONPacket* packet);
	void HandleListConsoleCommand(APlayerController* player_controller, FString* command);
	void HandleListRconCommand(RCONClientConnection* rcon_connection, RCONPacket* packet);
	void HandleResolveConsoleCommand(APlayerController* player_controller, FString* command);
	void HandleResolveRconCommand(RCONClientConnection* rcon_connection, RCONPacket* packet);

private:
	ExoStructuresPlugin();

	void RegisterCommands();
	void UnregisterCommands();
	void RegisterHooks();
	void UnregisterHooks();
	void ReplyToConsole(APlayerController* player_controller, const FString& reply) const;
	void ReplyToRcon(RCONClientConnection* rcon_connection, RCONPacket* packet, const FString& reply) const;

	StructureOverrideService override_service_;
	bool loaded_ = false;
};
} // namespace ExoStructures
