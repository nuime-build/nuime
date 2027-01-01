// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#include "ErrorCategoryTests.hpp"
#include <Nuime/ErrorCategory.hpp>
#include <string>

using namespace Nuime;

ErrorCategoryTests::ErrorCategoryTests(const Ishiko::TestNumber& number, const Ishiko::TestContext& context)
    : TestSequence(number, "ErrorCategory tests", context)
{
    append<Ishiko::HeapAllocationErrorsTest>("name test 1", NameTest1);
    append<Ishiko::HeapAllocationErrorsTest>("message test 1", MessageTest1);
    append<Ishiko::HeapAllocationErrorsTest>("message test 2", MessageTest2);
    append<Ishiko::HeapAllocationErrorsTest>("Fail test 1", FailTest1);
    append<Ishiko::HeapAllocationErrorsTest>("Fail test 2", FailTest2);
}

void ErrorCategoryTests::NameTest1(Ishiko::Test& test)
{
    ISHIKO_TEST_FAIL_IF_NEQ(std::string(ErrorCategory::Get().name()), "Nuime::ErrorCategory");
    ISHIKO_TEST_PASS();
}

void ErrorCategoryTests::MessageTest1(Ishiko::Test& test)
{
    const char* message =
        ErrorCategory::Get().message(static_cast<int>(ErrorCategory::Value::generic_error), nullptr, 0);

    ISHIKO_TEST_FAIL_IF_NEQ(std::string(message), "generic error");
    ISHIKO_TEST_PASS();
}

void ErrorCategoryTests::MessageTest2(Ishiko::Test& test)
{
    const char* message = ErrorCategory::Get().message(1, nullptr, 0);

    ISHIKO_TEST_FAIL_IF_NEQ(std::string(message), "unknown value");
    ISHIKO_TEST_PASS();
}

void ErrorCategoryTests::FailTest1(Ishiko::Test& test)
{
    Ishiko::Error error;
    Fail(ErrorCategory::Value::generic_error, error);

    ISHIKO_TEST_FAIL_IF_NOT(error);
    ISHIKO_TEST_FAIL_IF_NOT(error.code().category().id() == ErrorCategory::Get().id());
    ISHIKO_TEST_FAIL_IF_NEQ(error.code().value(), static_cast<int>(ErrorCategory::Value::generic_error));
    ISHIKO_TEST_PASS();
}

void ErrorCategoryTests::FailTest2(Ishiko::Test& test)
{
    Ishiko::Error error;
    error.extensions().install<Ishiko::InfoErrorExtension>();
    Fail(ErrorCategory::Value::generic_error, "a message", "file1", 3, error);

    ISHIKO_TEST_FAIL_IF_NOT(error);
    ISHIKO_TEST_FAIL_IF_NOT(error.code().category().id() == ErrorCategory::Get().id());
    ISHIKO_TEST_FAIL_IF_NEQ(error.code().value(), static_cast<int>(ErrorCategory::Value::generic_error));

    std::string message;
    bool found = error.tryGetMessage(message);

    ISHIKO_TEST_FAIL_IF_NOT(found);
    ISHIKO_TEST_FAIL_IF_NEQ(message, "a message");
    ISHIKO_TEST_PASS();
}
