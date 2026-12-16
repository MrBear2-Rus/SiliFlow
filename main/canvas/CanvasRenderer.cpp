#include "CanvasRenderer.h"

#include "core/Types.h"
#include "core/sim/SimEngine.h"

#include <wx/brush.h>
#include <wx/font.h>
#include <wx/graphics.h>
#include <wx/pen.h>

#include <algorithm>
#include <cmath>

namespace sf
{

namespace
{

constexpr int kMaxGridLines = 600;          // 超过就不画细网格，避免卡顿

/// 画布文字统一走 ui::Font（跨平台字体回退在那一处处理）。
wxFont MakeFont(int pointSize = ui::fontsize::kBody)
{
    return ui::Font(pointSize);
}

/// 七段数码管的段码：bit0..6 = a,b,c,d,e,f,g
constexpr unsigned char kSegMask[16] = {
    0x3F, 0x06, 0x5B, 0x4F,  // 0 1 2 3
    0x66, 0x6D, 0x7D, 0x07,  // 4 5 6 7
    0x7F, 0x6F, 0x77, 0x7C,  // 8 9 A b
    0x39, 0x5E, 0x79, 0x71   // C d E F
};

wxChar HexDigitChar(unsigned value)
{
    static const wxChar kDigits[] = wxT("0123456789ABCDEF");
    return kDigits[value & 0x0F];
}

}  // namespace

// -----------------------------------------------------------------------------
//  主入口
// -----------------------------------------------------------------------------
void CanvasRenderer::Draw(wxGraphicsContext* gc, const CircuitSheet& sheet, const ViewInfo& view,
                          const RenderOptions& opts) const
{
    if (gc == nullptr) return;

    const wxSize client = view.clientSize;

    // 背景（设备坐标，不受变换影响）
    gc->SetBrush(wxBrush(palette::kCanvasBg));
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->DrawRectangle(0, 0, client.x, client.y);

    // 进入画布坐标系
    gc->PushState();
    gc->Translate(view.offset.x, view.offset.y);
    gc->Scale(view.scale, view.scale);

    if (opts.showGrid) DrawGrid(gc, view, opts);

    DrawWires(gc, sheet, view, opts);
    DrawComponents(gc, sheet, view, opts);
    DrawAnnotations(gc, sheet);
    DrawOverlays(gc, view, opts);

    gc->PopState();

    // 设备坐标叠层：不随缩放变化，所以在变换之外画。
    DrawChrome(gc, view);
}

// -----------------------------------------------------------------------------
//  设备坐标叠层（原型 .canvas-badge：左下角的电平图例胶囊）
// -----------------------------------------------------------------------------
void CanvasRenderer::DrawChrome(wxGraphicsContext* gc, const ViewInfo& view) const
{
    if (gc == nullptr || view.clientSize.x < 240 || view.clientSize.y < 120) return;

    struct Legend
    {
        wxColour colour;
        const char* label;
    };
    const Legend items[] = { { palette::kLogicZero, "0" },
                             { palette::kLogicOne, "1" },
                             { palette::kLogicX, "X" },
                             { palette::kLogicZ, "Z" } };

    const int padX = 11;
    const int padY = 3;
    const int itemGap = 10;   // .canvas-badge{gap:10px}
    const int dotGap = 5;     // .legend{gap:5px}
    const int dot = 8;        // .legend .dot{width:8px;height:8px}
    const int marginL = 12;
    const int marginB = 10;

    gc->SetFont(ui::Font(ui::fontsize::kCaption), ui::kTertiary);

    double total = padX * 2.0;
    double textW[4] = { 0, 0, 0, 0 };
    double textH = 0;
    for (int i = 0; i < 4; ++i)
    {
        double w = 0, h = 0;
        gc->GetTextExtent(wxString::FromUTF8(items[i].label), &w, &h);
        textW[i] = w;
        textH = std::max(textH, h);
        total += dot + dotGap + w + (i < 3 ? itemGap : 0);
    }

    const double height = std::max<double>(textH + padY * 2.0, dot + 6);
    const double x = marginL;
    const double y = view.clientSize.y - marginB - height;

    gc->SetPen(wxPen(ui::kHairline, 1));
    gc->SetBrush(wxBrush(wxColour(255, 255, 255, 214)));  // surface 84%
    gc->DrawRoundedRectangle(x, y, total, height, height / 2.0);

    double cx = x + padX;
    for (int i = 0; i < 4; ++i)
    {
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(items[i].colour));
        gc->DrawRoundedRectangle(cx, y + (height - dot) / 2.0, dot, dot, 2);
        cx += dot + dotGap;
        gc->SetFont(ui::Font(ui::fontsize::kCaption), ui::kTertiary);
        gc->DrawText(wxString::FromUTF8(items[i].label), cx, y + (height - textH) / 2.0);
        cx += textW[i] + itemGap;
    }
}

