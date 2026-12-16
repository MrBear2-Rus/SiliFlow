#include "PreferencesDialog.h"

#include "ui/UiKit.h"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/radiobut.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>

namespace sf
{

namespace
{

/// 分组小标题（原型里是 11.5px 次要色大写风格）。
wxStaticText* MakeSectionLabel(wxWindow* parent, const wxString& text)
{
    auto* label = new wxStaticText(parent, wxID_ANY, text);
    label->SetFont(ui::Font(ui::fontsize::kCaption, true));
    label->SetForegroundColour(ui::kSecondary);
    return label;
}

}  // namespace

PreferencesDialog::PreferencesDialog(wxWindow* parent, const AppSettings& current)
    : wxDialog(parent, wxID_ANY, "偏好设置", wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
{
    m_result = current;
    m_result.Sanitize();
    BuildUi(m_result);

    Bind(wxEVT_BUTTON, &PreferencesDialog::OnReset, this, wxID_RESET);
}

void PreferencesDialog::BuildUi(const AppSettings& current)
{
    SetBackgroundColour(ui::kPanel);

    auto* root = new wxBoxSizer(wxVERTICAL);

    auto* head = new ui::PanelHeader(this, "偏好设置", "网格、吸附与自动保存");
    root->Add(head, 0, wxEXPAND);

    const int pad = FromDIP(ui::space::kLg);
    const int gap = FromDIP(ui::space::kSm);
    const int indent = FromDIP(ui::space::kLg);

    auto* body = new wxBoxSizer(wxVERTICAL);

    // ---- 网格 ----
    body->Add(MakeSectionLabel(this, "网格"), 0, wxBOTTOM, FromDIP(ui::space::kXs));

    m_step5 = new wxRadioButton(this, wxID_ANY, "5 px（精细）", wxDefaultPosition, wxDefaultSize,
                                wxRB_GROUP);
    m_step10 = new wxRadioButton(this, wxID_ANY, "10 px（默认）");
    m_step20 = new wxRadioButton(this, wxID_ANY, "20 px（粗格）");

    for (wxRadioButton* rb : {m_step5, m_step10, m_step20})
    {
        rb->SetFont(ui::Font(ui::fontsize::kBody));
        rb->SetForegroundColour(ui::kTitleText);
        body->Add(rb, 0, wxLEFT | wxBOTTOM, indent + gap);
    }

    switch (current.gridStep)
    {
    case 5:  m_step5->SetValue(true); break;
    case 20: m_step20->SetValue(true); break;
    default: m_step10->SetValue(true); break;
    }

    m_snap = new wxCheckBox(this, wxID_ANY, "吸附到网格（拖动时按住 Shift 可临时关闭）");
    m_snap->SetFont(ui::Font(ui::fontsize::kBody));
    m_snap->SetValue(current.snapEnabled);
    body->Add(m_snap, 0, wxLEFT | wxBOTTOM, indent + gap);

    m_showGrid = new wxCheckBox(this, wxID_ANY, "显示网格线");
    m_showGrid->SetFont(ui::Font(ui::fontsize::kBody));
    m_showGrid->SetValue(current.showGrid);
    body->Add(m_showGrid, 0, wxLEFT | wxBOTTOM, indent + gap);

    // ---- 自动保存 ----
    body->AddSpacer(FromDIP(ui::space::kMd));
    body->Add(MakeSectionLabel(this, "自动保存"), 0, wxBOTTOM, FromDIP(ui::space::kXs));

    auto* autoRow = new wxBoxSizer(wxHORIZONTAL);
    m_autoSave = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(FromDIP(90), -1),
                                wxSP_ARROW_KEYS, AppSettings::kAutoSaveMin, AppSettings::kAutoSaveMax,
                                current.autoSaveSeconds);
    m_autoSave->SetFont(ui::Font(ui::fontsize::kBody));

    auto* unit = new wxStaticText(this, wxID_ANY, "秒（0 = 关闭）");
    unit->SetFont(ui::Font(ui::fontsize::kCaption));
    unit->SetForegroundColour(ui::kTertiary);

    autoRow->Add(m_autoSave, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(ui::space::kSm));
    autoRow->Add(unit, 0, wxALIGN_CENTER_VERTICAL);
    body->Add(autoRow, 0, wxLEFT | wxBOTTOM, indent + gap);

    auto* note = new wxStaticText(this, wxID_ANY, "自动保存将在后续版本接线，本轮先记住这个设置。");
    note->SetFont(ui::Font(ui::fontsize::kCaption));
    note->SetForegroundColour(ui::kTertiary);
    body->Add(note, 0, wxLEFT | wxBOTTOM, indent + FromDIP(ui::space::kMd));

    root->Add(body, 1, wxEXPAND | wxALL, pad);

    // ---- 按钮条：恢复默认（左） + 取消 / 确定（右） ----
    auto* strip = new wxBoxSizer(wxHORIZONTAL);
    auto* reset = new ui::Button(this, wxID_RESET, ui::Glyph::Refresh, "恢复默认", ui::Button::Style::Text,
                                 "把全部偏好恢复成出厂值");
    strip->Add(reset, 0, wxRIGHT, gap);
    strip->AddStretchSpacer(1);
    strip->Add(new wxButton(this, wxID_CANCEL, "取消"), 0, wxRIGHT, gap);
    strip->Add(new wxButton(this, wxID_OK, "确定"), 0);
    root->Add(strip, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, pad);

    SetSizerAndFit(root);
    SetMinSize(GetSize());
    CentreOnParent();
}

void PreferencesDialog::OnReset(wxCommandEvent& WXUNUSED(event))
{
    const AppSettings defaults;

    m_step5->SetValue(defaults.gridStep == 5);
    m_step10->SetValue(defaults.gridStep == 10);
    m_step20->SetValue(defaults.gridStep == 20);
    m_snap->SetValue(defaults.snapEnabled);
    m_showGrid->SetValue(defaults.showGrid);
    m_autoSave->SetValue(defaults.autoSaveSeconds);
}

bool PreferencesDialog::TransferDataFromWindow()
{
    CollectFromControls();
    return true;
}

void PreferencesDialog::CollectFromControls()
{
    if (m_step5->GetValue())
        m_result.gridStep = 5;
    else if (m_step20->GetValue())
        m_result.gridStep = 20;
    else
        m_result.gridStep = 10;

    m_result.snapEnabled = m_snap->GetValue();
    m_result.showGrid = m_showGrid->GetValue();
    m_result.autoSaveSeconds = m_autoSave->GetValue();
    m_result.Sanitize();
}

}  // namespace sf
