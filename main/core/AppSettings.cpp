#include "AppSettings.h"

#include <algorithm>

namespace sf
{

void AppSettings::Sanitize()
{
    gridStep = grid::ClampGridStep(gridStep);
    autoSaveSeconds = std::clamp(autoSaveSeconds, kAutoSaveMin, kAutoSaveMax);
}

wxString AppSettings::Describe() const
{
    return wxString::Format("网格 %dpx · 吸附%s · 网格显示%s · 自动保存%s", gridStep,
                            snapEnabled ? "开" : "关", showGrid ? "开" : "关",
                            autoSaveSeconds <= 0 ? wxString("关闭")
                                                 : wxString::Format("%d 秒", autoSaveSeconds));
}

}  // namespace sf