// -----------------------------------------------------------------------------
//  网格
// -----------------------------------------------------------------------------
void CanvasRenderer::DrawGrid(wxGraphicsContext* gc, const ViewInfo& view, const RenderOptions& opts) const
{
    const Rect vis = view.VisibleCanvasRect();
    const int step = (opts.gridStep > 0) ? opts.gridStep : grid::kDefaultStep;
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(*wxTRANSPARENT_BRUSH);

    auto drawLines = [&](int step, const wxColour& color)
    {
        const int x0 = static_cast<int>(std::floor(static_cast<double>(vis.x) / step)) * step;
        const int y0 = static_cast<int>(std::floor(static_cast<double>(vis.y) / step)) * step;
        const int nx = vis.width / step + 2;
        const int ny = vis.height / step + 2;
        if (nx + ny > kMaxGridLines) return;

        wxGraphicsPath path = gc->CreatePath();
        for (int i = 0; i < nx; ++i)
        {
            const int x = x0 + i * step;
            path.MoveToPoint(x, vis.y);
            path.AddLineToPoint(x, vis.y + vis.height);
        }
        for (int i = 0; i < ny; ++i)
        {
            const int y = y0 + i * step;
            path.MoveToPoint(vis.x, y);
            path.AddLineToPoint(vis.x + vis.width, y);
        }

        gc->SetPen(wxPen(color, 1));
        gc->StrokePath(path);
    };

    // 细网格：缩得太小时不画
    if (view.scale >= 0.5) drawLines(step, palette::kGrid);
    // 粗网格始终画：每 5 个小格一条，任何档位下都是 5×5 一块
    drawLines(step * 5, palette::kGridMajor);
}

// -----------------------------------------------------------------------------
//  导线
// -----------------------------------------------------------------------------
wxColour CanvasRenderer::WireColour(const LogicVector* simulated, LogicSignal fallback)
{
    if (simulated == nullptr)
        return fallback == LogicSignal::Z ? palette::kWireIdle : LogicSignalColour(fallback);
    if (simulated->Width() == 1) return LogicSignalColour(simulated->Bit(0));

    // 总线使用中性色，含不确定位时高亮。
    for (int bit = 0; bit < simulated->Width(); ++bit)
        if (simulated->Bit(bit) == LogicSignal::X) return palette::kLogicX;
    return palette::kWireIdle;
}

void CanvasRenderer::DrawWires(wxGraphicsContext* gc, const CircuitSheet& sheet, const ViewInfo& view,
                               const RenderOptions& opts) const
{
    const Rect vis = view.VisibleCanvasRect();

    for (const auto& w : sheet.wires)
    {
        if (!vis.Intersects(w->Bounds())) continue;  // 可见区裁剪

        // 电平来源：仿真值优先；没有仿真结果（未求值 / 这根线不在任何网络里）
        // 时退回 wire->signal —— 也就是手工指定的那个值。
        LogicVector value;
        const bool hasValue = opts.sim != nullptr && opts.sim->TryWireValue(w->id, value);
        const int bits = hasValue ? value.Width() : 1;
        const wxColour colour = WireColour(hasValue ? &value : nullptr, w->signal);

        // 位宽越大画得越粗：1 位用默认，4 位 4px，8 位以上 6px
        const int busPen = (bits > 1) ? (2 + (bits >= 8 ? 4 : (bits >= 4 ? 2 : 1))) : 0;
        const bool hovered = (w->id == opts.hoverWireId);

        w->DrawStyled(gc, hovered, w->selected, opts.drawWireHandles, 3, colour,
                      busPen > 0 ? busPen : w->strokeWidth);

        // 位宽标注（>1 位才画）
        if (bits > 1 && !w->pts.empty())
        {
            const Point mid = w->pts[w->pts.size() / 2].pos;
            gc->SetFont(MakeFont(7), palette::kTextDim);
            gc->DrawText(wxString::Format("%d", bits), mid.x + 3, mid.y - 10);
        }
    }
}

// -----------------------------------------------------------------------------
//  元件
// -----------------------------------------------------------------------------
void CanvasRenderer::DrawComponents(wxGraphicsContext* gc, const CircuitSheet& sheet, const ViewInfo& view,
                                    const RenderOptions& opts) const
{
    const Rect vis = view.VisibleCanvasRect();

    for (const auto& c : sheet.components)
    {
        if (!vis.Intersects(c->Bounds())) continue;
        DrawOneComponent(gc, *c, view, opts, false);
    }

    // 待放置的元件作为预览层
    if (opts.previewComponent != nullptr) DrawOneComponent(gc, *opts.previewComponent, view, opts, true);
}

