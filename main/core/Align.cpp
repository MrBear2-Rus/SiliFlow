#include "Align.h"

#include <algorithm>
#include <cmath>

namespace sf
{

Rect UnionBounds(const std::vector<ComponentInstance*>& comps)
{
    if (comps.empty()) return Rect();

    Rect r = comps.front()->Bounds();
    for (size_t i = 1; i < comps.size(); ++i) r.Union(comps[i]->Bounds());
    return r;
}

std::vector<Point> ComputeAlignDeltas(const std::vector<ComponentInstance*>& comps, AlignMode mode)
{
    std::vector<Point> deltas(comps.size(), Point(0, 0));
    if (comps.size() < 2) return deltas;

    const Rect box = UnionBounds(comps);
    if (box.IsEmpty()) return deltas;

    for (size_t i = 0; i < comps.size(); ++i)
    {
        const Rect b = comps[i]->Bounds();
        Point& d = deltas[i];
        switch (mode)
        {
        case AlignMode::Left:    d.x = box.GetLeft() - b.GetLeft(); break;
        case AlignMode::HCenter: d.x = (box.GetLeft() + box.GetWidth() / 2) - (b.GetLeft() + b.GetWidth() / 2); break;
        case AlignMode::Right:   d.x = box.GetRight() - b.GetRight(); break;
        case AlignMode::Top:     d.y = box.GetTop() - b.GetTop(); break;
        case AlignMode::VCenter: d.y = (box.GetTop() + box.GetHeight() / 2) - (b.GetTop() + b.GetHeight() / 2); break;
        case AlignMode::Bottom:  d.y = box.GetBottom() - b.GetBottom(); break;
        }
    }
    return deltas;
}

std::vector<Point> ComputeDistributeDeltas(const std::vector<ComponentInstance*>& comps, DistributeMode mode)
{
    std::vector<Point> deltas(comps.size(), Point(0, 0));
    if (comps.size() < 3) return deltas;

    const bool horizontal = (mode == DistributeMode::Horizontal);

    // 按中心坐标排序后重排中间项；首尾固定。
    std::vector<size_t> order(comps.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;

    const std::vector<Point> centers = [&]
    {
        std::vector<Point> c;
        c.reserve(comps.size());
        for (const ComponentInstance* comp : comps) c.push_back(comp->Center());
        return c;
    }();

    std::stable_sort(order.begin(), order.end(),
                     [&centers, horizontal](size_t a, size_t b)
                     {
                         if (horizontal)
                             return centers[a].x != centers[b].x ? centers[a].x < centers[b].x
                                                                 : centers[a].y < centers[b].y;
                         return centers[a].y != centers[b].y ? centers[a].y < centers[b].y
                                                             : centers[a].x < centers[b].x;
                     });

    const int first = horizontal ? centers[order.front()].x : centers[order.front()].y;
    const int last = horizontal ? centers[order.back()].x : centers[order.back()].y;
    const int span = last - first;
    if (span <= 0) return deltas;  // 首尾重合，没有可分配的跨度

    const int slots = static_cast<int>(order.size()) - 1;
    for (size_t k = 1; k + 1 < order.size(); ++k)
    {
        const size_t idx = order[k];
        const int want =
            first + static_cast<int>(std::lround(static_cast<double>(span) * static_cast<double>(k) / slots));
        const int have = horizontal ? centers[idx].x : centers[idx].y;
        if (horizontal)
            deltas[idx].x = want - have;
        else
            deltas[idx].y = want - have;
    }
    return deltas;
}

void ApplyDeltas(const std::vector<ComponentInstance*>& comps, const std::vector<Point>& deltas)
{
    const size_t n = std::min(comps.size(), deltas.size());
    for (size_t i = 0; i < n; ++i)
    {
        comps[i]->pos = Point(comps[i]->pos.x + deltas[i].x, comps[i]->pos.y + deltas[i].y);
    }
}

bool AllZero(const std::vector<Point>& deltas)
{
    for (const Point& d : deltas)
        if (d.x != 0 || d.y != 0) return false;
    return true;
}

}  // namespace sf
