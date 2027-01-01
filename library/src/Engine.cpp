// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#include "Engine.hpp"
#include "ErrorCategory.hpp"
#include <Nuime/BuildFiles/CMake/CMakeListsWriter.hpp>
#include <Nuime/BuildFiles/Nuime/NuimeWellKnownStrings.hpp>
#include <Ishiko/BasePlatform.hpp>
#include <boost/filesystem.hpp>
#include <cctype>
#include <string>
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

// The kinds of input that are exported for now.
enum class InputKind
{
    cpp_header,
    cpp_source,
    nasm_source
};

// A recognised input group, with its paths relative to the generated CMakeLists.txt directory.
struct CollectedGroup
{
    InputKind m_kind;
    std::vector<NuimeCondition> m_conditions;
    std::vector<std::string> m_files;
    std::vector<std::string> m_include_directories;
};

// A CMake variable and the files it lists, which are only part of the build when the condition holds.
struct ConditionalFilesVariable
{
    std::string m_name;
    std::string m_condition;
    std::vector<std::string> m_files;
};

// A CMake variable and the files it lists, plus the variables to append to it when their condition holds.
struct FilesVariable
{
    std::string m_name;
    std::vector<std::string> m_files;
    std::vector<ConditionalFilesVariable> m_conditional_variables;
};

// What the input groups of a recipe contribute to the CMake file.
struct CollectedInputs
{
    std::vector<FilesVariable> m_variables;
    std::vector<std::string> m_private_include_directories;
};

// Gathers the recognised source/header input groups, with the files and the user include directories declared on
// each. Paths are resolved against the group's base (relative to the build file's directory) and then
// re-expressed relative to the generated CMakeLists.txt directory.
std::vector<CollectedGroup> CollectGroups(const std::vector<NuimeInputGroup>& input_groups,
    const boost::filesystem::path& build_file_dir, const boost::filesystem::path& output_dir)
{
    std::vector<CollectedGroup> result;
    for (const NuimeInputGroup& input_group : input_groups)
    {
        CollectedGroup group;
        if (input_group.hasLabel(WellKnownStrings::k_cpp_source))
        {
            group.m_kind = InputKind::cpp_source;
        }
        else if (input_group.hasLabel(WellKnownStrings::k_cpp_header))
        {
            group.m_kind = InputKind::cpp_header;
        }
        else if (input_group.hasLabel(WellKnownStrings::k_nasm_source))
        {
            group.m_kind = InputKind::nasm_source;
        }
        else
        {
            // Only recognised input kinds are exported for now.
            continue;
        }

        group.m_conditions = input_group.conditions();

        boost::filesystem::path base(input_group.base());
        for (const NuimeInput& input : input_group.inputs())
        {
            boost::filesystem::path source = base / input.asString();
            if (source.is_relative())
            {
                source = build_file_dir / source;
            }
            source = source.lexically_normal();
            group.m_files.push_back(source.lexically_relative(output_dir).generic_string());
        }

        for (const NuimeProperty& property : input_group.properties().properties())
        {
            if (property.name() == WellKnownStrings::k_cpp_user_include_directories)
            {
                boost::filesystem::path directory(property.value());
                if (directory.is_relative())
                {
                    directory = build_file_dir / directory;
                }
                directory = directory.lexically_normal();
                group.m_include_directories.push_back(directory.lexically_relative(output_dir).generic_string());
            }
        }

        result.push_back(group);
    }
    return result;
}

