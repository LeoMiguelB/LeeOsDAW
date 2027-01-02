#pragma once

#include "model/ProjectCommand.h"

#include <cstdint>
#include <string>

namespace leeos
{

enum class ExitConfirmChoice : uint8_t
{
    SaveAndQuit = 0,
    DiscardAndQuit = 1,
    Cancel = 2
};

enum class ExitConfirmAction : uint8_t
{
    None,
    SaveAndQuit,
    DiscardAndQuit,
    Cancel
};

class ExitConfirmModel
{
public:
    void open(std::string projectLabel = "Untitled");
    void close() noexcept;

    bool isOpen() const noexcept { return open_; }
    ExitConfirmChoice selected() const noexcept { return selected_; }
    const std::string& projectLabel() const noexcept { return projectLabel_; }

    void setSelected(ExitConfirmChoice choice) noexcept { selected_ = choice; }
    void moveSelection(int delta) noexcept;

    ExitConfirmAction handleKey(const KeyInput& key) noexcept;
    ExitConfirmAction activateChoice(ExitConfirmChoice choice) noexcept;

private:
    bool open_ = false;
    ExitConfirmChoice selected_ = ExitConfirmChoice::SaveAndQuit;
    std::string projectLabel_ = "Untitled";
};

} // namespace leeos
