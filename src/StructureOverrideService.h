#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#include <API/ARK/Ark.h>

#include "Config.h"

namespace ExoStructures
{
class StructureOverrideService
{
public:
	explicit StructureOverrideService(std::filesystem::path config_path);

	void LoadInitialConfig();
	FString ReloadConfig();
	FString ValidateConfig();
	FString ListOverrides(const std::string& filter, int page);
	FString ResolveBlueprint(const std::string& blueprint_input);
	void OnStructurePlaced(APrimalStructure* structure);
	void Shutdown();

private:
	struct PendingApplication
	{
		TWeakObjectPtr<APrimalStructure> structure;
		StructureOverride override_entry;
	};

	FString ReloadConfigInternal(bool startup);
	std::shared_ptr<const OverrideRegistry> GetRegistrySnapshot();
	std::string GetStructureBlueprint(APrimalStructure* structure) const;
	bool MarkProcessedForFrame(APrimalStructure* structure);
	void QueuePendingApplication(APrimalStructure* structure, const StructureOverride& override_entry);
	void SchedulePendingFlush();
	void FlushPendingApplications();
	void ApplyOverride(APrimalStructure* structure, const StructureOverride& override_entry, bool allow_defer);
	FString BuildConfigFailureReply(const std::string& action, const std::vector<std::string>& errors, bool keep_previous) const;
	FString BuildConfigSuccessReply(const std::string& action, const OverrideRegistry& registry) const;
	void WarnOnce(const std::string& key, const std::string& message);

	ConfigService config_service_;
	std::shared_ptr<const OverrideRegistry> active_registry_;

	std::mutex mutex_;
	std::vector<PendingApplication> pending_applications_;
	std::unordered_set<uintptr_t> processed_this_frame_;
	std::unordered_set<std::string> warning_once_keys_;
	bool pending_flush_scheduled_ = false;
	bool processed_frame_clear_scheduled_ = false;
};
} // namespace ExoStructures
