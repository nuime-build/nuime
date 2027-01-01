// SPDX-FileCopyrightText: 2026 Xavier Leclercq
// SPDX-License-Identifier: MIT

#ifndef GUARD_NUIME_ERRORCATEGORY_HPP
#define GUARD_NUIME_ERRORCATEGORY_HPP

#include <Ishiko/Errors.hpp>
#include <string>

namespace Nuime
{
    class ErrorCategory : public Ishiko::ErrorCategory
    {
    public:
        enum class Value
        {
            generic_error = -1
        };

        static const ErrorCategory& Get() noexcept;

        const char* name() const noexcept override;
        const char* message(int ev, char* buffer, size_t len) const noexcept override;

    private:
        ErrorCategory() noexcept;
    };

    void Fail(ErrorCategory::Value value, Ishiko::Error& error) noexcept;
    void Fail(ErrorCategory::Value value, const std::string& message, const char* file, int line,
        Ishiko::Error& error) noexcept;
}

#endif
