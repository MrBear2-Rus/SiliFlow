#include "Preferences.h"

#include <wx/app.h>
#include <wx/config.h>
#include <wx/log.h>

namespace sf
{

namespace
{

// 键名集中在这里，避免读写两侧拼错。
// 不带前导 '/'：wxConfig 里前导斜杠表示「从根开始」，配合注册表后端时
// 会写到 HKCU\Software\<vendor>\<app>\Editor 之下的相对位置，容易踩空。
const char* const kGridStep = "Editor/GridStep";
const char* const kSnapEnabled = "Editor/SnapEnabled";
const char* const kShowGrid = "Editor/ShowGrid";
const char* const kAutoSaveSeconds = "Editor/AutoSaveSeconds";

/// wxConfigBase::Get(false) 只在有人调用过 Set() 之后才返回对象；
/// wxApp 初始化时并不会自动创建。这里统一负责「拿不到就建一个默认的」。
///
/// 注意：构造函数参数是 appName，vendor 取 wxApp::GetVendorName()。
/// 两者都在 cMain.cpp 的 OnInit 里设成了 "SiliFlow"，
/// 所以最终落在 HKCU\Software\SiliFlow\SiliFlow。
wxConfigBase* Config()
{
    wxConfigBase* cfg = wxConfigBase::Get(false);
    if (cfg == nullptr)
    {
        cfg = new wxConfig(wxTheApp->GetAppName(), wxTheApp->GetVendorName());
        wxConfigBase::Set(cfg);
    }
    return cfg;
}

}  // namespace

AppSettings LoadAppSettings()
{
    AppSettings s;
    wxConfigBase* cfg = Config();
    if (cfg == nullptr) return s;  // 没初始化配置：用默认值

    long grid = s.gridStep;
    cfg->Read(kGridStep, &grid, static_cast<long>(s.gridStep));
    s.gridStep = static_cast<int>(grid);

    cfg->Read(kSnapEnabled, &s.snapEnabled, s.snapEnabled);
    cfg->Read(kShowGrid, &s.showGrid, s.showGrid);

    long autosave = s.autoSaveSeconds;
    cfg->Read(kAutoSaveSeconds, &autosave, static_cast<long>(s.autoSaveSeconds));
    s.autoSaveSeconds = static_cast<int>(autosave);

    // 文件里可能是手工改过的脏值，一律钳到合法范围
    s.Sanitize();
    return s;
}

bool SaveAppSettings(const AppSettings& settings)
{
    wxConfigBase* cfg = Config();
    if (cfg == nullptr)
    {
        wxLogDebug("SiliFlow: 无法创建 wxConfig，偏好不会落盘");
        return false;
    }

    AppSettings clean = settings;
    clean.Sanitize();

    cfg->Write(kGridStep, static_cast<long>(clean.gridStep));
    cfg->Write(kSnapEnabled, clean.snapEnabled);
    cfg->Write(kShowGrid, clean.showGrid);
    cfg->Write(kAutoSaveSeconds, static_cast<long>(clean.autoSaveSeconds));

    const bool flushed = cfg->Flush();
    if (!flushed) wxLogDebug("SiliFlow: wxConfig::Flush() 失败");
    return flushed;
}

}  // namespace sf
