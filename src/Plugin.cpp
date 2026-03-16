#include "Plugin.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <vector>

#include <Logger/Logger.h>

namespace
{
constexpr auto kPluginName = "ExoStructures";
constexpr auto kReloadCommandName = "ExoStructures.Reload";
constexpr auto kValidateCommandName = "ExoStructures.Validate";
constexpr auto kListCommandName = "ExoStructures.List";
constexpr auto kResolveCommandName = "ExoStructures.Resolve";

DECLARE_HOOK(APrimalStructure_PlacedStructure, void, APrimalStructure*, AShooterPlayerController*);
DECLARE_HOOK(APrimalStructureBed_PlacedStructure, void, APrimalStructureBed*, AShooterPlayerController*);
DECLARE_HOOK(APrimalStructureItemContainer_PlacedStructure, void, APrimalStructureItemContainer*, AShooterPlayerController*);
DECLARE_HOOK(APrimalStructureItemContainer_CropPlot_PlacedStructure, void, APrimalStructureItemContainer_CropPlot*, AShooterPlayerController*);

template <typename T>
void EnsureHook(const std::string& hook_name, LPVOID detour, T** original)
{
	if (!ArkApi::GetHooks().SetHook(hook_name, detour, original))
	{
		throw std::runtime_error("Failed to register hook '" + hook_name + "'");
	}
}

std::vector<std::string> ParseCommandArguments(FString* command)
{
	std::vector<std::string> arguments;
	if (command == nullptr)
	{
		return arguments;
	}

	TArray<FString> parsed;
	command->ParseIntoArrayWS(parsed, nullptr, true);

	for (int32 index = 1; index < parsed.Num(); ++index)
	{
		arguments.push_back(parsed[index].ToString());
	}

	return arguments;
}

bool TryParsePositivePage(const std::string& value, int& page)
{
	if (value.empty())
	{
		return false;
	}

	const bool is_numeric = std::all_of(value.begin(), value.end(), [](unsigned char character)
	{
		return std::isdigit(character) != 0;
	});

	if (!is_numeric)
	{
		return false;
	}

	page = std::stoi(value);
	return page > 0;
}

FString BuildListUsageReply()
{
	return FString("Usage: ExoStructures.List [filter] [page]");
}

FString BuildResolveUsageReply()
{
	return FString("Usage: ExoStructures.Resolve <blueprint>");
}

void __fastcall Hook_APrimalStructure_PlacedStructure(APrimalStructure* structure, AShooterPlayerController* player_controller)
{
	APrimalStructure_PlacedStructure_original(structure, player_controller);
	ExoStructures::ExoStructuresPlugin::Get().OnStructurePlaced(structure);
}

void __fastcall Hook_APrimalStructureBed_PlacedStructure(
	APrimalStructureBed* structure,
	AShooterPlayerController* player_controller)
{
	APrimalStructureBed_PlacedStructure_original(structure, player_controller);
	ExoStructures::ExoStructuresPlugin::Get().OnStructurePlaced(static_cast<APrimalStructure*>(structure));
}

void __fastcall Hook_APrimalStructureItemContainer_PlacedStructure(
	APrimalStructureItemContainer* structure,
	AShooterPlayerController* player_controller)
{
	APrimalStructureItemContainer_PlacedStructure_original(structure, player_controller);
	ExoStructures::ExoStructuresPlugin::Get().OnStructurePlaced(static_cast<APrimalStructure*>(structure));
}

void __fastcall Hook_APrimalStructureItemContainer_CropPlot_PlacedStructure(
	APrimalStructureItemContainer_CropPlot* structure,
	AShooterPlayerController* player_controller)
{
	APrimalStructureItemContainer_CropPlot_PlacedStructure_original(structure, player_controller);
	ExoStructures::ExoStructuresPlugin::Get().OnStructurePlaced(static_cast<APrimalStructure*>(structure));
}
} // namespace

