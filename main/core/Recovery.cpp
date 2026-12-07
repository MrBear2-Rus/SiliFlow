#include "Recovery.h"

#include <wx/dir.h>
#include <wx/file.h>
#include <wx/filename.h>

namespace sf
{
namespace
{
std::unique_ptr<wxSingleInstanceChecker> LockSnapshot(const wxString& path)
{
    auto lock = std::make_unique<wxSingleInstanceChecker>();
    if (!lock->Create("SiliFlow-recovery-" + wxFileName(path).GetFullName()) ||
        lock->IsAnotherRunning()) return nullptr;
    return lock;
}

bool Fail(wxString* err, const wxString& message)
{
    if (err != nullptr) *err = message;
    return false;
}

wxString SnapshotPath(const wxString& entry)
{
    std::string bytes;
    if (!ReadProjectFile(entry, bytes, nullptr)) return entry;
    const Json manifest = Json::parse(bytes, nullptr, false);
    if (!manifest.is_object() || !manifest.contains("sidecar")) return entry;
    const wxString sidecar = GetStr(manifest, "sidecar");
    const wxString original = GetStr(manifest, "originalPath");
    if (!wxFileName(original).IsAbsolute() ||
        sidecar != original + "." + wxFileName(entry).GetFullName()) return entry;
    return sidecar;
}

bool RemoveIfPresent(const wxString& path)
{
    return !wxFileExists(path) || wxRemoveFile(path);
}
}

bool Recovery::Write(const Project& project, int intervalSeconds, const wxString& directory, wxString* err)
{
    if (intervalSeconds <= 0 || !project.dirty) return true;
    const Json payload = {
        {"recoveryVersion", 1},
        {"originalPath", ToUtf8(project.path)},
        {"activeSheet", ToUtf8(project.activeSheetName)},
        {"project", project.ToJson()}
    };
    const std::string bytes = payload.dump(2);
    if (!m_snapshot.IsEmpty() && bytes == m_lastWritten && wxFileExists(m_snapshot)) return true;

    if (m_snapshot.IsEmpty())
    {
        if (!wxDirExists(directory) && !wxFileName::Mkdir(directory, 0700, wxPATH_MKDIR_FULL) &&
            !wxDirExists(directory)) return Fail(err, "无法创建恢复目录：" + directory);

        const wxString prefix = wxFileName(directory, "snapshot-").GetFullPath();
        const wxString reservation = wxFileName::CreateTempFileName(prefix);
        if (reservation.IsEmpty()) return Fail(err, "无法分配恢复文件");
        const wxString entry = reservation + ".sfproj.autosave";
        auto lock = LockSnapshot(entry);
        wxRemoveFile(reservation);
        if (!lock || wxFileExists(entry)) return Fail(err, "恢复文件名已被占用");

        wxString snapshot = entry;
        if (!project.path.IsEmpty())
        {
            wxFileName original(project.path);
            if (!original.IsAbsolute() && !original.MakeAbsolute())
                return Fail(err, "无法解析工程保存路径");
            snapshot = original.GetFullPath() + "." + wxFileName(entry).GetFullName();
            if (wxFileExists(snapshot)) return Fail(err, "同名工程恢复文件已存在");
            const Json manifest = {{"sidecar", ToUtf8(snapshot)}, {"originalPath", ToUtf8(original.GetFullPath())}};
            if (!WriteProjectFileAtomically(entry, manifest.dump(), err)) return false;
        }
        m_entry = entry;
        m_snapshot = snapshot;
        m_lock = std::move(lock);
    }
    if (!WriteProjectFileAtomically(m_snapshot, bytes, err)) return false;
    m_lastWritten = bytes;
    return true;
}

bool Recovery::Adopt(const wxString& snapshot, Library* library, std::unique_ptr<Project>& restored, wxString* err)
{
    auto lock = LockSnapshot(snapshot);
    if (!lock) return Fail(err, "另一实例正在使用恢复文件");
    auto project = std::make_unique<Project>();
    std::string bytes;
    const wxString dataPath = SnapshotPath(snapshot);
    if (!ReadProjectFile(dataPath, bytes, err)) return false;
    try
    {
        const Json payload = Json::parse(bytes);
        if (payload.at("recoveryVersion") != 1 || !payload.at("originalPath").is_string())
            return Fail(err, "恢复文件格式无效");
        const auto& data = payload.at("project");
        if (data.at("format") != "siliFlow-project" || data.at("version") != 2)
            return Fail(err, "恢复工程格式无效");
        if (!project->FromJson(data, library, err)) return false;
        if (project->ToJson() != data) return Fail(err, "恢复工程数据不完整");
        project->path = GetStr(payload, "originalPath");
        const wxString active = GetStr(payload, "activeSheet");
        if (project->Sheet(active) != nullptr) project->activeSheetName = active;
    }
    catch (const std::exception&)
    {
        return Fail(err, "恢复文件损坏：" + snapshot);
    }
    if (!Clear()) return Fail(err, "无法清除当前恢复文件");
    project->MarkDirty();
    m_entry = snapshot;
    m_snapshot = dataPath;
    m_lastWritten = std::move(bytes);
    m_lock = std::move(lock);
    restored = std::move(project);
    return true;
}

std::vector<wxString> Recovery::Pending(const wxString& directory)
{
    std::vector<wxString> results;
    if (!wxDirExists(directory)) return results;
    wxDir dir(directory);
    if (!dir.IsOpened()) return results;
    wxString name;
    for (bool more = dir.GetFirst(&name, "*.sfproj.autosave", wxDIR_FILES);
         more; more = dir.GetNext(&name))
    {
        const wxString path = wxFileName(directory, name).GetFullPath();
        if (LockSnapshot(path)) results.push_back(path);
    }
    return results;
}

wxString Recovery::Label(const wxString& snapshot)
{
    std::string bytes;
    if (ReadProjectFile(SnapshotPath(snapshot), bytes, nullptr))
    {
        try
        {
            const Json data = Json::parse(bytes);
            const wxString original = GetStr(data, "originalPath");
            if (!original.empty()) return original;
            const wxString name = GetStr(data.at("project"), "name", "未命名");
            return wxString("尚未正式保存：") + name + "（" + wxFileName(snapshot).GetFullName() + "）";
        }
        catch (const std::exception&) {}
    }
    return wxString("恢复文件可能已损坏：") + wxFileName(snapshot).GetFullName();
}

bool Recovery::Discard(const wxString& snapshot)
{
    auto lock = LockSnapshot(snapshot);
    return lock && RemoveIfPresent(SnapshotPath(snapshot)) && RemoveIfPresent(snapshot);
}

bool Recovery::Clear()
{
    const bool removed = m_entry.IsEmpty() || (RemoveIfPresent(m_snapshot) && RemoveIfPresent(m_entry));
    m_entry.clear();
    m_snapshot.clear();
    m_lastWritten.clear();
    m_lock.reset();
    return removed;
}

} // namespace sf
