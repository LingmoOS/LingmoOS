// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

class EtcFileStore
{
public:
    struct Error
    {
        std::string name;
        std::string message;
    };

    template<typename T>
    struct Result
    {
        std::optional<T> value;
        Error error;

        explicit operator bool() const { return value.has_value(); }
    };

    struct File
    {
        std::vector<uint8_t> contents;
        std::string resolvedPath;
    };

    EtcFileStore(std::string etcRoot, std::string transactionRoot);

    Result<std::vector<std::string>> listFiles() const;
    Result<File> readFile(const std::string &path) const;
    Result<std::string> writeFile(const std::string &path, const std::string &resolvedPath,
                                  const std::vector<uint8_t> &expectedContents,
                                  const std::vector<uint8_t> &contents);
    Result<bool> rollback(const std::string &transactionId);

private:
    Result<std::string> resolveFile(const std::string &path) const;

    std::string m_etcRoot;
    std::string m_transactionRoot;
};
