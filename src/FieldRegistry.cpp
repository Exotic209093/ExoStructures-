#include "FieldRegistry.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>

#include <API/ARK/Ark.h>

namespace
{
using json = nlohmann::json;

constexpr char kRequiresInventoryStructure[] = "requires an inventory-capable structure";
constexpr char kRequiresCropPlotStructure[] = "requires a crop plot structure";
constexpr char kInventoryUnavailableAfterDefer[] = "could not access the inventory component after the deferred apply";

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

bool ParseFloatInRange(
	const json& input,
	const float min_value,
	const bool min_inclusive,
	const std::optional<float> max_value,
	const bool max_inclusive,
	ExoStructures::FieldValue& out_value,
	std::string& error_message,
	const char* description)
{
	if (!input.is_number())
	{
		error_message = description;
		return false;
	}

	const double numeric_value = input.get<double>();
	if (!std::isfinite(numeric_value) || numeric_value > static_cast<double>((std::numeric_limits<float>::max)()))
	{
		error_message = description;
		return false;
	}

	const auto within_min = min_inclusive ? numeric_value >= min_value : numeric_value > min_value;
	if (!within_min)
	{
		error_message = description;
		return false;
	}

	if (max_value.has_value())
	{
		const auto within_max = max_inclusive ? numeric_value <= *max_value : numeric_value < *max_value;
		if (!within_max)
		{
			error_message = description;
			return false;
		}
	}

	out_value = static_cast<float>(numeric_value);
	error_message.clear();
	return true;
}

bool ParseIntegralInRange(
	const json& input,
	const int min_value,
	const bool min_inclusive,
	const std::optional<int> max_value,
	const bool max_inclusive,
	ExoStructures::FieldValue& out_value,
	std::string& error_message,
	const char* description)
{
	if (!input.is_number())
	{
		error_message = description;
		return false;
	}

	const double numeric_value = input.get<double>();
	if (!std::isfinite(numeric_value)
		|| std::floor(numeric_value) != numeric_value
		|| numeric_value > static_cast<double>((std::numeric_limits<int>::max)()))
	{
		error_message = description;
		return false;
	}

	const auto integral_value = static_cast<int>(numeric_value);
	const auto within_min = min_inclusive ? integral_value >= min_value : integral_value > min_value;
	if (!within_min)
	{
		error_message = description;
		return false;
	}

	if (max_value.has_value())
	{
		const auto within_max = max_inclusive ? integral_value <= *max_value : integral_value < *max_value;
		if (!within_max)
		{
			error_message = description;
			return false;
		}
	}

	out_value = integral_value;
	error_message.clear();
	return true;
}

bool ParsePositiveFloat(const json& input, ExoStructures::FieldValue& out_value, std::string& error_message)
{
	return ParseFloatInRange(
		input,
		0.0f,
		false,
		std::nullopt,
		true,
		out_value,
		error_message,
		"must be a finite number greater than 0");
}

bool ParseNonNegativeFloat(const json& input, ExoStructures::FieldValue& out_value, std::string& error_message)
{
	return ParseFloatInRange(
		input,
		0.0f,
		true,
		std::nullopt,
		true,
		out_value,
		error_message,
		"must be a finite number greater than or equal to 0");
}

bool ParsePositiveInt(const json& input, ExoStructures::FieldValue& out_value, std::string& error_message)
{
	return ParseIntegralInRange(
		input,
		0,
		false,
		std::nullopt,
		true,
		out_value,
		error_message,
		"must be a positive integer");
}

bool ParsePercent(const json& input, ExoStructures::FieldValue& out_value, std::string& error_message)
{
	return ParseFloatInRange(
		input,
		0.0f,
		true,
		100.0f,
		true,
		out_value,
		error_message,
		"must be a finite number between 0 and 100");
}

bool ParseNonEmptyString(const json& input, ExoStructures::FieldValue& out_value, std::string& error_message)
{
	if (!input.is_string())
	{
		error_message = "must be a non-empty string";
		return false;
	}

	std::string string_value = Trim(input.get<std::string>());
	if (string_value.empty())
	{
		error_message = "must be a non-empty string";
		return false;
	}

	out_value = std::move(string_value);
	error_message.clear();
	return true;
}

float GetFloat(const ExoStructures::FieldValue& value)
{
	return std::get<float>(value);
}

int GetInt(const ExoStructures::FieldValue& value)
{
	return std::get<int>(value);
}

const std::string& GetString(const ExoStructures::FieldValue& value)
{
	return std::get<std::string>(value);
}

ExoStructures::ApplyResult Applied(ExoStructures::ApplyContext& context, const bool inventory_dirty = false)
{
	context.any_applied = true;
	context.force_net_update = true;
	context.inventory_dirty = context.inventory_dirty || inventory_dirty;
	return {};
}

ExoStructures::ApplyResult Deferred()
{
	return { ExoStructures::ApplyResultKind::Deferred, nullptr };
}

ExoStructures::ApplyResult Warning(const char* reason)
{
	return { ExoStructures::ApplyResultKind::Warning, reason };
}

enum class ComponentStatus
{
	Ready,
	Deferred,
	Warning
};

ComponentStatus AcquireItemContainer(
	ExoStructures::ApplyContext& context,
	APrimalStructureItemContainer*& item_container,
	const char*& warning_message)
{
	if (context.item_container == nullptr
		&& context.structure != nullptr
		&& context.structure->IsA(APrimalStructureItemContainer::StaticClass()))
	{
		context.item_container = static_cast<APrimalStructureItemContainer*>(context.structure);
	}

	item_container = context.item_container;
	if (item_container == nullptr)
	{
		warning_message = kRequiresInventoryStructure;
		return ComponentStatus::Warning;
	}

	return ComponentStatus::Ready;
}

ComponentStatus AcquireInventory(
	ExoStructures::ApplyContext& context,
	UPrimalInventoryComponent*& inventory,
	const char*& warning_message)
{
	APrimalStructureItemContainer* item_container = nullptr;
	const auto item_container_status = AcquireItemContainer(context, item_container, warning_message);
	if (item_container_status != ComponentStatus::Ready)
	{
		return item_container_status;
	}

	if (context.inventory == nullptr)
	{
		context.inventory = item_container->MyInventoryComponentField();
	}

	inventory = context.inventory;
	if (inventory == nullptr)
	{
		if (context.allow_defer)
		{
			return ComponentStatus::Deferred;
		}

		warning_message = kInventoryUnavailableAfterDefer;
		return ComponentStatus::Warning;
	}

	return ComponentStatus::Ready;
}

ComponentStatus AcquireCropPlot(
	ExoStructures::ApplyContext& context,
	APrimalStructureItemContainer_CropPlot*& crop_plot,
	const char*& warning_message)
{
	APrimalStructureItemContainer* item_container = nullptr;
	const auto item_container_status = AcquireItemContainer(context, item_container, warning_message);
	if (item_container_status != ComponentStatus::Ready)
	{
		return item_container_status;
	}

	if (context.crop_plot == nullptr
		&& item_container->IsA(APrimalStructureItemContainer_CropPlot::StaticClass()))
	{
		context.crop_plot = static_cast<APrimalStructureItemContainer_CropPlot*>(item_container);
	}

	crop_plot = context.crop_plot;
	if (crop_plot == nullptr)
	{
		warning_message = kRequiresCropPlotStructure;
		return ComponentStatus::Warning;
	}

	return ComponentStatus::Ready;
}

ExoStructures::ApplyResult FromComponentStatus(const ComponentStatus status, const char* warning_message)
{
	switch (status)
	{
	case ComponentStatus::Ready:
		return {};
	case ComponentStatus::Deferred:
		return Deferred();
	case ComponentStatus::Warning:
	default:
		return Warning(warning_message);
	}
}

float PercentToFraction(const ExoStructures::FieldValue& value)
{
	return GetFloat(value) / 100.0f;
}

ExoStructures::ApplyResult ApplyHealth(ExoStructures::ApplyContext& context, const ExoStructures::FieldValue& value)
{
	const float hp = GetFloat(value);
	context.structure->SetMaxHealth(hp);
	context.structure->SetHealth(hp);
	context.structure->ReplicatedHealthField() = hp;
	context.structure->LastReplicatedHealthField() = hp;
	context.structure->UpdatedHealth(true);
	return Applied(context);
}

ExoStructures::ApplyResult ApplySlots(ExoStructures::ApplyContext& context, const ExoStructures::FieldValue& value)
{
	UPrimalInventoryComponent* inventory = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireInventory(context, inventory, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	const int slot_count = GetInt(value);
	inventory->NumSlotsField() = slot_count;
	inventory->MaxInventoryItemsField() = slot_count;
	inventory->AbsoluteMaxInventoryItemsField() = slot_count;
	context.item_container->MaxItemCountField() = slot_count;
	return Applied(context, true);
}

ExoStructures::ApplyResult ApplyDecaySeconds(ExoStructures::ApplyContext& context, const ExoStructures::FieldValue& value)
{
	context.structure->DecayDestructionPeriodField() = GetFloat(value);
	return Applied(context);
}

ExoStructures::ApplyResult ApplyDecayMultiplier(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	context.structure->DecayDestructionPeriodMultiplierField() = GetFloat(value);
	return Applied(context);
}

ExoStructures::ApplyResult ApplyRepairInterval(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	context.structure->RepairCheckIntervalField() = GetFloat(value);
	return Applied(context);
}

ExoStructures::ApplyResult ApplyRepairPercent(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	context.structure->RepairPercentPerIntervalField() = PercentToFraction(value);
	return Applied(context);
}

ExoStructures::ApplyResult ApplyDemolishPercent(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	context.structure->DemolishGiveItemCraftingResourcePercentageField() = PercentToFraction(value);
	return Applied(context);
}

ExoStructures::ApplyResult ApplyMaxInventoryWeight(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	UPrimalInventoryComponent* inventory = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireInventory(context, inventory, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	inventory->MaxInventoryWeightField() = GetFloat(value);
	return Applied(context, true);
}

ExoStructures::ApplyResult ApplyCraftingSpeed(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	UPrimalInventoryComponent* inventory = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireInventory(context, inventory, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	inventory->CraftingItemSpeedField() = GetFloat(value);
	return Applied(context, true);
}

ExoStructures::ApplyResult ApplyMaxCraftQueue(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	UPrimalInventoryComponent* inventory = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireInventory(context, inventory, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	inventory->MaxItemCraftQueueEntriesField() = GetInt(value);
	return Applied(context, true);
}

ExoStructures::ApplyResult ApplyRemoteViewDistance(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	UPrimalInventoryComponent* inventory = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireInventory(context, inventory, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	inventory->MaxRemoteInventoryViewingDistanceField() = GetFloat(value);
	return Applied(context, true);
}

ExoStructures::ApplyResult ApplyFuelConsumptionMultiplier(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	APrimalStructureItemContainer* item_container = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireItemContainer(context, item_container, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	const float multiplier = GetFloat(value);
	item_container->FuelConsumptionIntervalsMultiplierField() = multiplier;
	item_container->SinglePlayerFuelConsumptionIntervalsMultiplierField() = multiplier;
	return Applied(context);
}

ExoStructures::ApplyResult ApplyPoweredRange(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	APrimalStructureItemContainer* item_container = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireItemContainer(context, item_container, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	item_container->PoweredNearbyStructureRangeField() = GetFloat(value);
	return Applied(context);
}

ExoStructures::ApplyResult ApplySolarRefreshInterval(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	APrimalStructureItemContainer* item_container = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireItemContainer(context, item_container, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	const float interval = GetFloat(value);
	item_container->SolarRefreshIntervalMinField() = interval;
	item_container->SolarRefreshIntervalMaxField() = interval;
	item_container->SolarRefreshIntervalField() = interval;
	return Applied(context);
}

ExoStructures::ApplyResult ApplyCropRefreshInterval(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	APrimalStructureItemContainer_CropPlot* crop_plot = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireCropPlot(context, crop_plot, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	const float interval = GetFloat(value);
	crop_plot->CropRefreshIntervalMinField() = interval;
	crop_plot->CropRefreshIntervalMaxField() = interval;
	crop_plot->CropRefreshIntervalField() = interval;
	return Applied(context);
}

ExoStructures::ApplyResult ApplyFertilizerConsumptionMultiplier(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	APrimalStructureItemContainer_CropPlot* crop_plot = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireCropPlot(context, crop_plot, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	crop_plot->FertilizerConsumptionRateMultiplierField() = GetFloat(value);
	return Applied(context);
}

ExoStructures::ApplyResult ApplyInventoryNameOverride(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	UPrimalInventoryComponent* inventory = nullptr;
	const char* warning_message = nullptr;
	const auto status = AcquireInventory(context, inventory, warning_message);
	if (status != ComponentStatus::Ready)
	{
		return FromComponentStatus(status, warning_message);
	}

	inventory->InventoryNameOverrideField() = FString(GetString(value));
	return Applied(context, true);
}

ExoStructures::ApplyResult ApplyPlacementMaxRange(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	context.structure->PlacementMaxRangeField() = GetFloat(value);
	return Applied(context);
}

ExoStructures::ApplyResult ApplyMaxSnapRange(
	ExoStructures::ApplyContext& context,
	const ExoStructures::FieldValue& value)
{
	context.structure->MaxSnapLocRangeField() = GetFloat(value);
	return Applied(context);
}

std::string FormatFloat(const float value)
{
	std::ostringstream stream;
	stream << std::fixed << std::setprecision(4) << value;

	std::string text = stream.str();
	while (!text.empty() && text.back() == '0')
	{
		text.pop_back();
	}

	if (!text.empty() && text.back() == '.')
	{
		text.pop_back();
	}

	if (text.empty())
	{
		return "0";
	}

	return text;
}

std::string QuoteString(const std::string& value)
{
	std::string escaped;
	escaped.reserve(value.size() + 2);
	escaped.push_back('"');

	for (const char character : value)
	{
		if (character == '"' || character == '\\')
		{
			escaped.push_back('\\');
		}

		escaped.push_back(character);
	}

	escaped.push_back('"');
	return escaped;
}

std::vector<ExoStructures::FieldDefinition> BuildFieldDefinitions()
{
	return {
		{ "hp", &ParsePositiveFloat, &ApplyHealth },
		{ "slots", &ParsePositiveInt, &ApplySlots },
		{ "decay_seconds", &ParsePositiveFloat, &ApplyDecaySeconds },
		{ "decay_multiplier", &ParseNonNegativeFloat, &ApplyDecayMultiplier },
		{ "repair_interval_seconds", &ParsePositiveFloat, &ApplyRepairInterval },
		{ "repair_percent_per_interval", &ParsePercent, &ApplyRepairPercent },
		{ "demolish_resource_return_percent", &ParsePercent, &ApplyDemolishPercent },
		{ "max_inventory_weight", &ParsePositiveFloat, &ApplyMaxInventoryWeight },
		{ "crafting_speed", &ParseNonNegativeFloat, &ApplyCraftingSpeed },
		{ "max_craft_queue", &ParsePositiveInt, &ApplyMaxCraftQueue },
		{ "remote_view_distance", &ParsePositiveFloat, &ApplyRemoteViewDistance },
		{ "fuel_consumption_multiplier", &ParseNonNegativeFloat, &ApplyFuelConsumptionMultiplier },
		{ "powered_range", &ParsePositiveFloat, &ApplyPoweredRange },
		{ "solar_refresh_interval_seconds", &ParsePositiveFloat, &ApplySolarRefreshInterval },
		{ "crop_refresh_interval_seconds", &ParsePositiveFloat, &ApplyCropRefreshInterval },
		{ "fertilizer_consumption_multiplier", &ParseNonNegativeFloat, &ApplyFertilizerConsumptionMultiplier },
		{ "inventory_name_override", &ParseNonEmptyString, &ApplyInventoryNameOverride },
		{ "placement_max_range", &ParsePositiveFloat, &ApplyPlacementMaxRange },
		{ "max_snap_range", &ParsePositiveFloat, &ApplyMaxSnapRange }
	};
}
} // namespace

namespace ExoStructures
{
const std::vector<FieldDefinition>& GetFieldDefinitions()
{
	static const auto definitions = BuildFieldDefinitions();
	return definitions;
}

const FieldDefinition* FindFieldDefinition(const std::string& name)
{
	const auto& definitions = GetFieldDefinitions();
	const auto iterator = std::find_if(definitions.begin(), definitions.end(), [&name](const FieldDefinition& definition)
	{
		return definition.name == name;
	});

	return iterator != definitions.end() ? &(*iterator) : nullptr;
}

std::vector<std::string> GetKnownFieldNames()
{
	std::vector<std::string> names;
	names.reserve(GetFieldDefinitions().size());

	for (const auto& definition : GetFieldDefinitions())
	{
		names.emplace_back(definition.name);
	}

	return names;
}

std::string FormatFieldValue(const FieldValue& value)
{
	if (std::holds_alternative<float>(value))
	{
		return FormatFloat(std::get<float>(value));
	}

	if (std::holds_alternative<int>(value))
	{
		return std::to_string(std::get<int>(value));
	}

	return QuoteString(std::get<std::string>(value));
}

std::string DescribeOverrideFields(const StructureOverride& override_entry)
{
	std::ostringstream stream;
	bool first = true;

	for (const auto& definition : GetFieldDefinitions())
	{
		const auto field_iterator = override_entry.values.find(definition.name);
		if (field_iterator == override_entry.values.end())
		{
			continue;
		}

		if (!first)
		{
			stream << ", ";
		}

		first = false;
		stream << definition.name << '=' << FormatFieldValue(field_iterator->second);
	}

	return first ? std::string("(none)") : stream.str();
}
} // namespace ExoStructures
