#include "game/flow/SaveGames.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <format>

#include <json.hpp>

#include "core/DotNet.h"
#include "core/Files.h"

#if defined(__vita__)
#include <psp2/rtc.h>
#endif

namespace Mdk::Game::Flow
{
    namespace
    {
        int Number(const nlohmann::json& root, const char* name, int fallback)
        {
            auto value = root.find(name);
            return value != root.end() && value->is_number() ? ToInt(value->get<double>()) : fallback;
        }
    }

    std::string SaveGame::ToJson() const
    {
        // Utf8JsonWriter's order and compact form, not nlohmann's (sorted keys).
        auto text = std::format(R"({{"type":{},"level":{},"health":{},"deaths":{},"strike_used":{},"time":{})",
            static_cast<int>(Kind), Level, Health, Deaths, StrikeUsed ? "true" : "false", nlohmann::json(Time).dump());
        if (State.has_value())
        {
            text += R"(,"snapshot":)" + *State;
        }

        return text + "}";
    }

    std::optional<SaveGame> SaveGame::Parse(const std::string& text)
    {
        try
        {
            auto root = nlohmann::json::parse(text);
            auto levelValue = root.is_object() ? root.find("level") : root.end();
            if (!root.is_object() || levelValue == root.end())
            {
                return std::nullopt;
            }

            auto level = ToInt(levelValue->get<double>());
            if (level < FirstLevel || level > LastLevel)
            {
                return std::nullopt;
            }

            auto kind = static_cast<SaveKind>(Number(root, "type", static_cast<int>(SaveKind::LevelStart)));
            auto s = root.find("strike_used");
            auto strike = s != root.end() && s->is_boolean() && s->get<bool>();
            auto t = root.find("time");
            auto time = t != root.end() && t->is_string() ? t->get<std::string>() : "";
            auto snapshot = root.find("snapshot");
            auto state = snapshot != root.end() && snapshot->is_object() ? std::optional<std::string>(snapshot->dump()) : std::nullopt;
            return SaveGame{kind, level, Number(root, "health", FullHealth), Number(root, "deaths", 0), strike, time, state};
        }
        catch (const nlohmann::json::parse_error&)
        {
            return std::nullopt;
        }
    }

    bool SaveGames::Write(const std::string& name, const SaveGame& save)
    {
        try
        {
            Mdk::Directory::CreateDirectory(_directory);
            File::WriteAllText(PathOf(name), save.ToJson());
            return true;
        }
        catch (const IOException&)
        {
            return false;
        }
    }

    SaveGames::Writer::Writer(const SaveGames& saves, const std::string& name, const SaveGame& save)
        : _path(saves.PathOf(name)), _temporary(Path::Combine(saves._directory, name + ".tmp")), _text(save.ToJson())
    {
        try
        {
            Mdk::Directory::CreateDirectory(saves._directory);
        }
        catch (const IOException&)
        {
            // The file can't be opened then.
        }

        _file.open(_temporary, std::ios::binary | std::ios::trunc);
    }

    bool SaveGames::Writer::WriteTo(float part)
    {
        const auto goal = part >= 1.f ? _text.size() : static_cast<size_t>(static_cast<float>(_text.size()) * part);
        if (goal > _written)
        {
            _file.write(_text.data() + _written, static_cast<std::streamsize>(goal - _written));
            _written = goal;
        }

        return _file.good();
    }

    float SaveGames::Writer::Written() const { return static_cast<float>(_written) / static_cast<float>(_text.size()); }

    bool SaveGames::Writer::Finish()
    {
        _file.close();
        if (_file.fail() || _written != _text.size())
        {
            std::remove(_temporary.c_str());
            return false;
        }

        // The Vita doesn't rename over a file.
        std::remove(_path.c_str());
        return std::rename(_temporary.c_str(), _path.c_str()) == 0;
    }

    bool SaveGames::Exists(const std::string& name) const { return File::Exists(PathOf(name)); }

