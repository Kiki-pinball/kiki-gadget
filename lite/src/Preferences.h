#pragma once

#include "Workflow.h"
#include "core/Json.h"

namespace kiki::lite {
inline constexpr char settingsName[] = "kiki-gadget-settings.json";

// Store prepared game locations, never the source card, keys or credentials.
bool readSettings(const fs::path &file, native::json::Value &document);
bool writeSettings(const fs::path &file, native::json::Value::Object root);
fs::path executablePath();
fs::path preferenceFile();
enum class Minimize { Ask, Taskbar, Tray };
Minimize minimizePreference(const fs::path &file);
bool saveMinimizePreference(const fs::path &file, Minimize choice);
bool loadSelection(const fs::path &file, Installation &host);
bool saveSelection(const fs::path &file, const Installation &host);
std::vector<Table> savedGames(const fs::path &file);
bool rememberGame(const fs::path &file, const Table &game);
} // namespace kiki::lite
