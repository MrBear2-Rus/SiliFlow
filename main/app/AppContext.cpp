#include "AppContext.h"

namespace sf
{

AppContext::AppContext()
{
    m_undoStack.SetChangeCallback([this] { if (m_project != nullptr) m_project->MarkDirty(); });
}

AppContext::~AppContext() = default;

bool AppContext::Initialize()
{
    m_library = Library::CreateBuiltin();
    if (m_library == nullptr) return false;

    m_project = Project::CreateNew(m_library.get());
    if (m_project == nullptr) return false;
    m_project->MarkClean();

    Rebind();
    m_undoStack.Clear();
    return true;
}

void AppContext::Rebind()
{
    library = m_library.get();
    project = m_project.get();
    undo = &m_undoStack;
    sim = &m_sim;
}

void AppContext::NewProject()
{
    if (!m_recovery.Clear()) Log("无法清除旧工程的恢复文件。");
    InstallProject(Project::CreateNew(m_library.get()));
    Log("已新建工程。");
}

void AppContext::InstallProject(std::unique_ptr<Project> next)
{
    m_undoStack.Clear();
    m_project = std::move(next);
    Rebind();
    NotifyActiveSheetChanged();
    NotifySheetChanged();
    NotifySelectionChanged();
    NotifyUndoStateChanged();
}

bool AppContext::OpenProject(const wxString& path, wxString* err)
{
    if (m_project != nullptr && m_project->dirty)
    {
        // 覆盖提示由调用方（MainFrame）负责，这里只做「保存后打开」的兜底
        Log("注意：当前工程有未保存的改动。");
    }

    auto loaded = std::make_unique<Project>();
    if (!loaded->Load(path, m_library.get(), err)) return false;

    if (!m_recovery.Clear()) Log("无法清除旧工程的恢复文件。");
    InstallProject(std::move(loaded));
    Log(wxString::Format("已打开工程：%s（%zu 张图纸）", path, m_project->sheets.size()));
    return true;
}

bool AppContext::RestoreProject(const wxString& snapshot, wxString* err)
{
    std::unique_ptr<Project> restored;
    if (!m_recovery.Adopt(snapshot, m_library.get(), restored, err)) return false;
    InstallProject(std::move(restored));
    Log("已恢复工程，请检查并正式保存。");
    return true;
}

bool AppContext::SaveProjectTo(const wxString& path, wxString* err)
{
    if (m_project == nullptr) return false;
    if (!m_project->Save(path, err)) return false;

    if (!m_recovery.Clear()) Log("工程已保存，但无法清除恢复文件。");
    Log(wxString::Format("已保存：%s", path));
    NotifySheetChanged();
    return true;
}

bool AppContext::SaveProject(wxString* err)
{
    if (m_project == nullptr) return false;

    if (m_project->path.IsEmpty())
    {
        if (err != nullptr) *err = "尚未指定保存路径";
        return false;
    }
    return SaveProjectTo(m_project->path, err);
}

}  // namespace sf
