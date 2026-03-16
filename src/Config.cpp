#include "Config.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <fstream>
#include <unordered_set>

#include <json.hpp>

#include "FieldRegistry.h"

namespace
{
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

bool StartsWithInsensitive(const std::string& value, const std::string& prefix)
{
	if (value.size() < prefix.size())
	{
		return false;
	}

	return ToLowerAscii(value.substr(0, prefix.size())) == ToLowerAscii(prefix);
}

bool EndsWithInsensitive(const std::string& value, const std::string& suffix)
{
	if (value.size() < suffix.size())
	{
		return false;
	}

	return ToLowerAscii(value.substr(value.size() - suffix.size())) == ToLowerAscii(suffix);
}

void AddError(std::vector<std::string>& errors, const std::string& message)
{
	errors.push_back(message);
}

const std::unordered_set<std::string>& GetAllowedOverrideKeys()
{
	static const auto allowed_keys = []()
	{
		std::unordered_set<std::string> keys{ "blueprint" };
		for (const auto& field_name : ExoStructures::GetKnownFieldNames())
		{
			keys.insert(field_name);
		}

		return keys;
	}();

	return allowed_keys;
}

bool ValidateObjectKeys(
	const nlohmann::json& object,
	const std::unordered_set<std::string>& allowed_keys,
	std::vector<std::string>& errors,
	const std::string& context)
{
	bool valid = true;

	for (const auto& [key, unused_value] : object.items())
	{
		static_cast<void>(unused_value);

		if (allowed_keys.find(key) == allowed_keys.end())
		{
			AddError(errors, context + " contains unknown field '" + key + "'");
			valid = false;
		}
	}

	return valid;
}
} // namespace

namespace ExoStructures
{
ConfigService::ConfigService(std::filesystem::path config_path)
	: config_path_(std::move(config_path))
{
}

ConfigLoadResult ConfigService::Load() const
{
	ConfigLoadResult result;

	std::ifstream file(config_path_);
	if (!file.is_open())
	{
		AddError(result.errors, "Config file not found: " + config_path_.string());
		return result;
	}

	nlohmann::json root;
	try
	{
		file >> root;
	}
	catch (const std::exception& exception)
	{
		AddError(result.errors, "Failed to parse JSON: " + std::string(exception.what()));
		return result;
	}

	if (!root.is_object())
	{
		AddError(result.errors, "Root config value must be a JSON object");
		return result;
	}

	ValidateObjectKeys(root, { "version", "overrides" }, result.errors, "Root config");

	if (!root.contains("version"))
	{
		AddError(result.errors, "Root config is missing required field 'version'");
	}
	else if (!root["version"].is_number_integer())
	{
		AddError(result.errors, "Field 'version' must be an integer");
	}
	else if (root["version"].get<int>() != 1)
	{
		AddError(result.errors, "Field 'version' must be set to 1 for this plugin version");
	}

	if (!root.contains("overrides"))
	{
		AddError(result.errors, "Root config is missing required field 'overrides'");
	}
	else if (!root["overrides"].is_array())
	{
		AddError(result.errors, "Field 'overrides' must be an array");
	}

	auto registry = std::make_shared<OverrideRegistry>();
	std::unordered_set<std::string> seen_blueprints;

	if (root.contains("overrides") && root["overrides"].is_array())
	{
		for (size_t index = 0; index < root["overrides"].size(); ++index)
		{
			const auto& entry = root["overrides"][index];
			const auto context = "Override entry #" + std::to_string(index);

			if (!entry.is_object())
			{
				AddError(result.errors, context + " must be a JSON object");
				continue;
			}

			ValidateObjectKeys(entry, GetAllowedOverrideKeys(), result.errors, context);

			if (!entry.contains("blueprint"))
			{
				AddError(result.errors, context + " is missing required field 'blueprint'");
				continue;
			}

			if (!entry["blueprint"].is_string())
			{
				AddError(result.errors, context + " field 'blueprint' must be a string");
				continue;
			}

			std::string normalization_error;
			std::string normalized_blueprint = NormalizeBlueprintPath(
				entry["blueprint"].get<std::string>(), &normalization_error);

			if (!normalization_error.empty())
			{
				AddError(result.errors, context + " field 'blueprint' " + normalization_error);
				continue;
			}

			if (!seen_blueprints.insert(normalized_blueprint).second)
			{
				AddError(result.errors, context + " duplicates blueprint path '" + normalized_blueprint + "'");
				continue;
			}

			StructureOverride override_entry;
			override_entry.blueprint = normalized_blueprint;

			for (const auto& [key, value] : entry.items())
			{
				if (key == "blueprint")
				{
					continue;
				}

				const auto* definition = FindFieldDefinition(key);
				if (definition == nullptr)
				{
					continue;
				}

				FieldValue parsed_value;
				std::string parse_error;
				if (!definition->parse(value, parsed_value, parse_error))
				{
					AddError(result.errors, context + " field '" + key + "' " + parse_error);
					continue;
				}

				override_entry.values.emplace(definition->name, std::move(parsed_value));
			}

			if (override_entry.values.empty())
			{
				AddError(result.errors, context + " must define at least one modifier field");
				continue;
			}

			registry->overrides.emplace(override_entry.blueprint, override_entry);
		}
	}

	if (!result.errors.empty())
	{
		return result;
	}

	result.success = true;
	result.registry = registry;
	return result;
}

const std::filesystem::path& ConfigService::GetPath() const
{
	return config_path_;
}

std::string ConfigService::NormalizeBlueprintPath(const std::string& value, std::string* error_message)
{
	auto fail = [error_message](const std::string& message) -> std::string
	{
		if (error_message != nullptr)
		{
			*error_message = message;
		}

		return {};
	};

	std::string normalized = Trim(value);
	if (normalized.empty())
	{
		return fail("cannot be empty");
	}

	std::replace(normalized.begin(), normalized.end(), '\\', '/');

	for (const std::string prefix : { "BlueprintGeneratedClass'", "Blueprint'", "Class'" })
	{
		if (StartsWithInsensitive(normalized, prefix))
		{
			normalized = normalized.substr(prefix.size());
			break;
		}
	}

	if (!normalized.empty() && normalized.front() == '\'')
	{
		normalized.erase(normalized.begin());
	}

	if (!normalized.empty() && normalized.back() == '\'')
	{
		normalized.pop_back();
	}

	const auto dot_position = normalized.rfind('.');
	if (dot_position == std::string::npos || dot_position == 0 || dot_position == normalized.size() - 1)
	{
		return fail("must use a full asset or class path like /Game/Path/Object.Object_C");
	}

	std::string package_name = normalized.substr(0, dot_position);
	std::string object_name = normalized.substr(dot_position + 1);

	if (package_name.empty() || object_name.empty())
	{
		return fail("must use a full asset or class path like /Game/Path/Object.Object_C");
	}

	if (!EndsWithInsensitive(object_name, "_c"))
	{
		object_name += "_C";
	}

	normalized = package_name + "." + object_name;
	normalized = ToLowerAscii(normalized);

	if (error_message != nullptr)
	{
		error_message->clear();
	}

	return normalized;
}
} // namespace ExoStructures
