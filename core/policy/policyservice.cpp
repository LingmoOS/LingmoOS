// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "policyservice.h"

#include "base/json.h"
#include "common/detached_call.h"

#include <chrono>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace dbus = Lingmo::Base::dbus;

namespace {

namespace json = Lingmo::base::json;
using namespace Lingmo::Policy;

constexpr char kPolkitAction[] = "org.lingmo.policy.modify";
constexpr char kErrorFailed[] = "org.lingmo.Policy.Error.Failed";

using PolkitSubject = std::tuple<std::string, dbus::VariantMap>;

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

json::Value stringArray(const std::vector<std::string> &values)
{
    json::Value::Array array;
    array.reserve(values.size());
    for (const std::string &value : values)
        array.emplace_back(value);
    return json::Value(std::move(array));
}

dbus::VariantMap effectiveValueMap(const EffectiveValue &value)
{
    return {
            {"value", value.value},
            {"source", value.source},
            {"scope", value.scope},
            {"enforced", value.enforced},
            {"locked", value.locked},
            {"conflict", value.conflict},
    };
}

dbus::VariantMap effectiveFeatureMap(const EffectiveFeature &feature)
{
    return {
            {"component", feature.component},
            {"name", feature.name},
            {"description", feature.description},
            {"configured", feature.configured},
            {"effective", feature.effective},
            {"locked", feature.locked},
            {"source", feature.source},
            {"activation", feature.activation},
            {"available", feature.available},
            {"blockedBy", feature.blockedBy},
            {"requires", feature.requirements},
            {"enforcers", feature.enforcers},
            {"probe", feature.probe},
    };
}

dbus::VariantMap manifestMap(const FeatureManifest &manifest)
{
    return {
            {"id", manifest.id},
            {"component", manifest.component},
            {"componentName", manifest.componentName},
            {"provider", manifest.provider},
            {"service", manifest.service},
            {"name", manifest.name},
            {"description", manifest.description},
            {"scope", scopeText(manifest.scope)},
            {"default", manifest.defaultState},
            {"activation", activationText(manifest.activation)},
            {"requires", manifest.requirements},
            {"probe", manifest.probe},
            {"enforcers", manifest.enforcers},
    };
}

json::Value gpoToJson(const Gpo &gpo)
{
    auto policiesObject = [](const std::map<std::string, std::string> &policies) {
        json::Value::Object members;
        for (const auto &[key, value] : policies)
            members.emplace_back(key, json::Value(value));
        return json::Value::object(std::move(members));
    };
    json::Value::Object users;
    for (const auto &[uid, policies] : gpo.userPoliciesByUid)
        users.emplace_back(std::to_string(uid), policiesObject(policies));
    return json::Value::object({
            {"id", gpo.id},
            {"name", gpo.name},
            {"enabled", gpo.enabled},
            {"computerEnabled", gpo.computerEnabled},
            {"userEnabled", gpo.userEnabled},
            {"version", int64_t(gpo.version)},
            {"computer", policiesObject(gpo.computerPolicies)},
            {"user", policiesObject(gpo.userPolicies)},
            {"users", json::Value::object(std::move(users))},
    });
}

json::Value effectiveToJson(const EffectiveState &state)
{
    json::Value::Object policies;
    for (const auto &[id, value] : state.policies) {
        policies.emplace_back(id, json::Value::object({
                                           {"value", value.value},
                                           {"source", value.source},
                                           {"scope", value.scope},
                                           {"enforced", value.enforced},
                                           {"locked", value.locked},
                                           {"conflict", value.conflict},
                                   }));
    }
    json::Value::Object features;
    for (const auto &[id, feature] : state.features) {
        features.emplace_back(id, json::Value::object({
                                           {"component", feature.component},
                                           {"name", feature.name},
                                           {"description", feature.description},
                                           {"configured", feature.configured},
                                           {"effective", feature.effective},
                                           {"locked", feature.locked},
                                           {"source", feature.source},
                                           {"activation", feature.activation},
                                           {"available", feature.available},
                                           {"blockedBy", feature.blockedBy},
                                           {"requires", stringArray(feature.requirements)},
                                           {"enforcers", stringArray(feature.enforcers)},
                                           {"probe", feature.probe},
                                   }));
    }
    json::Value::Array conflicts;
    for (const Conflict &conflict : state.conflicts) {
        conflicts.push_back(json::Value::object({
                {"key", conflict.key},
                {"winnerValue", conflict.winnerValue},
                {"winnerSource", conflict.winnerSource},
                {"loserValue", conflict.loserValue},
                {"loserSource", conflict.loserSource},
        }));
    }
    return json::Value::object({
            {"target", state.target},
            {"revision", int64_t(state.revision)},
            {"policies", json::Value::object(std::move(policies))},
            {"features", json::Value::object(std::move(features))},
            {"conflicts", json::Value(std::move(conflicts))},
    });
}

std::string scopeOfTarget(const std::string &target)
{
    return target == "computer" ? "computer" : "user";
}

} // namespace