void CanvasRenderer::DrawOneComponent(wxGraphicsContext* gc, const ComponentInstance& comp,
                                      const ViewInfo& view, const RenderOptions& opts, bool preview) const
{
    const bool hovered = (comp.id == opts.hoverComponentId);

    if (preview) gc->BeginLayer(0.5);

    // 图元：整体平移过去画，避免每帧复制形状。
    // hex 元件的符号里烘焙了一个占位文字「0」（见 core/Library.cpp），实时读数又画在同一位置，
    // 两者叠起来就是「灰 0 后面透着黑 1」，看着像重影。画实时值时跳过这个占位文字；
    // 放置预览（preview）没有实时值，仍然显示它，这样拖出来时不会是个空框。
    const bool hideHexPlaceholder =
        !preview && opts.sim != nullptr && comp.def != nullptr && comp.def->kind == "hex";

    gc->PushState();
    gc->Translate(comp.pos.x, comp.pos.y);
    for (const Shape& s : comp.xShapes)
    {
        if (hideHexPlaceholder && std::holds_alternative<TextShape>(s)) continue;
        DrawShape(gc, s);
    }
    gc->PopState();

    // 引脚
    const double pinRadius = 2.5;
    for (int i = 0; i < static_cast<int>(comp.pins.size()); ++i)
    {
        const Pin& pin = comp.pins[i];
        const Point pp(comp.pos.x + pin.pos.x, comp.pos.y + pin.pos.y);

        const bool hot = hovered && (i == opts.hoverPinIndex);
        gc->SetPen(wxPen(hot ? palette::kPinHot : palette::kPin, hot ? 2 : 1));
        gc->SetBrush(wxBrush(hot ? palette::kPinHot : palette::kPin));
        gc->DrawEllipse(pp.x - pinRadius, pp.y - pinRadius, pinRadius * 2, pinRadius * 2);

        if (opts.showPinNames)
        {
            gc->SetFont(MakeFont(7), palette::kTextDim);
            gc->DrawText(pin.identifier, pp.x + 4, pp.y - 10);
        }
    }

    // 指示灯：按仿真值点亮。灯罩是模板里唯一的那个圆，填上它就行。
    if (!preview && opts.sim != nullptr && comp.def != nullptr && comp.def->kind == "led")
    {
        const LogicSignal v = opts.sim->PinSignal(comp.id, 0);

        for (const Shape& s : comp.xShapes)
        {
            const CircleShape* lamp = std::get_if<CircleShape>(&s);
            if (lamp == nullptr) continue;

            const Point cc(comp.pos.x + lamp->center.x, comp.pos.y + lamp->center.y);
            const double r = std::max(1.0, static_cast<double>(lamp->radius) - 1.5);

            gc->SetPen(*wxTRANSPARENT_PEN);
            gc->SetBrush(wxBrush(LogicSignalColour(v)));
            gc->DrawEllipse(cc.x - r, cc.y - r, r * 2, r * 2);
            break;
        }
    }

    // 拨动开关：合上时给本体填一层淡绿
    if (!preview && opts.sim != nullptr && comp.def != nullptr && comp.def->kind == "switch" &&
        opts.sim->PinSignal(comp.id, 0) == LogicSignal::One)
    {
        for (const Shape& s : comp.xShapes)
        {
            const RectShape* body = std::get_if<RectShape>(&s);
            if (body == nullptr) continue;

            gc->SetPen(*wxTRANSPARENT_PEN);
            gc->SetBrush(wxBrush(wxColour(palette::kLogicOne.Red(), palette::kLogicOne.Green(),
                                          palette::kLogicOne.Blue(), 56)));
            gc->DrawRectangle(comp.pos.x + body->rect.x, comp.pos.y + body->rect.y, body->rect.width,
                              body->rect.height);
            break;
        }
    }

    // 探针 / 十六进制显示 / 七段数码管：按仿真值显示读数
    if (!preview && opts.sim != nullptr && comp.def != nullptr)
    {
        const wxString& kind = comp.def->kind;

        if (kind == "probe")
        {
            const LogicVector v = opts.sim->PinValue(comp.id, 0);
            const wxString text = v.ToDisplay();

            gc->SetFont(ui::Font(ui::fontsize::kBody, true), palette::kText);
            double tw = 0, th = 0;
            gc->GetTextExtent(text, &tw, &th);
            gc->DrawText(text, comp.pos.x + comp.boxSize.x + 6, comp.pos.y + (comp.boxSize.y - th) / 2.0);
        }
        else if (kind == "hex")
        {
            const LogicVector v = opts.sim->PinValue(comp.id, 0);
            const bool known = v.AllKnown();
            const wxString text = known ? wxString(HexDigitChar(static_cast<unsigned>(v.ToUnsigned())))
                                        : wxString("?");

            gc->SetFont(ui::Font(ui::fontsize::kDisplay, true), known ? palette::kText : palette::kLogicX);
            double tw = 0, th = 0;
            gc->GetTextExtent(text, &tw, &th);
            gc->DrawText(text, comp.pos.x + (comp.boxSize.x - tw) / 2.0,
                         comp.pos.y + (comp.boxSize.y - th) / 2.0);
        }
        else if (kind == "7seg")
        {
            const LogicVector v = opts.sim->PinValue(comp.id, 0);
            if (v.AllKnown() && v.Width() >= 4)
            {
                const unsigned digit = static_cast<unsigned>(v.ToUnsigned() & 0xF);
                const unsigned char mask = kSegMask[digit];

                struct Seg
                {
                    Point a, b;
                };
                const Seg segs[7] = {{Point(12, 18), Point(48, 18)}, {Point(50, 20), Point(50, 44)},
                                     {Point(50, 50), Point(50, 74)}, {Point(12, 80), Point(48, 80)},
                                     {Point(10, 50), Point(10, 74)}, {Point(10, 20), Point(10, 44)},
                                     {Point(12, 49), Point(48, 49)}};

                gc->SetPen(wxPen(palette::kLogicX, 3));
                for (int i = 0; i < 7; ++i)
                {
                    if ((mask & (1u << i)) == 0) continue;
                    gc->StrokeLine(comp.pos.x + segs[i].a.x, comp.pos.y + segs[i].a.y,
                                   comp.pos.x + segs[i].b.x, comp.pos.y + segs[i].b.y);
                }
            }
        }
    }

    // 选中 / 悬停外框
    if (comp.selected || hovered)
    {
        const Rect b = comp.Bounds().Inflate(2, 2);
        wxPen pen(comp.selected ? palette::kSelect : palette::kWireHover, comp.selected ? 2 : 1);
        pen.SetStyle(comp.selected ? wxPENSTYLE_SOLID : wxPENSTYLE_DOT);
        gc->SetPen(pen);
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        gc->DrawRectangle(b.x, b.y, b.width, b.height);
    }

    // 标签
    if (opts.showLabels && !comp.label.IsEmpty())
    {
        gc->SetFont(MakeFont(10), palette::kText);
        double tw = 0, th = 0;
        gc->GetTextExtent(comp.label, &tw, &th);
        gc->DrawText(comp.label, comp.pos.x + (comp.boxSize.x - tw) / 2.0, comp.pos.y - th - 2);
    }

    if (preview) gc->EndLayer();
}

