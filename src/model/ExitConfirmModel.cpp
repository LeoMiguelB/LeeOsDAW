#include "model/ExitConfirmModel.h"

namespace leeos
{

namespace
{
constexpr int kChoiceCount = 3;
}

void ExitConfirmModel::open(std::string projectLabel)
{
    open_ = true;
    selected_ = ExitConfirmChoice::SaveAndQuit;
    projectLabel_ = projectLabel.empty() ? "Untitled" : std::move(projectLabel);
}

void ExitConfirmModel::close() noexcept
{
    open_ = false;
}

void ExitConfirmModel::moveSelection(int delta) noexcept
{
    const int cur = static_cast<int>(selected_);
    int next = (cur + delta) % kChoiceCount;
    if (next < 0)
        next += kChoiceCount;
    selected_ = static_cast<ExitConfirmChoice>(next);
}

ExitConfirmAction ExitConfirmModel::activateChoice(ExitConfirmChoice choice) noexcept
{
    selected_ = choice;
    open_ = false;
    switch (choice)
    {
    case ExitConfirmChoice::SaveAndQuit:    return ExitConfirmAction::SaveAndQuit;
    case ExitConfirmChoice::DiscardAndQuit: return ExitConfirmAction::DiscardAndQuit;
    case ExitConfirmChoice::Cancel:         return ExitConfirmAction::Cancel;
    }
    return ExitConfirmAction::Cancel;
}

ExitConfirmAction ExitConfirmModel::handleKey(const KeyInput& key) noexcept
{
    if (!open_)
        return ExitConfirmAction::None;

    if (key.isEscape)
        return activateChoice(ExitConfirmChoice::Cancel);

    if (key.isTab)
    {
        moveSelection(key.shift ? -1 : 1);
        return ExitConfirmAction::None;
    }

    if (key.isRight || key.isDown || (!key.ctrl && !key.alt && (key.ch == 'l' || key.ch == 'j')))
    {
        moveSelection(1);
        return ExitConfirmAction::None;
    }

    if (key.isLeft || key.isUp || (!key.ctrl && !key.alt && (key.ch == 'h' || key.ch == 'k')))
    {
        moveSelection(-1);
        return ExitConfirmAction::None;
    }

    if (key.isEnter || key.isSpace)
        return activateChoice(selected_);

    if (!key.ctrl && !key.alt)
    {
        if (key.ch == 's' || key.ch == 'S')
            return activateChoice(ExitConfirmChoice::SaveAndQuit);
        if (key.ch == 'd' || key.ch == 'D')
            return activateChoice(ExitConfirmChoice::DiscardAndQuit);
        if (key.ch == 'c' || key.ch == 'C')
            return activateChoice(ExitConfirmChoice::Cancel);
    }

    return ExitConfirmAction::None;
}

} // namespace leeos
