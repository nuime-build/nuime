// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#include "Engine.hpp"
#include "ErrorCategory.hpp"
#include <Nuime/BuildFiles/CMake/CMakeListsWriter.hpp>
#include <Nuime/BuildFiles/Nuime/NuimeWellKnownStrings.hpp>
#include <Ishiko/BasePlatform.hpp>
#include <boost/filesystem.hpp>
#include <cctype>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Nuime;

namespace
{

// Maps a nuime configuration axis value to the CMake configuration name it corresponds to.
std::string ToCMakeConfiguration(const std::string& configuration)
{
    if (configuration == "debug")
    {
        return "Debug";
    }
    if (configuration == "release")
    {
        return "Release";
    }
    return configuration;
}

// Maps a nuime architecture axis value to the Visual Studio platform name CMake exposes through
// CMAKE_VS_PLATFORM_NAME (which reflects the -A option), e.g. x86 -> Win32.
std::string ToVSPlatformName(const std::string& architecture)
{
    if (architecture == "x86")
    {
        return "Win32";
    }
    if (architecture == "x64")
    {
        return "x64";
    }
    if (architecture == "arm64")
    {
        return "ARM64";
    }
    return architecture;
}

// Maps a nuime platform axis value to the CMake condition that holds when building for that platform. Fails
// for a value with no CMake equivalent yet.
std::string ToCMakePlatformCondition(const std::string& platform, Ishiko::Error& error)
{
    if (platform == Ishiko::PlatformNames::k_windows)
    {
        return "WIN32";
    }
    if (platform == Ishiko::PlatformNames::k_linux)
    {
        return "CMAKE_SYSTEM_NAME STREQUAL \"Linux\"";
    }
    Fail(ErrorCategory::Value::generic_error, "unsupported platform: " + platform, __FILE__, __LINE__, error);
    return "";
}

// Compiles an input group's conditions to the condition of a CMake if() command: the values of one condition
// are alternatives (OR) and all the conditions must hold (AND). Fails if there are no conditions, callers
// must handle unconditional groups separately. An axis or a value that can't be compiled also fails rather than
// leaving the group unconditional, which would silently build platform-specific files everywhere.
std::string CompileConditions(const std::vector<NuimeCondition>& conditions, Ishiko::Error& error)
{
    if (conditions.empty())
    {
        Fail(ErrorCategory::Value::generic_error, "no conditions to compile", __FILE__, __LINE__, error);
        return "";
    }

    std::string result;
    for (const NuimeCondition& condition : conditions)
    {
        if (condition.axis() != WellKnownStrings::k_platform)
        {
            Fail(ErrorCategory::Value::generic_error, "unsupported condition axis: " + condition.axis(), __FILE__,
                __LINE__, error);
            return "";
        }
        if (condition.values().empty())
        {
            Fail(ErrorCategory::Value::generic_error, "condition on axis " + condition.axis() + " has no values",
                __FILE__, __LINE__, error);
            return "";
        }

        std::string alternatives;
        for (const std::string& value : condition.values())
        {
            std::string platform_condition = ToCMakePlatformCondition(value, error);
            if (error)
            {
                return "";
            }
            if (!alternatives.empty())
            {
                alternatives += " OR ";
            }
            alternatives += platform_condition;
        }

        if ((conditions.size() > 1) && (condition.values().size() > 1))
        {
            alternatives = "(" + alternatives + ")";
        }
        if (!result.empty())
        {
            result += " AND ";
        }
        result += alternatives;
    }
    return result;
}

// Include directories grouped by the CMake condition under which they apply.
typedef std::vector<std::pair<std::string, std::vector<std::string>>> ConditionalDirectories;

void AddConditionalDirectory(ConditionalDirectories& directories, const std::string& condition,
    const std::string& directory)
{
    for (auto& entry : directories)
    {
        if (entry.first == condition)
        {
            entry.second.push_back(directory);
            return;
        }
    }
    directories.push_back(std::make_pair(condition, std::vector<std::string>(1, directory)));
}

// Compiles a configuration tag to the piece of an OUTPUT_NAME it contributes: a build-time choice in
// multi-config generators, so one $<CONFIG:...> expression per non-empty value.
std::string CompileConfigurationTag(const NuimeStructuredFilename::Tag& tag)
{
    std::string result;
    for (const auto& value : tag.values())
    {
        if (!value.second.empty())
        {
            result += "$<$<CONFIG:" + ToCMakeConfiguration(value.first) + ">:" + value.second + ">";
        }
    }
    return result;
}

// Only executables and static libraries are exported for now, everything else is silently ignored.
bool IsExported(const NuimeTarget& target)
{
    return target.hasLabel(WellKnownStrings::k_executable) || target.hasLabel(WellKnownStrings::k_static_library);
}

// Returns the CMake languages the project needs: a language is only listed when an exported target has sources in
// it, because CMake fails to configure a project that lists a language whose compiler isn't installed. With no
// sources at all, NONE stops CMake from enabling its default languages.
std::vector<std::string> GetCMakeLanguages(const std::vector<NuimeRecipe>& recipes)
{
    bool has_cpp_sources = false;
    bool has_nasm_sources = false;
    for (const NuimeRecipe& recipe : recipes)
    {
        if (!IsExported(recipe.target()))
        {
            continue;
        }
        for (const NuimeInputGroup& input_group : recipe.inputGroups())
        {
            if (input_group.hasLabel(WellKnownStrings::k_cpp_source))
            {
                has_cpp_sources = true;
            }
            if (input_group.hasLabel(WellKnownStrings::k_nasm_source))
            {
                has_nasm_sources = true;
            }
        }
    }

    std::vector<std::string> languages;
    if (has_cpp_sources)
    {
        languages.push_back("CXX");
    }
    if (has_nasm_sources)
    {
        languages.push_back("ASM_NASM");
    }
    if (languages.empty())
    {
        languages.push_back("NONE");
    }
    return languages;
}

// Returns the part of a variable name that identifies the platforms a group is restricted to: the condition
// values in upper case, joined with underscores, e.g. WINDOWS. Only valid once the conditions compiled.
std::string GetPlatformTag(const std::vector<NuimeCondition>& conditions)
{
    std::string result;
    for (const NuimeCondition& condition : conditions)
    {
        for (const std::string& value : condition.values())
        {
            if (!result.empty())
            {
                result += "_";
            }
            for (char c : value)
            {
                result += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
        }
    }
    return result;
}

// The files of one kind, e.g. C++ sources, that are only part of the build when a condition holds.
struct ConditionalFiles
{
    std::string m_condition;
    std::string m_platform_tag;
    std::string m_variable_name;
    std::vector<std::string> m_files;
};

// All the files of one kind: those that are always part of the build and those that depend on a condition, with
// one entry per distinct condition.
struct FilesOfKind
{
    std::string m_language;
    std::string m_kind;
    std::string m_variable_name;
    std::vector<std::string> m_files;
    std::vector<ConditionalFiles> m_conditional_files;
};

// What the input groups of a recipe contribute to the CMake file.
struct RecipeInputs
{
    std::vector<FilesOfKind> m_files;
    std::vector<std::string> m_include_directories;
    ConditionalDirectories m_conditional_include_directories;
};

FilesOfKind& GetOrAddFilesOfKind(std::vector<FilesOfKind>& all_files, const std::string& language,
    const std::string& kind)
{
    for (FilesOfKind& files : all_files)
    {
        if ((files.m_language == language) && (files.m_kind == kind))
        {
            return files;
        }
    }
    FilesOfKind files;
    files.m_language = language;
    files.m_kind = kind;
    all_files.push_back(files);
    return all_files.back();
}

ConditionalFiles& GetOrAddConditionalFiles(std::vector<ConditionalFiles>& all_files, const std::string& condition,
    const std::string& platform_tag)
{
    for (ConditionalFiles& files : all_files)
    {
        if (files.m_condition == condition)
        {
            return files;
        }
    }
    ConditionalFiles files;
    files.m_condition = condition;
    files.m_platform_tag = platform_tag;
    all_files.push_back(files);
    return all_files.back();
}

// Resolves a path against the build file's directory and re-expresses it relative to the directory of the
// generated CMakeLists.txt.
std::string ToOutputRelativePath(const boost::filesystem::path& path, const boost::filesystem::path& build_file_dir,
    const boost::filesystem::path& output_dir)
{
    boost::filesystem::path result = path;
    if (result.is_relative())
    {
        result = build_file_dir / result;
    }
    return result.lexically_normal().lexically_relative(output_dir).generic_string();
}

// Gathers the files of the recognised source/header input groups, and the user include directories declared on
// those groups. Groups of the same kind with the same condition are merged.
RecipeInputs CollectInputs(const std::vector<NuimeInputGroup>& input_groups,
    const boost::filesystem::path& build_file_dir, const boost::filesystem::path& output_dir, Ishiko::Error& error)
{
    RecipeInputs result;
    for (const NuimeInputGroup& input_group : input_groups)
    {
        std::string language;
        std::string kind;
        if (input_group.hasLabel(WellKnownStrings::k_cpp_source))
        {
            language = "CPP";
            kind = "SOURCE_FILES";
        }
        else if (input_group.hasLabel(WellKnownStrings::k_cpp_header))
        {
            language = "CPP";
            kind = "HEADER_FILES";
        }
        else if (input_group.hasLabel(WellKnownStrings::k_nasm_source))
        {
            language = "NASM";
            kind = "SOURCE_FILES";
        }
        else
        {
            // Only recognised input kinds are exported for now.
            continue;
        }

        boost::filesystem::path base(input_group.base());
        std::vector<std::string> files;
        for (const NuimeInput& input : input_group.inputs())
        {
            files.push_back(ToOutputRelativePath(base / input.asString(), build_file_dir, output_dir));
        }

        std::vector<std::string> include_directories;
        for (const NuimeProperty& property : input_group.properties().properties())
        {
            if (property.name() == WellKnownStrings::k_cpp_user_include_directories)
            {
                include_directories.push_back(ToOutputRelativePath(property.value(), build_file_dir, output_dir));
            }
        }

        FilesOfKind& files_of_kind = GetOrAddFilesOfKind(result.m_files, language, kind);
        if (input_group.conditions().empty())
        {
            files_of_kind.m_files.insert(files_of_kind.m_files.end(), files.begin(), files.end());
            result.m_include_directories.insert(result.m_include_directories.end(), include_directories.begin(),
                include_directories.end());
        }
        else
        {
            std::string condition = CompileConditions(input_group.conditions(), error);
            if (error)
            {
                return result;
            }

            ConditionalFiles& conditional_files = GetOrAddConditionalFiles(files_of_kind.m_conditional_files,
                condition, GetPlatformTag(input_group.conditions()));
            conditional_files.m_files.insert(conditional_files.m_files.end(), files.begin(), files.end());
            for (const std::string& directory : include_directories)
            {
                AddConditionalDirectory(result.m_conditional_include_directories, condition, directory);
            }
        }
    }
    return result;
}

// Names the variable for each kind, e.g. CPP_SOURCE_FILES, and for each condition within it, e.g.
// CPP_WINDOWS_SOURCE_FILES. Different conditions can have the same platform tag, in which case a number is added
// to keep the names distinct, e.g. CPP_WINDOWS_LINUX_2_SOURCE_FILES.
void AssignVariableNames(RecipeInputs& inputs)
{
    for (FilesOfKind& files : inputs.m_files)
    {
        files.m_variable_name = files.m_language + "_" + files.m_kind;

        std::set<std::string> used_names;
        for (ConditionalFiles& conditional_files : files.m_conditional_files)
        {
            std::string prefix = files.m_language + "_" + conditional_files.m_platform_tag;
            std::string name = prefix + "_" + files.m_kind;
            for (int i = 2; !used_names.insert(name).second; ++i)
            {
                name = prefix + "_" + std::to_string(i) + "_" + files.m_kind;
            }
            conditional_files.m_variable_name = name;
        }
    }
}

// Writes the variables holding the files. The conditional files have variables of their own, which are appended
// to the variable for their kind inside if() blocks. The variable for the kind is always set, even if empty, so
// that nothing inherited from an enclosing scope leaks in when no condition holds.
void WriteInputs(CMakeListsWriter& writer, const RecipeInputs& inputs)
{
    for (const FilesOfKind& files : inputs.m_files)
    {
        writer.writeBlankLine();
        writer.writeSetCommand(files.m_variable_name, files.m_files);
        for (const ConditionalFiles& conditional_files : files.m_conditional_files)
        {
            writer.writeBlankLine();
            writer.writeSetCommand(conditional_files.m_variable_name, conditional_files.m_files);
        }
    }

    for (const FilesOfKind& files : inputs.m_files)
    {
        for (const ConditionalFiles& conditional_files : files.m_conditional_files)
        {
            writer.writeBlankLine();
            writer.writeIfCommand(conditional_files.m_condition);
            writer.writeListAppendCommand(files.m_variable_name,
                std::vector<std::string>(1, "${" + conditional_files.m_variable_name + "}"));
            writer.writeEndIfCommand();
        }
    }
}

}

void Engine::load(const boost::filesystem::path& path, Ishiko::Error& error)
{
    m_build_file.load(path, error);
}

void Engine::exportToCMake(const boost::filesystem::path& output_path, Ishiko::Error& error)
{
    CMakeListsWriter writer(output_path, error);
    if (error)
    {
        return;
    }

    writer.writeCMakeMinimumRequiredCommand("3.16");
    writer.writeProjectCommand(m_build_file.name(), GetCMakeLanguages(m_build_file.recipes()));

    // A group's base and inputs give a path relative to the build file's directory (unless the base
    // is absolute). CMake needs each source relative to the generated CMakeLists.txt instead.
    boost::filesystem::path build_file_dir =
        boost::filesystem::absolute(m_build_file.path()).parent_path().lexically_normal();
    boost::filesystem::path output_dir =
        boost::filesystem::absolute(output_path).parent_path().lexically_normal();

    for (const NuimeRecipe& recipe : m_build_file.recipes())
    {
        const NuimeTarget& target = recipe.target();

        if (!IsExported(target))
        {
            continue;
        }

        // Check for the executable label first, then static library.
        bool is_executable = target.hasLabel(WellKnownStrings::k_executable);
        bool is_static_library = target.hasLabel(WellKnownStrings::k_static_library);

        // Each recognised input group becomes a CMake variable (referenced by add_library/add_executable),
        // and the user include directories declared on those groups become the target's PRIVATE include
        // directories, under the same conditions as the groups that declare them.
        RecipeInputs inputs = CollectInputs(recipe.inputGroups(), build_file_dir, output_dir, error);
        if (error)
        {
            return;
        }
        AssignVariableNames(inputs);
        WriteInputs(writer, inputs);

        std::vector<std::string> variable_references;
        for (const FilesOfKind& files : inputs.m_files)
        {
            variable_references.push_back("${" + files.m_variable_name + "}");
        }

        // The artifact name is the recipe's first output, falling back to the target name. The base of
        // that same output group, if any, is the directory the built artifact should be placed in.
        std::string name = target.name();
        std::string output_directory;
        const NuimeOutput* artifact = nullptr;
        for (const NuimeOutputGroup& output_group : recipe.outputGroups())
        {
            if (!output_group.outputs().empty())
            {
                const NuimeOutput& output = output_group.outputs()[0];
                name = output.asString();
                output_directory = output_group.base();
                artifact = &output;
                break;
            }
        }

        writer.writeBlankLine();
        if (is_executable)
        {
            writer.writeAddExecutableCommand(name, variable_references);
        }
        else
        {
            writer.writeAddLibraryCommand(name, variable_references);
        }

        // A static library's output directory maps to ARCHIVE_OUTPUT_DIRECTORY. CMake resolves a
        // relative value of that property against the build tree, so anchor it to the source tree
        // (CMAKE_CURRENT_SOURCE_DIR, i.e. the generated CMakeLists.txt directory). Wrapping the value in
        // a generator expression also stops multi-config generators (Visual Studio) from appending a
        // per-configuration subdirectory - the configuration is already carried by the artifact name.
        if (is_static_library && !output_directory.empty())
        {
            boost::filesystem::path directory(output_directory);
            if (directory.is_relative())
            {
                directory = build_file_dir / directory;
            }
            directory = directory.lexically_normal();
            std::string relative = directory.lexically_relative(output_dir).generic_string();
            writer.writeBlankLine();
            writer.writeSetTargetPropertiesCommand(name, "ARCHIVE_OUTPUT_DIRECTORY",
                "$<1:${CMAKE_CURRENT_SOURCE_DIR}/" + relative + ">");
        }

        // An explicit filename layout maps to CMake's PREFIX and OUTPUT_NAME. Each tag is compiled to
        // the construct its axis resolves through (e.g. configuration -> a $<CONFIG:...> expression).
        if (artifact && artifact->hasFilename())
        {
            const NuimeStructuredFilename& filename = artifact->filename();
            if (!filename.prefix().empty())
            {
                writer.writeBlankLine();
                writer.writeSetTargetPropertiesCommand(name, "PREFIX", filename.prefix());
            }

            // OUTPUT_NAME is the stem plus each tag's contribution. The configuration axis compiles to a
            // generator expression; the architecture axis is resolved at configure time, so it is emitted
            // as a variable (set from CMAKE_VS_PLATFORM_NAME) that OUTPUT_NAME then references.
            std::string output_name = name;
            for (const NuimeStructuredFilename::Tag& tag : filename.tags())
            {
                if (tag.axis() == WellKnownStrings::k_configuration)
                {
                    output_name += CompileConfigurationTag(tag);
                }
                else if (tag.axis() == WellKnownStrings::k_architecture)
                {
                    std::vector<std::pair<std::string, std::string>> cases;
                    for (const auto& value : tag.values())
                    {
                        cases.push_back(std::make_pair(ToVSPlatformName(value.first), value.second));
                    }
                    writer.writeBlankLine();
                    writer.writeStringSwitchCommand("NUIME_ARCH_TAG", "CMAKE_VS_PLATFORM_NAME", cases);
                    output_name += "${NUIME_ARCH_TAG}";
                }
            }
            writer.writeBlankLine();
            writer.writeSetTargetPropertiesCommand(name, "OUTPUT_NAME", output_name);
        }

        if (!inputs.m_include_directories.empty())
        {
            writer.writeBlankLine();
            writer.writeTargetIncludeDirectoriesCommand(name, "PRIVATE", inputs.m_include_directories);
        }
        for (const auto& entry : inputs.m_conditional_include_directories)
        {
            writer.writeBlankLine();
            writer.writeIfCommand(entry.first);
            writer.writeTargetIncludeDirectoriesCommand(name, "PRIVATE", entry.second);
            writer.writeEndIfCommand();
        }
    }

    writer.close();
}
