#pragma once

// =============================================================================
//  SiliFlow · core/AppSettings.h
//  应用级偏好（值容器，纯逻辑，不碰任何 wx 控件）。
//
//  为什么放在 core：
//   · 这些值被 L3（画布）和 L4（对话框）共同读写，放任何一侧都会造成横向依赖；
//   · 自检可以直接验证「非法值被钳住」，不需要创建窗口。
//
//  落盘（wxConfig）在 app/Preferences.cpp 里做，本文件只管值与合法性。
// =============================================================================

#include "Types.h"

#include <wx/string.h>

namespace sf
{

struct AppSettings
{
    /// 吸附网格档位：5 / 10 / 20（读取时钳到最近的合法档）
    int gridStep = grid::kDefaultStep;
    /// 吸附总开关
    bool snapEnabled = true;
    /// 画布是否绘制网格
    bool showGrid = true;
    /// 自动保存间隔（秒）。0 = 关闭。D4 才真正接线。
    int autoSaveSeconds = 120;

    static constexpr int kAutoSaveMin = 0;
    static constexpr int kAutoSaveMax = 3600;

    /// 把各字段钳到合法范围。读配置后必须先调这个，别信文件里的值。
    void Sanitize();

    /// 与另一份比较（用于「取消」时判断是否要回滚）。
    bool operator==(const AppSettings& o) const
    {
        return gridStep == o.gridStep && snapEnabled == o.snapEnabled && showGrid == o.showGrid &&
               autoSaveSeconds == o.autoSaveSeconds;
    }
    bool operator!=(const AppSettings& o) const { return !(*this == o); }

    /// 写一个可读的摘要，用于日志 / 自检输出。
    wxString Describe() const;
};

}  // namespace sf
