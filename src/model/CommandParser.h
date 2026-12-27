#pragma once

#include "ProjectCommand.h"

#include <optional>
#include <string>
#include <string_view>

namespace leeos
{

struct ParseResult
{
    std::optional<ProjectCommand> command;
    std::string error;

    bool ok() const noexcept
    {
        return command.has_value() && error.empty();
    }
};

class CommandParser
{
public:
    static ParseResult parse(std::string_view input);
};

} // namespace leeos
