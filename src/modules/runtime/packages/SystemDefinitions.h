#pragma once
#include "../../../core/Json.h"
#include <filesystem>
#include <memory>
#include <mutex>
#include <map>
#include <vector>
#include <stdexcept>

namespace kiki::native::systems {
struct Definition {
    json::Value data;
    std::string get(const char *key) const {
        const auto *field = data.find(key);
        return field && field->isString() ? field->string() : std::string{};
    }
    bool flag(const char *key, bool fallback = false) const {
        const auto *value = data.find(key);
        return value && value->isBoolean() ? value->boolean() : fallback;
    }
    unsigned number(const char *key) const {
        uint64_t n = 0;
        const auto *value = data.find(key);
        return value && value->unsignedInteger(&n) && n <= 255 ? unsigned(n) : 0;
    }
    std::wstring label(const char *key) const {
        const auto value = get(key);
        return {value.begin(), value.end()};
    }
};
using DefinitionPtr = std::shared_ptr<const Definition>;
struct Definitions {
    std::map<std::string, DefinitionPtr, std::less<>> systems;
    DefinitionPtr registration;
    DefinitionPtr catalog;
    std::filesystem::path root;

    void add(const std::string &bytes, const std::string &expected = {}) {
        auto item = std::make_shared<Definition>();
        if (!json::parse(bytes, &item->data, nullptr, 16384)) throw std::runtime_error("Invalid system definition");
        const auto id = item->get("system");
        if (id.empty() || (!expected.empty() && id != expected) || item->get("prefix").empty() ||
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != id.npos ||
            !systems.emplace(id,item).second) throw std::runtime_error("Invalid system identity");
        if (const auto *record = item->data.find("registration")) {
            auto value = std::make_shared<Definition>(Definition{*record});
            const auto profile = value->get("profile");
            const auto prefix = value->get("gameId") + "/";
            const auto digest = value->get("payloadHash");
            if (registration || value->get("system") != id || profile.rfind(prefix,0) != 0 ||
                profile.size() <= prefix.size() || digest.size() != 64 ||
                digest.find_first_not_of("0123456789abcdef") != digest.npos ||
                value->get("record").rfind("installations/",0) != 0)
                throw std::runtime_error("Invalid system registration");
            for (auto key : {"module","probe","entry","record","manifestKey","dependency","pythonVersion","gameId"}) {
                const auto name = value->get(key);
                const auto leaf = name.substr(std::string_view(key) == "record" ? std::string_view("installations/").size() : 0);
                if (leaf.empty() || leaf.find("..") != leaf.npos ||
                    leaf.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") != leaf.npos)
                    throw std::runtime_error("Invalid registration field");
            }
            registration = value;
        }
        if (item->flag("machineCatalog")) {
            const auto profile = item->get("profile"), prefix = item->get("model") + "/";
            if (catalog || profile.rfind(prefix,0) != 0 || profile.size() <= prefix.size() ||
                item->get("localSchema").empty() || !item->number("capabilities"))
                throw std::runtime_error("Invalid or ambiguous local catalog");
            for (auto key : {"localFile","module","payload","gameId","model"}) {
                const auto leaf = item->get(key);
                if (leaf.empty() || leaf.find("..") != leaf.npos ||
                    leaf.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") != leaf.npos)
                    throw std::runtime_error("Invalid catalog filename");
            }
            catalog = item;
        }
    }
};

inline std::shared_ptr<const Definitions> &definitionStore() {
    static std::shared_ptr<const Definitions> value = [] {
        auto result = std::make_shared<Definitions>();
        return result;
    }();
    return value;
}
inline std::mutex definitionMutex;
inline auto definitions() {
    std::lock_guard guard(definitionMutex);
    return definitionStore();
}
inline DefinitionPtr definition(std::string_view id) {
    const auto current = definitions();
    const auto it = current->systems.find(id);
    return it == current->systems.end() ? nullptr : it->second;
}
namespace registration {
inline std::string get(const char *key) {
    const auto item = definitions()->registration;
    return item ? item->get(key) : std::string{};
}
inline std::filesystem::path selection(const std::filesystem::path &store) {
    return store / get("system") / "active.json";
}
}
}
