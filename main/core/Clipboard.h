#pragma once

// =============================================================================
//  SiliFlow · core/Clipboard.h
//  剪贴板片段（纯逻辑，不碰 wx 控件、不碰系统剪贴板）。
//
//  职责边界：
//   · 本模块只负责「图纸选中集 <-> JSON 片段」的序列化与粘贴。
//   · 系统剪贴板（wxClipboard）的存取放在 app/ 层；core/ 只吃/吐 JSON 字符串，
//     从而守住 L2 不反向依赖 L4 的约束。
//   · 撤销事务由调用方包裹（粘贴一次 = 一个事务），本模块不持有 UndoStack。
//
//  片段格式（version 1）：
//    {
//      "format": "siliflow-clipboard",
//      "version": 1,
//      "components": [
//        { "id":3, "defType":"and", "pos":{"x":..,"y":..}, "rotation":0,
//          "mirrored":false, "label":"U1", "value":"", "width":1 }, ... ],
//      "wires": [
//        { "id":7, "strokeWidth":2, "signal":"Z",
//          "points":[ {"pos":{"x":..,"y":..},"type":2}, ... ],
//          "left":{"comp":3,"pin":0,"pos":{...}}, "right":{...} }, ... ]
//    }
//
//  收录规则：
//   · 元件：当前选中的全部元件。
//   · 导线：自身被选中，或两端都接在「选中集内」的元件上。
//     两端若接在未复制元件上，粘贴时会自动悬空（compId/pinIndex = -1）。
// =============================================================================

#include "Circuit.h"
#include "Json.h"

#include <vector>

namespace sf
{

class Library;

class Clipboard
{
public:
    /// 片段格式版本。将来字段不兼容时递增。
    static constexpr int kFormatVersion = 1;

    /// 把图纸的当前选中集序列化为片段 JSON。
    /// 没有选中元件时，components 为空数组（是否可用由 HasContent 判断）。
    static Json Serialize(const CircuitSheet& sheet);

    /// 片段里是否有可粘贴的对象（元件或导线）。
    static bool HasContent(const Json& fragment);

    struct PasteResult
    {
        std::vector<int> compIds;        ///< 新分配的元件 id
        std::vector<int> wireIds;        ///< 新分配的导线 id
        int skippedComponents = 0;       ///< 因库里找不到定义而跳过的元件数
    };

    /// 把片段按 offset 平移后插入图纸。
    ///  · 用 sheet.nextCompId / nextWireId 分配新 id，建立旧 id → 新 id 映射。
    ///  · 导线两端的 compId / pinIndex 全部按映射重写；未复制到的端点自动悬空。
    ///  · 新对象默认选中（selected = true），便于复制后立即拖动。
    /// 调用方负责用 ScopeTransaction 包住，使其成为一步撤销。
    static PasteResult Paste(CircuitSheet& sheet, const Json& fragment, const Library* library,
                             const Point& offset);
};

}  // namespace sf
