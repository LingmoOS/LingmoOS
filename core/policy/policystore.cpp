// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "policystore.h"

#include "base/file.h"
#include "base/strings.h"
#include "base/uuid.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace Lingmo::Policy {

namespace {

namespace fs = std::filesystem;
namespace strings = Lingmo::base::strings;

constexpr char kErrorInvalidArgs[] = "org.lingmo.Policy.Error.InvalidArgs";
constexpr char kErrorInvalidValue[] = "org.lingmo.Policy.Error.InvalidValue";
constexpr char kErrorNotFound[] = "org.lingmo.Policy.Error.NotFound";
constexpr char kErrorIO[] = "org.lingmo.Policy.Error.IO";
constexpr char kErrorInvalidTransaction[] = "org.lingmo.Policy.Error.InvalidTransaction";
constexpr size_t kRetainedTransactions = 32;
constexpr char kLocalGpoId[] = "gpo-local";

template<typename T>
Result<T> failure(std::string name, std::string message)
{
    return Result<T>{std::nullopt, Error{std::move(name), std::move(message)}};
}

template<typename T>
Result<T> success(T value)
{
    return Result<T>{std::move(value), Error{}};
}

std::string trim(std::string_view text)
{
    return std::string(strings::trimmed(text));
}

bool parseBool(std::string_view text, bool &out)
{
    if (text == "true") {
        out = true;
        return true;
    }
    if (text == "false") {
        out = false;
        return true;
    }
    return false;
}

std::string boolText(bool value)
{
    return value ? "true" : "false";
}

bool containsControl(std::string_view text)
{
    return std::any_of(text.begin(), text.end(), [](unsigned char c) {
        return c == '\n' || c == '\r' || c == '\0';
    });
}

bool validGpoId(const std::string &id)
{
    if (!strings::startsWith(id, "gpo-") || id.size() <= 4 || id.size() > 80)
        return false;
    for (char c : id) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-'))
            return false;
    }
    return true;
}

bool validToken(std::string_view text)
{
    if (text.empty() || text.size() > 64)
        return false;
    for (char c : text) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
            return false;
    }
    return true;
}

bool validPolicyKey(const std::string &id)
{
    if (id.empty() || id.size() > 200)
        return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
    });
}

bool validFeatureId(const std::string &id)
{
    static constexpr std::string_view kPrefix = "org.lingmo.feature.";
    if (!strings::startsWith(id, kPrefix))
        return false;
    const std::string rest = id.substr(kPrefix.size());
    const auto dot = rest.rfind('.');
    if (dot == std::string::npos)
        return false;
    return validToken(rest.substr(0, dot)) && validToken(rest.substr(dot + 1));
}

struct IniEntry
{
    std::string section;
    std::string key;
    std::string value;
};

bool parseIni(std::string_view text, std::vector<IniEntry> &entries, std::string &error)
{
    std::istringstream input{std::string(text)};
    std::string line;
    std::string section;
    int lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const std::string stripped = trim(line);
        if (stripped.empty() || stripped[0] == '#' || stripped[0] == ';')
            continue;
        if (stripped.front() == '[') {
            if (stripped.back() != ']' || stripped.size() < 2) {
                error = "Malformed section at line " + std::to_string(lineNumber);
                return false;
            }
            section = trim(std::string_view(stripped).substr(1, stripped.size() - 2));
            if (section.empty()) {
                error = "Empty section at line " + std::to_string(lineNumber);
                return false;
            }
            continue;
        }
        const auto equals = stripped.find('=');
        if (equals == std::string::npos) {
            error = "Malformed entry at line " + std::to_string(lineNumber);
            return false;
        }
        const std::string key = trim(std::string_view(stripped).substr(0, equals));
        const std::string value = trim(std::string_view(stripped).substr(equals + 1));
        if (key.empty()) {
            error = "Empty key at line " + std::to_string(lineNumber);
            return false;
        }
        entries.push_back({section, key, value});
    }
    return true;
}

bool parseScope(std::string_view text, Scope &scope)
{
    if (text == "computer") {
        scope = Scope::Computer;
        return true;
    }
    if (text == "user") {
        scope = Scope::User;
        return true;
    }
    if (text == "both") {
        scope = Scope::Both;
        return true;
    }
    return false;
}

std::string scopeText(Scope scope)
{
    switch (scope) {
    case Scope::Computer:
        return "computer";
    case Scope::User:
        return "user";
    case Scope::Both:
        return "both";
    }
    return "both";
}

bool scopeAllowsHalf(Scope scope, bool computer)
{
    if (scope == Scope::Both)
        return true;
    return computer ? scope == Scope::Computer : scope == Scope::User;
}

bool parseType(std::string_view text, ValueType &type)
{
    if (text == "bool") {
        type = ValueType::Bool;
        return true;
    }
    if (text == "enum") {
        type = ValueType::Enum;
        return true;
    }
    if (text == "int") {
        type = ValueType::Int;
        return true;
    }
    if (text == "string") {
        type = ValueType::String;
        return true;
    }
    if (text == "string-list") {
        type = ValueType::StringList;
        return true;
    }
    if (text == "path") {
        type = ValueType::Path;
        return true;
    }
    return false;
}

bool parseActivation(std::string_view text, Activation &activation)
{
    if (text == "live") {
        activation = Activation::Live;
        return true;
    }
    if (text == "relogin") {
        activation = Activation::Relogin;
        return true;
    }
    if (text == "reboot") {
        activation = Activation::Reboot;
        return true;
    }
    return false;
}

std::string activationText(Activation activation)
{
    switch (activation) {
    case Activation::Live:
        return "live";
    case Activation::Relogin:
        return "relogin";
    case Activation::Reboot:
        return "reboot";
    }
    return "live";
}

std::vector<std::string> splitList(std::string_view text)
{
    std::vector<std::string> result;
    for (const std::string &part : strings::split(text, ',', strings::SplitBehavior::SkipEmptyParts)) {
        const std::string value = trim(part);
        if (!value.empty())
            result.push_back(value);
    }
    return result;
}

std::string joinList(const std::vector<std::string> &values)
{
    std::vector<std::string_view> views;
    views.reserve(values.size());
    for (const std::string &value : values)
        views.push_back(value);
    return strings::join(views, ",");
}

bool validatePolicyValue(const PolicyDefinition &definition, const std::string &value,
                         std::string &message)
{
    if (containsControl(value)) {
        message = "Policy values must be a single line";
        return false;
    }
    switch (definition.type) {
    case ValueType::Bool: {
        bool parsed = false;
        if (!parseBool(value, parsed)) {
            message = "Expected true or false";
            return false;
        }
        return true;
    }
    case ValueType::Enum:
        if (std::find(definition.values.begin(), definition.values.end(), value) ==
            definition.values.end()) {
            message = "Value is not one of the allowed values";
            return false;
        }
        return true;
    case ValueType::Int: {
        const auto parsed = strings::toNumber<int64_t>(value);
        if (!parsed) {
            message = "Expected an integer";
            return false;
        }
        if (definition.minimum && *parsed < *definition.minimum) {
            message = "Value is below the minimum";
            return false;
        }
        if (definition.maximum && *parsed > *definition.maximum) {
            message = "Value is above the maximum";
            return false;
        }
        return true;
    }
    case ValueType::String:
        return true;
    case ValueType::StringList:
        for (const std::string &item : splitList(value)) {
            if (containsControl(item)) {
                message = "List items must be single-line";
                return false;
            }
        }
        return true;
    case ValueType::Path:
        if (value.empty() || value.front() != '/') {
            message = "Expected an absolute path";
            return false;
        }
        return true;
    }
    return false;
}

