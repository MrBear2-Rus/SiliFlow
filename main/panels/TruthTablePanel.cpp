#include "TruthTablePanel.h"

#include "core/Project.h"
#include "core/Types.h"
#include "ui/UiKit.h"

#include <wx/button.h>
#include <wx/filedlg.h>
#include <wx/listctrl.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace sf
{

TruthTablePanel::TruthTablePanel(wxWindow* parent, Services* services, wxWindowID id)
    : wxPanel(parent, id), m_services(services)
{
    SetBackgroundColour(ui::kPanel);

    auto* root = new wxBoxSizer(wxVERTICAL);

    m_head = new ui::PanelHeader(this, "真值表", "尚未生成");
    root->Add(m_head, 0, wxEXPAND);

    // 动作条：重新生成 / 导出
    auto* bar = new wxBoxSizer(wxHORIZONTAL);
    m_refresh = new ui::Button(this, wxID_ANY, ui::Glyph::Refresh, "重新生成");
    m_refresh->SetOnClick(
        [this]
        {
            Generate();
        });
    m_export = new ui::Button(this, wxID_ANY, ui::Glyph::FolderOpen, "导出 CSV");
    m_export->SetOnClick(
        [this]
        {
            ExportCsv();
        });
    m_export->Enable(false);

    bar->AddSpacer(FromDIP(ui::space::kMd));
    bar->Add(m_refresh, 0, wxRIGHT, FromDIP(ui::space::kXs));
    bar->Add(m_export, 0);
    root->Add(bar, 0, wxTOP | wxBOTTOM, FromDIP(ui::space::kSm));

    m_list = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL);
    m_list->SetBackgroundColour(ui::kPanel);
    m_list->SetFont(ui::Font(ui::fontsize::kBody));
    root->Add(m_list, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(ui::space::kMd));

    m_hint = new wxStaticText(this, wxID_ANY, "放好 input / output 端口后点「重新生成」。");
    m_hint->SetFont(ui::Font(ui::fontsize::kCaption));
    m_hint->SetForegroundColour(ui::kTertiary);
    root->Add(m_hint, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(ui::space::kMd));

    SetSizer(root);
}

void TruthTablePanel::Invalidate()
{
    if (!m_result.ok) return;
    sim::TruthTableResult stale;
    stale.error = "工程或活动图纸已变化，请重新生成真值表。";
    SetResult(stale);
}

bool TruthTablePanel::Generate()
{
    if (m_services == nullptr || m_services->project == nullptr)
    {
        sim::TruthTableResult failed;
        failed.error = "没有打开的工程。";
        SetResult(failed);
        return false;
    }

    CircuitSheet* sheet = m_services->project->Active();
    if (sheet == nullptr)
    {
        sim::TruthTableResult failed;
        failed.error = "没有活动图纸。";
        SetResult(failed);
        return false;
    }

    m_hasSequentialComponents = sim::TruthTable::HasSequentialComponents(*sheet);
    SetResult(sim::TruthTable::Build(*sheet));
    return m_result.ok;
}

void TruthTablePanel::SetResult(const sim::TruthTableResult& result)
{
    m_result = result;

    if (m_head != nullptr) m_head->SetSubtitle(sim::TruthTable::Summary(m_result));
    if (m_export != nullptr) m_export->Enable(m_result.ok);

    if (m_hint != nullptr)
    {
        if (!m_result.ok)
        {
            m_hint->SetForegroundColour(ui::kDanger);
            m_hint->SetLabel(m_result.error);
        }
        else
        {
            m_hint->SetForegroundColour(ui::kTertiary);
            wxString hint = wxString::Format("共 %d 行；CSV 可用 Excel 直接打开。", m_result.RowCount());
            if (m_hasSequentialComponents)
                hint += "\n含时序元件：表格按上电初态计算组合输出，不推进时钟，也不是状态转换表。";
            m_hint->SetLabel(hint);
        }
        m_hint->Wrap(GetClientSize().x > 0 ? GetClientSize().x - FromDIP(24) : 600);
        Layout();
    }

    FillList();
}

void TruthTablePanel::FillList()
{
    if (m_list == nullptr) return;

    m_list->Freeze();
    m_list->DeleteAllItems();
    while (m_list->GetColumnCount() > 0) m_list->DeleteColumn(0);

    if (!m_result.ok)
    {
        m_list->Thaw();
        return;
    }

    int col = 0;
    m_list->InsertColumn(col++, "#", wxLIST_FORMAT_RIGHT, FromDIP(46));
    for (const auto& title : sim::TruthTable::ColumnTitles(m_result))
        m_list->InsertColumn(col++, title, wxLIST_FORMAT_LEFT, FromDIP(96));

    for (int i = 0; i < m_result.RowCount(); ++i)
    {
        const sim::TruthTableRow& row = m_result.rows[static_cast<size_t>(i)];
        const long item = m_list->InsertItem(i, wxString::Format("%d", i + 1));

        int sub = 1;
        for (const LogicVector& v : row.inputs) m_list->SetItem(item, sub++, v.ToText());
        for (const LogicVector& v : row.outputs) m_list->SetItem(item, sub++, v.ToText());
    }

    m_list->Thaw();
}

bool TruthTablePanel::ExportCsv()
{
    if (!m_result.ok) return false;

    wxFileDialog dlg(this, "导出真值表", wxEmptyString, "truth-table.csv",
                     "CSV 文件 (*.csv)|*.csv|所有文件 (*.*)|*.*", wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return false;

    wxString error;
    if (!sim::TruthTable::WriteCsv(m_result, dlg.GetPath(), &error))
    {
        wxMessageBox(error, "导出真值表", wxOK | wxICON_ERROR, this);
        return false;
    }

    if (m_services != nullptr) m_services->Log("真值表已导出：" + dlg.GetPath());
    return true;
}

}  // namespace sf
