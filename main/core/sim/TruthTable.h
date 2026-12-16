#pragma once

// =============================================================================
//  SiliFlow · core/sim/TruthTable.h
//  S3 真值表：对一张图纸穷举输入组合，逐行记录输出端口的电平。
//
//  三条硬约定：
//   1. **独立副本求值**。Build() 内部另开一个 SimEngine 挂在同一张图纸上，
//      不动调用方引擎的 tick 计数、强制电平与时序状态 —— 生成真值表不能
//      改变用户正在看的波形。
//   2. **只认端口**。输入列 = 驱动型的 input 端口，输出列 = 只观察的 output
//      端口；一个都没放就明确报错并说清楚要放什么（不静默生成空表）。
//   3. **位宽上限 12**。2¹² = 4096 行，超过就拒绝而不是在 UI 线程上跑几十万次
//      求值。
//
//  真值表只覆盖组合逻辑：时序元件的锁存值在副本里是上电初值，不会随时间推进。
// =============================================================================

#include "SimEngine.h"

#include "core/Circuit.h"

#include <wx/string.h>

#include <vector>

namespace sf
{
namespace sim
{

/// 真值表的一列（输入或输出端口）
struct TruthTableColumn
{
    int compId = -1;
    wxString name;    ///< 元件标签；没有标签时退化成 defType#id
    int width = 1;    ///< 端口位宽
};

/// 一行：输入按列顺序、输出按列顺序
struct TruthTableRow
{
    std::vector<LogicVector> inputs;
    std::vector<LogicVector> outputs;
};

struct TruthTableResult
{
    bool ok = false;
    wxString error;  ///< ok 为 false 时的原因（直接给用户看）

    std::vector<TruthTableColumn> inputs;
    std::vector<TruthTableColumn> outputs;
    std::vector<TruthTableRow> rows;

    int InputBits() const;
    int RowCount() const { return static_cast<int>(rows.size()); }
};

class TruthTable
{
public:
    /// 输入总位宽上限（2^12 = 4096 行）。
    static constexpr int kMaxInputBits = 12;

    /// 穷举一张图纸的组合真值表。失败时 result.ok = false，error 可直接展示。
    static TruthTableResult Build(const CircuitSheet& sheet);

    /// 导出 CSV 文本（逗号分隔，数值用二进制位串，左高右低）。
    static wxString ToCsv(const TruthTableResult& result);
    static std::vector<wxString> ColumnTitles(const TruthTableResult& result);
    static bool WriteCsv(const TruthTableResult& result, const wxString& path, wxString* error);
    static bool HasSequentialComponents(const CircuitSheet& sheet);

    /// 一行摘要（面板标题 / 状态栏用）。
    static wxString Summary(const TruthTableResult& result);
};

}  // namespace sim
}  // namespace sf
