#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace ExoStructures
{
using FieldValue = std::variant<float, int, std::string>;

struct StructureOverride
{
	std::string blueprint;
	std::unordered_map<std::string, FieldValue> values;
};

struct OverrideRegistry
{
	int version = 1;
	std::unordered_map<std::string, StructureOverride> overrides;

	size_t GetFieldCount() const
	{
		size_t count = 0;
		for (const auto& [unused_blueprint, override_entry] : overrides)
		{
			static_cast<void>(unused_blueprint);
			count += override_entry.values.size();
		}

		return count;
	}

	const StructureOverride* FindOverride(const std::string& blueprint) const
	{
		const auto iterator = overrides.find(blueprint);
		return iterator != overrides.end() ? &iterator->second : nullptr;
	}
};

struct ConfigLoadResult
{
	bool success = false;
	std::shared_ptr<const OverrideRegistry> registry;
	std::vector<std::string> errors;
};

class ConfigService
{
public:
	explicit ConfigService(std::filesystem::path config_path);

	ConfigLoadResult Load() const;
	const std::filesystem::path& GetPath() const;

	static std::string NormalizeBlueprintPath(const std::string& value, std::string* error_message = nullptr);

private:
	std::filesystem::path config_path_;
};
} // namespace ExoStructures