std::string singleLine(std::string value)
{
    for (char &c : value) {
        if (c == '\n' || c == '\r' || c == '\0')
            c = ' ';
    }
    return value;
}

struct PolicyTarget
{
    bool computer = true;
    bool shared = false;
    std::optional<uint32_t> uid;
};

bool parseUid(const std::string &text, uint32_t &uid)
{
    const auto parsed = strings::toNumber<uint64_t>(text);
    if (!parsed || *parsed > 4294967294ull)
        return false;
    uid = uint32_t(*parsed);
    return true;
}

bool parsePolicyTarget(const std::string &target, PolicyTarget &out)
{
    if (target == "computer") {
        out = {};
        return true;
    }
    if (target == "user" || target == "user:all") {
        out.computer = false;
        out.shared = true;
        out.uid.reset();
        return true;
    }
    const auto colon = target.find(':');
    if (colon != std::string::npos && target.substr(0, colon) == "user") {
        uint32_t uid = 0;
        if (!parseUid(target.substr(colon + 1), uid))
            return false;
        out.computer = false;
        out.shared = false;
        out.uid = uid;
        return true;
    }
    return false;
}

bool parseAssignmentTarget(const std::string &target, std::string &key)
{
    if (target == "computer") {
        key = "computer";
        return true;
    }
    if (target == "user" || target == "user:all") {
        key = "user:all";
        return true;
    }
    const auto colon = target.find(':');
    if (colon != std::string::npos && target.substr(0, colon) == "user") {
        uint32_t uid = 0;
        if (!parseUid(target.substr(colon + 1), uid))
            return false;
        key = "user:" + std::to_string(uid);
        return true;
    }
    return false;
}

bool parseEffectiveTarget(const std::string &target, std::string &key, std::optional<uint32_t> &uid)
{
    uid.reset();
    if (target == "computer") {
        key = "computer";
        return true;
    }
    if (target == "user" || target == "user:all") {
        key = "user:all";
        return true;
    }
    const auto colon = target.find(':');
    if (colon != std::string::npos && target.substr(0, colon) == "user") {
        uint32_t parsed = 0;
        if (!parseUid(target.substr(colon + 1), parsed))
            return false;
        uid = parsed;
        key = "user:" + std::to_string(parsed);
        return true;
    }
    return false;
}

struct Catalog
{
    std::map<std::string, PolicyDefinition> definitions;
    std::map<std::string, FeatureManifest> features;
    std::vector<FeatureManifest> featureList;
};

using Assignments = std::map<std::string, std::vector<Assignment>>;
using Gpos = std::map<std::string, Gpo>;

void appendFile(const fs::path &path, const std::string &contents, std::string &error)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        error = "Cannot write " + path.string();
        return;
    }
    output.write(contents.data(), std::streamsize(contents.size()));
    if (!output)
        error = "Cannot write " + path.string();
}

