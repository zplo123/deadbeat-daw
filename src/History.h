#pragma once

#include "engine/Project.h"

namespace deadbeat
{

// Undo and redo, by keeping copies of the project.
class History
{
public:
    static constexpr size_t limit = 200;

    // Call with the project as it was before an edit. A continued edit, such as a drag, is undone in one go.
    void record (Project before, bool continued)
    {
        redos.clear();
        if (continued && ! undos.empty())
            return;

        undos.push_back (std::move (before));
        if (undos.size() > limit)
            undos.pop_front();
    }

    bool undo (Project& current)    { return swap (current, undos, redos); }
    bool redo (Project& current)    { return swap (current, redos, undos); }
    bool canUndo() const            { return ! undos.empty(); }
    bool canRedo() const            { return ! redos.empty(); }
    void clear()                    { undos.clear(); redos.clear(); }

private:
    static bool swap (Project& current, std::deque<Project>& from, std::deque<Project>& to)
    {
        if (from.empty())
            return false;

        to.push_back (std::move (current));
        current = std::move (from.back());
        from.pop_back();
        return true;
    }

    std::deque<Project> undos, redos;
};

} // namespace deadbeat
