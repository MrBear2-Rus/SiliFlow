#include "TruthTable.h"

#include <algorithm>

namespace sf
{
namespace sim
{

namespace
{

/// 端口列名：优先用标签，没有标签时退回 defType#id。
wxString ColumnName(const ComponentInstance& c)
{
    if (!c.label.IsEmpty()) return c.label;
    return wxString::Format("%s#%d", c.defType, c.id);
}

/// 位向量按「第 0 位是最低位」展开成十进制数值（给 CSV 里的十六进制列用）。
wxString BitsText(const LogicVector& v)
{
    return v.ToText();
}

}  // namespace

int TruthTableResult::InputBits() const
{
    int bits = 0;
    for (const TruthTableColumn& c : inputs) bits += c.width;
    return bits;
}

TruthTableResult TruthTable::Build(const CircuitSheet& sheet)
{
    TruthTableResult result;

    // ---- 1. 找输入 / 输出端口 ----
    for (const auto& comp : sheet.components)
    {
        if (comp == nullptr || comp->def == nullptr) continue;
        if (comp->def->kind != "port" || comp->pins.empty()) continue;

        const bool isInput = !comp->def->outputs.empty();  // 驱动型端口 = 输入
        const bool isOutput = comp->def->outputs.empty();  // 只观察 = 输出
        if (!isInput && !isOutput) continue;

        TruthTableColumn col;
        col.compId = comp->id;
        col.name = ColumnName(*comp);
        col.width = std::max(1, comp->pins[0].width);

        (isInput ? result.inputs : result.outputs).push_back(col);
    }

    if (result.inputs.empty())
    {
        result.error = "图纸上没有输入端口（input）。先放 input 引脚作为要被穷举的输入。";
        return result;
    }
    if (result.outputs.empty())
    {
        result.error = "图纸上没有输出端口（output）。先放 output 引脚来观察结果。";
        return result;
    }

    // ---- 2. 位宽上限 ----
    const int bits = result.InputBits();
    if (bits > kMaxInputBits)
    {
        result.error = wxString::Format(
            "输入总位宽 %d 超过上限 %d（2^%d = %d 行）。请减少输入端口或收窄位宽。", bits, kMaxInputBits,
            kMaxInputBits, 1 << kMaxInputBits);
        return result;
    }

    // ---- 3. 独立副本求值 ----
    //  Attach 只读图纸（BuildNets 是 const），不会改 tick / 强制电平；
    //  const_cast 仅用于满足既有接口签名。
    SimEngine probe;
    probe.Attach(const_cast<CircuitSheet*>(&sheet));

    const int rows = 1 << bits;
    result.rows.reserve(static_cast<size_t>(rows));

    for (int mask = 0; mask < rows; ++mask)
    {
        int offset = 0;
        TruthTableRow row;
        row.inputs.reserve(result.inputs.size());
        row.outputs.reserve(result.outputs.size());

        for (const TruthTableColumn& col : result.inputs)
        {
            LogicVector v(col.width, LogicSignal::Zero);
            for (int b = 0; b < col.width; ++b)
            {
                const bool one = ((mask >> (offset + b)) & 1) != 0;
                v.SetBit(b, one ? LogicSignal::One : LogicSignal::Zero);
            }
            probe.SetForcedQuiet(col.compId, v);
            offset += col.width;
            row.inputs.push_back(v);
        }

        probe.Evaluate();

        for (const TruthTableColumn& col : result.outputs)
        {
            // 输出端口是「只观察」的：读它输入引脚所在网络上的值。
            row.outputs.push_back(probe.PinValue(col.compId, 0));
        }

        result.rows.push_back(std::move(row));
    }

    result.ok = true;
    return result;
}

wxString TruthTable::ToCsv(const TruthTableResult& result)
{
    if (!result.ok) return wxString();

    wxString csv;

    // 表头：列名 + 位宽（多位列才能和位串对上）
    for (size_t i = 0; i < result.inputs.size(); ++i)
    {
        const TruthTableColumn& c = result.inputs[i];
        csv += (i == 0) ? wxString() : wxString(",");
        csv += c.name;
        if (c.width > 1) csv += wxString::Format("[%d]", c.width);
    }
    for (const TruthTableColumn& c : result.outputs)
    {
        csv += ",";
        csv += c.name;
        if (c.width > 1) csv += wxString::Format("[%d]", c.width);
    }
    csv += "\n";

    for (const TruthTableRow& row : result.rows)
    {
        bool first = true;
        for (const LogicVector& v : row.inputs)
        {
            if (!first) csv += ",";
            first = false;
            csv += BitsText(v);
        }
        for (const LogicVector& v : row.outputs)
        {
            csv += ",";
            csv += BitsText(v);
        }
        csv += "\n";
    }

    return csv;
}

wxString TruthTable::Summary(const TruthTableResult& result)
{
    if (!result.ok)
    {
        return result.error.IsEmpty() ? wxString("真值表生成失败") : result.error;
    }

    return wxString::Format("真值表：%zu 输入 / %zu 输出 · %d 行（输入 %d 位）", result.inputs.size(),
                            result.outputs.size(), result.RowCount(), result.InputBits());
}

}  // namespace sim
}  // namespace sf
