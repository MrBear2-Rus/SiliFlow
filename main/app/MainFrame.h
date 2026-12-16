#pragma once

// =============================================================================
//  SiliFlow · app/MainFrame.h
//  主窗口（L4 装配层）：
//    · 用 wxAUI 把各面板拼成工作台
//    · 持有 AppContext（工程 / 元件库 / 撤销栈）
//    · 把 Services 的命令回调接到「当前活动图纸」的画布上
//    · 菜单路由与文件生命周期
// =============================================================================

#include "AppContext.h"
#include "core/AppSettings.h"

#include <wx/aui/aui.h>
#include <wx/frame.h>
#include <wx/menu.h>
#include <wx/timer.h>

#include <unordered_map>
#include <vector>

// -----------------------------------------------------------------------------
//  窗口外壳策略
//    Windows：去掉原生标题栏，改用自绘标题栏（配合自绘工具栏，观感统一）
//    Linux / macOS：保留原生标题栏，交给窗口管理器。
//      否则 GTK 下容易出现双标题栏、拉不动、缩不了、没有窗口阴影等一堆 WM 兼容问题。
//  想强制走某一侧，编译时定义 SF_CUSTOM_CHROME=0/1 即可。
// -----------------------------------------------------------------------------
#ifndef SF_CUSTOM_CHROME
#ifdef __WXMSW__
#define SF_CUSTOM_CHROME 1
#else
#define SF_CUSTOM_CHROME 0
#endif
#endif

class wxCloseEvent;
class wxDialog;
class wxCommandEvent;
class wxTimerEvent;
class wxUpdateUIEvent;

namespace sf
{

class CanvasNoteBook;
class CanvasPanel;
class ConsolePanel;
class PropertyPanel;
class ToolboxPanel;
class TreePanel;
class WavePanel;
class TruthTablePanel;
class CircuitSheet;

// Apple 风格自定义外壳（定义见 MainFrame.cpp）
class AppTitleBar;
class AppMenuBar;
class AppToolBar;

class MainFrame : public wxFrame
{
public:
    explicit MainFrame(const wxString& title, bool startupSmoke = false);
    ~MainFrame() override;

    /// 命令行 --selfcheck 时把结果打到「消息」面板
    void ShowSelfCheckReport(const wxString& report, int exitCode);

private:
    // ---- 装配 ----
    void SetupUi();
    void SetupAppChrome();
    void SetupAuiLayout();
    void SetupStatusBar();
    void BindMenuHandlers();
    void WireServices();

    // ---- Apple 外壳同步 ----
    void SyncToolBar();     ///< 把当前活动画布的工具同步到工具栏高亮
    void SyncSimButtons();  ///< 同步运行 / 停止按钮状态

    // ---- 辅助 ----
    CanvasPanel* ActiveCanvas() const;
    CircuitSheet* ActiveSheet() const;

    /// 自绘菜单栏接管菜单后，菜单项里的快捷键不会再注册到窗口。
    /// 这里把菜单树上所有加速键收进 m_menuAccels，由 OnCharHook 分发。
    void CollectMenuAccelerators();
    void OnCharHook(wxKeyEvent& event);
    void UpdateTitle();
    void UpdateStatusBar();
    void UpdateUndoMenuState();
    void RefreshAllPanels();

    /// 有未保存改动时询问是否保存。返回 false 表示用户取消了当前操作。
    bool ConfirmDiscardChanges();
    bool SaveCurrentProject(bool choosePath);
    void ConfigureAutoSave();
    void OnAutoSaveTimer(wxTimerEvent& event);
    void OfferRecovery();

    // ---- 编辑偏好 ----
    //  唯一数据源是 m_settings（core/AppSettings）。改动后调 ApplyGridPreferences()
    //  写回所有画布，再 SaveAppSettings() 落盘。
    void ApplyGridPreferences();  ///< 把网格档位 / 吸附 / 网格显示写回所有画布并刷新
    void LoadPreferences();       ///< 启动时读盘并应用
    void StorePreferences();      ///< 落盘（失败只记日志，不打断操作）

    AppSettings m_settings;

    void RebuildNotebook();

    // ---- 仿真 ----
    /// 把引擎挂到当前活动图纸并重算一次
    void RebindSim();
    /// 让画布与面板按新的电平重绘
    void RefreshSimViews();
    void SetSimClockHz(int hz);
    void ApplySimRunning(bool on);

    void OnSimRun(wxCommandEvent& event);
    void OnSimStop(wxCommandEvent& event);
    void OnSimStep(wxCommandEvent& event);
    void OnSimReset(wxCommandEvent& event);
    void OnSimFreq(wxCommandEvent& event);
    void OnSimTruthTable(wxCommandEvent& event);
    void OnSimTimer(wxTimerEvent& event);
    void OnUpdateSim(wxUpdateUIEvent& event);

