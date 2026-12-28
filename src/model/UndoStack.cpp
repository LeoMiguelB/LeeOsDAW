#include "model/UndoStack.h"

#include <algorithm>
#include <utility>

namespace leeos
{

UndoStack::UndoStack(std::size_t maxHistory) noexcept
    : maxHistory_(std::max<std::size_t>(1, maxHistory))
{
}

void UndoStack::pushUndo(ProjectSnapshot beforeState)
{
    undoStack_.push_back(std::move(beforeState));
    while (undoStack_.size() > maxHistory_)
        undoStack_.pop_front();
    redoStack_.clear();
}

std::optional<ProjectSnapshot> UndoStack::undo(ProjectSnapshot currentState)
{
    if (undoStack_.empty())
        return std::nullopt;

    ProjectSnapshot restored = std::move(undoStack_.back());
    undoStack_.pop_back();

    redoStack_.push_back(std::move(currentState));
    while (redoStack_.size() > maxHistory_)
        redoStack_.pop_front();

    return restored;
}

std::optional<ProjectSnapshot> UndoStack::redo(ProjectSnapshot currentState)
{
    if (redoStack_.empty())
        return std::nullopt;

    ProjectSnapshot restored = std::move(redoStack_.back());
    redoStack_.pop_back();

    undoStack_.push_back(std::move(currentState));
    while (undoStack_.size() > maxHistory_)
        undoStack_.pop_front();

    return restored;
}

void UndoStack::clear() noexcept
{
    undoStack_.clear();
    redoStack_.clear();
}

} // namespace leeos