// -----------------------------------------------------------------------------
//  注释图元
// -----------------------------------------------------------------------------
void CanvasRenderer::DrawAnnotations(wxGraphicsContext* gc, const CircuitSheet& sheet) const
{
    for (const Shape& s : sheet.annotations) DrawShape(gc, s);
}

// -----------------------------------------------------------------------------
//  叠加层：框选 / 框擦 / 橡皮筋 / 绘图预览
// -----------------------------------------------------------------------------
void CanvasRenderer::DrawOverlays(wxGraphicsContext* gc, const ViewInfo& view, const RenderOptions& opts) const
{
    gc->SetBrush(*wxTRANSPARENT_BRUSH);

    if (opts.selectionRect != nullptr && opts.selectionRect->width > 0 && opts.selectionRect->height > 0)
    {
        const Rect& r = *opts.selectionRect;
        wxPen pen(palette::kSelect, 1);
        pen.SetStyle(wxPENSTYLE_SHORT_DASH);
        gc->SetPen(pen);
        gc->SetBrush(wxBrush(wxColour(palette::kSelect.Red(), palette::kSelect.Green(), palette::kSelect.Blue(), 28)));
        gc->DrawRectangle(r.x, r.y, r.width, r.height);
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
    }

    if (opts.eraserRect != nullptr && opts.eraserRect->width > 0 && opts.eraserRect->height > 0)
    {
        const Rect& r = *opts.eraserRect;
        wxPen pen(palette::kLogicOne, 1);
        pen.SetStyle(wxPENSTYLE_SHORT_DASH);
        gc->SetPen(pen);
        gc->DrawRectangle(r.x, r.y, r.width, r.height);
    }

    if (opts.rubberBand != nullptr && opts.rubberBand->size() >= 2)
    {
        wxPen pen(palette::kWireSelect, 2);
        pen.SetStyle(wxPENSTYLE_SHORT_DASH);
        gc->SetPen(pen);

        wxGraphicsPath path = gc->CreatePath();
        path.MoveToPoint((*opts.rubberBand)[0].x, (*opts.rubberBand)[0].y);
        for (size_t i = 1; i < opts.rubberBand->size(); ++i)
            path.AddLineToPoint((*opts.rubberBand)[i].x, (*opts.rubberBand)[i].y);
        gc->StrokePath(path);
    }

    if (opts.previewShape != nullptr) DrawShape(gc, *opts.previewShape);
}

}  // namespace sf