std::vector<fs::path> configFiles(const fs::path &directory)
{
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code statusError;
        if (!it->is_regular_file(statusError) || statusError)
            continue;
        if (it->path().extension() != ".conf")
            continue;
        files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

bool loadDefinitionsFrom(const fs::path &directory, Catalog &catalog, std::string &error)
{
    if (directory.empty())
        return true;
    std::error_code existsError;
    if (!fs::exists(directory, existsError))
        return true;
    for (const fs::path &file : configFiles(directory)) {
        const auto contents = Lingmo::base::file::read(file.string());
        if (!contents) {
            error = "Cannot read " + file.string();
            return false;
        }
        std::vector<IniEntry> entries;
        if (!parseIni(*contents, entries, error)) {
            error = file.string() + ": " + error;
            return false;
        }
        std::map<std::string, std::map<std::string, std::string>> parsed;
        std::vector<std::string> order;
        for (const IniEntry &entry : entries) {
            if (!strings::startsWith(entry.section, "definition ")) {
                error = file.string() + ": expected [definition <id>] sections";
                return false;
            }
            const std::string id = trim(std::string_view(entry.section).substr(11));
            if (!parsed.contains(id))
                order.push_back(id);
            parsed[id][entry.key] = entry.value;
        }
        for (const std::string &id : order) {
            const auto &properties = parsed[id];
            static const std::set<std::string> known {
                    "category", "type", "scope", "values", "min", "max", "default", "description"};
            for (const auto &[key, value] : properties) {
                if (!known.contains(key)) {
                    error = file.string() + ": unknown definition property '" + key + "'";
                    return false;
                }
            }
            PolicyDefinition definition;
            definition.id = id;
            definition.category = properties.contains("category") ? properties.at("category") : "Other";
            if (!properties.contains("type") ||
                !parseType(properties.at("type"), definition.type)) {
                error = file.string() + ": definition " + id + " has an invalid type";
                return false;
            }
            if (properties.contains("scope")) {
                if (!parseScope(properties.at("scope"), definition.scope)) {
                    error = file.string() + ": definition " + id + " has an invalid scope";
                    return false;
                }
            } else {
                definition.scope = Scope::Both;
            }
            if (properties.contains("values"))
                definition.values = splitList(properties.at("values"));
            if (definition.type == ValueType::Enum && definition.values.empty()) {
                error = file.string() + ": enum definition " + id + " has no values";
                return false;
            }
            if (properties.contains("min")) {
                const auto parsedMin = strings::toNumber<int64_t>(properties.at("min"));
                if (!parsedMin) {
                    error = file.string() + ": definition " + id + " has an invalid min";
                    return false;
                }
                definition.minimum = *parsedMin;
            }
            if (properties.contains("max")) {
                const auto parsedMax = strings::toNumber<int64_t>(properties.at("max"));
                if (!parsedMax) {
                    error = file.string() + ": definition " + id + " has an invalid max";
                    return false;
                }
                definition.maximum = *parsedMax;
            }
            if (properties.contains("default")) {
                std::string message;
                if (!validatePolicyValue(definition, properties.at("default"), message)) {
                    error = file.string() + ": definition " + id + " default: " + message;
                    return false;
                }
                definition.defaultValue = properties.at("default");
            }
            if (properties.contains("description"))
                definition.description = properties.at("description");
            if (!validPolicyKey(definition.id) || catalog.definitions.contains(definition.id)) {
                error = file.string() + ": invalid or duplicate definition id '" + id + "'";
                return false;
            }
            catalog.definitions.emplace(definition.id, std::move(definition));
        }
    }
    return true;
}

bool loadFeaturesFrom(const fs::path &directory, Catalog &catalog, std::string &error)
{
    if (directory.empty())
        return true;
    std::error_code existsError;
    if (!fs::exists(directory, existsError))
        return true;
    for (const fs::path &file : configFiles(directory)) {
        const auto contents = Lingmo::base::file::read(file.string());
        if (!contents) {
            error = "Cannot read " + file.string();
            return false;
        }
        std::vector<IniEntry> entries;
        if (!parseIni(*contents, entries, error)) {
            error = file.string() + ": " + error;
            return false;
        }
        std::map<std::string, std::string> component;
        std::map<std::string, std::map<std::string, std::string>> features;
        std::vector<std::string> order;
        for (const IniEntry &entry : entries) {
            if (entry.section == "component") {
                component[entry.key] = entry.value;
            } else if (strings::startsWith(entry.section, "feature ")) {
                const std::string key = trim(std::string_view(entry.section).substr(8));
                if (!features.contains(key))
                    order.push_back(key);
                features[key][entry.key] = entry.value;
            } else {
                error = file.string() + ": expected [component] or [feature <name>]";
                return false;
            }
        }
        static const std::set<std::string> componentKeys {"id", "name", "description", "provider", "service"};
        for (const auto &[key, value] : component) {
            if (!componentKeys.contains(key)) {
                error = file.string() + ": unknown component property '" + key + "'";
                return false;
            }
        }
        if (!component.contains("id") || !validToken(component.at("id"))) {
            error = file.string() + ": missing or invalid component id";
            return false;
        }
        const std::string componentId = component.at("id");
        static const std::set<std::string> featureKeys {
                "name", "description", "scope", "default", "activation", "requires", "probe", "enforcers"};
        for (const std::string &key : order) {
            const auto &properties = features[key];
            for (const auto &[property, value] : properties) {
                if (!featureKeys.contains(property)) {
                    error = file.string() + ": unknown feature property '" + property + "'";
                    return false;
                }
                if (containsControl(value)) {
                    error = file.string() + ": feature property '" + property + "' must be single-line";
                    return false;
                }
            }
            if (!validToken(key)) {
                error = file.string() + ": invalid feature name '" + key + "'";
                return false;
            }
            FeatureManifest manifest;
            manifest.component = componentId;
            manifest.componentName = component.contains("name") ? component.at("name") : componentId;
            manifest.provider = component.contains("provider") ? component.at("provider") : "";
            manifest.service = component.contains("service") ? component.at("service") : "";
            manifest.id = "org.lingmo.feature." + componentId + "." + key;
            manifest.name = properties.contains("name") ? properties.at("name") : key;
            manifest.description = properties.contains("description") ? properties.at("description") : "";
            if (properties.contains("scope")) {
                if (!parseScope(properties.at("scope"), manifest.scope)) {
                    error = file.string() + ": invalid scope for feature " + manifest.id;
                    return false;
                }
            }
            if (properties.contains("default")) {
                manifest.defaultState = properties.at("default");
                if (manifest.defaultState != "enabled" && manifest.defaultState != "disabled") {
                    error = file.string() + ": invalid default for feature " + manifest.id;
                    return false;
                }
            }
            if (properties.contains("activation") &&
                !parseActivation(properties.at("activation"), manifest.activation)) {
                error = file.string() + ": invalid activation for feature " + manifest.id;
                return false;
            }
            if (properties.contains("requires"))
                manifest.requirements = splitList(properties.at("requires"));
            for (const std::string &required : manifest.requirements) {
                if (!validFeatureId(required)) {
                    error = file.string() + ": invalid required feature '" + required + "'";
                    return false;
                }
            }
            if (properties.contains("enforcers"))
                manifest.enforcers = splitList(properties.at("enforcers"));
            if (properties.contains("probe"))
                manifest.probe = properties.at("probe");

            if (catalog.features.contains(manifest.id) || catalog.definitions.contains(manifest.id)) {
                error = file.string() + ": duplicate feature id '" + manifest.id + "'";
                return false;
            }
            PolicyDefinition definition;
            definition.id = manifest.id;
            definition.category = manifest.scope == Scope::User ? "User Configuration/Components and Features"
                                                                : "Computer Configuration/Components and Features";
            definition.type = ValueType::Enum;
            definition.scope = manifest.scope;
            definition.values = {"enabled", "disabled"};
            definition.description = manifest.description;
            catalog.definitions.emplace(definition.id, std::move(definition));
            catalog.features.emplace(manifest.id, manifest);
            catalog.featureList.push_back(std::move(manifest));
        }
    }
    std::sort(catalog.featureList.begin(), catalog.featureList.end(),
              [](const FeatureManifest &left, const FeatureManifest &right) {
                  return left.id < right.id;
              });
    return true;
}

bool loadCatalogRoots(const PolicyPaths &paths, Catalog &catalog, std::string &error)
{
    const fs::path roots[] = {fs::path(paths.dataRoot), fs::path(paths.extraDataRoot)};
    for (const fs::path &root : roots) {
        if (root.empty())
            continue;
        if (!loadDefinitionsFrom(root / "definitions", catalog, error))
            return false;
        if (!loadFeaturesFrom(root / "features", catalog, error))
            return false;
    }
    // Reject dependency cycles; missing dependencies are allowed and are
    // reported as unavailable at evaluation time.
    std::map<std::string, int> color;
    std::function<bool(const std::string &)> visit = [&](const std::string &id) -> bool {
        color[id] = 1;
        const auto manifest = catalog.features.find(id);
        if (manifest != catalog.features.end()) {
            for (const std::string &required : manifest->second.requirements) {
                if (!catalog.features.contains(required))
                    continue;
                const int state = color[required];
                if (state == 1)
                    return false;
                if (state == 0 && !visit(required))
                    return false;
            }
        }
        color[id] = 2;
        return true;
    };
    for (const auto &[id, manifest] : catalog.features) {
        if (color[id] == 0 && !visit(id)) {
            error = "Feature dependency cycle involving " + id;
            return false;
        }
    }
    return true;
}

} // namespace

PolicyStore::PolicyStore(PolicyPaths paths)
    : m_paths(std::move(paths))
{
}

Result<std::map<std::string, PolicyDefinition>> PolicyStore::definitions() const
{
    Catalog catalog;
    std::string error;
    if (!loadCatalogRoots(m_paths, catalog, error))
        return failure<std::map<std::string, PolicyDefinition>>(kErrorInvalidValue, error);
    return success(std::move(catalog.definitions));
}

Result<std::vector<FeatureManifest>> PolicyStore::featureList() const
{
    Catalog catalog;
    std::string error;
    if (!loadCatalogRoots(m_paths, catalog, error))
        return failure<std::vector<FeatureManifest>>(kErrorInvalidValue, error);
    return success(std::move(catalog.featureList));
}