PolicyService::PolicyService(PolicyStore &store)
    : m_store(store)
{
}

bool PolicyService::exportTo(Lingmo::Base::DBus::Connection *bus)
{
    m_bus = bus;
    m_object = std::make_unique<dbus::Object>(bus, "/org/lingmo/Policy", "org.lingmo.Policy");

    m_object->addMethod("ListGPOs", "", "a{sa{sv}}",
                        [this](dbus::MethodCall &call) {
        authorize(call, [this](dbus::MethodCall &request) {
            const auto gpos = m_store.listGpos();
            if (!gpos) {
                request.replyError(gpos.error.name, gpos.error.message);
                return;
            }
            std::map<std::string, dbus::VariantMap> result;
            for (const Gpo &gpo : *gpos.value) {
                result.emplace(gpo.id, dbus::VariantMap{
                        {"name", gpo.name},
                        {"enabled", gpo.enabled},
                        {"computerEnabled", gpo.computerEnabled},
                        {"userEnabled", gpo.userEnabled},
                        {"version", uint64_t(gpo.version)},
                });
            }
            request.reply(result);
        });
    });

    m_object->addMethod("GetGPO", "s", "s",
                        [this](dbus::MethodCall &call) {
        std::string id;
        if (!call.read(id)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a GPO identifier");
            return;
        }
        authorize(call, [this, id = std::move(id)](dbus::MethodCall &request) {
            const auto gpo = m_store.getGpo(id);
            if (!gpo) {
                request.replyError(gpo.error.name, gpo.error.message);
                return;
            }
            request.reply(gpoToJson(*gpo.value).serialize(false));
        });
    });

    m_object->addMethod("CreateGPO", "s", "s",
                        [this](dbus::MethodCall &call) {
        std::string name;
        if (!call.read(name)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a GPO name");
            return;
        }
        authorize(call, [this, name = std::move(name)](dbus::MethodCall &request) {
            const auto created = m_store.createGpo(name);
            if (!created) {
                request.replyError(created.error.name, created.error.message);
                return;
            }
            request.reply(*created.value);
            notifyGpo(*created.value);
        });
    });

    m_object->addMethod("DeleteGPO", "s", "",
                        [this](dbus::MethodCall &call) {
        std::string id;
        if (!call.read(id)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a GPO identifier");
            return;
        }
        authorize(call, [this, id = std::move(id)](dbus::MethodCall &request) {
            const auto removed = m_store.deleteGpo(id);
            if (!removed) {
                request.replyError(removed.error.name, removed.error.message);
                return;
            }
            request.reply();
            notifyGpo(id);
            notifyChanged("all", "all");
        });
    });

    m_object->addMethod("SetGPOEnabled", "sb", "",
                        [this](dbus::MethodCall &call) {
        std::string id;
        bool enabled = false;
        if (!call.read(id, enabled)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a GPO identifier and state");
            return;
        }
        authorize(call, [this, id = std::move(id), enabled](dbus::MethodCall &request) {
            const auto result = m_store.setGpoEnabled(id, enabled);
            if (!result) {
                request.replyError(result.error.name, result.error.message);
                return;
            }
            request.reply();
            notifyGpo(id);
            notifyChanged("all", "all");
        });
    });

    m_object->addMethod("SetGPOHalfEnabled", "ssb", "",
                        [this](dbus::MethodCall &call) {
        std::string id;
        std::string half;
        bool enabled = false;
        if (!call.read(id, half, enabled)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a GPO identifier, half and state");
            return;
        }
        authorize(call, [this, id = std::move(id), half = std::move(half), enabled](dbus::MethodCall &request) {
            const auto result = m_store.setGpoHalfEnabled(id, half, enabled);
            if (!result) {
                request.replyError(result.error.name, result.error.message);
                return;
            }
            request.reply();
            notifyGpo(id);
            notifyChanged(half, "all");
        });
    });

    m_object->addMethod("SetPolicy", "ssss", "",
                        [this](dbus::MethodCall &call) {
        std::string gpoId;
        std::string target;
        std::string key;
        std::string value;
        if (!call.read(gpoId, target, key, value)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected GPO, target, key and value");
            return;
        }
        authorize(call, [this, gpoId = std::move(gpoId), target = std::move(target), key = std::move(key),
                         value = std::move(value)](dbus::MethodCall &request) {
            const auto result = m_store.setPolicy(gpoId, target, key, value);
            if (!result) {
                request.replyError(result.error.name, result.error.message);
                return;
            }
            request.reply();
            notifyGpo(gpoId);
            notifyChanged(scopeOfTarget(target), target);
        });
    });

    m_object->addMethod("UnsetPolicy", "sss", "",
                        [this](dbus::MethodCall &call) {
        std::string gpoId;
        std::string target;
        std::string key;
        if (!call.read(gpoId, target, key)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected GPO, target and key");
            return;
        }
        authorize(call, [this, gpoId = std::move(gpoId), target = std::move(target), key = std::move(key)](
                                dbus::MethodCall &request) {
            const auto result = m_store.unsetPolicy(gpoId, target, key);
            if (!result) {
                request.replyError(result.error.name, result.error.message);
                return;
            }
            request.reply();
            notifyGpo(gpoId);
            notifyChanged(scopeOfTarget(target), target);
        });
    });

    m_object->addMethod("GetAssignments", "s", "a(sb)",
                        [this](dbus::MethodCall &call) {
        std::string target;
        if (!call.read(target)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected an assignment target");
            return;
        }
        authorize(call, [this, target = std::move(target)](dbus::MethodCall &request) {
            const auto assignments = m_store.getAssignments(target);
            if (!assignments) {
                request.replyError(assignments.error.name, assignments.error.message);
                return;
            }
            std::vector<std::tuple<std::string, bool>> reply;
            reply.reserve(assignments.value->size());
            for (const Assignment &entry : *assignments.value)
                reply.emplace_back(entry.gpoId, entry.enforced);
            request.reply(reply);
        });
    });

    m_object->addMethod("SetAssignments", "sa(sb)", "",
                        [this](dbus::MethodCall &call) {
        std::string target;
        std::vector<std::tuple<std::string, bool>> entries;
        if (!call.read(target, entries)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected target and assignment entries");
            return;
        }
        authorize(call, [this, target = std::move(target), entries = std::move(entries)](
                                dbus::MethodCall &request) {
            std::vector<Assignment> assignments;
            assignments.reserve(entries.size());
            for (const auto &[gpoId, enforced] : entries)
                assignments.push_back({gpoId, enforced});
            const auto result = m_store.setAssignments(target, assignments);
            if (!result) {
                request.replyError(result.error.name, result.error.message);
                return;
            }
            request.reply();
            notifyChanged(scopeOfTarget(target), target);
        });
    });

    m_object->addMethod("ListFeatures", "", "a{sa{sv}}",
                        [this](dbus::MethodCall &call) {
        const auto features = m_store.featureList();
        if (!features) {
            call.replyError(features.error.name, features.error.message);
            return;
        }
        std::map<std::string, dbus::VariantMap> result;
        for (const FeatureManifest &manifest : *features.value)
            result.emplace(manifest.id, manifestMap(manifest));
        call.reply(result);
    });

    m_object->addMethod("GetFeatureStates", "s", "a{sa{sv}}",
                        [this](dbus::MethodCall &call) {
        std::string target;
        if (!call.read(target)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a target");
            return;
        }
        const auto state = m_store.effective(target);
        if (!state) {
            call.replyError(state.error.name, state.error.message);
            return;
        }
        std::map<std::string, dbus::VariantMap> result;
        for (const auto &[id, feature] : state.value->features)
            result.emplace(id, effectiveFeatureMap(feature));
        call.reply(result);
    });

    m_object->addMethod("GetEffective", "s", "a{sa{sv}}",
                        [this](dbus::MethodCall &call) {
        std::string target;
        if (!call.read(target)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a target");
            return;
        }
        const auto state = m_store.effective(target);
        if (!state) {
            call.replyError(state.error.name, state.error.message);
            return;
        }
        std::map<std::string, dbus::VariantMap> result;
        for (const auto &[id, value] : state.value->policies)
            result.emplace(id, effectiveValueMap(value));
        call.reply(result);
    });

    m_object->addMethod("SetFeaturePolicy", "sss", "",
                        [this](dbus::MethodCall &call) {
        std::string featureId;
        std::string target;
        std::string state;
        if (!call.read(featureId, target, state)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected feature, target and state");
            return;
        }
        authorize(call, [this, featureId = std::move(featureId), target = std::move(target),
                         state = std::move(state)](dbus::MethodCall &request) {
            const auto result = m_store.setFeaturePolicy(featureId, target, state);
            if (!result) {
                request.replyError(result.error.name, result.error.message);
                return;
            }
            request.reply();
            notifyGpo("gpo-local");
            notifyChanged(scopeOfTarget(target), target);
            std::string effectiveTarget = "computer";
            if (target == "user" || target == "user:all")
                effectiveTarget = "user:all";
            else if (target != "computer")
                effectiveTarget = target;
            const auto effective = m_store.effective(effectiveTarget);
            if (effective && effective.value->features.contains(featureId)) {
                const EffectiveFeature &feature = effective.value->features.at(featureId);
                if (m_object)
                    m_object->emitSignal("FeatureChanged", featureId, feature.effective,
                                         feature.source, feature.activation);
            }
        });
    });

    m_object->addMethod("Refresh", "", "t",
                        [this](dbus::MethodCall &call) {
        const auto revision = m_store.refresh();
        if (!revision) {
            call.replyError(revision.error.name, revision.error.message);
            return;
        }
        call.reply(uint64_t(*revision.value));
        notifyChanged("all", "all");
    });

    m_object->addMethod("GetRevision", "", "t",
                        [this](dbus::MethodCall &call) {
        const auto revision = m_store.revision();
        if (!revision) {
            call.replyError(revision.error.name, revision.error.message);
            return;
        }
        call.reply(uint64_t(*revision.value));
    });

    m_object->addMethod("GetReport", "s", "s",
                        [this](dbus::MethodCall &call) {
        std::string target;
        if (!call.read(target)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a target");
            return;
        }
        const auto state = m_store.effective(target);
        if (!state) {
            call.replyError(state.error.name, state.error.message);
            return;
        }
        call.reply(effectiveToJson(*state.value).serialize(false));
    });

    m_object->addMethod("ListTransactions", "", "as",
                        [this](dbus::MethodCall &call) {
        authorize(call, [this](dbus::MethodCall &request) {
            const auto transactions = m_store.listTransactions();
            if (!transactions) {
                request.replyError(transactions.error.name, transactions.error.message);
                return;
            }
            request.reply(*transactions.value);
        });
    });

    m_object->addMethod("Rollback", "s", "",
                        [this](dbus::MethodCall &call) {
        std::string transactionId;
        if (!call.read(transactionId)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a transaction identifier");
            return;
        }
        authorize(call, [this, transactionId = std::move(transactionId)](dbus::MethodCall &request) {
            const auto result = m_store.rollback(transactionId);
            if (!result) {
                request.replyError(result.error.name, result.error.message);
                return;
            }
            request.reply();
            notifyChanged("all", "all");
        });
    });

    m_object->addSignal("Changed", "ss");
    m_object->addSignal("GPOChanged", "s");
    m_object->addSignal("FeatureChanged", "ssss");
    return m_object->publish();
}

