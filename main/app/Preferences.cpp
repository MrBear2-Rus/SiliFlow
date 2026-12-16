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
        // 注册表不可写时，wxRegConfig 在构造 / 首次打开键时就会 wxLogError —— GUI 下
        // 表现为程序一启动就弹「Can't create registry key …」。偏好本来就是有则用、
        // 无则默认，这里安静降级；真写不进去的结果由 SaveAppSettings 的返回值体现。
        wxLogNull quiet;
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

    // 读失败（键不存在 / 无权限）不该在启动时弹模态框，直接用默认值即可。
    wxLogNull quiet;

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

    bool ok = false;
    {
        // wxRegConfig 写失败会直接走 wxLogError —— GUI 下就是一个模态错误框，
        // 把用户刚点完「确定」的操作打断（典型场景：注册表键没有写权限）。
        // 这里临时吞掉日志，失败信息由调用方在消息面板提示一次，界面继续用当前设置。
        wxLogNull quiet;

        cfg->Write(kGridStep, static_cast<long>(clean.gridStep));
        cfg->Write(kSnapEnabled, clean.snapEnabled);
        cfg->Write(kShowGrid, clean.showGrid);
        cfg->Write(kAutoSaveSeconds, static_cast<long>(clean.autoSaveSeconds));

        const bool flushed = cfg->Flush();
        if (!flushed) wxLogDebug("SiliFlow: wxConfig::Flush() 失败");

        // Flush 的返回值不足以说明真的写进去了（键不可写时可能是静默失败），
        // 从注册表读回来比对一次，作为「已落盘」的判据。
        long written = -1;
        cfg->Read(kAutoSaveSeconds, &written, -1);
        ok = flushed && written == static_cast<long>(clean.autoSaveSeconds);
    }

    return ok;
}

}  // namespace sf
