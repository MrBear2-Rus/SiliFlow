#include "Clipboard.h"

#include "Library.h"

#include <map>
#include <utility>

namespace sf
{

// -----------------------------------------------------------------------------
//  序列化
// -----------------------------------------------------------------------------
Json Clipboard::Serialize(const CircuitSheet& sheet)
{
    // 选中元件按 id 排序，保证片段稳定（同一选中集多次复制结果一致）
    std::map<int, const ComponentInstance*> selected;
    for (const auto& c : sheet.components)
        if (c->selected) selected.emplace(c->id, c.get());

    Json fragment;
    fragment["format"] = "siliflow-clipboard";
    fragment["version"] = kFormatVersion;

    // ---- 元件 ----
    Json comps = Json::array();
    for (const auto& entry : selected)
    {
        const ComponentInstance* c = entry.second;
        Json e;
        e["id"] = c->id;
        e["defType"] = ToUtf8(c->defType);
        PutPoint(e, "pos", c->pos);
        e["rotation"] = c->rotation;
        e["mirrored"] = c->mirrored;
        e["label"] = ToUtf8(c->label);
        e["value"] = ToUtf8(c->value);
        e["width"] = c->width;
        comps.push_back(std::move(e));
    }
    fragment["components"] = std::move(comps);

    // ---- 导线：自身选中，或两端都接在选中元件上 ----
    Json wires = Json::array();
    for (const auto& w : sheet.wires)
    {
        const bool bothAttached = w->left.Attached() && w->right.Attached();
        const bool bothInSelection = bothAttached && selected.count(w->left.compId) != 0 &&
                                     selected.count(w->right.compId) != 0;
        if (!w->selected && !bothInSelection) continue;

        Json e;
        e["id"] = w->id;
        e["strokeWidth"] = w->strokeWidth;
        e["signal"] = ToUtf8(LogicSignalName(w->signal));

        Json points = Json::array();
        for (const ControlPoint& cp : w->pts)
        {
            Json p;
            PutPoint(p, "pos", cp.pos);
            p["type"] = static_cast<int>(cp.type);
            points.push_back(std::move(p));
        }
        e["points"] = std::move(points);

        auto dumpEndpoint = [](const WireEndpoint& ep)
        {
            Json je;
            je["comp"] = ep.compId;
            je["pin"] = ep.pinIndex;
            PutPoint(je, "pos", ep.pos);
            return je;
        };
        e["left"] = dumpEndpoint(w->left);
        e["right"] = dumpEndpoint(w->right);

        wires.push_back(std::move(e));
    }
    fragment["wires"] = std::move(wires);

    return fragment;
}

bool Clipboard::HasContent(const Json& fragment)
{
    if (!fragment.is_object()) return false;

    if (Has(fragment, "components") && fragment["components"].is_array() &&
        !fragment["components"].empty())
        return true;

    if (Has(fragment, "wires") && fragment["wires"].is_array() && !fragment["wires"].empty())
        return true;

    return false;
}

// -----------------------------------------------------------------------------
//  粘贴
// -----------------------------------------------------------------------------
Clipboard::PasteResult Clipboard::Paste(CircuitSheet& sheet, const Json& fragment,
                                        const Library* library, const Point& offset)
{
    PasteResult result;
    std::map<int, int> idMap;  // 旧元件 id → 新元件 id

    // ---- 元件：先建，导线才能按映射重写端点 ----
    if (Has(fragment, "components") && fragment["components"].is_array())
    {
        for (const Json& e : fragment["components"])
        {
            // 兼容 defType（本格式）与 type（ComponentInstance::ToJson）两种写法
            const wxString defType = GetStr(e, "defType", GetStr(e, "type"));
            const ComponentDef* def = (library != nullptr && !defType.IsEmpty())
                                          ? library->Find(defType)
                                          : nullptr;
            if (def == nullptr)
            {
                ++result.skippedComponents;
                continue;
            }

            auto comp = std::make_unique<ComponentInstance>();
            comp->id = sheet.nextCompId++;

            const Point rawPos = GetPoint(e, "pos", Point(GetInt(e, "x", 0), GetInt(e, "y", 0)));
            comp->pos = Point(rawPos.x + offset.x, rawPos.y + offset.y);
            comp->rotation = ((GetInt(e, "rotation", 0) % 4) + 4) % 4;
            comp->mirrored = GetBool(e, "mirrored", false);
            comp->label = GetStr(e, "label");
            comp->value = GetStr(e, "value");

            comp->width = GetInt(e, "width", 1);
            if (comp->width < 1) comp->width = 1;
            if (comp->width > kMaxBusWidth) comp->width = kMaxBusWidth;

            comp->Rebuild(*def);

            // 标签：
            //  · 用户手改过的（CLK / a / U_A —— 不是「前缀+纯数字」）原样保留；
            //  · 默认样式的（片段里带来的 U1 / input2）必须重新取号，否则副本会和原件重名。
            // 判定规则与 CircuitSheet::RenumberLabels 共用，避免两处口径打架。
            const wxString prefix = CircuitSheet::LabelPrefixFor(*def);
            if (!CircuitSheet::IsDefaultLabel(comp->label, prefix) && !comp->label.IsEmpty())
                ;  // 保留用户标签
            else
                comp->label = sheet.NextLabel(*def);

            comp->selected = true;

            const int oldId = GetInt(e, "id", -1);
            if (oldId >= 0) idMap[oldId] = comp->id;

            result.compIds.push_back(comp->id);
            sheet.components.push_back(std::move(comp));
        }
    }

    // ---- 导线：端点按 idMap 重编 ----
    if (Has(fragment, "wires") && fragment["wires"].is_array())
    {
        for (const Json& e : fragment["wires"])
        {
            auto wire = std::make_unique<Wire>();
            wire->id = sheet.nextWireId++;

            wire->strokeWidth = GetInt(e, "strokeWidth", 2);
            if (wire->strokeWidth < 1) wire->strokeWidth = 1;
            wire->signal = LogicSignalFromName(GetStr(e, "signal", "Z"), LogicSignal::Z);

            auto remapEndpoint = [&](const Json& je) -> WireEndpoint
            {
                WireEndpoint ep;
                ep.compId = GetInt(je, "comp", -1);
                ep.pinIndex = GetInt(je, "pin", -1);

                const Point rawPos = GetPoint(je, "pos", Point(0, 0));
                ep.pos = Point(rawPos.x + offset.x, rawPos.y + offset.y);

                if (ep.compId >= 0)
                {
                    const auto it = idMap.find(ep.compId);
                    if (it == idMap.end())
                    {
                        // 依附的元件没有被复制 → 该端悬空
                        ep.Detach();
                    }
                    else
                    {
                        ep.compId = it->second;
                        if (const ComponentInstance* nc = sheet.FindComponent(ep.compId))
                        {
                            if (ep.pinIndex >= 0 &&
                                ep.pinIndex < static_cast<int>(nc->pins.size()))
                                ep.pos = nc->PinPos(ep.pinIndex);
                        }
                    }
                }
                else
                {
                    ep.Detach();  // 保持悬空，但位置随 offset 平移
                }
                return ep;
            };

            if (Has(e, "left") && e["left"].is_object()) wire->left = remapEndpoint(e["left"]);
            if (Has(e, "right") && e["right"].is_object()) wire->right = remapEndpoint(e["right"]);

            // ---- 控制点 ----
            wire->pts.clear();
            if (Has(e, "points") && e["points"].is_array())
            {
                for (const Json& pe : e["points"])
                {
                    ControlPoint cp;
                    const Point rawPos = GetPoint(pe, "pos", Point(0, 0));
                    cp.pos = Point(rawPos.x + offset.x, rawPos.y + offset.y);
                    cp.type = static_cast<CPType>(
                        GetInt(pe, "type", static_cast<int>(CPType::Free)));
                    wire->pts.push_back(cp);
                }
            }

            // 端点处控制点必须与（已重定位的）端点一致
            if (wire->pts.empty())
            {
                wire->pts = Wire::Route(wire->left.pos, wire->right.pos);
            }
            else
            {
                wire->pts.front().pos = wire->left.pos;
                wire->pts.back().pos = wire->right.pos;
            }

            wire->selected = true;
            result.wireIds.push_back(wire->id);
            sheet.wires.push_back(std::move(wire));
        }
    }

    return result;
}

}  // namespace sf