namespace ExoStructures
{
ExoStructuresPlugin& ExoStructuresPlugin::Get()
{
	static ExoStructuresPlugin instance;
	return instance;
}

ExoStructuresPlugin::ExoStructuresPlugin()
	: override_service_(std::filesystem::path("ArkApi") / "Plugins" / kPluginName / "config.json")
{
}

void ExoStructuresPlugin::Load()
{
	if (loaded_)
	{
		return;
	}

	RegisterCommands();

	try
	{
		RegisterHooks();
		override_service_.LoadInitialConfig();
		loaded_ = true;

		Log::GetLog()->info("{} plugin loaded", kPluginName);
	}
	catch (const std::exception&)
	{
		UnregisterHooks();
		UnregisterCommands();
		throw;
	}
}

void ExoStructuresPlugin::Unload()
{
	if (!loaded_)
	{
		return;
	}

	override_service_.Shutdown();
	UnregisterHooks();
	UnregisterCommands();
	loaded_ = false;

	Log::GetLog()->info("{} plugin unloaded", kPluginName);
}

void ExoStructuresPlugin::OnStructurePlaced(APrimalStructure* structure)
{
	override_service_.OnStructurePlaced(structure);
}

void ExoStructuresPlugin::HandleReloadConsoleCommand(APlayerController* player_controller, FString* command)
{
	static_cast<void>(command);

	const FString reply = override_service_.ReloadConfig();
	ReplyToConsole(player_controller, reply);
}

void ExoStructuresPlugin::HandleReloadRconCommand(RCONClientConnection* rcon_connection, RCONPacket* packet)
{
	const FString reply = override_service_.ReloadConfig();
	ReplyToRcon(rcon_connection, packet, reply);
}

void ExoStructuresPlugin::HandleValidateConsoleCommand(APlayerController* player_controller, FString* command)
{
	static_cast<void>(command);

	const FString reply = override_service_.ValidateConfig();
	ReplyToConsole(player_controller, reply);
}

void ExoStructuresPlugin::HandleValidateRconCommand(RCONClientConnection* rcon_connection, RCONPacket* packet)
{
	const FString reply = override_service_.ValidateConfig();
	ReplyToRcon(rcon_connection, packet, reply);
}

void ExoStructuresPlugin::HandleListConsoleCommand(APlayerController* player_controller, FString* command)
{
	const auto arguments = ParseCommandArguments(command);
	std::string filter;
	int page = 1;

	if (arguments.size() > 2)
	{
		ReplyToConsole(player_controller, BuildListUsageReply());
		return;
	}

	if (arguments.size() == 1)
	{
		if (!TryParsePositivePage(arguments[0], page))
		{
			filter = arguments[0];
		}
	}
	else if (arguments.size() == 2)
	{
		filter = arguments[0];
		if (!TryParsePositivePage(arguments[1], page))
		{
			ReplyToConsole(player_controller, BuildListUsageReply());
			return;
		}
	}

	ReplyToConsole(player_controller, override_service_.ListOverrides(filter, page));
}

void ExoStructuresPlugin::HandleListRconCommand(RCONClientConnection* rcon_connection, RCONPacket* packet)
{
	const auto arguments = ParseCommandArguments(&packet->Body);
	std::string filter;
	int page = 1;

	if (arguments.size() > 2)
	{
		ReplyToRcon(rcon_connection, packet, BuildListUsageReply());
		return;
	}

	if (arguments.size() == 1)
	{
		if (!TryParsePositivePage(arguments[0], page))
		{
			filter = arguments[0];
		}
	}
	else if (arguments.size() == 2)
	{
		filter = arguments[0];
		if (!TryParsePositivePage(arguments[1], page))
		{
			ReplyToRcon(rcon_connection, packet, BuildListUsageReply());
			return;
		}
	}

	ReplyToRcon(rcon_connection, packet, override_service_.ListOverrides(filter, page));
}

void ExoStructuresPlugin::HandleResolveConsoleCommand(APlayerController* player_controller, FString* command)
{
	const auto arguments = ParseCommandArguments(command);
	if (arguments.size() != 1)
	{
		ReplyToConsole(player_controller, BuildResolveUsageReply());
		return;
	}

	ReplyToConsole(player_controller, override_service_.ResolveBlueprint(arguments[0]));
}

void ExoStructuresPlugin::HandleResolveRconCommand(RCONClientConnection* rcon_connection, RCONPacket* packet)
{
	const auto arguments = ParseCommandArguments(&packet->Body);
	if (arguments.size() != 1)
	{
		ReplyToRcon(rcon_connection, packet, BuildResolveUsageReply());
		return;
	}

	ReplyToRcon(rcon_connection, packet, override_service_.ResolveBlueprint(arguments[0]));
}

void ExoStructuresPlugin::RegisterCommands()
{
	ArkApi::GetCommands().AddConsoleCommand(kReloadCommandName, [](APlayerController* player_controller, FString* command, bool)
	{
		ExoStructuresPlugin::Get().HandleReloadConsoleCommand(player_controller, command);
	});

	ArkApi::GetCommands().AddRconCommand(kReloadCommandName, [](RCONClientConnection* rcon_connection, RCONPacket* packet, UWorld*)
	{
		ExoStructuresPlugin::Get().HandleReloadRconCommand(rcon_connection, packet);
	});

	ArkApi::GetCommands().AddConsoleCommand(kValidateCommandName, [](APlayerController* player_controller, FString* command, bool)
	{
		ExoStructuresPlugin::Get().HandleValidateConsoleCommand(player_controller, command);
	});

	ArkApi::GetCommands().AddRconCommand(kValidateCommandName, [](RCONClientConnection* rcon_connection, RCONPacket* packet, UWorld*)
	{
		ExoStructuresPlugin::Get().HandleValidateRconCommand(rcon_connection, packet);
	});

	ArkApi::GetCommands().AddConsoleCommand(kListCommandName, [](APlayerController* player_controller, FString* command, bool)
	{
		ExoStructuresPlugin::Get().HandleListConsoleCommand(player_controller, command);
	});

	ArkApi::GetCommands().AddRconCommand(kListCommandName, [](RCONClientConnection* rcon_connection, RCONPacket* packet, UWorld*)
	{
		ExoStructuresPlugin::Get().HandleListRconCommand(rcon_connection, packet);
	});

	ArkApi::GetCommands().AddConsoleCommand(kResolveCommandName, [](APlayerController* player_controller, FString* command, bool)
	{
		ExoStructuresPlugin::Get().HandleResolveConsoleCommand(player_controller, command);
	});

	ArkApi::GetCommands().AddRconCommand(kResolveCommandName, [](RCONClientConnection* rcon_connection, RCONPacket* packet, UWorld*)
	{
		ExoStructuresPlugin::Get().HandleResolveRconCommand(rcon_connection, packet);
	});
}

void ExoStructuresPlugin::UnregisterCommands()
{
	ArkApi::GetCommands().RemoveConsoleCommand(kReloadCommandName);
	ArkApi::GetCommands().RemoveRconCommand(kReloadCommandName);
	ArkApi::GetCommands().RemoveConsoleCommand(kValidateCommandName);
	ArkApi::GetCommands().RemoveRconCommand(kValidateCommandName);
	ArkApi::GetCommands().RemoveConsoleCommand(kListCommandName);
	ArkApi::GetCommands().RemoveRconCommand(kListCommandName);
	ArkApi::GetCommands().RemoveConsoleCommand(kResolveCommandName);
	ArkApi::GetCommands().RemoveRconCommand(kResolveCommandName);
}

void ExoStructuresPlugin::RegisterHooks()
{
	EnsureHook("APrimalStructure.PlacedStructure", &Hook_APrimalStructure_PlacedStructure, &APrimalStructure_PlacedStructure_original);
	EnsureHook("APrimalStructureBed.PlacedStructure", &Hook_APrimalStructureBed_PlacedStructure, &APrimalStructureBed_PlacedStructure_original);
	EnsureHook("APrimalStructureItemContainer.PlacedStructure", &Hook_APrimalStructureItemContainer_PlacedStructure, &APrimalStructureItemContainer_PlacedStructure_original);
	EnsureHook(
		"APrimalStructureItemContainer_CropPlot.PlacedStructure",
		&Hook_APrimalStructureItemContainer_CropPlot_PlacedStructure,
		&APrimalStructureItemContainer_CropPlot_PlacedStructure_original);
}

void ExoStructuresPlugin::UnregisterHooks()
{
	ArkApi::GetHooks().DisableHook("APrimalStructure.PlacedStructure", &Hook_APrimalStructure_PlacedStructure);
	ArkApi::GetHooks().DisableHook("APrimalStructureBed.PlacedStructure", &Hook_APrimalStructureBed_PlacedStructure);
	ArkApi::GetHooks().DisableHook("APrimalStructureItemContainer.PlacedStructure", &Hook_APrimalStructureItemContainer_PlacedStructure);
	ArkApi::GetHooks().DisableHook(
		"APrimalStructureItemContainer_CropPlot.PlacedStructure",
		&Hook_APrimalStructureItemContainer_CropPlot_PlacedStructure);
}

void ExoStructuresPlugin::ReplyToConsole(APlayerController* player_controller, const FString& reply) const
{
	auto* shooter_controller = static_cast<AShooterPlayerController*>(player_controller);
	FString reply_copy(reply);
	TArray<FString> lines;
	reply_copy.ParseIntoArrayLines(lines, true);
	if (lines.Num() == 0)
	{
		lines.Add(reply_copy);
	}

	for (int32 index = 0; index < lines.Num(); ++index)
	{
		if (shooter_controller != nullptr)
		{
			FString message(lines[index]);
			shooter_controller->ClientServerChatDirectMessage(&message, FColorList::Green, false);
		}

		Log::GetLog()->info("{}", lines[index].ToString());
	}
}

void ExoStructuresPlugin::ReplyToRcon(
	RCONClientConnection* rcon_connection,
	RCONPacket* packet,
	const FString& reply) const
{
	if (rcon_connection != nullptr && packet != nullptr)
	{
		FString message(reply);
		rcon_connection->SendMessageW(packet->Id, 0, &message);
	}

	FString reply_copy(reply);
	TArray<FString> lines;
	reply_copy.ParseIntoArrayLines(lines, true);
	if (lines.Num() == 0)
	{
		lines.Add(reply_copy);
	}

	for (int32 index = 0; index < lines.Num(); ++index)
	{
		Log::GetLog()->info("{}", lines[index].ToString());
	}
}
} // namespace ExoStructures

extern "C" __declspec(dllexport) void Plugin_Init()
{
	Log::Get().Init(kPluginName);

	try
	{
		ExoStructures::ExoStructuresPlugin::Get().Load();
	}
	catch (const std::exception& exception)
	{
		Log::GetLog()->error("Failed to initialize {}: {}", kPluginName, exception.what());
	}
}

extern "C" __declspec(dllexport) void Plugin_Unload()
{
	try
	{
		ExoStructures::ExoStructuresPlugin::Get().Unload();
	}
	catch (const std::exception& exception)
	{
		Log::GetLog()->error("Failed to unload {} cleanly: {}", kPluginName, exception.what());
	}
}
