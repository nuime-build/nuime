// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#ifndef GUARD_NUIME_CONFIG_HPP
#define GUARD_NUIME_CONFIG_HPP

#include <Ishiko/Errors.hpp>
#include <boost/filesystem/path.hpp>
#include <string>
#include <vector>

namespace Nuime
{
    // The contents of a '.nuime-config' file: tool-level configuration that lives above the individual
    // build files and drives the engine. For now it only carries the resolve map that turns dependency
    // URLs (identities) into local build file paths, but it is expected to grow other settings over time.
    //
    // Discovery of the file (walking up the directory tree) happens at the CLI edge; this class only
    // loads a file it is handed and answers resolution queries, which keeps it injectable and its tests
    // hermetic.
    class Config
    {
    public:
        Config();

        void load(const boost::filesystem::path& path, Ishiko::Error& error);

        // The directory the config file lives in. Relative paths in the resolve map are anchored here.
        const boost::filesystem::path& rootDirectory() const;

        // Maps a dependency URL to a local build file path by longest-prefix substitution. Returns true and
        // sets 'path' if a resolve entry matches. Returns false and leaves 'path' unchanged if none does. The
        // file system is not accessed so the resolved path may not exist.
        bool resolve(const std::string& url, boost::filesystem::path& path) const;

    private:
        struct ResolveEntry
        {
            std::string url_prefix;
            std::string path;
        };

        boost::filesystem::path m_root_directory;
        std::vector<ResolveEntry> m_resolve_entries;
    };
}

#endif