    // ---- 文件 ----
    void OnFileNew(wxCommandEvent& event);
    void OnFileOpen(wxCommandEvent& event);
    void OnFileSave(wxCommandEvent& event);
    void OnFileSaveAs(wxCommandEvent& event);
    void OnFileOpenVcd(wxCommandEvent& event);
    void OnFileExit(wxCommandEvent& event);

    // ---- 编辑 ----
    void OnEditUndo(wxCommandEvent& event);
    void OnEditRedo(wxCommandEvent& event);
    void OnEditCut(wxCommandEvent& event);
    void OnEditCopy(wxCommandEvent& event);
    void OnEditPaste(wxCommandEvent& event);
    void OnEditClone(wxCommandEvent& event);
    void OnEditDelete(wxCommandEvent& event);
    void OnEditSelectAll(wxCommandEvent& event);
    void OnEditAlign(wxCommandEvent& event);
    void OnEditDistribute(wxCommandEvent& event);
    void OnEditRenumberLabels(wxCommandEvent& event);
    void OnEditNotImplemented(wxCommandEvent& event);
    void OnEditPreferences(wxCommandEvent& event);
    void OnUpdateEdit(wxUpdateUIEvent& event);

    // ---- 视图 ----
    void OnViewZoomIn(wxCommandEvent& event);
    void OnViewZoomOut(wxCommandEvent& event);
    void OnViewZoomFit(wxCommandEvent& event);
    void OnViewZoomReset(wxCommandEvent& event);
    void OnViewToggleGrid(wxCommandEvent& event);
    void OnViewTogglePinNames(wxCommandEvent& event);
    void OnViewToggleLabels(wxCommandEvent& event);
    void OnViewTogglePanel(wxCommandEvent& event);
    void OnViewGridStep(wxCommandEvent& event);
    void OnViewSnapToggle(wxCommandEvent& event);
    void OnUpdateView(wxUpdateUIEvent& event);

    // ---- 工具 ----
    void OnToolSelect(wxCommandEvent& event);
    void OnDrawKindSelect(wxCommandEvent& event);
    void OnToolRotate(wxCommandEvent& event);
    void OnToolMirror(wxCommandEvent& event);
    void OnUpdateTool(wxUpdateUIEvent& event);

    // ---- 图纸 ----
    void OnSheetNew(wxCommandEvent& event);
    void OnSheetClose(wxCommandEvent& event);

    // ---- Verilog ----
    void OnVerilogExport(wxCommandEvent& event);
    void OnVerilogImport(wxCommandEvent& event);
    void OnVerilogSyncStatus(wxCommandEvent& event);
    void OnVerilogOpenFile(wxCommandEvent& event);

    // ---- 帮助 ----
    void OnHelpShortcuts(wxCommandEvent& event);
    void OnAbout(wxCommandEvent& event);
    void OnHelpSelfCheck(wxCommandEvent& event);

    void OnClose(wxCloseEvent& event);

    AppContext m_ctx;
    wxAuiManager m_aui;

    CanvasNoteBook* m_notebook = nullptr;
    ToolboxPanel* m_toolbox = nullptr;
    PropertyPanel* m_property = nullptr;
    TreePanel* m_tree = nullptr;
    WavePanel* m_wave = nullptr;
    ConsolePanel* m_console = nullptr;
    wxPanel* m_bottomHost = nullptr;

    // 真值表（S3）：第一次点「仿真 → 真值表」时惰性创建，复用一个对话框。
    wxDialog* m_truthDialog = nullptr;
    TruthTablePanel* m_truthPanel = nullptr;

    // ---- Apple 自定义外壳 ----
    AppTitleBar* m_titleBar = nullptr;
    AppMenuBar* m_menuBar = nullptr;
    AppToolBar* m_toolBar = nullptr;
    std::vector<wxMenu*> m_menus;  ///< 自绘外壳里承载的弹出菜单（本窗口持有）
    /// 菜单快捷键表：键 = (修饰键 << 24) | 键码，值 = 菜单命令 id。
    /// 自绘外壳下 wxMenuBar 被销毁，没有它这些快捷键就完全失效（F5 / Ctrl+T / Ctrl+Z …）。
    std::unordered_map<long, int> m_menuAccels;

    /// 自动节拍。放在这里而不是 core —— 定时器是界面层的事。
    wxTimer m_simTimer;
    wxTimer m_autoSaveTimer;
    int m_simHz = 2;
};

}  // namespace sf