namespace {

fs::path gpoDirectory(const PolicyPaths &paths, const std::string &id)
{
    return fs::path(paths.configRoot) / "gpos" / id;
}

Result<Gpo> readGpo(const PolicyPaths &paths, const std::string &id)
{
    const fs::path directory = gpoDirectory(paths, id);
    const auto contents = Lingmo::base::file::read((directory / "gpo.conf").string());
    if (!contents)
        return failure<Gpo>(kErrorNotFound, "GPO not found: " + id);
    std::vector<IniEntry> entries;
    std::string error;
    if (!parseIni(*contents, entries, error))
        return failure<Gpo>(kErrorIO, error);
    Gpo gpo;
    gpo.id = id;
    for (const IniEntry &entry : entries) {
        if (entry.section != "gpo")
            continue;
        if (entry.key == "id") {
            if (entry.value != id)
                return failure<Gpo>(kErrorIO, "GPO id mismatch in " + directory.string());
        } else if (entry.key == "name") {
            gpo.name = entry.value;
        } else if (entry.key == "enabled") {
            if (!parseBool(entry.value, gpo.enabled))
                return failure<Gpo>(kErrorIO, "Invalid enabled flag for " + id);
        } else if (entry.key == "computer-enabled") {
            if (!parseBool(entry.value, gpo.computerEnabled))
                return failure<Gpo>(kErrorIO, "Invalid computer-enabled flag for " + id);
        } else if (entry.key == "user-enabled") {
            if (!parseBool(entry.value, gpo.userEnabled))
                return failure<Gpo>(kErrorIO, "Invalid user-enabled flag for " + id);
        } else if (entry.key == "version") {
            const auto parsed = strings::toNumber<uint64_t>(entry.value);
            if (parsed)
                gpo.version = *parsed;
        }
    }
    if (gpo.name.empty())
        return failure<Gpo>(kErrorIO, "GPO " + id + " has no name");

    auto loadPolicies = [&](const fs::path &file, std::map<std::string, std::string> &out) -> bool {
        std::error_code existsError;
        if (!fs::exists(file, existsError))
            return true;
        const auto data = Lingmo::base::file::read(file.string());
        if (!data)
            return false;
        std::vector<IniEntry> policyEntries;
        std::string parseError;
        if (!parseIni(*data, policyEntries, parseError))
            return false;
        for (const IniEntry &entry : policyEntries) {
            if (entry.section != "policies")
                continue;
            out[entry.key] = entry.value;
        }
        return true;
    };
    if (!loadPolicies(directory / "computer" / "policies.conf", gpo.computerPolicies) ||
        !loadPolicies(directory / "user" / "policies.conf", gpo.userPolicies))
        return failure<Gpo>(kErrorIO, "Cannot read policies of GPO " + id);

    std::error_code errorCode;
    const fs::path userDirectory = directory / "user";
    for (fs::directory_iterator it(userDirectory, errorCode), end;
         !errorCode && it != end; it.increment(errorCode)) {
        std::error_code statusError;
        if (!it->is_directory(statusError) || statusError)
            continue;
        uint32_t uid = 0;
        if (!parseUid(it->path().filename().string(), uid))
            continue;
        std::map<std::string, std::string> policies;
        if (!loadPolicies(it->path() / "policies.conf", policies))
            return failure<Gpo>(kErrorIO, "Cannot read policies of GPO " + id);
        if (!policies.empty())
            gpo.userPoliciesByUid[uid] = std::move(policies);
    }
    return success(std::move(gpo));
}

Result<bool> writePoliciesFile(const fs::path &file, const std::map<std::string, std::string> &policies)
{
    std::error_code error;
    if (policies.empty()) {
        fs::remove(file, error);
        return success(true);
    }
    fs::create_directories(file.parent_path(), error);
    if (error)
        return failure<bool>(kErrorIO, "Cannot create " + file.parent_path().string());
    std::ostringstream output;
    output << "[policies]\n";
    for (const auto &[key, value] : policies)
        output << key << " = " << value << "\n";
    const std::string contents = output.str();
    if (!Lingmo::base::file::writeAtomically(file.string(), contents))
        return failure<bool>(kErrorIO, "Cannot write " + file.string());
    return success(true);
}

Result<bool> writeGpo(const PolicyPaths &paths, const Gpo &gpo)
{
    const fs::path directory = gpoDirectory(paths, gpo.id);
    std::error_code error;
    fs::create_directories(directory / "computer", error);
    fs::create_directories(directory / "user", error);
    if (error)
        return failure<bool>(kErrorIO, "Cannot create GPO directory");
    std::ostringstream meta;
    meta << "[gpo]\n"
         << "id = " << gpo.id << "\n"
         << "name = " << singleLine(gpo.name) << "\n"
         << "enabled = " << boolText(gpo.enabled) << "\n"
         << "computer-enabled = " << boolText(gpo.computerEnabled) << "\n"
         << "user-enabled = " << boolText(gpo.userEnabled) << "\n"
         << "version = " << gpo.version << "\n";
    if (!Lingmo::base::file::writeAtomically((directory / "gpo.conf").string(), meta.str()))
        return failure<bool>(kErrorIO, "Cannot write GPO metadata");
    if (auto result = writePoliciesFile(directory / "computer" / "policies.conf",
                                        gpo.computerPolicies);
        !result)
        return result;
    if (auto result = writePoliciesFile(directory / "user" / "policies.conf", gpo.userPolicies);
        !result)
        return result;
    for (const auto &[uid, policies] : gpo.userPoliciesByUid) {
        if (auto result = writePoliciesFile(directory / "user" / std::to_string(uid) / "policies.conf",
                                            policies);
            !result)
            return result;
    }
    // Remove per-user policy files that no longer exist in the GPO.
    const fs::path userDirectory = directory / "user";
    for (fs::directory_iterator it(userDirectory, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code statusError;
        if (!it->is_directory(statusError) || statusError)
            continue;
        uint32_t uid = 0;
        if (!parseUid(it->path().filename().string(), uid))
            continue;
        if (!gpo.userPoliciesByUid.contains(uid)) {
            std::error_code cleanupError;
            fs::remove_all(it->path(), cleanupError);
        }
    }
    return success(true);
}

Result<Gpos> loadAllGpos(const PolicyPaths &paths)
{
    Gpos result;
    const fs::path root = fs::path(paths.configRoot) / "gpos";
    std::error_code error;
    if (!fs::exists(root, error))
        return success(std::move(result));
    for (fs::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        std::error_code statusError;
        if (!it->is_directory(statusError) || statusError)
            continue;
        const std::string id = it->path().filename().string();
        if (!validGpoId(id))
            return failure<Gpos>(kErrorIO, "Invalid GPO directory: " + id);
        auto gpo = readGpo(paths, id);
        if (!gpo)
            return failure<Gpos>(gpo.error.name, gpo.error.message);
        result.emplace(id, std::move(*gpo.value));
    }
    if (error)
        return failure<Gpos>(kErrorIO, "Cannot list GPO directory: " + error.message());
    return success(std::move(result));
}

Result<Assignments> loadAssignments(const PolicyPaths &paths)
{
    Assignments result;
    const auto contents = Lingmo::base::file::read(
            (fs::path(paths.configRoot) / "assignments.conf").string());
    if (!contents)
        return success(std::move(result));
    std::vector<IniEntry> entries;
    std::string error;
    if (!parseIni(*contents, entries, error))
        return failure<Assignments>(kErrorIO, error);
    for (const IniEntry &entry : entries) {
        std::string canonical;
        if (!parseAssignmentTarget(entry.section, canonical))
            return failure<Assignments>(kErrorIO, "Invalid assignment section '" + entry.section + "'");
        if (entry.key != "link" && entry.key != "enforced")
            return failure<Assignments>(kErrorIO, "Invalid assignment key '" + entry.key + "'");
        if (!validGpoId(entry.value))
            return failure<Assignments>(kErrorIO, "Invalid GPO id in assignments");
        result[canonical].push_back({entry.value, entry.key == "enforced"});
    }
    return success(std::move(result));
}

Result<bool> writeAssignments(const PolicyPaths &paths, const Assignments &assignments)
{
    std::ostringstream output;
    for (const auto &[target, entries] : assignments) {
        if (entries.empty())
            continue;
        output << "[" << target << "]\n";
        for (const Assignment &entry : entries) {
            if (!entry.enforced)
                output << "link = " << entry.gpoId << "\n";
        }
        for (const Assignment &entry : entries) {
            if (entry.enforced)
                output << "enforced = " << entry.gpoId << "\n";
        }
        output << "\n";
    }
    const fs::path file = fs::path(paths.configRoot) / "assignments.conf";
    std::error_code error;
    fs::create_directories(paths.configRoot, error);
    if (error)
        return failure<bool>(kErrorIO, "Cannot create policy directory");
    const std::string contents = output.str();
    if (!Lingmo::base::file::writeAtomically(file.string(), contents))
        return failure<bool>(kErrorIO, "Cannot write assignments");
    return success(true);
}

std::string targetFilePath(const std::string &target)
{
    if (target == "computer")
        return "computer.conf";
    if (target == "user:all")
        return "user-all.conf";
    return "user-" + target.substr(5) + ".conf";
}


EffectiveState computeEffectiveState(const Catalog &catalog, const Assignments &assignments,
                                     const Gpos &gpos, const std::string &target,
                                     uint64_t revision)
{
    EffectiveState state;
    state.target = target;
    state.revision = revision;
    std::string targetKey;
    std::optional<uint32_t> uid;
    parseEffectiveTarget(target, targetKey, uid);

    struct Candidate
    {
        std::string value;
        std::string source;
        bool enforced = false;
    };
    using CandidateMap = std::map<std::string, Candidate>;

    auto candidateForHalf = [&](bool computer, std::optional<uint32_t> concreteUid) -> CandidateMap {
        CandidateMap result;
        std::map<std::string, int> ranks;
        std::vector<Assignment> links;
        if (computer) {
            if (const auto it = assignments.find("computer"); it != assignments.end())
                links = it->second;
        } else {
            if (const auto it = assignments.find("user:all"); it != assignments.end())
                links.insert(links.end(), it->second.begin(), it->second.end());
            if (concreteUid) {
                if (const auto it = assignments.find("user:" + std::to_string(*concreteUid));
                    it != assignments.end())
                    links.insert(links.end(), it->second.begin(), it->second.end());
            }
        }
        int index = 0;
        for (const Assignment &assignment : links) {
            const auto gpoIt = gpos.find(assignment.gpoId);
            if (gpoIt == gpos.end()) {
                ++index;
                continue;
            }
            const Gpo &gpo = gpoIt->second;
            const bool halfEnabled = computer ? gpo.computerEnabled : gpo.userEnabled;
            if (!gpo.enabled || !halfEnabled) {
                ++index;
                continue;
            }
            const std::map<std::string, std::string> *policies = nullptr;
            if (computer) {
                policies = &gpo.computerPolicies;
            } else if (concreteUid && gpo.userPoliciesByUid.contains(*concreteUid)) {
                policies = &gpo.userPoliciesByUid.at(*concreteUid);
            } else {
                policies = &gpo.userPolicies;
            }
            const int rank = (assignment.enforced ? 1000000 : 0) + index;
            for (const auto &[key, value] : *policies) {
                const auto definition = catalog.definitions.find(key);
                if (definition == catalog.definitions.end())
                    continue;
                if (!scopeAllowsHalf(definition->second.scope, computer))
                    continue;
                if (!result.contains(key) || rank >= ranks[key]) {
                    result[key] = Candidate{value, gpo.id, assignment.enforced};
                    ranks[key] = rank;
                }
            }
            ++index;
        }
        return result;
    };

    const CandidateMap computerCandidates = candidateForHalf(true, std::nullopt);
    CandidateMap userCandidates;
    if (targetKey != "computer") {
        if (targetKey == "user:all")
            userCandidates = candidateForHalf(false, std::nullopt);
        else
            userCandidates = candidateForHalf(false, uid);
    }

    auto choose = [&](const PolicyDefinition &definition, EffectiveValue &out,
                      Conflict *conflict) -> bool {
        const Candidate *computer = nullptr;
        const Candidate *user = nullptr;
        if (definition.scope == Scope::Computer || definition.scope == Scope::Both) {
            if (const auto it = computerCandidates.find(definition.id);
                it != computerCandidates.end())
                computer = &it->second;
        }
        if (definition.scope == Scope::User || definition.scope == Scope::Both) {
            if (const auto it = userCandidates.find(definition.id); it != userCandidates.end())
                user = &it->second;
        }
        const Candidate *winner = nullptr;
        if (definition.scope == Scope::Computer) {
            winner = computer;
        } else if (definition.scope == Scope::User) {
            winner = user;
        } else if (computer && user) {
            winner = computer;
            if (conflict && computer->value != user->value) {
                conflict->key = definition.id;
                conflict->winnerValue = computer->value;
                conflict->winnerSource = computer->source;
                conflict->loserValue = user->value;
                conflict->loserSource = user->source;
            }
        } else {
            winner = computer ? computer : user;
        }
        if (!winner)
            return false;
        out.value = winner->value;
        out.source = winner->source;
        out.scope = (winner == computer) ? "computer" : "user";
        out.enforced = winner->enforced;
        out.locked = true;
        out.conflict = conflict && conflict->key == definition.id;
        return true;
    };

    for (const auto &[id, definition] : catalog.definitions) {
        if (catalog.features.contains(id))
            continue;
        EffectiveValue value;
        Conflict conflict;
        if (choose(definition, value, &conflict)) {
            state.policies.emplace(id, std::move(value));
            if (!conflict.key.empty())
                state.conflicts.push_back(std::move(conflict));
        }
    }

    struct FeatureBase
    {
        EffectiveValue policy;
        bool configured = false;
    };
    std::map<std::string, FeatureBase> bases;
    for (const auto &[id, manifest] : catalog.features) {
        FeatureBase base;
        EffectiveValue value;
        if (choose(catalog.definitions.at(id), value, nullptr)) {
            base.policy = value;
            base.configured = true;
        }
        bases.emplace(id, std::move(base));
    }

    std::map<std::string, std::string> stateMemo;
    std::map<std::string, bool> availableMemo;
    std::map<std::string, std::string> blockedMemo;
    std::function<std::string(const std::string &)> effectiveOf =
            [&](const std::string &id) -> std::string {
        if (const auto memo = stateMemo.find(id); memo != stateMemo.end())
            return memo->second;
        const auto manifest = catalog.features.find(id);
        if (manifest == catalog.features.end())
            return "disabled";
        bool available = true;
        std::string blocked;
        for (const std::string &required : manifest->second.requirements) {
            if (!catalog.features.contains(required)) {
                available = false;
                blocked = required;
                break;
            }
            if (effectiveOf(required) == "disabled") {
                available = false;
                blocked = required;
                break;
            }
        }
        availableMemo[id] = available;
        blockedMemo[id] = blocked;
        std::string resolved;
        if (!available) {
            resolved = "disabled";
        } else {
            const FeatureBase &base = bases.at(id);
            resolved = base.configured ? base.policy.value : manifest->second.defaultState;
        }
        stateMemo[id] = resolved;
        return resolved;
    };

    for (const auto &[id, manifest] : catalog.features) {
        const std::string resolved = effectiveOf(id);
        const FeatureBase &base = bases.at(id);
        EffectiveFeature feature;
        feature.id = id;
        feature.component = manifest.component;
        feature.name = manifest.name;
        feature.description = manifest.description;
        feature.configured = base.configured ? base.policy.value : "not-configured";
        feature.effective = resolved;
        feature.locked = base.configured;
        feature.source = base.configured ? base.policy.source : "default";
        feature.activation = activationText(manifest.activation);
        feature.available = availableMemo[id];
        feature.blockedBy = blockedMemo[id];
        feature.requirements = manifest.requirements;
        feature.enforcers = manifest.enforcers;
        feature.probe = manifest.probe;
        state.features.emplace(id, std::move(feature));
    }
    return state;
}

} // namespace

Result<uint64_t> PolicyStore::revision() const
{
    const auto contents = Lingmo::base::file::read((fs::path(m_paths.runtimeRoot) / "revision").string());
    if (!contents)
        return success<uint64_t>(0);
    const auto parsed = strings::toNumber<uint64_t>(*contents);
    return success<uint64_t>(parsed ? *parsed : 0);
}

Result<uint64_t> PolicyStore::refresh()
{
    Catalog catalog;
    std::string error;
    if (!loadCatalogRoots(m_paths, catalog, error))
        return failure<uint64_t>(kErrorInvalidValue, error);
    auto assignments = loadAssignments(m_paths);
    if (!assignments)
        return failure<uint64_t>(assignments.error.name, assignments.error.message);
    auto gpos = loadAllGpos(m_paths);
    if (!gpos)
        return failure<uint64_t>(gpos.error.name, gpos.error.message);
    auto previousRevision = revision();
    const uint64_t nextRevision = (previousRevision ? *previousRevision.value : 0) + 1;

    std::set<std::string> targets {"computer", "user:all"};
    for (const auto &[key, entries] : *assignments.value) {
        if (!entries.empty() && (key == "computer" || key == "user:all" ||
                                 strings::startsWith(key, "user:")))
            targets.insert(key);
    }
    for (const auto &[gpoId, gpo] : *gpos.value) {
        (void)gpoId;
        for (const auto &[uid, policies] : gpo.userPoliciesByUid) {
            (void)policies;
            targets.insert("user:" + std::to_string(uid));
        }
    }

    std::error_code errorCode;
    const fs::path effectiveDirectory = fs::path(m_paths.runtimeRoot) / "effective";
    fs::create_directories(effectiveDirectory, errorCode);
    if (errorCode)
        return failure<uint64_t>(kErrorIO, "Cannot create effective snapshot directory");

    std::set<std::string> writtenFiles;
    for (const std::string &target : targets) {
        EffectiveState state = computeEffectiveState(catalog, *assignments.value, *gpos.value,
                                                     target, nextRevision);
        if (auto snapshot = writeSnapshot(state); !snapshot)
            return failure<uint64_t>(snapshot.error.name, snapshot.error.message);
        writtenFiles.insert(targetFilePath(target));
    }

    // Remove stale per-user snapshots.
    for (fs::directory_iterator it(effectiveDirectory, errorCode), end;
         !errorCode && it != end; it.increment(errorCode)) {
        const std::string name = it->path().filename().string();
        if (strings::startsWith(name, "user-") && strings::endsWith(name, ".conf") &&
            !writtenFiles.contains(name)) {
            std::error_code cleanupError;
            fs::remove(it->path(), cleanupError);
        }
    }

    if (!Lingmo::base::file::writeAtomically((fs::path(m_paths.runtimeRoot) / "revision").string(),
                                             std::to_string(nextRevision)))
        return failure<uint64_t>(kErrorIO, "Cannot write policy revision");
    return success(nextRevision);
}

Result<bool> PolicyStore::writeSnapshot(const EffectiveState &state)
{
    std::ostringstream output;
    output << "[meta]\n"
           << "target = " << state.target << "\n"
           << "revision = " << state.revision << "\n\n";
    for (const auto &[id, value] : state.policies) {
        output << "[policy " << id << "]\n"
               << "value = " << singleLine(value.value) << "\n"
               << "source = " << singleLine(value.source) << "\n"
               << "scope = " << value.scope << "\n"
               << "enforced = " << boolText(value.enforced) << "\n"
               << "locked = " << boolText(value.locked) << "\n"
               << "conflict = " << boolText(value.conflict) << "\n\n";
    }
    for (const auto &[id, feature] : state.features) {
        output << "[feature " << id << "]\n"
               << "component = " << singleLine(feature.component) << "\n"
               << "name = " << singleLine(feature.name) << "\n"
               << "description = " << singleLine(feature.description) << "\n"
               << "configured = " << feature.configured << "\n"
               << "effective = " << feature.effective << "\n"
               << "locked = " << boolText(feature.locked) << "\n"
               << "source = " << singleLine(feature.source) << "\n"
               << "activation = " << feature.activation << "\n"
               << "available = " << boolText(feature.available) << "\n"
               << "blocked-by = " << singleLine(feature.blockedBy) << "\n"
               << "requires = " << joinList(feature.requirements) << "\n"
               << "enforcers = " << joinList(feature.enforcers) << "\n"
               << "probe = " << singleLine(feature.probe) << "\n\n";
    }
    const fs::path directory = fs::path(m_paths.runtimeRoot) / "effective";
    std::error_code error;
    fs::create_directories(directory, error);
    const fs::path file = directory / targetFilePath(state.target);
    if (!Lingmo::base::file::writeAtomically(file.string(), output.str()))
        return failure<bool>(kErrorIO, "Cannot write effective snapshot " + file.string());
    return success(true);
}

Result<EffectiveState> PolicyStore::effective(const std::string &target) const
{
    std::string targetKey;
    std::optional<uint32_t> uid;
    if (!parseEffectiveTarget(target, targetKey, uid))
        return failure<EffectiveState>(kErrorInvalidArgs, "Expected computer, user:all or user:<uid>");
    Catalog catalog;
    std::string error;
    if (!loadCatalogRoots(m_paths, catalog, error))
        return failure<EffectiveState>(kErrorInvalidValue, error);
    auto assignments = loadAssignments(m_paths);
    if (!assignments)
        return failure<EffectiveState>(assignments.error.name, assignments.error.message);
    auto gpos = loadAllGpos(m_paths);
    if (!gpos)
        return failure<EffectiveState>(gpos.error.name, gpos.error.message);
    auto currentRevision = revision();
    return success(computeEffectiveState(catalog, *assignments.value, *gpos.value, targetKey,
                                         currentRevision ? *currentRevision.value : 0));
}

Result<std::vector<Gpo>> PolicyStore::listGpos() const
{
    auto gpos = loadAllGpos(m_paths);
    if (!gpos)
        return failure<std::vector<Gpo>>(gpos.error.name, gpos.error.message);
    std::vector<Gpo> result;
    result.reserve(gpos.value->size());
    for (auto &[id, gpo] : *gpos.value)
        result.push_back(std::move(gpo));
    return success(std::move(result));
}

Result<Gpo> PolicyStore::getGpo(const std::string &id) const
{
    if (!validGpoId(id))
        return failure<Gpo>(kErrorInvalidArgs, "Invalid GPO identifier");
    return readGpo(m_paths, id);
}

Result<std::string> PolicyStore::createGpo(const std::string &name)
{
    const std::string cleaned = trim(name);
    if (cleaned.empty() || cleaned.size() > 128 || containsControl(cleaned))
        return failure<std::string>(kErrorInvalidArgs, "Expected a non-empty single-line GPO name");
    const std::string id = "gpo-" + Lingmo::base::Uuid::generate().toString();
    Gpo gpo;
    gpo.id = id;
    gpo.name = cleaned;
    auto result = transactional<bool>([&]() -> Result<bool> {
        return writeGpo(m_paths, gpo);
    });
    if (!result)
        return failure<std::string>(result.error.name, result.error.message);
    return success(id);
}

Result<bool> PolicyStore::deleteGpo(const std::string &id)
{
    if (!validGpoId(id))
        return failure<bool>(kErrorInvalidArgs, "Invalid GPO identifier");
    auto existing = getGpo(id);
    if (!existing)
        return failure<bool>(existing.error.name, existing.error.message);
    return transactional<bool>([&]() -> Result<bool> {
        std::error_code error;
        fs::remove_all(gpoDirectory(m_paths, id), error);
        if (error)
            return failure<bool>(kErrorIO, "Cannot remove GPO directory");
        auto assignments = loadAssignments(m_paths);
        if (!assignments)
            return failure<bool>(assignments.error.name, assignments.error.message);
        bool changed = false;
        for (auto &[target, entries] : *assignments.value) {
            const size_t before = entries.size();
            entries.erase(std::remove_if(entries.begin(), entries.end(),
                                         [&](const Assignment &entry) { return entry.gpoId == id; }),
                          entries.end());
            if (entries.size() != before)
                changed = true;
        }
        if (changed)
            return writeAssignments(m_paths, *assignments.value);
        return success(true);
    });
}

Result<bool> PolicyStore::setGpoEnabled(const std::string &id, bool enabled)
{
    if (!validGpoId(id))
        return failure<bool>(kErrorInvalidArgs, "Invalid GPO identifier");
    auto existing = getGpo(id);
    if (!existing)
        return failure<bool>(existing.error.name, existing.error.message);
    Gpo gpo = *existing.value;
    gpo.enabled = enabled;
    ++gpo.version;
    return transactional<bool>([&]() -> Result<bool> { return writeGpo(m_paths, gpo); });
}

Result<bool> PolicyStore::setGpoHalfEnabled(const std::string &id, const std::string &half,
                                            bool enabled)
{
    if (!validGpoId(id))
        return failure<bool>(kErrorInvalidArgs, "Invalid GPO identifier");
    if (half != "computer" && half != "user")
        return failure<bool>(kErrorInvalidArgs, "Expected computer or user half");
    auto existing = getGpo(id);
    if (!existing)
        return failure<bool>(existing.error.name, existing.error.message);
    Gpo gpo = *existing.value;
    if (half == "computer")
        gpo.computerEnabled = enabled;
    else
        gpo.userEnabled = enabled;
    ++gpo.version;
    return transactional<bool>([&]() -> Result<bool> { return writeGpo(m_paths, gpo); });
}

namespace {

bool targetScopeAllowed(Scope scope, const PolicyTarget &target)
{
    return scopeAllowsHalf(scope, target.computer);
}

} // namespace

Result<bool> PolicyStore::setPolicy(const std::string &gpoId, const std::string &target,
                                    const std::string &key, const std::string &value)
{
    if (!validGpoId(gpoId))
        return failure<bool>(kErrorInvalidArgs, "Invalid GPO identifier");
    PolicyTarget parsedTarget;
    if (!parsePolicyTarget(target, parsedTarget))
        return failure<bool>(kErrorInvalidArgs, "Expected computer, user or user:<uid>");
    Catalog catalog;
    std::string error;
    if (!loadCatalogRoots(m_paths, catalog, error))
        return failure<bool>(kErrorInvalidValue, error);
    const auto definition = catalog.definitions.find(key);
    if (definition == catalog.definitions.end())
        return failure<bool>(kErrorNotFound, "Unknown policy: " + key);
    if (!targetScopeAllowed(definition->second.scope, parsedTarget))
        return failure<bool>(kErrorInvalidValue,
                             "Policy " + key + " is not valid for this target scope");
    std::string validationError;
    if (!validatePolicyValue(definition->second, value, validationError))
        return failure<bool>(kErrorInvalidValue, validationError);
    auto existing = getGpo(gpoId);
    if (!existing)
        return failure<bool>(existing.error.name, existing.error.message);
    Gpo gpo = *existing.value;
    if (parsedTarget.computer) {
        gpo.computerPolicies[key] = value;
    } else if (parsedTarget.shared) {
        gpo.userPolicies[key] = value;
    } else {
        gpo.userPoliciesByUid[*parsedTarget.uid][key] = value;
    }
    ++gpo.version;
    return transactional<bool>([&]() -> Result<bool> { return writeGpo(m_paths, gpo); });
}

Result<bool> PolicyStore::unsetPolicy(const std::string &gpoId, const std::string &target,
                                      const std::string &key)
{
    if (!validGpoId(gpoId))
        return failure<bool>(kErrorInvalidArgs, "Invalid GPO identifier");
    PolicyTarget parsedTarget;
    if (!parsePolicyTarget(target, parsedTarget))
        return failure<bool>(kErrorInvalidArgs, "Expected computer, user or user:<uid>");
    auto existing = getGpo(gpoId);
    if (!existing)
        return failure<bool>(existing.error.name, existing.error.message);
    Gpo gpo = *existing.value;
    bool removed = false;
    if (parsedTarget.computer) {
        removed = gpo.computerPolicies.erase(key) > 0;
    } else if (parsedTarget.shared) {
        removed = gpo.userPolicies.erase(key) > 0;
    } else {
        const auto it = gpo.userPoliciesByUid.find(*parsedTarget.uid);
        if (it != gpo.userPoliciesByUid.end()) {
            removed = it->second.erase(key) > 0;
            if (it->second.empty())
                gpo.userPoliciesByUid.erase(it);
        }
    }
    if (!removed)
        return success(true);
    ++gpo.version;
    return transactional<bool>([&]() -> Result<bool> { return writeGpo(m_paths, gpo); });
}

Result<std::vector<Assignment>> PolicyStore::getAssignments(const std::string &target) const
{
    std::string key;
    if (!parseAssignmentTarget(target, key))
        return failure<std::vector<Assignment>>(kErrorInvalidArgs,
                                                 "Expected computer, user:all or user:<uid>");
    auto assignments = loadAssignments(m_paths);
    if (!assignments)
        return failure<std::vector<Assignment>>(assignments.error.name, assignments.error.message);
    const auto it = assignments.value->find(key);
    if (it == assignments.value->end())
        return success(std::vector<Assignment>{});
    return success(it->second);
}

Result<bool> PolicyStore::setAssignments(const std::string &target,
                                         const std::vector<Assignment> &entries)
{
    std::string key;
    if (!parseAssignmentTarget(target, key))
        return failure<bool>(kErrorInvalidArgs, "Expected computer, user:all or user:<uid>");
    auto gpos = loadAllGpos(m_paths);
    if (!gpos)
        return failure<bool>(gpos.error.name, gpos.error.message);
    std::set<std::string> seen;
    for (const Assignment &entry : entries) {
        if (!validGpoId(entry.gpoId) || !gpos.value->contains(entry.gpoId))
            return failure<bool>(kErrorNotFound, "Unknown GPO in assignment: " + entry.gpoId);
        if (!seen.insert(entry.gpoId).second)
            return failure<bool>(kErrorInvalidValue, "Duplicate GPO in assignment: " + entry.gpoId);
    }
    return transactional<bool>([&]() -> Result<bool> {
        auto assignments = loadAssignments(m_paths);
        if (!assignments)
            return failure<bool>(assignments.error.name, assignments.error.message);
        if (entries.empty())
            assignments.value->erase(key);
        else
            (*assignments.value)[key] = entries;
        return writeAssignments(m_paths, *assignments.value);
    });
}

Result<bool> PolicyStore::setFeaturePolicy(const std::string &featureId, const std::string &target,
                                           const std::string &state)
{
    Catalog catalog;
    std::string error;
    if (!loadCatalogRoots(m_paths, catalog, error))
        return failure<bool>(kErrorInvalidValue, error);
    const auto featureIt = catalog.features.find(featureId);
    if (featureIt == catalog.features.end())
        return failure<bool>(kErrorNotFound, "Unknown feature: " + featureId);
    PolicyTarget parsedTarget;
    if (!parsePolicyTarget(target, parsedTarget))
        return failure<bool>(kErrorInvalidArgs, "Expected computer, user or user:<uid>");
    const FeatureManifest &manifest = featureIt->second;
    if (manifest.scope == Scope::Computer && !parsedTarget.computer)
        return failure<bool>(kErrorInvalidValue, "Feature " + featureId + " is computer-scoped");
    if (manifest.scope == Scope::User && parsedTarget.computer)
        return failure<bool>(kErrorInvalidValue, "Feature " + featureId + " is user-scoped");

    std::string normalized;
    if (state == "enabled" || state == "disabled")
        normalized = state;
    else if (state == "unconfigured" || state == "not-configured" || state.empty())
        normalized = "unconfigured";
    else
        return failure<bool>(kErrorInvalidValue, "Expected enabled, disabled or unconfigured");

    return transactional<bool>([&]() -> Result<bool> {
        std::string assignmentKey;
        if (parsedTarget.computer)
            assignmentKey = "computer";
        else if (parsedTarget.shared)
            assignmentKey = "user:all";
        else
            assignmentKey = "user:" + std::to_string(*parsedTarget.uid);

        auto assignments = loadAssignments(m_paths);
        if (!assignments)
            return failure<bool>(assignments.error.name, assignments.error.message);
        Gpo local;
        bool hasLocal = false;
        if (auto existing = getGpo(kLocalGpoId); existing) {
            local = *existing.value;
            hasLocal = true;
        } else {
            local.id = kLocalGpoId;
            local.name = "Local Policy";
        }

        if (normalized == "unconfigured") {
            bool removed = false;
            if (parsedTarget.computer) {
                removed = local.computerPolicies.erase(featureId) > 0;
            } else if (parsedTarget.shared) {
                removed = local.userPolicies.erase(featureId) > 0;
            } else {
                auto it = local.userPoliciesByUid.find(*parsedTarget.uid);
                if (it != local.userPoliciesByUid.end()) {
                    removed = it->second.erase(featureId) > 0;
                    if (it->second.empty())
                        local.userPoliciesByUid.erase(it);
                }
            }
            if (!removed)
                return success(true);
            ++local.version;
            return writeGpo(m_paths, local);
        }

        auto &links = (*assignments.value)[assignmentKey];
        const bool linked = std::any_of(links.begin(), links.end(),
                                        [](const Assignment &entry) {
                                            return entry.gpoId == kLocalGpoId;
                                        });
        if (!linked)
            links.push_back({kLocalGpoId, false});

        if (parsedTarget.computer)
            local.computerPolicies[featureId] = normalized;
        else if (parsedTarget.shared)
            local.userPolicies[featureId] = normalized;
        else
            local.userPoliciesByUid[*parsedTarget.uid][featureId] = normalized;
        ++local.version;
        if (auto result = writeGpo(m_paths, local); !result)
            return result;
        if (!linked)
            return writeAssignments(m_paths, *assignments.value);
        return success(true);
    });
}

Result<std::string> PolicyStore::beginTransaction()
{
    const fs::path root = m_paths.transactionRoot;
    std::error_code error;
    fs::create_directories(root, error);
    if (error)
        return failure<std::string>(kErrorIO, "Cannot create transaction directory");
    const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
    std::ostringstream id;
    id << "txn-" << now << "-" << Lingmo::base::Uuid::generate().toString().substr(0, 8);
    const std::string transactionId = id.str();
    const fs::path directory = root / transactionId;
    fs::create_directories(directory, error);
    if (error)
        return failure<std::string>(kErrorIO, "Cannot create transaction snapshot");
    const fs::path configRoot = m_paths.configRoot;
    if (fs::exists(configRoot, error)) {
        fs::copy(configRoot, directory / "snapshot",
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing, error);
        if (error) {
            fs::remove_all(directory);
            return failure<std::string>(kErrorIO, "Cannot snapshot policy storage: " + error.message());
        }
    } else {
        std::ofstream marker(directory / "empty");
        if (!marker) {
            fs::remove_all(directory);
            return failure<std::string>(kErrorIO, "Cannot create transaction marker");
        }
    }
    return success(transactionId);
}

Result<bool> PolicyStore::restoreTransaction(const std::string &transactionId)
{
    if (transactionId.size() <= 4 || !strings::startsWith(transactionId, "txn-") ||
        !std::all_of(transactionId.begin(), transactionId.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '-';
        }))
        return failure<bool>(kErrorInvalidTransaction, "Invalid transaction identifier");
    std::error_code error;
    const fs::path root = fs::path(m_paths.transactionRoot);
    const fs::path directory = root / transactionId;
    const fs::path canonicalRoot = fs::canonical(root, error);
    if (error)
        return failure<bool>(kErrorInvalidTransaction, "Transaction storage is missing");
    const fs::path canonicalDirectory = fs::canonical(directory, error);
    if (error)
        return failure<bool>(kErrorInvalidTransaction, "Transaction not found: " + transactionId);
    const std::string rootText = canonicalRoot.string();
    const std::string directoryText = canonicalDirectory.string();
    if (directoryText.size() <= rootText.size() ||
        directoryText.compare(0, rootText.size(), rootText) != 0 ||
        directoryText[rootText.size()] != '/')
        return failure<bool>(kErrorInvalidTransaction, "Transaction escapes storage");

