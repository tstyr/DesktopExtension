#pragma once
#include "core/common.h"
#include <functional>

namespace dx {
// The taskbar recovery journal is the line "DesktopExtension taskbar 1" followed by one
// "window pid created" line per hidden tray. Nothing declared here touches a window.
struct Tray { UINT_PTR window{}; DWORD pid{}; ULONGLONG created{}; };
enum class JournalStatus { missing, unreadable, complete, corrupt };
struct Journal {
    JournalStatus status{JournalStatus::corrupt};
    std::vector<Tray> trays; // Every well-formed record, including those of a corrupt journal.
};
Journal parseJournal(std::string_view bytes);
Journal readJournal(const fs::path& path);

// The window side of a restore, supplied by the caller.
struct TrayWindows {
    std::function<bool(const Tray&)> recorded; // The record still names that Explorer tray.
    std::function<std::vector<HWND>()> current;
    std::function<std::vector<HWND>(const std::vector<HWND>&)> show; // Returns those still hidden.
};
enum class JournalAction { keep, remove, quarantine };
struct JournalRestore { JournalAction action{JournalAction::keep}; bool restored{}, revealed{}; };
JournalRestore restoreJournal(const Journal& journal, bool explicitlyRequested, const TrayWindows& windows);
bool settleJournal(const fs::path& path, JournalAction action);
}
