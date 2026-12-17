// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#include "ConfigTests.hpp"
#include <Nuime/Config.hpp>

using namespace Nuime;
using namespace boost::filesystem;

ConfigTests::ConfigTests(const Ishiko::TestNumber& number, const Ishiko::TestContext& context)
    : TestSequence(number, "Config tests", context)
{
    append<Ishiko::HeapAllocationErrorsTest>("Constructor test 1", ConstructorTest1);
    append<Ishiko::HeapAllocationErrorsTest>("load test 1", LoadTest1);
    append<Ishiko::HeapAllocationErrorsTest>("resolve test 1", ResolveTest1);
    append<Ishiko::HeapAllocationErrorsTest>("resolve test 2", ResolveTest2);
}

void ConfigTests::ConstructorTest1(Ishiko::Test& test)
{
    Config config;

    ISHIKO_TEST_FAIL_IF_NEQ(config.rootDirectory(), "");

    boost::filesystem::path resolved_path;
    bool resolved = config.resolve("https://github.com/ishiko-cpp/base-platform", resolved_path);

    ISHIKO_TEST_FAIL_IF(resolved);
    ISHIKO_TEST_FAIL_IF_NOT(resolved_path.empty());
    ISHIKO_TEST_PASS();
}

void ConfigTests::LoadTest1(Ishiko::Test& test)
{
    boost::filesystem::path input_path = test.context().getDataPath("example.nuime-config");

    Config config;

    Ishiko::Error error;
    config.load(input_path, error);

    ISHIKO_TEST_FAIL_IF(error);
    ISHIKO_TEST_FAIL_IF_NEQ(config.rootDirectory(), input_path.parent_path());
    ISHIKO_TEST_PASS();
}

void ConfigTests::ResolveTest1(Ishiko::Test& test)
{
    boost::filesystem::path input_path = test.context().getDataPath("example.nuime-config");

    Config config;

    Ishiko::Error error;
    config.load(input_path, error);

    ISHIKO_TEST_ABORT_IF(error);

    // The longer "ishiko-cpp/" prefix must win over the "github.com/" prefix.
    boost::filesystem::path resolved_path;
    bool resolved = config.resolve(
        "https://github.com/ishiko-cpp/base-platform/build-files/nuime/ishiko_baseplatform.nuime", resolved_path);

    boost::filesystem::path expected =
        input_path.parent_path() / "Projects/ishiko/cpp/base-platform/build-files/nuime/ishiko_baseplatform.nuime";

    ISHIKO_TEST_FAIL_IF_NOT(resolved);
    ISHIKO_TEST_FAIL_IF_NEQ(resolved_path, expected);
    ISHIKO_TEST_PASS();
}

void ConfigTests::ResolveTest2(Ishiko::Test& test)
{
    boost::filesystem::path input_path = test.context().getDataPath("example.nuime-config");

    Config config;

    Ishiko::Error error;
    config.load(input_path, error);

    ISHIKO_TEST_ABORT_IF(error);

    // A URL that matches no resolve entry is unresolved and the output path is left unchanged.
    boost::filesystem::path resolved_path = "unchanged";
    bool resolved = config.resolve("https://example.com/some/other/thing.nuime", resolved_path);

    ISHIKO_TEST_FAIL_IF(resolved);
    ISHIKO_TEST_FAIL_IF_NEQ(resolved_path, "unchanged");
    ISHIKO_TEST_PASS();
}
