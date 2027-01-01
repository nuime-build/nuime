// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#include "ErrorCategory.hpp"

using namespace Nuime;

ErrorCategory::ErrorCategory() noexcept
    : Ishiko::ErrorCategory(ID(0x19d0361ab06b4b2fULL, 0x99cc479f0f6f2ccaULL)) // 19d0361a-b06b-4b2f-99cc-479f0f6f2cca
{
}

const ErrorCategory& ErrorCategory::Get() noexcept
{
    static ErrorCategory the_category;
    return the_category;
}

const char* ErrorCategory::name() const noexcept
{
    return "Nuime::ErrorCategory";
}

const char* ErrorCategory::message(int ev, char* buffer, size_t len) const noexcept
{
    switch (static_cast<Value>(ev))
    {
    case Value::generic_error:
        return "generic error";

    default:
        return "unknown value";
    }
}

void Nuime::Fail(ErrorCategory::Value value, Ishiko::Error& error) noexcept
{
    error.fail(ErrorCategory::Get(), static_cast<int>(value));
}

void Nuime::Fail(ErrorCategory::Value value, const std::string& message, const char* file, int line,
    Ishiko::Error& error) noexcept
{
    error.fail(ErrorCategory::Get(), static_cast<int>(value), message, file, line);
}