    std::vector<SaveGames::Entry> SaveGames::Newest() const
    {
        std::vector<Entry> entries;
        for (const auto& name : List())
        {
            if (name == LastGame)
            {
                continue;
            }

            // The snapshot, nearly all of the file, comes after these.
            std::string start(256, '\0');
            std::ifstream file(PathOf(name), std::ios::binary);
            file.read(start.data(), static_cast<std::streamsize>(start.size()));
            start.resize(static_cast<size_t>(file.gcount()));
            const auto after = [&](std::string_view key)
            {
                const auto at = start.find(key);
                return at == std::string::npos ? std::string() : start.substr(at + key.size(), 19);
            };
            const int level = std::atoi(after("\"level\":").c_str());
            entries.push_back({name, level >= 3 && level <= 8 ? level : 0, after("\"time\":\"")});
        }

        std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.Time > b.Time; });
        return entries;
    }

    std::string SaveGames::FreeName(const std::string& name) const
    {
        auto free = name;
        for (int i = 1; Exists(free); i++)
        {
            free = std::format("SAVE{}", i);
        }

        return free;
    }

    std::string SaveGames::When(const std::string& time)
    {
        int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
        if (std::sscanf(time.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &year, &month, &day, &hour, &minute, &second) != 6
            || month < 1 || month > 12)
        {
            return "";
        }

#if defined(__vita__)
        SceDateTime clock{};
        clock.year = static_cast<unsigned short>(year);
        clock.month = static_cast<unsigned short>(month);
        clock.day = static_cast<unsigned short>(day);
        clock.hour = static_cast<unsigned short>(hour);
        clock.minute = static_cast<unsigned short>(minute);
        clock.second = static_cast<unsigned short>(second);
        SceRtcTick utc{}, local{};
        if (sceRtcGetTick(&clock, &utc) >= 0 && sceRtcConvertUtcToLocalTime(&utc, &local) >= 0 && sceRtcSetTick(&clock, &local) >= 0)
        {
            year = clock.year;
            month = clock.month;
            day = clock.day;
            hour = clock.hour;
            minute = clock.minute;
        }
#endif

        static constexpr const char* Months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        return std::format("{} {}, {}  {}:{:02} {}", Months[month - 1], day, year, hour % 12 == 0 ? 12 : hour % 12, minute, hour < 12 ? "AM" : "PM");
    }

    std::optional<SaveGame> SaveGames::Read(const std::string& name) const
    {
        auto path = PathOf(name);
        return File::Exists(path) ? SaveGame::Parse(File::ReadAllText(path)) : std::nullopt;
    }

    void SaveGames::Delete(const std::string& name)
    {
        if (File::Exists(PathOf(name)))
        {
            File::Delete(PathOf(name));
        }
    }

    std::vector<std::string> SaveGames::List() const
    {
        if (!Mdk::Directory::Exists(_directory))
        {
            return {};
        }

        std::vector<std::string> names;
        for (const auto& file : Mdk::Directory::GetFiles(_directory, std::string("*") + Extension))
        {
            names.push_back(Path::GetFileNameWithoutExtension(file));
        }

        std::sort(names.begin(), names.end());
        return names;
    }

    std::optional<std::string> SaveGames::QuickSlot(const std::optional<std::string>& session) const
    {
        if (session.has_value() && File::Exists(PathOf(*session)))
        {
            return session;
        }

        // OrderByDescending is stable: the first of equally new files wins.
        auto names = List();
        std::stable_sort(names.begin(), names.end(), [this](const std::string& a, const std::string& b)
            {
                return File::LastWriteTime(PathOf(a)) > File::LastWriteTime(PathOf(b));
            });
        return names.empty() ? std::nullopt : std::optional<std::string>(names.front());
    }

    std::string SaveGames::PathOf(const std::string& name) const
    {
        return Path::Combine(_directory, name + Extension);
    }

    SaveGames SaveGames::In(const std::string& userFolder)
    {
        return SaveGames(Path::Combine(userFolder, SavesFolder));
    }
}
