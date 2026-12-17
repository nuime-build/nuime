// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#ifndef GUARD_NUIME_LIBRARY_TESTS_CONFIGTESTS_HPP
#define GUARD_NUIME_LIBRARY_TESTS_CONFIGTESTS_HPP

#include <Ishiko/TestFramework.hpp>

class ConfigTests : public Ishiko::TestSequence
{
public:
    ConfigTests(const Ishiko::TestNumber& number, const Ishiko::TestContext& context);

private:
    static void ConstructorTest1(Ishiko::Test& test);
    static void LoadTest1(Ishiko::Test& test);
    static void ResolveTest1(Ishiko::Test& test);
    static void ResolveTest2(Ishiko::Test& test);
};

#endif
