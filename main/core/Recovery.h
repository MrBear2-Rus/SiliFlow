#pragma once

#include "Project.h"
#include <wx/snglinst.h>

namespace sf
{

// A local catalog makes sidecar snapshots discoverable at startup.
class Recovery
{
public:
    bool Write(const Project& project, int intervalSeconds, const wxString& directory, wxString* err);
    bool Adopt(const wxString& snapshot, Library* library, std::unique_ptr<Project>& restored, wxString* err);
    static std::vector<wxString> Pending(const wxString& directory);
    static bool Discard(const wxString& snapshot);
    static wxString Label(const wxString& snapshot);
    bool Clear();

    const wxString& Snapshot() const { return m_snapshot; }
    const wxString& Entry() const { return m_entry; }

private:
    wxString m_entry;
    wxString m_snapshot;
    std::unique_ptr<wxSingleInstanceChecker> m_lock;
    std::string m_lastWritten;
};

} // namespace sf
