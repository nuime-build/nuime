// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#include "Config.hpp"
#include <Ishiko/TidyYAML.hpp>

using namespace Nuime;

Config::Config()
{
}

void Config::load(const boost::filesystem::path& path, Ishiko::Error& error)
{
    m_root_directory = path.parent_path();

    try
    {
        YAML::Node root = YAML::LoadFile(path.string());

        for (const auto& entry_node : root["resolve"])
        {
            ResolveEntry entry;
            entry.url_prefix = entry_node["url-prefix"].as<std::string>();
            entry.path = entry_node["path"].as<std::string>();
            m_resolve_entries.push_back(entry);
        }
    }
    catch (const std::exception& e)
    {
        error.fail(Ishiko::ErrorsErrorCategory::Get(),
            static_cast<int>(Ishiko::ErrorsErrorCategory::Value::generic_error), e.what(), __FILE__, __LINE__);
    }
}

const boost::filesystem::path& Config::rootDirectory() const
{
    return m_root_directory;
}

bool Config::resolve(const std::string& url, boost::filesystem::path& path) const
{
    const ResolveEntry* best_match = nullptr;
    for (const ResolveEntry& entry : m_resolve_entries)
    {
        if ((url.size() >= entry.url_prefix.size()) &&
            (url.compare(0, entry.url_prefix.size(), entry.url_prefix) == 0))
        {
            if ((best_match == nullptr) || (entry.url_prefix.size() > best_match->url_prefix.size()))
            {
                best_match = &entry;
            }
        }
    }

    if (best_match == nullptr)
    {
        return false;
    }

    boost::filesystem::path local(best_match->path + url.substr(best_match->url_prefix.size()));
    if (local.is_absolute())
    {
        path = local;
    }
    else
    {
        path = m_root_directory / local;
    }
    return true;
}