void PolicyService::authorize(dbus::MethodCall &call,
                              std::function<void(dbus::MethodCall &)> operation)
{
    dbus::MethodCall request = call;
    dbus::Message check = m_bus->newMethodCall(
            "org.freedesktop.PolicyKit1", "/org/freedesktop/PolicyKit1/Authority",
            "org.freedesktop.PolicyKit1.Authority", "CheckAuthorization");
    const PolkitSubject subject{"system-bus-name", {{"name", dbus::Variant(call.message().sender())}}};
    check.append(subject, std::string(kPolkitAction), std::map<std::string, std::string>(),
                 uint32_t(1), std::string());

    Lingmo::Core::callDetached(
            m_bus, check,
            [request, operation = std::move(operation)](const dbus::Reply &reply) mutable {
                std::tuple<bool, bool, std::map<std::string, std::string>> result;
                if (!reply.read(result)) {
                    request.replyError(kErrorFailed, "Could not verify policy authorization");
                    return;
                }
                if (!std::get<0>(result)) {
                    request.replyError("org.freedesktop.DBus.Error.AccessDenied",
                                       "Not authorized to manage group policy");
                    return;
                }
                operation(request);
            },
            std::chrono::hours(24));
}

void PolicyService::notifyGpo(const std::string &id)
{
    if (m_object)
        m_object->emitSignal("GPOChanged", id);
}

void PolicyService::notifyChanged(const std::string &scope, const std::string &target)
{
    if (m_object)
        m_object->emitSignal("Changed", scope, target);
}
