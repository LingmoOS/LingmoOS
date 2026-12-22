// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/dbus.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace dbus = Lingmo::Base::dbus;

namespace {

constexpr char kService[] = "org.lingmo.Policy";
constexpr char kObject[] = "/org/lingmo/Policy";
constexpr char kInterface[] = "org.lingmo.Policy";

template<typename T>
T valueOf(const dbus::VariantMap &map, const std::string &key, T fallback = T())
{
    const auto it = map.find(key);
    return it == map.end() ? fallback : it->second.value<T>(fallback);
}

void printError(const std::string &context, const dbus::Reply &reply, const std::string &fallback)
{
    std::cerr << context << ": "
              << (reply.isError() ? reply.error().message : fallback) << '\n';
}

int usage()
{
    std::cerr << "Usage:\n"
              << "  lingmo-policy gpo list\n"
              << "  lingmo-policy gpo show <gpo-id>\n"
              << "  lingmo-policy gpo create <name>\n"
              << "  lingmo-policy gpo delete <gpo-id>\n"
              << "  lingmo-policy gpo enable|disable <gpo-id> [computer|user]\n"
              << "  lingmo-policy assign <computer|user:all|user:<uid>> <gpo-id> [--enforced]\n"
              << "  lingmo-policy unassign <computer|user:all|user:<uid>> <gpo-id>\n"
              << "  lingmo-policy set <gpo-id> <computer|user|user:<uid>> <key> <value>\n"
              << "  lingmo-policy unset <gpo-id> <computer|user|user:<uid>> <key>\n"
              << "  lingmo-policy update\n"
              << "  lingmo-policy report [--target=computer|user:all|user:<uid>] [--json]\n"
              << "  lingmo-policy feature list\n"
              << "  lingmo-policy feature status [--target=computer|user:all|user:<uid>] [--json]\n"
              << "  lingmo-policy feature enable|disable <feature-id> [--target=computer|user|user:all|user:<uid>]\n"
              << "  lingmo-policy transactions\n"
              << "  lingmo-policy rollback <transaction-id|latest>\n";
    return 2;
}

bool parseTargetOption(const std::vector<std::string> &args, std::string &target, bool &json,
                       std::vector<std::string> &positional)
{
    target = "computer";
    json = false;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        if (arg == "--json") {
            json = true;
        } else if (arg.rfind("--target=", 0) == 0) {
            target = arg.substr(9);
        } else if (arg == "--target" && i + 1 < args.size()) {
            target = args[++i];
        } else {
            positional.push_back(arg);
        }
    }
    return !target.empty();
}

