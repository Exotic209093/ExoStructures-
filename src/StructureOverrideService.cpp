#include "StructureOverrideService.h"

#include <algorithm>
#include <cctype>
#include <sstream>

#include <Logger/Logger.h>

#include "FieldRegistry.h"

namespace
{
constexpr auto kPendingFlushCallbackId = "ExoStructures.PendingFlush";
constexpr auto kProcessedFrameClearCallbackId = "ExoStructures.ProcessedFrameClear";
constexpr size_t kListPageSize = 10;

std::string Trim(const std::string& value)
{
	const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char character)
	{
		return std::isspace(character) != 0;
	});

	if (first == value.end())
	{
		return {};
	}

	const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char character)
	{
		return std::isspace(character) != 0;
	}).base();

	return std::string(first, last);
}

std::string ToLowerAscii(std::string value)
{
	std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character)
	{
		return static_cast<char>(std::tolower(character));
	});

	return value;
}
} // namespace

namespace ExoStructures
{
StructureOverrideService::StructureOverrideService(std::filesystem::path config_path)
	: config_service_(std::move(config_path)),
	  active_registry_(std::make_shared<OverrideRegistry>())
{
}

void StructureOverrideService::LoadInitialConfig()
{
	ReloadConfigInternal(true);
}

FString StructureOverrideService::ReloadConfig()
{
	return ReloadConfigInternal(false);
}

FString StructureOverrideService::ValidateConfig()
{
	const ConfigLoadResult load_result = config_service_.Load();
	if (!load_result.success)
	{
		Log::GetLog()->error("ExoStructures validation failed for {}", config_service_.GetPath().string());
		for (const auto& error : load_result.errors)
		{
			Log::GetLog()->error("Config validation error: {}", error);
		}

		return BuildConfigFailureReply("validation", load_result.errors, false);
	}

	Log::GetLog()->info(
		"Validated ExoStructures config from {} with {} override(s) and {} field value(s)",
		config_service_.GetPath().string(),
		load_result.registry->overrides.size(),
		load_result.registry->GetFieldCount());

	return BuildConfigSuccessReply("validated", *load_result.registry);
}

FString StructureOverrideService::ListOverrides(const std::string& filter, int page)
{
	const auto registry = GetRegistrySnapshot();
	std::vector<const StructureOverride*> matches;
	matches.reserve(registry ? registry->overrides.size() : 0);

	const std::string normalized_filter = ToLowerAscii(Trim(filter));
	if (registry != nullptr)
	{
		for (const auto& [blueprint, override_entry] : registry->overrides)
		{
			if (!normalized_filter.empty() && blueprint.find(normalized_filter) == std::string::npos)
			{
				continue;
			}

			matches.push_back(&override_entry);
		}
	}

	std::sort(matches.begin(), matches.end(), [](const StructureOverride* left, const StructureOverride* right)
	{
		return left->blueprint < right->blueprint;
	});

	if (matches.empty())
	{
		return FString("ExoStructures list found no matching overrides.");
	}

	const size_t total_pages = (matches.size() + kListPageSize - 1) / kListPageSize;
	size_t bounded_page = static_cast<size_t>(page > 1 ? page : 1);
	if (bounded_page > total_pages)
	{
		bounded_page = total_pages;
	}

	const size_t start_index = (bounded_page - 1) * kListPageSize;
	size_t end_index = start_index + kListPageSize;
	if (end_index > matches.size())
	{
		end_index = matches.size();
	}

	std::ostringstream stream;
	stream << "ExoStructures list: showing " << (start_index + 1) << "-" << end_index << " of "
		<< matches.size() << " override(s)";
	if (!normalized_filter.empty())
	{
		stream << " matching '" << normalized_filter << "'";
	}

	stream << ". Page " << bounded_page << "/" << total_pages;

	for (size_t index = start_index; index < end_index; ++index)
	{
		stream << "\n" << (index + 1) << ". " << matches[index]->blueprint
			<< " => " << DescribeOverrideFields(*matches[index]);
	}

	return FString(stream.str());
}

FString StructureOverrideService::ResolveBlueprint(const std::string& blueprint_input)
{
	std::string normalization_error;
	const std::string normalized_blueprint = ConfigService::NormalizeBlueprintPath(blueprint_input, &normalization_error);
	if (!normalization_error.empty())
	{
		return FString("ExoStructures resolve failed: blueprint " + normalization_error);
	}

	const auto registry = GetRegistrySnapshot();
	const StructureOverride* override_entry = registry != nullptr ? registry->FindOverride(normalized_blueprint) : nullptr;

	std::ostringstream stream;
	stream << "Normalized blueprint: " << normalized_blueprint;

	if (override_entry == nullptr)
	{
		stream << "\nMatch: no";
	}
	else
	{
		stream << "\nMatch: yes";
		stream << "\nFields: " << DescribeOverrideFields(*override_entry);
	}

	return FString(stream.str());
}

void StructureOverrideService::OnStructurePlaced(APrimalStructure* structure)
{
	if (structure == nullptr)
	{
		return;
	}

	const auto registry = GetRegistrySnapshot();
	if (!registry || registry->overrides.empty())
	{
		return;
	}

	const std::string blueprint = GetStructureBlueprint(structure);
	if (blueprint.empty())
	{
		return;
	}

	const StructureOverride* override_entry = registry->FindOverride(blueprint);
	if (override_entry == nullptr)
	{
		return;
	}

	if (!MarkProcessedForFrame(structure))
	{
		return;
	}

	ApplyOverride(structure, *override_entry, true);
}

void StructureOverrideService::Shutdown()
{
	ArkApi::GetCommands().RemoveOnTickCallback(kPendingFlushCallbackId);
	ArkApi::GetCommands().RemoveOnTickCallback(kProcessedFrameClearCallbackId);

	std::lock_guard<std::mutex> lock(mutex_);
	pending_applications_.clear();
	processed_this_frame_.clear();
	warning_once_keys_.clear();
	pending_flush_scheduled_ = false;
	processed_frame_clear_scheduled_ = false;
}

FString StructureOverrideService::ReloadConfigInternal(const bool startup)
{
	const ConfigLoadResult load_result = config_service_.Load();
	if (!load_result.success)
	{
		Log::GetLog()->error("Failed to load ExoStructures config from {}", config_service_.GetPath().string());
		for (const auto& error : load_result.errors)
		{
			Log::GetLog()->error("Config validation error: {}", error);
		}

		if (startup)
		{
			Log::GetLog()->warn("ExoStructures started with an empty override registry");
			return "ExoStructures config failed to load. No overrides are active.";
		}

		return BuildConfigFailureReply("reload", load_result.errors, true);
	}

	{
		std::lock_guard<std::mutex> lock(mutex_);
		active_registry_ = load_result.registry;
		warning_once_keys_.clear();
	}

	if (startup)
	{
		Log::GetLog()->info(
			"Loaded ExoStructures config from {} with {} override(s) and {} field value(s)",
			config_service_.GetPath().string(),
			load_result.registry->overrides.size(),
			load_result.registry->GetFieldCount());

		return BuildConfigSuccessReply("loaded", *load_result.registry);
	}

	Log::GetLog()->info(
		"Reloaded ExoStructures config from {} with {} override(s) and {} field value(s)",
		config_service_.GetPath().string(),
		load_result.registry->overrides.size(),
		load_result.registry->GetFieldCount());

	return BuildConfigSuccessReply("reloaded", *load_result.registry);
}

std::shared_ptr<const OverrideRegistry> StructureOverrideService::GetRegistrySnapshot()
{
	std::lock_guard<std::mutex> lock(mutex_);
	return active_registry_;
}

std::string StructureOverrideService::GetStructureBlueprint(APrimalStructure* structure) const
{
	if (structure == nullptr || structure->ClassField() == nullptr)
	{
		return {};
	}

	FString class_path;
	structure->ClassField()->GetPathName(&class_path, nullptr);

	std::string normalization_error;
	std::string blueprint = ConfigService::NormalizeBlueprintPath(class_path.ToString(), &normalization_error);
	if (!normalization_error.empty())
	{
		Log::GetLog()->warn(
			"Unable to normalize runtime structure class path '{}': {}",
			class_path.ToString(),
			normalization_error);
		return {};
	}

	return blueprint;
}

bool StructureOverrideService::MarkProcessedForFrame(APrimalStructure* structure)
{
	const auto object_key = reinterpret_cast<uintptr_t>(structure);

	std::lock_guard<std::mutex> lock(mutex_);
	const auto inserted = processed_this_frame_.insert(object_key).second;
	if (inserted && !processed_frame_clear_scheduled_)
	{
		processed_frame_clear_scheduled_ = true;
		ArkApi::GetCommands().AddOnTickCallback(kProcessedFrameClearCallbackId, [this](float)
		{
			ArkApi::GetCommands().RemoveOnTickCallback(kProcessedFrameClearCallbackId);

			std::lock_guard<std::mutex> callback_lock(mutex_);
			processed_this_frame_.clear();
			processed_frame_clear_scheduled_ = false;
		});
	}

	return inserted;
}

void StructureOverrideService::QueuePendingApplication(
	APrimalStructure* structure,
	const StructureOverride& override_entry)
{
	PendingApplication pending;
	pending.structure = GetWeakReference(structure);
	pending.override_entry = override_entry;

	{
		std::lock_guard<std::mutex> lock(mutex_);
		pending_applications_.push_back(std::move(pending));
	}

	SchedulePendingFlush();
}

void StructureOverrideService::SchedulePendingFlush()
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (pending_flush_scheduled_)
	{
		return;
	}

