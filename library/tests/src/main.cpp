// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#include "ConfigTests.hpp"
#include "EngineTests.hpp"
#include "ErrorCategoryTests.hpp"
#include <Nuime/BuildFiles/linkoptions.hpp>
#include <Nuime/linkoptions.hpp>
#include <Ishiko/TestFramework.hpp>
#include <exception>

using namespace Ishiko;

int main(int argc, char* argv[])
{
    try
    {
        TestHarness::CommandLineSpecification command_line_spec;
        Configuration configuration = command_line_spec.createDefaultConfiguration();
        configuration.set("context.data", "../../data");
        configuration.set("context.reference", "../../reference");
        configuration.set("context.output", "../../output");
        CommandLineParser::parse(command_line_spec, argc, argv, configuration);

        TestHarness the_test_harness("Nuime Library Tests", configuration);

        TestSequence& the_tests = the_test_harness.tests();
        the_tests.append<ErrorCategoryTests>();
        the_tests.append<ConfigTests>();
        the_tests.append<EngineTests>();

        return the_test_harness.run();
    }
    catch (const std::exception& e)
    {
        return TestApplicationReturnCode::exception;
    }
    catch (...)
    {
        return TestApplicationReturnCode::exception;
    }
}
