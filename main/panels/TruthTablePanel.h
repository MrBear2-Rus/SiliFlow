#pragma once

// =============================================================================
//  SiliFlow · panels/TruthTablePanel.h
//  S3 真值表面板：把当前图纸的组合逻辑穷举成一张表，支持导出 CSV。
//
//  面板本身不碰仿真引擎：生成走 core/sim/TruthTable（内部用独立副本求值），
//  所以打开真值表不会改变画布上正在看的电平与 tick 计数。
// =============================================================================

#include "core/Services.h"
#include "core/sim/TruthTable.h"

#include <wx/panel.h>
#include <wx/string.h>

class wxListCtrl;
class wxStaticText;

namespace sf
{

namespace ui
{
class Button;
class PanelHeader;
}  // namespace ui

class TruthTablePanel : public wxPanel
{
public:
    TruthTablePanel(wxWindow* parent, Services* services, wxWindowID id = wxID_ANY);

    /// 对当前活动图纸重新生成真值表。没有活动图纸 / 生成失败都会更新面板文案。
    bool Generate();
    void Invalidate();

    /// 把当前结果导出为 CSV（UTF-8 带 BOM，Excel 直接可读）。返回是否写出成功。
    bool ExportCsv();

    /// 直接展示一份结果（生成入口与外部调用共用）。
    void SetResult(const sim::TruthTableResult& result);

    const sim::TruthTableResult& Result() const { return m_result; }

private:
    void FillList();
    bool m_hasSequentialComponents = false;

    Services* m_services = nullptr;

    ui::PanelHeader* m_head = nullptr;
    ui::Button* m_refresh = nullptr;
    ui::Button* m_export = nullptr;
    wxListCtrl* m_list = nullptr;
    wxStaticText* m_hint = nullptr;

    sim::TruthTableResult m_result;
};

}  // namespace sf