    const fs::path snapshot = canonicalDirectory / "snapshot";
    const fs::path configRoot = m_paths.configRoot;
    const bool hasSnapshot = fs::is_directory(snapshot, error);
    const bool wasEmpty = fs::exists(canonicalDirectory / "empty", error);
    if (!hasSnapshot && !wasEmpty)
        return failure<bool>(kErrorInvalidTransaction, "Transaction has no snapshot");
    fs::remove_all(configRoot, error);
    if (error)
        return failure<bool>(kErrorIO, "Cannot restore policy storage: " + error.message());
    if (hasSnapshot) {
        fs::copy(snapshot, configRoot,
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing, error);
        if (error)
            return failure<bool>(kErrorIO, "Cannot restore policy storage: " + error.message());
    }
    return success(true);
}

void PolicyStore::pruneTransactions()
{
    auto transactions = listTransactions();
    if (!transactions || transactions.value->size() <= kRetainedTransactions)
        return;
    const size_t removeCount = transactions.value->size() - kRetainedTransactions;
    for (size_t i = 0; i < removeCount; ++i) {
        std::error_code error;
        fs::remove_all(fs::path(m_paths.transactionRoot) / (*transactions.value)[i], error);
    }
}

Result<std::vector<std::string>> PolicyStore::listTransactions() const
{
    std::vector<std::string> result;
    const fs::path root = m_paths.transactionRoot;
    std::error_code error;
    if (!fs::exists(root, error))
        return success(std::move(result));
    for (fs::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        std::error_code statusError;
        if (!it->is_directory(statusError) || statusError)
            continue;
        const std::string name = it->path().filename().string();
        if (strings::startsWith(name, "txn-"))
            result.push_back(name);
    }
    std::sort(result.begin(), result.end());
    return success(std::move(result));
}