// Returns the CMake variable that lists all the files of a kind.
std::string GetVariableName(InputKind kind)
{
    switch (kind)
    {
    case InputKind::cpp_header:
        return "CPP_HEADER_FILES";

    case InputKind::cpp_source:
        return "CPP_SOURCE_FILES";

    case InputKind::nasm_source:
        return "NASM_SOURCE_FILES";
    }
    return "";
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

// Returns the CMake variable that lists the files of a kind that depend on some conditions, e.g.
// CPP_WINDOWS_SOURCE_FILES.
std::string GetConditionalVariableName(InputKind kind, const std::vector<NuimeCondition>& conditions)
{
    std::string platform_tag = GetPlatformTag(conditions);
    switch (kind)
    {
    case InputKind::cpp_header:
        return "CPP_" + platform_tag + "_HEADER_FILES";

    case InputKind::cpp_source:
        return "CPP_" + platform_tag + "_SOURCE_FILES";

    case InputKind::nasm_source:
        return "NASM_" + platform_tag + "_SOURCE_FILES";
    }
    return "";
}

// Adds the files of a group with conditions to the variable for its condition, creating the variable if this is
// the first group with that condition.
void AddConditionalGroup(const CollectedGroup& group, std::vector<ConditionalFilesVariable>& variables,
    Ishiko::Error& error)
{
    std::string condition = CompileConditions(group.m_conditions, error);
    if (error)
    {
        return;
    }

    std::string name = GetConditionalVariableName(group.m_kind, group.m_conditions);
    for (ConditionalFilesVariable& variable : variables)
    {
        if (variable.m_condition == condition)
        {
            variable.m_files.insert(variable.m_files.end(), group.m_files.begin(), group.m_files.end());
            return;
        }
        if (variable.m_name == name)
        {
            // TODO: choose distinct names instead
            Fail(ErrorCategory::Value::generic_error, "different conditions for variable " + name, __FILE__, __LINE__,
                error);
            return;
        }
    }

    ConditionalFilesVariable variable;
    variable.m_name = name;
    variable.m_condition = condition;
    variable.m_files = group.m_files;
    variables.push_back(variable);
}

// Decides which variables to define: one for each kind that has at least one group, listing the files of the
// groups of that kind without conditions, and one for each distinct condition on the other groups of that kind.
CollectedInputs AnalyzeGroups(const std::vector<CollectedGroup>& groups, Ishiko::Error& error)
{
    CollectedInputs result;
    for (InputKind kind : { InputKind::cpp_header, InputKind::cpp_source, InputKind::nasm_source })
    {
        FilesVariable variable;
        variable.m_name = GetVariableName(kind);
        bool has_groups = false;
        for (const CollectedGroup& group : groups)
        {
            if (group.m_kind != kind)
            {
                continue;
            }

            has_groups = true;
            if (group.m_conditions.empty())
            {
                variable.m_files.insert(variable.m_files.end(), group.m_files.begin(), group.m_files.end());
            }
            else
            {
                AddConditionalGroup(group, variable.m_conditional_variables, error);
                if (error)
                {
                    return result;
                }
            }
        }
        if (has_groups)
        {
            result.m_variables.push_back(variable);
        }
    }
    for (const CollectedGroup& group : groups)
    {
        if (!group.m_conditions.empty() && !group.m_include_directories.empty())
        {
            // TODO: support this
            Fail(ErrorCategory::Value::generic_error,
                "include directories are not supported on an input group with conditions", __FILE__, __LINE__, error);
            return result;
        }
        result.m_private_include_directories.insert(result.m_private_include_directories.end(),
            group.m_include_directories.begin(), group.m_include_directories.end());
    }
    return result;
}

// Writes a set() command for each variable, then appends the conditional ones to the variable for their kind
// inside if() blocks. The variable for a kind is set even if it has no files of its own, so that nothing inherited
// from an enclosing scope leaks in when no condition holds.
void WriteInputs(CMakeListsWriter& writer, const CollectedInputs& inputs)
{
    for (const FilesVariable& variable : inputs.m_variables)
    {
        writer.writeBlankLine();
        writer.writeSetCommand(variable.m_name, variable.m_files);
        for (const ConditionalFilesVariable& conditional_variable : variable.m_conditional_variables)
        {
            writer.writeBlankLine();
            writer.writeSetCommand(conditional_variable.m_name, conditional_variable.m_files);
        }
    }

    for (const FilesVariable& variable : inputs.m_variables)
    {
        for (const ConditionalFilesVariable& conditional_variable : variable.m_conditional_variables)
        {
            writer.writeBlankLine();
            writer.writeIfCommand(conditional_variable.m_condition);
            writer.writeListAppendCommand(variable.m_name,
                std::vector<std::string>(1, "${" + conditional_variable.m_name + "}"));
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

        // Each recognised kind of input becomes a CMake variable (referenced by add_library/add_executable),
        // and the user include directories declared on those groups become the target's PRIVATE include
        // directories.
        std::vector<CollectedGroup> groups = CollectGroups(recipe.inputGroups(), build_file_dir, output_dir);
        CollectedInputs inputs = AnalyzeGroups(groups, error);
        if (error)
        {
            return;
        }
        WriteInputs(writer, inputs);

        std::vector<std::string> variable_references;
        for (const FilesVariable& variable : inputs.m_variables)
        {
            variable_references.push_back("${" + variable.m_name + "}");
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

        if (!inputs.m_private_include_directories.empty())
        {
            writer.writeBlankLine();
            writer.writeTargetIncludeDirectoriesCommand(name, "PRIVATE", inputs.m_private_include_directories);
        }
    }

    writer.close();
}
