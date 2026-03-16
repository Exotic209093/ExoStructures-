#pragma once

#include <string>
#include <vector>

#include <json.hpp>

#include "Config.h"

struct APrimalStructure;
struct APrimalStructureItemContainer;
struct APrimalStructureItemContainer_CropPlot;
struct UPrimalInventoryComponent;

namespace ExoStructures
{
enum class ApplyResultKind
{
	Applied,
	Deferred,
	Warning
};

struct ApplyContext
{
	APrimalStructure* structure = nullptr;
	APrimalStructureItemContainer* item_container = nullptr;
	APrimalStructureItemContainer_CropPlot* crop_plot = nullptr;
	UPrimalInventoryComponent* inventory = nullptr;
	bool allow_defer = true;
	bool any_applied = false;
	bool inventory_dirty = false;
	bool force_net_update = false;
};

struct ApplyResult
{
	ApplyResultKind kind = ApplyResultKind::Applied;
	const char* warning_reason = nullptr;
};

struct FieldDefinition
{
	const char* name = nullptr;
	bool (*parse)(const nlohmann::json& input, FieldValue& out_value, std::string& error_message) = nullptr;
	ApplyResult (*apply)(ApplyContext& context, const FieldValue& value) = nullptr;
};

const std::vector<FieldDefinition>& GetFieldDefinitions();
const FieldDefinition* FindFieldDefinition(const std::string& name);
std::vector<std::string> GetKnownFieldNames();
std::string FormatFieldValue(const FieldValue& value);
std::string DescribeOverrideFields(const StructureOverride& override_entry);
} // namespace ExoStructures