Result<bool> PolicyStore::rollback(const std::string &transactionId)
{
    std::string resolvedId = transactionId;
    if (resolvedId == "latest") {
        auto transactions = listTransactions();
        if (!transactions)
            return failure<bool>(transactions.error.name, transactions.error.message);
        if (transactions.value->empty())
            return failure<bool>(kErrorNotFound, "No transaction is available to roll back");
        resolvedId = transactions.value->back();
    }
    auto restored = restoreTransaction(resolvedId);
    if (!restored)
        return failure<bool>(restored.error.name, restored.error.message);
    auto refreshed = refresh();
    if (!refreshed)
        return failure<bool>(refreshed.error.name, refreshed.error.message);
    std::error_code error;
    fs::remove_all(fs::path(m_paths.transactionRoot) / resolvedId, error);
    return success(true);
}

template<typename T>
Result<T> PolicyStore::transactional(const std::function<Result<T>()> &operation)
{
    auto snapshot = beginTransaction();
    if (!snapshot)
        return failure<T>(snapshot.error.name, snapshot.error.message);
    const std::string transactionId = *snapshot.value;
    auto result = operation();
    if (!result) {
        restoreTransaction(transactionId);
        std::error_code cleanupError;
        fs::remove_all(fs::path(m_paths.transactionRoot) / transactionId, cleanupError);
        return result;
    }
    auto refreshed = refresh();
    if (!refreshed) {
        restoreTransaction(transactionId);
        std::error_code cleanupError;
        fs::remove_all(fs::path(m_paths.transactionRoot) / transactionId, cleanupError);
        refresh();
        return failure<T>(refreshed.error.name, refreshed.error.message);
    }
    pruneTransactions();
    return result;
}

} // namespace Lingmo::Policy
