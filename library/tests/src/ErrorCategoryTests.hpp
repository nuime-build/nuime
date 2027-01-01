// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#ifndef GUARD_NUIME_LIBRARY_TESTS_ERRORCATEGORYTESTS_HPP
#define GUARD_NUIME_LIBRARY_TESTS_ERRORCATEGORYTESTS_HPP

#include <Ishiko/TestFramework.hpp>

class ErrorCategoryTests : public Ishiko::TestSequence
{
public:
    ErrorCategoryTests(const Ishiko::TestNumber& number, const Ishiko::TestContext& context);

private:
    static void NameTest1(Ishiko::Test& test);
    static void MessageTest1(Ishiko::Test& test);
    static void MessageTest2(Ishiko::Test& test);
    static void FailTest1(Ishiko::Test& test);
    static void FailTest2(Ishiko::Test& test);
};

#endif
