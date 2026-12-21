#pragma once

#include <string>

namespace kiki::native::maintenance {

bool readIniBoolean(const std::wstring &path, const std::string &section,
                    const std::string &key, bool fallback = false);

bool setIniBoolean(const std::wstring &path, const std::string &section,
                   const std::string &key, bool enabled,
                   std::wstring *error = nullptr);

/* The trimmed raw value of the setting, empty when the file is unreadable
 * or the key is absent. */
std::wstring readIniValue(const std::wstring &path, const std::wstring &section,
                          const std::wstring &key);

/* Writes Key = value in place, preserving every other byte of the file and
 * creating the file, section or key when absent. An empty value writes an
 * explicitly blank "Key =" line rather than removing the setting. */
bool setIniValue(const std::wstring &path, const std::wstring &section,
                 const std::wstring &key, const std::wstring &value,
                 std::wstring *error = nullptr);

bool createProfileSidecar(const std::wstring &tableFile,
                          const std::string &gameId,
                          const std::string &version,
                          std::wstring *createdSidecar = nullptr,
                          std::wstring *error = nullptr,
                          bool folderNamed = false,
                          const std::string &initialSettings = {});

bool replaceFileTransactionally(const std::wstring &source,
                                const std::wstring &destination,
                                const std::wstring &transactionId,
                                std::wstring *error = nullptr);

}  // namespace kiki::native::maintenance