	pending_flush_scheduled_ = true;
	ArkApi::GetCommands().AddOnTickCallback(kPendingFlushCallbackId, [this](float)
	{
		ArkApi::GetCommands().RemoveOnTickCallback(kPendingFlushCallbackId);
		FlushPendingApplications();
	});
}

void StructureOverrideService::FlushPendingApplications()
{
	std::vector<PendingApplication> pending;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		pending.swap(pending_applications_);
		pending_flush_scheduled_ = false;
	}

	for (PendingApplication& application : pending)
	{
		APrimalStructure* structure = application.structure.Get();
		if (structure == nullptr)
		{
			continue;
		}

		ApplyOverride(structure, application.override_entry, false);
	}
}

void StructureOverrideService::ApplyOverride(
	APrimalStructure* structure,
	const StructureOverride& override_entry,
	const bool allow_defer)
{
	if (structure == nullptr)
	{
		return;
	}

	ApplyContext context;
	context.structure = structure;
	context.allow_defer = allow_defer;

	bool pending_needed = false;

	for (const auto& definition : GetFieldDefinitions())
	{
		const auto field_iterator = override_entry.values.find(definition.name);
		if (field_iterator == override_entry.values.end())
		{
			continue;
		}

		const ApplyResult apply_result = definition.apply(context, field_iterator->second);
		switch (apply_result.kind)
		{
		case ApplyResultKind::Applied:
			break;
		case ApplyResultKind::Deferred:
			pending_needed = true;
			break;
		case ApplyResultKind::Warning:
			WarnOnce(
				std::string(definition.name) + ":" + override_entry.blueprint,
				"Field '" + std::string(definition.name) + "' skipped for "
				+ override_entry.blueprint + " because it " + apply_result.warning_reason);
			break;
		}
	}

	if (context.inventory_dirty && context.inventory != nullptr)
	{
		context.inventory->InventoryRefresh();
	}

	if (context.force_net_update)
	{
		structure->ForceNetUpdate(false, true, false);
	}

	if (pending_needed && allow_defer)
	{
		QueuePendingApplication(structure, override_entry);
	}
}

FString StructureOverrideService::BuildConfigFailureReply(
	const std::string& action,
	const std::vector<std::string>& errors,
	const bool keep_previous) const
{
	std::ostringstream stream;
	stream << "ExoStructures " << action << " failed with " << errors.size() << " validation error(s).";
	if (keep_previous)
	{
		stream << " Previous config kept.";
	}

	for (const auto& error : errors)
	{
		stream << "\n- " << error;
	}

	return FString(stream.str());
}

FString StructureOverrideService::BuildConfigSuccessReply(
	const std::string& action,
	const OverrideRegistry& registry) const
{
	std::ostringstream stream;
	stream << "ExoStructures " << action << " " << registry.overrides.size()
		<< " override(s) with " << registry.GetFieldCount() << " configured field(s).";
	return FString(stream.str());
}

void StructureOverrideService::WarnOnce(const std::string& key, const std::string& message)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (!warning_once_keys_.insert(key).second)
	{
		return;
	}

	Log::GetLog()->warn("{}", message);
}
} // namespace ExoStructures
