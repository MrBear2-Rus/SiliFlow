#pragma once

// =============================================================================
//  SiliFlow · core/Align.h
//  批量对齐 / 分布（纯逻辑，不碰任何 wx 控件）。
//
//  为什么放在 core 而不是 canvas：
//   · 算法只依赖 CircuitSheet + ComponentInstance::Bounds()，没有一行业务属于界面；
//   · 放在这里自检能直接调（自检跑在 --selfcheck 下，没有主窗口，不能实例化画布）；
//   · canvas/CanvasEventHandler 只负责「开事务 → 调这里 → 提交事务」，不重复实现算法。
//
//  约定：
//   · 对齐取选中元件的并集包围盒；元件自身尺寸不同也能对齐（按各自的 Bounds）。
//   · 分布固定首尾，中间按中心坐标线性插值，末项误差不会累积。
//   · 调用方负责撤销事务；本文件里的函数**不改选中集**、**不重算导线端点**。
// =============================================================================

#include "Circuit.h"
#include "Types.h"

#include <vector>

namespace sf
{

/// 一组元件的并集包围盒。空集返回空矩形（IsEmpty() 为真）。
Rect UnionBounds(const std::vector<ComponentInstance*>& comps);

/// 计算对齐所需的位移（与 comps 一一对应）。不做任何修改，纯函数。
/// 少于 2 个元件、或包围盒为空时返回全零。
std::vector<Point> ComputeAlignDeltas(const std::vector<ComponentInstance*>& comps, AlignMode mode);

/// 计算等距分布所需的位移。首尾两项恒为 (0,0)。
/// 少于 3 个元件、或首尾中心重合（跨度为 0）时返回全零。
std::vector<Point> ComputeDistributeDeltas(const std::vector<ComponentInstance*>& comps, DistributeMode mode);

/// 把 deltas 应用到元件上（只改 pos，不碰选中集与导线）。
void ApplyDeltas(const std::vector<ComponentInstance*>& comps, const std::vector<Point>& deltas);

/// deltas 是否全是 (0,0)。用于「已经对齐了就别留一条空撤销记录」。
bool AllZero(const std::vector<Point>& deltas);

}  // namespace sf
