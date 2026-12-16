#pragma once

// =============================================================================
//  SiliFlow · app/PreferencesDialog.h
//  偏好设置对话框（编辑 → 偏好设置…）。
//
//  只负责「编辑一份 AppSettings 副本」：确定时把结果交给调用方，
//  取消时什么都不写。落盘与生效由 MainFrame 负责。
//
//  UI 规范：控件只用 ui/UiKit.h，颜色字号尺寸只从 ui:: 令牌取并过 FromDIP()。
// =============================================================================

#include "core/AppSettings.h"

#include <wx/dialog.h>

class wxRadioButton;
class wxCheckBox;
class wxSpinCtrl;

namespace sf
{

class PreferencesDialog : public wxDialog
{
public:
    PreferencesDialog(wxWindow* parent, const AppSettings& current);

    /// 用户在对话框里编辑后的结果（仅在 ShowModal() == wxID_OK 时有意义）。
    const AppSettings& Result() const { return m_result; }

protected:
    /// 点「确定」时 wxWidgets 会调这里；返回 false 会阻止对话框关闭。
    bool TransferDataFromWindow() override;

private:
    void BuildUi(const AppSettings& current);
    void OnReset(wxCommandEvent& event);
    void CollectFromControls();

    AppSettings m_result;

    wxRadioButton* m_step5 = nullptr;
    wxRadioButton* m_step10 = nullptr;
    wxRadioButton* m_step20 = nullptr;
    wxCheckBox* m_snap = nullptr;
    wxCheckBox* m_showGrid = nullptr;
    wxSpinCtrl* m_autoSave = nullptr;
};

}  // namespace sf
