// AVC Studio – Rückgängig/Wiederholen über Workspace-Schnappschüsse
// Ein Schnappschuss ist das Workspace-JSON vor einer Änderung. Das ist einfach,
// robust und deckt jede Art von Bearbeitung ab (Workspaces sind wenige hundert KB groß).
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <deque>
#include <optional>
#include <string>

namespace avc
{
class UndoStack
{
public:
    explicit UndoStack (size_t limit = 200) : maxEntries (limit) {}

    // Zustand vor einer Änderung merken
    void push (std::string before, std::string label)
    {
        undoEntries.push_back ({ std::move (before), std::move (label) });
        while (undoEntries.size() > maxEntries)
            undoEntries.pop_front();
        redoEntries.clear();
    }

    bool canUndo () const { return ! undoEntries.empty(); }
    bool canRedo () const { return ! redoEntries.empty(); }
    std::string undoLabel () const { return undoEntries.empty() ? std::string {} : undoEntries.back().label; }
    std::string redoLabel () const { return redoEntries.empty() ? std::string {} : redoEntries.back().label; }

    // Liefert den wiederherzustellenden Zustand; current wird für Wiederholen gemerkt
    std::optional<std::string> undo (std::string current)
    {
        if (undoEntries.empty()) return std::nullopt;
        auto e = std::move (undoEntries.back());
        undoEntries.pop_back();
        redoEntries.push_back ({ std::move (current), e.label });
        return std::move (e.state);
    }

    std::optional<std::string> redo (std::string current)
    {
        if (redoEntries.empty()) return std::nullopt;
        auto e = std::move (redoEntries.back());
        redoEntries.pop_back();
        undoEntries.push_back ({ std::move (current), e.label });
        return std::move (e.state);
    }

    void clear ()
    {
        undoEntries.clear();
        redoEntries.clear();
    }

private:
    struct Entry
    {
        std::string state;
        std::string label;
    };
    std::deque<Entry> undoEntries, redoEntries;
    size_t maxEntries;
};
} // namespace avc
