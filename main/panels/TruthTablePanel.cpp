#include "TruthTablePanel.h"

#include "core/Project.h"
#include "core/Types.h"
#include "ui/UiKit.h"

#include <wx/button.h>
#include <wx/filedlg.h>
#include <wx/file.h>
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

wxString TruthTablePanel::ColumnTitle(const sim::TruthTableColumn& col) const
{
    if (col.width > 1) return wxString::Format("%s[%d]", col.name, col.width);
    return col.name;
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
            m_hint->SetLabel(wxString::Format("共 %d 行；CSV 可用 Excel 直接打开。", m_result.RowCount()));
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
    for (const sim::TruthTableColumn& c : m_result.inputs)
        m_list->InsertColumn(col++, ColumnTitle(c), wxLIST_FORMAT_LEFT, FromDIP(96));
    for (const sim::TruthTableColumn& c : m_result.outputs)
        m_list->InsertColumn(col++, ColumnTitle(c), wxLIST_FORMAT_LEFT, FromDIP(96));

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

    wxFile file;
    if (!file.Create(dlg.GetPath(), true) || !file.Open(dlg.GetPath(), wxFile::write))
    {
        wxMessageBox("无法写入文件：" + dlg.GetPath(), "导出真值表", wxOK | wxICON_ERROR, this);
        return false;
    }

    // Excel 认 BOM；没有 BOM 时中文列名在简体中文 Windows 上会变乱码。
    const wxString text = wxString::FromUTF8("\xEF\xBB\xBF") + sim::TruthTable::ToCsv(m_result);
    const wxScopedCharBuffer utf8 = text.ToUTF8();
    const bool ok = file.Write(utf8.data(), utf8.length()) == utf8.length();
    file.Close();

    if (!ok)
    {
        wxMessageBox("写入不完整：" + dlg.GetPath(), "导出真值表", wxOK | wxICON_ERROR, this);
        return false;
    }

    if (m_services != nullptr) m_services->Log("真值表已导出：" + dlg.GetPath());
    return true;
}

}  // namespace sf
