// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "registryservice.h"

#include "common/detached_call.h"

#include <chrono>
#include <map>
#include <tuple>

namespace dbus = Lingmo::Base::dbus;

namespace {

constexpr char kPolkitAction[] = "org.lingmo.registry.modify-etc";
constexpr char kErrorFailed[] = "org.lingmo.Registry.Error.Failed";

using PolkitSubject = std::tuple<std::string, dbus::VariantMap>;

} // namespace

RegistryService::RegistryService(EtcFileStore &store)
    : m_store(store)
{
}

bool RegistryService::exportTo(Lingmo::Base::DBus::Connection *bus)
{
    m_bus = bus;
    m_object = std::make_unique<dbus::Object>(bus, "/org/lingmo/Registry", "org.lingmo.Registry");
    m_object->addMethod(
            "ListFiles", "", "as",
            [this](dbus::MethodCall &call) {
                authorize(call, [this](dbus::MethodCall &request) {
                    const auto result = m_store.listFiles();
                    if (!result)
                        request.replyError(result.error.name, result.error.message);
                    else
                        request.reply(*result.value);
                });
            });
    m_object->addMethod(
            "ReadFile", "s", "ays",
            [this](dbus::MethodCall &call) {
                std::string path;
                if (!call.read(path)) {
                    call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a relative /etc path");
                    return;
                }
                authorize(call, [this, path = std::move(path)](dbus::MethodCall &request) {
                    const auto result = m_store.readFile(path);
                    if (!result) {
                        request.replyError(result.error.name, result.error.message);
                        return;
                    }
                    request.reply(result.value->contents, result.value->resolvedPath);
                });
            });
    m_object->addMethod(
            "WriteFile", "ssayay", "s",
            [this](dbus::MethodCall &call) {
                std::string path;
                std::string resolvedPath;
                std::vector<uint8_t> expected;
                std::vector<uint8_t> contents;
                if (!call.read(path, resolvedPath, expected, contents)) {
                    call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Invalid file update request");
                    return;
                }
                authorize(call, [this, path = std::move(path), resolvedPath = std::move(resolvedPath),
                                 expected = std::move(expected), contents = std::move(contents)](
                                        dbus::MethodCall &request) {
                    const auto result = m_store.writeFile(path, resolvedPath, expected, contents);
                    if (!result)
                        request.replyError(result.error.name, result.error.message);
                    else
                        request.reply(*result.value);
                });
            });
    m_object->addMethod(
            "Rollback", "s", "",
            [this](dbus::MethodCall &call) {
                std::string transactionId;
                if (!call.read(transactionId)) {
                    call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Expected a transaction identifier");
                    return;
                }
                authorize(call, [this, transactionId = std::move(transactionId)](dbus::MethodCall &request) {
                    const auto result = m_store.rollback(transactionId);
                    if (!result)
                        request.replyError(result.error.name, result.error.message);
                    else
                        request.reply();
                });
            });
    return m_object->publish();
}

void RegistryService::authorize(
        dbus::MethodCall &call, std::function<void(dbus::MethodCall &)> operation)
{
    dbus::MethodCall request = call;
    dbus::Message check = m_bus->newMethodCall(
            "org.freedesktop.PolicyKit1", "/org/freedesktop/PolicyKit1/Authority",
            "org.freedesktop.PolicyKit1.Authority", "CheckAuthorization");
    const PolkitSubject subject {"system-bus-name", {{"name", dbus::Variant(call.message().sender())}}};
    check.append(subject, std::string(kPolkitAction), std::map<std::string, std::string>(),
                 uint32_t(1), std::string());

    Lingmo::Core::callDetached(
            m_bus, check,
            [request, operation = std::move(operation)](const dbus::Reply &reply) mutable {
                std::tuple<bool, bool, std::map<std::string, std::string>> result;
                if (!reply.read(result)) {
                    request.replyError(kErrorFailed, "Could not verify registry authorization");
                    return;
                }
                if (!std::get<0>(result)) {
                    request.replyError("org.freedesktop.DBus.Error.AccessDenied",
                                       "Not authorized to modify system configuration");
                    return;
                }
                operation(request);
            },
            std::chrono::hours(24));
}