bool targetValid(const std::string &target)
{
    if (target == "computer" || target == "user" || target == "user:all")
        return true;
    return target.rfind("user:", 0) == 0 && target.size() > 5 &&
           std::all_of(target.begin() + 5, target.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
}

void printFeatureStatus(const std::map<std::string, dbus::VariantMap> &features)
{
    for (const auto &[id, map] : features) {
        const std::string effective = valueOf<std::string>(map, "effective", "disabled");
        const bool locked = valueOf<bool>(map, "locked", false);
        const bool available = valueOf<bool>(map, "available", true);
        const std::string activation = valueOf<std::string>(map, "activation", "live");
        const std::string source = valueOf<std::string>(map, "source", "default");
        std::cout << id << ": " << effective;
        if (locked)
            std::cout << " [managed by " << source << "]";
        else
            std::cout << " [default/local]";
        if (activation != "live")
            std::cout << " (activation: " << activation << ")";
        if (!available) {
            const std::string blocked = valueOf<std::string>(map, "blockedBy", "");
            std::cout << " [unavailable" << (blocked.empty() ? "" : " due to " + blocked) << "]";
        }
        const std::string name = valueOf<std::string>(map, "name", "");
        if (!name.empty())
            std::cout << " — " << name;
        std::cout << '\n';
    }
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2)
        return usage();

    auto bus = dbus::Connection::open(dbus::Connection::Bus::System);
    if (!bus) {
        std::cerr << "Cannot connect to the system D-Bus\n";
        return 1;
    }
    dbus::Proxy policy(bus.get(), kService, kObject, kInterface);
    policy.setInteractiveAuthorizationAllowed(true);
    policy.setTimeout(std::chrono::hours(24));

    const std::string command = argv[1];
    std::vector<std::string> args;
    for (int i = 2; i < argc; ++i)
        args.emplace_back(argv[i]);

    if (command == "gpo" && !args.empty()) {
        const std::string sub = args[0];
        if (sub == "list" && args.size() == 1) {
            const dbus::Reply reply = policy.call("ListGPOs");
            const auto gpos = reply.value<std::map<std::string, dbus::VariantMap>>();
            if (!gpos) {
                printError("Cannot list GPOs", reply, "invalid service response");
                return 1;
            }
            if (gpos->empty()) {
                std::cout << "No GPOs\n";
                return 0;
            }
            for (const auto &[id, map] : *gpos) {
                std::cout << id << "\t" << valueOf<std::string>(map, "name", "") << "\t"
                          << (valueOf<bool>(map, "enabled", true) ? "enabled" : "disabled")
                          << "\tv" << valueOf<uint64_t>(map, "version", 0) << '\n';
            }
            return 0;
        }
        if (sub == "show" && args.size() == 2) {
            const dbus::Reply reply = policy.call("GetGPO", args[1]);
            if (reply.isError()) {
                printError("Cannot show GPO", reply, "invalid service response");
                return 1;
            }
            const auto text = reply.value<std::string>();
            if (!text) {
                printError("Cannot show GPO", reply, "invalid service response");
                return 1;
            }
            std::cout << *text << '\n';
            return 0;
        }
        if (sub == "create" && args.size() == 2) {
            const dbus::Reply reply = policy.call("CreateGPO", args[1]);
            const auto id = reply.value<std::string>();
            if (!id) {
                printError("Cannot create GPO", reply, "invalid service response");
                return 1;
            }
            std::cout << *id << '\n';
            return 0;
        }
        if (sub == "delete" && args.size() == 2) {
            const dbus::Reply reply = policy.call("DeleteGPO", args[1]);
            if (!reply) {
                printError("Cannot delete GPO", reply, "invalid service response");
                return 1;
            }
            std::cout << "Deleted GPO " << args[1] << '\n';
            return 0;
        }
        if ((sub == "enable" || sub == "disable") && (args.size() == 2 || args.size() == 3)) {
            const bool enabled = sub == "enable";
            const dbus::Reply reply = args.size() == 2
                    ? policy.call("SetGPOEnabled", args[1], enabled)
                    : policy.call("SetGPOHalfEnabled", args[1], args[2], enabled);
            if (!reply) {
                printError("Cannot change GPO state", reply, "invalid service response");
                return 1;
            }
            std::cout << (enabled ? "Enabled " : "Disabled ") << args[1] << '\n';
            return 0;
        }
        return usage();
    }

    if ((command == "assign" || command == "unassign") && args.size() >= 2 && args.size() <= 3) {
        const std::string target = args[0];
        const std::string gpoId = args[1];
        const bool enforced = args.size() == 3 && args[2] == "--enforced";
        if (args.size() == 3 && !enforced) {
            std::cerr << "Unknown option: " << args[2] << '\n';
            return 2;
        }
        const dbus::Reply current = policy.call("GetAssignments", target);
        const auto entries = current.value<std::vector<std::tuple<std::string, bool>>>();
        if (!entries) {
            printError("Cannot read assignments", current, "invalid service response");
            return 1;
        }
        std::vector<std::tuple<std::string, bool>> updated = *entries;
        if (command == "assign") {
            const bool exists = std::any_of(updated.begin(), updated.end(),
                                            [&](const auto &entry) { return std::get<0>(entry) == gpoId; });
            if (!exists)
                updated.emplace_back(gpoId, enforced);
        } else {
            updated.erase(std::remove_if(updated.begin(), updated.end(),
                                         [&](const auto &entry) { return std::get<0>(entry) == gpoId; }),
                          updated.end());
        }
        const dbus::Reply reply = policy.call("SetAssignments", target, updated);
        if (!reply) {
            printError("Cannot update assignments", reply, "invalid service response");
            return 1;
        }
        std::cout << (command == "assign" ? "Assigned " : "Unassigned ") << gpoId
                  << (enforced ? " (enforced)" : "") << " on " << target << '\n';
        return 0;
    }

    if ((command == "set" && args.size() == 4) || (command == "unset" && args.size() == 3)) {
        const dbus::Reply reply = command == "set"
                ? policy.call("SetPolicy", args[0], args[1], args[2], args[3])
                : policy.call("UnsetPolicy", args[0], args[1], args[2]);
        if (!reply) {
            printError(command == "set" ? "Cannot set policy" : "Cannot unset policy", reply,
                       "invalid service response");
            return 1;
        }
        std::cout << (command == "set" ? "Policy updated" : "Policy unset") << '\n';
        return 0;
    }

    if (command == "update" && args.empty()) {
        const dbus::Reply reply = policy.call("Refresh");
        const auto revision = reply.value<uint64_t>();
        if (!revision) {
            printError("Cannot refresh policy", reply, "invalid service response");
            return 1;
        }
        std::cout << "Policy refreshed; revision " << *revision << '\n';
        return 0;
    }

    if (command == "report") {
        std::string target;
        bool json = false;
        std::vector<std::string> positional;
        parseTargetOption(args, target, json, positional);
        if (!positional.empty() || !targetValid(target)) {
            return usage();
        }
        if (json) {
            const dbus::Reply reply = policy.call("GetReport", target);
            const auto text = reply.value<std::string>();
            if (!text) {
                printError("Cannot read policy report", reply, "invalid service response");
                return 1;
            }
            std::cout << *text << '\n';
            return 0;
        }
        const dbus::Reply effectiveReply = policy.call("GetEffective", target);
        const auto policies = effectiveReply.value<std::map<std::string, dbus::VariantMap>>();
        const dbus::Reply featuresReply = policy.call("GetFeatureStates", target);
        const auto features = featuresReply.value<std::map<std::string, dbus::VariantMap>>();
        const dbus::Reply revisionReply = policy.call("GetRevision");
        const auto revision = revisionReply.value<uint64_t>();
        if (!policies || !features) {
            printError("Cannot read policy report", policies ? featuresReply : effectiveReply,
                       "invalid service response");
            return 1;
        }
        std::cout << "Target: " << target;
        if (revision)
            std::cout << " (revision " << *revision << ")";
        std::cout << "\n\nPolicies:\n";
        if (policies->empty())
            std::cout << "  (none)\n";
        for (const auto &[id, map] : *policies) {
            std::cout << "  " << id << " = " << valueOf<std::string>(map, "value", "") << " ["
                      << valueOf<std::string>(map, "source", "default") << ", "
                      << valueOf<std::string>(map, "scope", "") << ", locked";
            if (valueOf<bool>(map, "enforced", false))
                std::cout << ", enforced";
            if (valueOf<bool>(map, "conflict", false))
                std::cout << ", conflict";
            std::cout << "]\n";
        }
        std::cout << "\nFeatures:\n";
        if (features->empty())
            std::cout << "  (none)\n";
        printFeatureStatus(*features);
        return 0;
    }

    if (command == "feature" && !args.empty()) {
        const std::string sub = args[0];
        std::vector<std::string> rest(args.begin() + 1, args.end());
        std::string target;
        bool json = false;
        std::vector<std::string> positional;
        parseTargetOption(rest, target, json, positional);
        if (!targetValid(target)) {
            return usage();
        }
        if (sub == "list" && positional.empty()) {
            const dbus::Reply reply = policy.call("ListFeatures");
            const auto features = reply.value<std::map<std::string, dbus::VariantMap>>();
            if (!features) {
                printError("Cannot list features", reply, "invalid service response");
                return 1;
            }
            for (const auto &[id, map] : *features) {
                std::cout << id << "\t" << valueOf<std::string>(map, "scope", "computer") << "\t"
                          << valueOf<std::string>(map, "default", "enabled") << "\t"
                          << valueOf<std::string>(map, "activation", "live") << "\t"
                          << valueOf<std::string>(map, "name", "") << '\n';
            }
            return 0;
        }
        if (sub == "status" && positional.empty()) {
            if (json) {
                const dbus::Reply reply = policy.call("GetReport", target);
                const auto text = reply.value<std::string>();
                if (!text) {
                    printError("Cannot read feature states", reply, "invalid service response");
                    return 1;
                }
                std::cout << *text << '\n';
                return 0;
            }
            const dbus::Reply reply = policy.call("GetFeatureStates", target);
            const auto features = reply.value<std::map<std::string, dbus::VariantMap>>();
            if (!features) {
                printError("Cannot read feature states", reply, "invalid service response");
                return 1;
            }
            printFeatureStatus(*features);
            return 0;
        }
        if ((sub == "enable" || sub == "disable") && positional.size() == 1) {
            const dbus::Reply reply = policy.call("SetFeaturePolicy", positional[0], target,
                                                  sub == "enable" ? "enabled" : "disabled");
            if (!reply) {
                printError("Cannot change feature policy", reply, "invalid service response");
                return 1;
            }
            std::cout << "Set " << positional[0] << " to " << (sub == "enable" ? "enabled" : "disabled")
                      << " for " << target << '\n';
            return 0;
        }
        return usage();
    }

    if (command == "transactions" && args.empty()) {
        const dbus::Reply reply = policy.call("ListTransactions");
        const auto transactions = reply.value<std::vector<std::string>>();
        if (!transactions) {
            printError("Cannot list transactions", reply, "invalid service response");
            return 1;
        }
        for (const std::string &id : *transactions)
            std::cout << id << '\n';
        return 0;
    }

    if (command == "rollback" && args.size() == 1) {
        const dbus::Reply reply = policy.call("Rollback", args[0]);
        if (!reply) {
            printError("Cannot roll back transaction", reply, "invalid service response");
            return 1;
        }
        std::cout << "Transaction rolled back\n";
        return 0;
    }

    return usage();
}
