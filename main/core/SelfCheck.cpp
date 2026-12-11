#include "SelfCheck.h"

#include "Align.h"
#include "AppSettings.h"
#include "Circuit.h"
#include "Clipboard.h"
#include "Command.h"
#include "Library.h"
#include "Project.h"
#include "Shape.h"
#include "sim/SimEngine.h"
#include "sim/TruthTable.h"

#include <wx/string.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace sf
{

namespace
{

class Reporter
{
public:
    void Section(const wxString& title) { m_out << "\n[" << title << "]\n"; }

    void Check(bool ok, const wxString& what)
    {
        if (ok)
        {
            ++m_passed;
            m_out << "  PASS  " << what << "\n";
        }
        else
        {
            ++m_failed;
            m_out << "  FAIL  " << what << "\n";
        }
    }

    void Info(const wxString& text) { m_out << "        " << text << "\n"; }

    int Failed() const { return m_failed; }
    int Passed() const { return m_passed; }
    wxString Text() const { return m_out; }

private:
    wxString m_out;
    int m_passed = 0;
    int m_failed = 0;
};

}  // namespace

int RunCoreSelfCheck(wxString* report)
{
    Reporter r;

    // ---------------------------------------------------------------- 元件库
    r.Section("元件库");
    auto lib = Library::CreateBuiltin();
    r.Check(lib->Size() >= 38, wxString::Format("内置元件数量 = %zu（期望 >= 38）", lib->Size()));
    r.Check(lib->Find("nand") != nullptr, "能按 type 找到 nand");
    r.Check(lib->Find("不存在的元件") == nullptr, "查不到的 type 返回 nullptr");
    r.Check(!lib->Categories().empty(), wxString::Format("分类数 = %zu", lib->Categories().size()));
    r.Check(lib->Find("counter") != nullptr && lib->Find("dffe") != nullptr && lib->Find("register") != nullptr,
            "时序元件族齐全（counter / dffe / register）");
    r.Check(lib->Find("mux4") != nullptr && lib->Find("decoder") != nullptr &&
                lib->Find("comparator") != nullptr && lib->Find("addsub") != nullptr,
            "组合元件族齐全（mux4 / decoder / comparator / addsub）");
    r.Check(lib->Find("switch") != nullptr && lib->Find("probe") != nullptr && lib->Find("7seg") != nullptr &&
                lib->Find("hex") != nullptr,
            "显示与交互件齐全（switch / probe / 7seg / hex）");
    r.Check(lib->Find("button") != nullptr && lib->Find("buspin") != nullptr,
            "瞬时按钮与总线引脚齐全（button / buspin）");

    bool definitionsComplete = true;
    bool allTagged = true;
    for (const ComponentDef* d : lib->All())
    {
        const bool ok = d->size.x > 0 && d->size.y > 0 && !d->shapes.empty() &&
                        (!d->inputs.empty() || !d->outputs.empty() || !d->inouts.empty());
        definitionsComplete = definitionsComplete && ok;
        if (!ok) r.Info(wxString::Format("可疑元件：%s（size=%dx%d, shapes=%zu, in=%zu out=%zu）", d->type,
                                         d->size.x, d->size.y, d->shapes.size(), d->inputs.size(),
                                         d->outputs.size()));

        // 没有 gate / kind 的元件在仿真里会被判「未知标签」，输出悬空 —— 一次性堵死
        const bool tagged = d->IsGate() || !d->kind.IsEmpty();
        allTagged = allTagged && tagged;
        if (!tagged) r.Info(wxString::Format("未打标签：%s（仿真会判未知标签）", d->type));
    }
    r.Check(definitionsComplete, "逐个检查元件定义字段完备性（可疑项见上方 Info）");
    r.Check(allTagged, "每个元件都有 gate 或 kind 标签");

    // ---------------------------------------------------------------- 变换
    r.Section("图元与元件变换");
    {
        // 绕原点顺时针 90°：(1,0) -> (0,1)
        r.Check(RotatePoint90(Point(1, 0), 1) == Point(0, 1), "RotatePoint90 (1,0) -> (0,1)");
        r.Check(RotatePoint90(Point(1, 0), 4) == Point(1, 0), "RotatePoint90 四次回到原位");

        // 各种图元旋转 4 次应回到原状
        std::vector<Shape> samples{
            MakeLine(Point(0, 0), Point(10, 5)),
            MakeRect(Rect(0, 0, 20, 10)),
            MakeCircle(Point(5, 5), 5),
            MakeArc(Point(0, 0), 20, -90, 90),
            MakeBezier(Point(0, 0), Point(5, 5), Point(10, 5), Point(15, 0)),
            MakePoly({Point(0, 0), Point(10, 0), Point(10, 10)}, true),
        };
        bool allBack = true;
        for (Shape s : samples)
        {
            const Shape original = s;
            for (int i = 0; i < 4; ++i) RotateShape90(s, 1);
            if (ShapeToJson(s) != ShapeToJson(original)) allBack = false;
        }
        r.Check(allBack, "6 种图元旋转 4×90° 后回到原始（JSON 逐字段相等）");

        // 元件旋转后中心不动
        const ComponentDef* andDef = lib->Find("and");
        ComponentInstance inst;
        inst.pos = Point(100, 200);
        inst.Rebuild(*andDef);

        const Point center0 = inst.Center();
        inst.RotateCw();
        const Point center1 = inst.Center();
        r.Check(std::abs(center0.x - center1.x) <= 1 && std::abs(center0.y - center1.y) <= 1,
                wxString::Format("旋转后中心不动 (%d,%d) -> (%d,%d)", center0.x, center0.y, center1.x, center1.y));
        r.Check(inst.boxSize.x == andDef->size.y && inst.boxSize.y == andDef->size.x,
                wxString::Format("旋转 90° 后宽高互换 %dx%d", inst.boxSize.x, inst.boxSize.y));

        inst.RotateCw();
        inst.RotateCw();
        inst.RotateCw();
        const Point center4 = inst.Center();
        r.Check(std::abs(center0.x - center4.x) <= 1 && std::abs(center0.y - center4.y) <= 1,
                "转满一圈回到原位");

        // 镜像后中心不动
        inst.ToggleMirror();
        const Point centerM = inst.Center();
        r.Check(centerM == center4, "镜像后中心不动");
        inst.ToggleMirror();

        // 画布坐标 <-> 局部坐标 往返一致
        const Point probe(137, 233);
        const Point back = inst.CanvasToLocal(probe);
        r.Info(wxString::Format("CanvasToLocal(%d,%d) = (%d,%d)", probe.x, probe.y, back.x, back.y));
    }

    // ---------------------------------------------------------------- 图纸
    r.Section("图纸：放元件 + 连线 + 往返");
    auto project = Project::CreateNew(lib.get());
    CircuitSheet* sheet = project->Top();
    r.Check(sheet != nullptr, "新建工程自带一张 main 图纸");

    // 放 20 个元件：交替摆成两列，保证引脚能对上
    std::vector<ComponentInstance*> placed;
    const wxString kinds[] = {"input", "and", "or", "not", "xor", "nand", "buf", "and3", "mux2", "dff"};
    for (int i = 0; i < 20; ++i)
    {
        const ComponentDef* d = lib->Find(kinds[i % 10]);
        if (d == nullptr) continue;
        placed.push_back(sheet->AddComponent(*d, Point(80 + (i % 4) * 260, 80 + (i / 4) * 180)));
    }
    r.Check(placed.size() == 20, wxString::Format("放置元件 = %zu（期望 20）", placed.size()));

    // 连 30 根线：优先接真实引脚，接不上就悬空连（只验证几何）
    int attached = 0;
    for (int i = 0; i < 30; ++i)
    {
        ComponentInstance* a = placed[i % placed.size()];
        ComponentInstance* b = placed[(i + 5) % placed.size()];
        if (a->pins.empty() || b->pins.empty()) continue;

        WireEndpoint ea;
        ea.compId = a->id;
        ea.pinIndex = 0;
        ea.pos = a->PinPos(0);

        WireEndpoint eb;
        eb.compId = b->id;
        eb.pinIndex = static_cast<int>(b->pins.size()) - 1;
        eb.pos = b->PinPos(eb.pinIndex);

        sheet->AddWire(ea, eb);
        ++attached;
    }
    r.Check(attached == 30, wxString::Format("连接导线 = %d（期望 30）", attached));

    // 命中测试 & 吸附
    {
        ComponentInstance* c0 = placed[0];
        const Point body = c0->Center();
        const ComponentInstance* hit = sheet->HitComponent(body);
        r.Check(hit == c0, "在元件中心命中该元件");

        const Point pinPos = c0->PinPos(0);
        WireEndpoint snapped;
        r.Check(sheet->SnapToPin(Point(pinPos.x + 3, pinPos.y + 3), 10, snapped) && snapped.compId == c0->id,
                "端点吸附能找到最近引脚");

        const Point faraway(99999, 99999);
        r.Check(sheet->HitComponent(faraway) == nullptr, "空白处命中测试返回 nullptr");
    }

    // 网络推导
    {
        const std::vector<Net> nets = sheet->BuildNets();
        r.Check(!nets.empty(), wxString::Format("推导出网络数 = %zu", nets.size()));

        bool allNamed = true;
        for (const Net& n : nets)
            if (n.name.IsEmpty()) allNamed = false;
        r.Check(allNamed, "每个网络都有名字");
    }

    // JSON 往返：元件数 / 导线数 / 引脚坐标必须完全一致
    const Json snapshot = sheet->ToJson();
    const size_t compCountBefore = sheet->components.size();
    const size_t wireCountBefore = sheet->wires.size();

    // 记录往返前的引脚绝对坐标
    std::vector<Point> pinBefore;
    for (const auto& c : sheet->components)
        for (int i = 0; i < static_cast<int>(c->pins.size()); ++i) pinBefore.push_back(c->PinPos(i));

    sheet->FromJson(snapshot, lib.get());

    r.Check(sheet->components.size() == compCountBefore,
            wxString::Format("往返后元件数一致 %zu == %zu", sheet->components.size(), compCountBefore));
    r.Check(sheet->wires.size() == wireCountBefore,
            wxString::Format("往返后导线数一致 %zu == %zu", sheet->wires.size(), wireCountBefore));

    std::vector<Point> pinAfter;
    for (const auto& c : sheet->components)
        for (int i = 0; i < static_cast<int>(c->pins.size()); ++i) pinAfter.push_back(c->PinPos(i));

    bool pinsSame = pinBefore.size() == pinAfter.size();
    if (pinsSame)
        for (size_t i = 0; i < pinBefore.size(); ++i)
            if (!NearlyEqual(pinBefore[i], pinAfter[i], 0)) pinsSame = false;
    r.Check(pinsSame, wxString::Format("往返后全部引脚坐标一致（%zu 个引脚）", pinBefore.size()));

    r.Check(sheet->ToJson() == snapshot, "二次序列化结果与首次逐字节一致");

    // ---------------------------------------------------------------- 对齐 / 分布
    r.Section("对齐与分布");
    {
        // 算法在 core/Align.cpp，是纯函数，这里直接调，不需要画布。
        // 布局：5 个尺寸不同的元件，摆成参差的位置。
        auto alignProj = Project::CreateNew(lib.get());
        CircuitSheet* as = alignProj->Top();

        const wxString alignKinds[] = {"and", "not", "input", "led", "and3"};
        const Point alignPos[] = {Point(100, 100), Point(260, 40), Point(420, 220), Point(180, 320),
                                  Point(520, 160)};
        std::vector<ComponentInstance*> five;
        for (int i = 0; i < 5; ++i)
            if (const ComponentDef* d = lib->Find(alignKinds[i]))
                five.push_back(as->AddComponent(*d, alignPos[i]));
        r.Check(five.size() == 5, wxString::Format("对齐用例：放置 5 个元件（实际 %zu）", five.size()));

        const Rect box = UnionBounds(five);
        r.Check(!box.IsEmpty(), wxString::Format("并集包围盒 = %dx%d", box.GetWidth(), box.GetHeight()));

        // ---- 6 种对齐 ----
        struct AlignCase
        {
            AlignMode mode;
            const char* what;
        };
        const AlignCase cases[] = {
            {AlignMode::Left, "左对齐"},    {AlignMode::HCenter, "水平居中"}, {AlignMode::Right, "右对齐"},
            {AlignMode::Top, "上对齐"},     {AlignMode::VCenter, "垂直居中"}, {AlignMode::Bottom, "下对齐"},
        };

        for (const AlignCase& c : cases)
        {
            // 每种模式都从同一份初始布局重来，互不干扰
            auto p = Project::CreateNew(lib.get());
            CircuitSheet* s = p->Top();
            std::vector<ComponentInstance*> comps;
            for (int i = 0; i < 5; ++i)
                if (const ComponentDef* d = lib->Find(alignKinds[i]))
                    comps.push_back(s->AddComponent(*d, alignPos[i]));

            const Json before = s->ToJson();
            const std::vector<Point> deltas = ComputeAlignDeltas(comps, c.mode);
            ApplyDeltas(comps, deltas);

            const Rect b = UnionBounds(comps);
            bool ok = true;
            for (const ComponentInstance* comp : comps)
            {
                const Rect r2 = comp->Bounds();
                switch (c.mode)
                {
                case AlignMode::Left:    ok = ok && r2.GetLeft() == b.GetLeft(); break;
                case AlignMode::HCenter: ok = ok && (r2.GetLeft() + r2.GetWidth() / 2) == (b.GetLeft() + b.GetWidth() / 2); break;
                case AlignMode::Right:   ok = ok && r2.GetRight() == b.GetRight(); break;
                case AlignMode::Top:     ok = ok && r2.GetTop() == b.GetTop(); break;
                case AlignMode::VCenter: ok = ok && (r2.GetTop() + r2.GetHeight() / 2) == (b.GetTop() + b.GetHeight() / 2); break;
                case AlignMode::Bottom:  ok = ok && r2.GetBottom() == b.GetBottom(); break;
                }
            }
            r.Check(ok, wxString::Format("%s：5 个元件全部对齐到包围盒对应边", c.what));

            // 对齐只动一个轴，另一个轴必须原样
            bool otherAxisKept = true;
            for (int i = 0; i < 5; ++i)
            {
                const bool horizontal = (c.mode == AlignMode::Left || c.mode == AlignMode::HCenter ||
                                         c.mode == AlignMode::Right);
                if (horizontal && comps[i]->pos.y != alignPos[i].y) otherAxisKept = false;
                if (!horizontal && comps[i]->pos.x != alignPos[i].x) otherAxisKept = false;
            }
            r.Check(otherAxisKept, wxString::Format("%s：只动一个轴，另一轴坐标不变", c.what));
            (void)before;
        }

        // ---- 已经对齐时不再产生位移（对应「不留空撤销记录」）----
        {
            auto p = Project::CreateNew(lib.get());
            CircuitSheet* s = p->Top();
            std::vector<ComponentInstance*> comps;
            for (int i = 0; i < 5; ++i)
                if (const ComponentDef* d = lib->Find(alignKinds[i]))
                    comps.push_back(s->AddComponent(*d, Point(200, 100 + i * 120)));

            ApplyDeltas(comps, ComputeAlignDeltas(comps, AlignMode::Left));
            const std::vector<Point> again = ComputeAlignDeltas(comps, AlignMode::Left);
            r.Check(AllZero(again), "已左对齐后再算一次，位移全为 0（不会留下空事务）");
        }

        // ---- 少于 2 个元件：不动 ----
        {
            auto p = Project::CreateNew(lib.get());
            ComponentInstance* only = p->Top()->AddComponent(*lib->Find("and"), Point(300, 300));
            const std::vector<Point> d = ComputeAlignDeltas({only}, AlignMode::Left);
            r.Check(d.size() == 1 && AllZero(d), "只选中 1 个元件时对齐不产生位移");
        }

        // ---- 水平等距 ----
        {
            auto p = Project::CreateNew(lib.get());
            CircuitSheet* s = p->Top();
            const Point spread[] = {Point(100, 100), Point(140, 100), Point(600, 100), Point(260, 100),
                                    Point(900, 100)};
            std::vector<ComponentInstance*> comps;
            for (int i = 0; i < 5; ++i)
                comps.push_back(s->AddComponent(*lib->Find("and"), spread[i]));

            const int halfW = comps.front()->boxSize.x / 2;
            const std::vector<Point> deltas = ComputeDistributeDeltas(comps, DistributeMode::Horizontal);
            ApplyDeltas(comps, deltas);

            std::vector<int> centers;
            for (const ComponentInstance* c : comps) centers.push_back(c->Center().x);
            std::sort(centers.begin(), centers.end());

            int minGap = 0, maxGap = 0;
            for (size_t i = 1; i < centers.size(); ++i)
            {
                const int gap = centers[i] - centers[i - 1];
                if (i == 1)
                    minGap = maxGap = gap;
                else
                {
                    minGap = std::min(minGap, gap);
                    maxGap = std::max(maxGap, gap);
                }
            }
            r.Check(maxGap - minGap <= 1,
                    wxString::Format("水平等距：相邻中心间距一致（最小 %d / 最大 %d）", minGap, maxGap));

            r.Check(centers.front() == 100 + halfW && centers.back() == 900 + halfW,
                    "水平等距：最左最右两个元件保持不动");
        }

        // ---- 垂直等距 ----
        {
            auto p = Project::CreateNew(lib.get());
            CircuitSheet* s = p->Top();
            const Point spread[] = {Point(100, 100), Point(100, 130), Point(100, 700), Point(100, 260),
                                    Point(100, 1000)};
            std::vector<ComponentInstance*> comps;
            for (int i = 0; i < 5; ++i)
                comps.push_back(s->AddComponent(*lib->Find("and"), spread[i]));

            ApplyDeltas(comps, ComputeDistributeDeltas(comps, DistributeMode::Vertical));

            std::vector<int> centers;
            for (const ComponentInstance* c : comps) centers.push_back(c->Center().y);
            std::sort(centers.begin(), centers.end());

            bool even = true;
            const int gap0 = centers[1] - centers[0];
            for (size_t i = 2; i < centers.size(); ++i)
                if (std::abs((centers[i] - centers[i - 1]) - gap0) > 1) even = false;
            r.Check(even, "垂直等距：相邻中心间距一致");
        }

        // ---- 少于 3 个元件：不动 ----
        {
            auto p = Project::CreateNew(lib.get());
            CircuitSheet* s = p->Top();
            ComponentInstance* a1 = s->AddComponent(*lib->Find("and"), Point(100, 100));
            ComponentInstance* a2 = s->AddComponent(*lib->Find("and"), Point(500, 100));
            const std::vector<Point> d = ComputeDistributeDeltas({a1, a2}, DistributeMode::Horizontal);
            r.Check(d.size() == 2 && AllZero(d), "只选中 2 个元件时分布不产生位移");
        }
    }

    // ---------------------------------------------------------------- 标签编号
    r.Section("标签自动编号");
    {
        auto p = Project::CreateNew(lib.get());
        CircuitSheet* s = p->Top();

        // 连续放 3 个与门：应为 U1 / U2 / U3
        ComponentInstance* a1 = s->AddComponent(*lib->Find("and"), Point(100, 100));
        ComponentInstance* a2 = s->AddComponent(*lib->Find("and"), Point(100, 220));
        ComponentInstance* a3 = s->AddComponent(*lib->Find("and"), Point(100, 340));
        r.Check(a1->label == "U1" && a2->label == "U2" && a3->label == "U3",
                wxString::Format("连续放 3 个与门 → %s / %s / %s", a1->label, a2->label, a3->label));

        // 逻辑门共用 U 族（前缀相同就不允许重名），or 门接在 U3 后面
        ComponentInstance* o1 = s->AddComponent(*lib->Find("or"), Point(300, 100));
        r.Check(o1->label == "U4", wxString::Format("or 门与与门共用 U 族 → %s（期望 U4）", o1->label));

        // 端口用类型名前缀，单独一族，从 1 开始
        ComponentInstance* in1 = s->AddComponent(*lib->Find("input"), Point(500, 100));
        ComponentInstance* in2 = s->AddComponent(*lib->Find("input"), Point(500, 220));
        r.Check(in1->label == "input1" && in2->label == "input2",
                wxString::Format("输入端口编号 → %s / %s", in1->label, in2->label));

        // 删掉 U2 再放一个：取最大值 +1 = U5，不复用 2
        s->RemoveComponent(a2->id);
        ComponentInstance* a4 = s->AddComponent(*lib->Find("and"), Point(100, 460));
        r.Check(a4->label == "U5", wxString::Format("删掉 U2 后再放一个 → %s（期望 U5，跳号不复用）", a4->label));

        // 用户手改过的标签保留
        a3->label = "CLK";
        r.Check(s->IsDefaultLabel(a3->label, "U") == false, "手改标签 CLK 不被判定为默认样式");
        r.Check(s->NextLabel(*lib->Find("and")) == "U6",
                wxString::Format("手改的 CLK 不占号，下一个仍是 %s（期望 U6）",
                                 s->NextLabel(*lib->Find("and"))));

        // ---- 批量重编 ----
        const int changed = s->RenumberLabels();
        r.Check(changed > 0, wxString::Format("批量重编改动了 %d 个标签", changed));

        std::set<wxString> labels;
        bool clkKept = false;
        bool allDefault = true;
        for (const auto& c : s->components)
        {
            labels.insert(c->label);
            if (c->label == "CLK") clkKept = true;
            const wxString prefix = CircuitSheet::LabelPrefixFor(*c->def);
            if (!CircuitSheet::IsDefaultLabel(c->label, prefix) && c->label != "CLK") allDefault = false;
        }
        r.Check(labels.size() == s->components.size(), "重编后全图标签无重复");
        r.Check(clkKept, "重编保留手改过的 CLK");
        r.Check(allDefault, "重编后其余标签都是默认样式");

        // 重编后 U 族应被压成连续的 U1 / U2 / U3 / U4（跳号被收回）
        // 重编后 U 族应被压成连续的 U1 / U2 / U3（CLK 是手改的，不参与）
        std::vector<int> uIndexes;
        for (const auto& c : s->components)
        {
            int idx = 0;
            if (CircuitSheet::IsDefaultLabel(c->label, "U", &idx)) uIndexes.push_back(idx);
        }
        std::sort(uIndexes.begin(), uIndexes.end());
        wxString dump;
        for (const auto& c : s->components) dump << c->label << " ";
        r.Info("重编后标签：" + dump);
        r.Check(uIndexes.size() == 3 && uIndexes[0] == 1 && uIndexes[1] == 2 && uIndexes[2] == 3,
                wxString::Format("重编后 U 族被压成 U1..U3（实际 %zu 个 U 标签）", uIndexes.size()));

        // 再重编一次应该零改动（幂等）
        r.Check(s->RenumberLabels() == 0, "已是最小编号时再次重编零改动");

        // ---- 粘贴时重编标签 ----
        {
            auto cp = Project::CreateNew(lib.get());
            CircuitSheet* cs = cp->Top();
            ComponentInstance* src1 = cs->AddComponent(*lib->Find("and"), Point(100, 100));
            ComponentInstance* src2 = cs->AddComponent(*lib->Find("and"), Point(100, 220));
            src1->selected = true;
            src2->selected = true;

            const Json fragment = Clipboard::Serialize(*cs);
            const Clipboard::PasteResult pr =
                Clipboard::Paste(*cs, fragment, lib.get(), Point(grid::kFine, grid::kFine));

            std::set<wxString> pastedLabels;
            wxString pasteDump;
            for (int cid : pr.compIds)
                if (const ComponentInstance* c = cs->FindComponent(cid))
                {
                    pastedLabels.insert(c->label);
                    pasteDump << c->label << " ";
                }
            r.Info("粘贴出的标签：" + pasteDump);

            r.Check(pastedLabels.size() == 2, wxString::Format("粘贴 2 个元件，标签各不相同（%zu 个不同）",
                                                               pastedLabels.size()));
            // 原件已占 U1 / U2，粘贴件应接在后面（U3 / U4）
            r.Check(pastedLabels.count("U1") == 0 && pastedLabels.count("U2") == 0,
                    "粘贴出的标签不与原件的 U1 / U2 重名");

            // 手改过的标签在粘贴时保留
            src1->label = "CLK";
            const Json fragment2 = Clipboard::Serialize(*cs);
            const Clipboard::PasteResult pr2 =
                Clipboard::Paste(*cs, fragment2, lib.get(), Point(grid::kFine * 2, grid::kFine * 2));
            bool clkCopied = false;
            for (int cid : pr2.compIds)
                if (const ComponentInstance* c = cs->FindComponent(cid))
                    if (c->label == "CLK") clkCopied = true;
            r.Check(clkCopied, "粘贴时保留手改过的标签 CLK");
        }
    }

    // ---------------------------------------------------------------- 网格档位
    r.Section("网格档位与吸附");
    {
        // 三档吸附：落点必须是档位的整数倍
        const int steps[] = {5, 10, 20};
        for (int step : steps)
        {
            bool allOnGrid = true;
            for (int v = 0; v < 200; v += 7)
            {
                const int snapped = SnapValue(v, step);
                if (snapped % step != 0) allOnGrid = false;
            }
            r.Check(allOnGrid, wxString::Format("%dpx 档：SnapValue 结果都是 %d 的倍数", step, step));
        }

        // 档位越大，吸附越粗：同一个点在不同档位下落点不同
        const Point probe(17, 33);
        r.Check(SnapPoint(probe, 5) == Point(15, 35), "5px 档：17,33 → 15,35");
        r.Check(SnapPoint(probe, 10) == Point(20, 30), "10px 档：17,33 → 20,30");
        r.Check(SnapPoint(probe, 20) == Point(20, 40), "20px 档：17,33 → 20,40");

        // step <= 0 表示不吸附，原值返回
        r.Check(SnapPoint(probe, 0) == probe, "档位 0 表示不吸附，原值返回");

        // 非法档位被钳到最近的合法档
        r.Check(grid::ClampGridStep(7) == 5, "非法档位 7 钳到 5");
        r.Check(grid::ClampGridStep(14) == 10 || grid::ClampGridStep(14) == 20,
                wxString::Format("非法档位 14 钳到最近合法档（实际 %d）", grid::ClampGridStep(14)));
        r.Check(grid::ClampGridStep(100) == 20, "非法档位 100 钳到 20");
        r.Check(grid::ClampGridStep(-3) == 5, "负档位钳到 5");
        r.Check(grid::ClampGridStep(grid::kFine) == grid::kDefaultStep, "默认档位保持不变");

        // 档位只影响落点，不影响元件自身的引脚间距（连线吸附半径是绝对值）
        r.Check(grid::kStepCount == 3, wxString::Format("档位数量 = %d（5 / 10 / 20）", grid::kStepCount));
    }

    // ---------------------------------------------------------------- 偏好设置
    r.Section("偏好设置");
    {
        // 默认值必须与既有行为一致（10px、吸附开、网格显示开）
        const AppSettings defaults;
        r.Check(defaults.gridStep == grid::kDefaultStep, wxString::Format("默认网格档 = %d", defaults.gridStep));
        r.Check(defaults.snapEnabled, "默认吸附开启");
        r.Check(defaults.showGrid, "默认显示网格");
        r.Check(defaults.autoSaveSeconds > 0,
                wxString::Format("默认自动保存间隔 = %d 秒", defaults.autoSaveSeconds));

        // 脏值必须被钳住（配置文件可能被手工改过）
        AppSettings dirty;
        dirty.gridStep = 37;
        dirty.autoSaveSeconds = -99;
        dirty.Sanitize();
        r.Check(dirty.gridStep == 20, wxString::Format("脏网格档 37 钳到 %d", dirty.gridStep));
        r.Check(dirty.autoSaveSeconds == AppSettings::kAutoSaveMin,
                wxString::Format("负间隔钳到 %d", dirty.autoSaveSeconds));

        AppSettings tooBig;
        tooBig.autoSaveSeconds = 99999;
        tooBig.Sanitize();
        r.Check(tooBig.autoSaveSeconds == AppSettings::kAutoSaveMax,
                wxString::Format("超大间隔钳到 %d", tooBig.autoSaveSeconds));

        // 比较运算（「取消」时用来判断有没有真的改过）
        AppSettings a, b;
        r.Check(a == b, "两份默认设置相等");
        b.gridStep = 20;
        r.Check(a != b, "改了网格档后两份设置不相等");

        // 摘要文字不能崩、要包含关键数字
        const wxString desc = a.Describe();
        r.Check(desc.Contains("10px") && desc.Contains("吸附开"), "摘要包含网格档与吸附状态");
    }

    // ---------------------------------------------------------------- 批量改位宽
    r.Section("批量改位宽");
    {
        auto p = Project::CreateNew(lib.get());
        CircuitSheet* s = p->Top();

        ComponentInstance* a1 = s->AddComponent(*lib->Find("and"), Point(100, 100));
        ComponentInstance* a2 = s->AddComponent(*lib->Find("and"), Point(100, 220));
        ComponentInstance* a3 = s->AddComponent(*lib->Find("and"), Point(100, 340));
        std::vector<ComponentInstance*> three = {a1, a2, a3};

        r.Check(a1->width == 1, "初始位宽 = 1");
        r.Check(CircuitSheet::ApplyPropertyTo(three, "width", "4") == 3, "批量改位宽改动 3 个");
        r.Check(a1->width == 4 && a2->width == 4 && a3->width == 4, "三个元件位宽都变成 4");

        const int pinWidth = a1->pins.empty() ? -1 : a1->pins.front().width;
        r.Check(pinWidth == 4, wxString::Format("引脚位宽跟着变成 4（实际 %d）", pinWidth));

        r.Check(CircuitSheet::ApplyPropertyTo(three, "width", "4") == 0, "已全部是 4 位时再次设置，零改动");

        CircuitSheet::ApplyPropertyTo(three, "width", "999");
        r.Check(a1->width == kMaxBusWidth, wxString::Format("超范围钳到 %d", kMaxBusWidth));
        CircuitSheet::ApplyPropertyTo(three, "width", "-5");
        r.Check(a1->width == 1, "负位宽钳到 1");

        r.Check(CircuitSheet::ApplyPropertyTo(three, "width", "abc") == 0, "非数字位宽不产生改动");
        r.Check(CircuitSheet::ApplyPropertyTo({}, "width", "4") == 0, "空集合零改动");

        // 标签不支持批量设置（必须唯一）
        r.Check(CircuitSheet::ApplyPropertyTo(three, "label", "GATE") == 0, "批量改标签被拒绝（标签必须唯一）");
        r.Check(a1->label == "U1", wxString::Format("拒绝后标签保持原样（%s）", a1->label));
    }

    // ---------------------------------------------------------------- 撤销
    r.Section("撤销栈");
    {
        UndoStack stack;
        const Json before = sheet->ToJson();
        const int id = sheet->AddComponent(*lib->Find("and"), Point(500, 500))->id;
        stack.Push(std::make_unique<SnapshotCommand>(*sheet, "放置元件", before, sheet->ToJson(), lib.get()));

        r.Check(stack.CanUndo(*sheet), "入栈后 CanUndo 为真");
        r.Check(stack.UndoName() == "放置元件", "撤销名正确");

        stack.Undo(*sheet);
        r.Check(sheet->FindComponent(id) == nullptr, "撤销后新增元件消失");

        stack.Redo(*sheet);
        r.Check(sheet->FindComponent(id) != nullptr, "重做后元件回来");
    }

    // ---------------------------------------------------------------- 工程
    r.Section("工程序列化");
    {
        Json pj = project->ToJson();
        auto restored = std::make_unique<Project>();
        wxString err;
        const bool ok = restored->FromJson(pj, lib.get(), &err);
        r.Check(ok, "工程 JSON 往返成功" + (ok ? wxString() : "：" + err));
        r.Check(restored->sheets.size() == project->sheets.size(), "图纸数量一致");
        r.Check(restored->topSheetName == project->topSheetName, "顶层图纸名一致");
    }

    // ---------------------------------------------------------------- 仿真
    r.Section("仿真：组合层");
    {
        // 另开一张干净图纸（main 图纸里已经塞了 20 个元件）
        auto simProj = Project::CreateNew(lib.get());
        CircuitSheet* ss = simProj->Top();

        ComponentInstance* pinA = ss->AddComponent(*lib->Find("input"), Point(80, 100));
        ComponentInstance* pinB = ss->AddComponent(*lib->Find("input"), Point(80, 300));
        ComponentInstance* gate = ss->AddComponent(*lib->Find("and"), Point(400, 180));
        ComponentInstance* pinY = ss->AddComponent(*lib->Find("output"), Point(700, 190));

        // 引脚下标约定：pins 的顺序是 inputs…outputs…inouts，所以
        //   input 端口 → 0 = Y（驱动）
        //   and 门     → 0 = A、1 = B、2 = Y
        //   output 端口→ 0 = A（只读）
        const auto connect = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            ss->AddWire(ea, eb);
        };

        connect(pinA, 0, gate, 0);
        connect(pinB, 0, gate, 1);
        connect(gate, 2, pinY, 0);

        sim::SimEngine eng;
        eng.Attach(ss);
        eng.Evaluate();

        r.Check(eng.ComponentCount() == 4,
                wxString::Format("仿真建图：元件 %zu（期望 4）", eng.ComponentCount()));
        r.Check(eng.NetCount() == 3, wxString::Format("仿真建图：网络 %zu（期望 3）", eng.NetCount()));
        r.Check(!eng.HasCombinationalLoop(), "这几条线里没有组合环");

        eng.SetForced(pinA->id, LogicVector(1, LogicSignal::Zero));
        eng.SetForced(pinB->id, LogicVector(1, LogicSignal::Zero));
        r.Check(eng.PinSignal(pinY->id, 0) == LogicSignal::Zero, "与门 0 · 0 → 0");

        eng.SetForced(pinA->id, LogicVector(1, LogicSignal::One));
        r.Check(eng.PinSignal(pinY->id, 0) == LogicSignal::Zero, "与门 1 · 0 → 0");

        eng.SetForced(pinB->id, LogicVector(1, LogicSignal::One));
        r.Check(eng.PinSignal(pinY->id, 0) == LogicSignal::One, "与门 1 · 1 → 1");

        // 四值支配律：0 能压住 X
        eng.SetForced(pinA->id, LogicVector(1, LogicSignal::Zero));
        eng.SetForced(pinB->id, LogicVector(1, LogicSignal::X));
        r.Check(eng.PinSignal(pinY->id, 0) == LogicSignal::Zero, "与门 0 · X → 0（0 支配）");

        eng.SetForced(pinA->id, LogicVector(1, LogicSignal::One));
        r.Check(eng.PinSignal(pinY->id, 0) == LogicSignal::X, "与门 1 · X → X");

        // 点击翻转：0 → 1 → 0
        eng.ClearForced(pinA->id);
        eng.ClearForced(pinB->id);
        const LogicSignal t0 = eng.PinSignal(pinA->id, 0);
        eng.TogglePin(pinA->id);
        const LogicSignal t1 = eng.PinSignal(pinA->id, 0);
        eng.TogglePin(pinA->id);
        const LogicSignal t2 = eng.PinSignal(pinA->id, 0);
        r.Check(t0 == LogicSignal::Zero && t1 == LogicSignal::One && t2 == LogicSignal::Zero,
                "输入端口点击翻转 0 → 1 → 0");
        r.Check(!eng.IsToggleable(gate->id), "与门不是可翻转元件");

        // 编辑后重建：加一个 const1
        ComponentInstance* c1 = ss->AddComponent(*lib->Find("const1"), Point(80, 480));
        eng.MarkDirty();
        eng.Evaluate();
        r.Check(eng.ComponentCount() == 5, "加元件后重建求值图，元件数变 5");
        r.Check(eng.PinSignal(c1->id, 0) == LogicSignal::Z, "没接线的元件引脚悬空（Z），不驱动");

        // 把它接到一个输出端口上，再验一次
        ComponentInstance* pinC = ss->AddComponent(*lib->Find("output"), Point(700, 490));
        connect(c1, 0, pinC, 0);
        eng.MarkDirty();
        eng.Evaluate();
        r.Check(eng.ComponentCount() == 6, "再重建，元件数变 6");
        r.Check(eng.PinSignal(pinC->id, 0) == LogicSignal::One, "const1 接上线后驱动高电平");

        // 复位：清掉全部强制电平与 tick 计数
        eng.SetForced(pinA->id, LogicVector(1, LogicSignal::One));
        eng.Reset();
        r.Check(!eng.ForcedValue(pinA->id, nullptr), "复位后强制电平被清空");
        r.Check(eng.TickCount() == 0, "复位后 tick 归零");
    }

    // ---------------------------------------------------------- 组合环 / 冲突
    r.Section("仿真：组合环与驱动冲突");
    {
        auto loopProj = Project::CreateNew(lib.get());
        CircuitSheet* ls = loopProj->Top();

        ComponentInstance* n1 = ls->AddComponent(*lib->Find("not"), Point(100, 100));
        ComponentInstance* n2 = ls->AddComponent(*lib->Find("not"), Point(500, 100));

        // not 的引脚：0 = A（读），1 = Y（驱动）
        const auto link = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            ls->AddWire(ea, eb);
        };
        link(n1, 1, n2, 0);
        link(n2, 1, n1, 0);

        sim::SimEngine loopEng;
        loopEng.Attach(ls);
        loopEng.Evaluate();
        r.Check(loopEng.HasCombinationalLoop(),
                wxString::Format("两个非门互接 → 检出 %d 处组合环", loopEng.LoopCount()));
        r.Check(loopEng.PinSignal(n1->id, 1) == LogicSignal::X, "环上的网络是 X，而不是某个假值");

        // 多驱动冲突：两个输入端口驱动同一个网络
        auto cProj = Project::CreateNew(lib.get());
        CircuitSheet* cs = cProj->Top();

        ComponentInstance* d1 = cs->AddComponent(*lib->Find("input"), Point(80, 100));
        ComponentInstance* d2 = cs->AddComponent(*lib->Find("input"), Point(80, 300));
        ComponentInstance* ob = cs->AddComponent(*lib->Find("output"), Point(600, 200));

        WireEndpoint w1;
        w1.compId = ob->id;
        w1.pinIndex = 0;
        w1.pos = ob->PinPos(0);

        WireEndpoint w2;
        w2.compId = d1->id;
        w2.pinIndex = 0;
        w2.pos = d1->PinPos(0);

        WireEndpoint w3;
        w3.compId = d2->id;
        w3.pinIndex = 0;
        w3.pos = d2->PinPos(0);

        cs->AddWire(w1, w2);
        cs->AddWire(w1, w3);  // 与上一根共用 ob 的引脚 → 三个引脚同属一个网络

        sim::SimEngine cEng;
        cEng.Attach(cs);
        cEng.SetForced(d1->id, LogicVector(1, LogicSignal::One));
        cEng.SetForced(d2->id, LogicVector(1, LogicSignal::Zero));
        r.Check(cEng.PinSignal(ob->id, 0) == LogicSignal::X, "两个驱动源电平冲突 → X");
        r.Check(cEng.LastConflictCount() >= 1,
                wxString::Format("冲突网络数 = %d", cEng.LastConflictCount()));
    }

    // ---------------------------------------------------------------- S2 时序
    r.Section("仿真：S2 时序（上升沿 / 移位 / 计数）");
    {
        auto seqProj = Project::CreateNew(lib.get());
        CircuitSheet* sq = seqProj->Top();

        const auto link = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            sq->AddWire(ea, eb);
        };

        ComponentInstance* data = sq->AddComponent(*lib->Find("input"), Point(40, 80));
        ComponentInstance* clk = sq->AddComponent(*lib->Find("clock"), Point(40, 260));
        ComponentInstance* ff1 = sq->AddComponent(*lib->Find("dff"), Point(260, 80));
        ComponentInstance* ff2 = sq->AddComponent(*lib->Find("dff"), Point(520, 80));
        ComponentInstance* out = sq->AddComponent(*lib->Find("output"), Point(780, 90));

        // dff 引脚：0 = D、1 = CLK、2 = Q、3 = QN
        link(data, 0, ff1, 0);
        link(clk, 0, ff1, 1);
        link(ff1, 2, ff2, 0);
        link(clk, 0, ff2, 1);
        link(ff2, 2, out, 0);

        sim::SimEngine eng;
        eng.Attach(sq);
        eng.Evaluate();

        r.Check(eng.LoopCount() == 0, "时钟 / 触发器链路没有组合环（时序元件是打断点）");
        r.Check(eng.PinSignal(ff1->id, 2) == LogicSignal::Zero, "上电初始 Q = 0");
        r.Check(eng.PinSignal(ff2->id, 2) == LogicSignal::Zero, "上电初始第二级 Q = 0");

        // 输入 1，走两拍：数据一级一级右移
        eng.SetForced(data->id, LogicVector(1, LogicSignal::One));
        eng.Tick();
        r.Check(eng.PinSignal(ff1->id, 2) == LogicSignal::One, "第 1 拍 ff1.Q = 1");
        r.Check(eng.PinSignal(ff2->id, 2) == LogicSignal::Zero,
                "第 1 拍 ff2.Q 仍是 0（同一拍统一采样，没有串两级）");
        eng.Tick();
        r.Check(eng.PinSignal(ff2->id, 2) == LogicSignal::One, "第 2 拍 ff2.Q = 1（2 位移位寄存器）");

        // 输入 0，再走两拍
        eng.SetForced(data->id, LogicVector(1, LogicSignal::Zero));
        eng.Tick();
        r.Check(eng.PinSignal(ff1->id, 2) == LogicSignal::Zero, "第 3 拍 ff1.Q 回到 0");
        r.Check(eng.PinSignal(ff2->id, 2) == LogicSignal::One, "第 3 拍 ff2.Q 仍是 1");
        eng.Tick();
        r.Check(eng.PinSignal(ff2->id, 2) == LogicSignal::Zero, "第 4 拍 ff2.Q 回到 0");
        r.Check(eng.TickCount() == 4, wxString::Format("tick 计数 = %d（期望 4）", eng.TickCount()));

        // 时序状态绝不写回图纸数据：tick 前后 ToJson 完全一致
        const Json beforeTick = sq->ToJson();
        eng.Tick();
        const Json afterTick = sq->ToJson();
        r.Check(beforeTick == afterTick, "tick 不修改图纸数据（ToJson 前后一致）");

        // 复位：强制电平 + 时序状态 + tick 全部归零
        eng.Reset();
        r.Check(eng.TickCount() == 0, "复位后 tick 归零");
        r.Check(eng.PinSignal(ff1->id, 2) == LogicSignal::Zero &&
                    eng.PinSignal(ff2->id, 2) == LogicSignal::Zero,
                "复位后两级 Q 全部清零");
    }

    // ---------------------------------------------------------------- 计数器 / 带使能
    {
        auto cntProj = Project::CreateNew(lib.get());
        CircuitSheet* cs2 = cntProj->Top();

        const auto link = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            cs2->AddWire(ea, eb);
        };

        ComponentInstance* clk = cs2->AddComponent(*lib->Find("clock"), Point(40, 160));
        ComponentInstance* pinRst = cs2->AddComponent(*lib->Find("input"), Point(40, 320));
        ComponentInstance* pinEn = cs2->AddComponent(*lib->Find("input"), Point(40, 440));
        ComponentInstance* cnt = cs2->AddComponent(*lib->Find("counter"), Point(300, 140));
        cnt->width = 4;
        cnt->Rebuild(*lib->Find("counter"));

        ComponentInstance* dataIn = cs2->AddComponent(*lib->Find("input"), Point(40, 560));
        ComponentInstance* dffEn = cs2->AddComponent(*lib->Find("input"), Point(40, 660));
        ComponentInstance* dfe = cs2->AddComponent(*lib->Find("dffe"), Point(620, 140));

        // 未接线的输出引脚读不到驱动值（ReadPin 语义是「网络上的值」），
        // 所以计数器 / 触发器的 Q、QN 都接到 output 端口上再读。
        ComponentInstance* cntOut = cs2->AddComponent(*lib->Find("output"), Point(620, 300));
        cntOut->width = 4;
        cntOut->Rebuild(*lib->Find("output"));
        ComponentInstance* dfeOut = cs2->AddComponent(*lib->Find("output"), Point(880, 140));
        ComponentInstance* dfeQnOut = cs2->AddComponent(*lib->Find("output"), Point(880, 240));

        // counter 引脚：0 = CLK、1 = RST、2 = EN、3 = Q
        link(clk, 0, cnt, 0);
        link(pinRst, 0, cnt, 1);
        link(pinEn, 0, cnt, 2);
        link(cnt, 3, cntOut, 0);

        // dffe 引脚：0 = D、1 = CLK、2 = EN、3 = Q、4 = QN
        link(dataIn, 0, dfe, 0);
        link(clk, 0, dfe, 1);
        link(dffEn, 0, dfe, 2);
        link(dfe, 3, dfeOut, 0);
        link(dfe, 4, dfeQnOut, 0);

        sim::SimEngine cEng;
        cEng.Attach(cs2);
        cEng.SetForced(pinRst->id, LogicVector(1, LogicSignal::Zero));
        cEng.SetForced(pinEn->id, LogicVector(1, LogicSignal::One));
        cEng.SetForced(dataIn->id, LogicVector(1, LogicSignal::One));
        cEng.SetForced(dffEn->id, LogicVector(1, LogicSignal::Zero));

        r.Check(cEng.PinValue(cntOut->id, 0).ToUnsigned() == 0, "计数器上电为 0");

        cEng.Tick();
        r.Check(cEng.PinValue(cntOut->id, 0).ToUnsigned() == 1, "第 1 拍计数器 = 1");
        cEng.Tick();
        cEng.Tick();
        r.Check(cEng.PinValue(cntOut->id, 0).ToUnsigned() == 3, "第 3 拍计数器 = 3");

        // 使能关：一拍之内保持
        cEng.SetForced(dffEn->id, LogicVector(1, LogicSignal::Zero));
        cEng.Tick();
        r.Check(cEng.PinValue(dfeOut->id, 0).ToUnsigned() == 0, "DFFE 使能为 0 时不锁存（保持 0）");

        // 使能开：上升沿锁存 1
        cEng.SetForced(dffEn->id, LogicVector(1, LogicSignal::One));
        cEng.Tick();
        r.Check(cEng.PinValue(dfeOut->id, 0).ToUnsigned() == 1, "DFFE 使能为 1 时锁存 D = 1");
        r.Check(cEng.PinValue(dfeQnOut->id, 0).ToUnsigned() == 0, "QN 是 Q 的反相");

        // 同步复位：RST = 1 的上升沿把计数器清零
        cEng.SetForced(pinRst->id, LogicVector(1, LogicSignal::One));
        cEng.Tick();
        r.Check(cEng.PinValue(cntOut->id, 0).ToUnsigned() == 0, "RST = 1 时计数器清零");
        r.Check(cEng.PinValue(dfeOut->id, 0).ToUnsigned() == 1, "复位计数器不影响触发器");

        // 计数满 / 溢出：4 位计数 16 拍回到 0
        cEng.SetForced(pinRst->id, LogicVector(1, LogicSignal::Zero));
        for (int i = 0; i < 16; ++i) cEng.Tick();
        r.Check(cEng.PinValue(cntOut->id, 0).ToUnsigned() == 0, "4 位计数器 16 拍溢出回到 0");
    }

    // ---------------------------------------------------------------- 开关 / 寄存器
    r.Section("仿真：拨动开关与寄存器");
    {
        auto swProj = Project::CreateNew(lib.get());
        CircuitSheet* ws = swProj->Top();

        const auto link = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            ws->AddWire(ea, eb);
        };

        ComponentInstance* sw = ws->AddComponent(*lib->Find("switch"), Point(80, 100));
        ComponentInstance* swOut = ws->AddComponent(*lib->Find("output"), Point(440, 110));
        link(sw, 0, swOut, 0);

        sim::SimEngine sEng;
        sEng.Attach(ws);
        sEng.Evaluate();
        r.Check(sEng.PinSignal(swOut->id, 0) == LogicSignal::Zero, "开关上电为 0");
        r.Check(sEng.IsToggleable(sw->id), "开关可以像输入端口一样被点击");

        sEng.TogglePin(sw->id);
        r.Check(sEng.PinSignal(swOut->id, 0) == LogicSignal::One, "点击后开关保持高电平");
        sEng.Tick();
        r.Check(sEng.PinSignal(swOut->id, 0) == LogicSignal::One, "走一拍后开关状态保持（不是瞬时按钮）");
        sEng.Reset();
        r.Check(sEng.PinSignal(swOut->id, 0) == LogicSignal::Zero, "复位后开关回到 0");
    }

    {
        auto regProj = Project::CreateNew(lib.get());
        CircuitSheet* rs = regProj->Top();

        const auto link = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            rs->AddWire(ea, eb);
        };

        ComponentInstance* clk = rs->AddComponent(*lib->Find("clock"), Point(40, 120));
        ComponentInstance* dIn = rs->AddComponent(*lib->Find("input"), Point(40, 300));
        ComponentInstance* rIn = rs->AddComponent(*lib->Find("input"), Point(40, 420));
        ComponentInstance* reg = rs->AddComponent(*lib->Find("register"), Point(320, 120));
        ComponentInstance* qOut = rs->AddComponent(*lib->Find("output"), Point(640, 130));

        // register 引脚：0 = D、1 = CLK、2 = RST、3 = Q
        link(dIn, 0, reg, 0);
        link(clk, 0, reg, 1);
        link(rIn, 0, reg, 2);
        link(reg, 3, qOut, 0);

        sim::SimEngine regEng;
        regEng.Attach(rs);
        regEng.SetForced(rIn->id, LogicVector(1, LogicSignal::Zero));
        regEng.SetForced(dIn->id, LogicVector(1, LogicSignal::One));

        regEng.Tick();
        r.Check(regEng.PinSignal(qOut->id, 0) == LogicSignal::One, "寄存器：D = 1 的上升沿锁存 1");

        regEng.SetForced(dIn->id, LogicVector(1, LogicSignal::Zero));
        regEng.Tick();
        r.Check(regEng.PinSignal(qOut->id, 0) == LogicSignal::Zero, "寄存器：D = 0 的上升沿锁存 0");

        regEng.SetForced(dIn->id, LogicVector(1, LogicSignal::One));
        regEng.Tick();
        r.Check(regEng.PinSignal(qOut->id, 0) == LogicSignal::One, "寄存器：重新锁存 1");

        regEng.SetForced(rIn->id, LogicVector(1, LogicSignal::One));
        regEng.Tick();
        r.Check(regEng.PinSignal(qOut->id, 0) == LogicSignal::Zero, "寄存器：RST = 1 的时钟沿同步清零");
    }

    // ---------------------------------------------------------------- 组合件
    r.Section("仿真：组合件（四选一 / 译码 / 比较 / 加减）");
    {
        const auto evalPins = [](ComponentInstance& inst, const std::vector<LogicVector>& inVals,
                                 std::vector<LogicVector>* outVals) -> sim::CompEval
        {
            const sim::CompEval e = sim::MakeCompEval(inst);
            outVals->assign(inst.pins.size(), LogicVector(1));
            for (size_t i = 0; i < inst.pins.size(); ++i)
                (*outVals)[i] = LogicVector(inst.pins[i].width);
            sim::EvalComponent(inst, e, inVals, *outVals, nullptr);
            return e;
        };

        // 四选一：S1S0 = 01 选 A1
        {
            ComponentInstance mux;
            mux.width = 4;
            mux.Rebuild(*lib->Find("mux4"));

            std::vector<LogicVector> in(mux.pins.size(), LogicVector(1, LogicSignal::Zero));
            in[0] = LogicVector::FromInt(1, 4);
            in[1] = LogicVector::FromInt(2, 4);
            in[2] = LogicVector::FromInt(3, 4);
            in[3] = LogicVector::FromInt(4, 4);
            in[4] = LogicVector(1, LogicSignal::One);
            in[5] = LogicVector(1, LogicSignal::Zero);

            std::vector<LogicVector> out;
            const sim::CompEval e = evalPins(mux, in, &out);
            r.Check(out[e.driverPins[0]].ToUnsigned() == 2, "MUX4：S1S0 = 01 选中 A1 = 2");

            in[4] = LogicVector(1, LogicSignal::X);
            evalPins(mux, in, &out);
            r.Check(out[e.driverPins[0]].Bit(0) == LogicSignal::X,
                    "MUX4：选择端不定且四路不同 → X");
        }

        // 2→4 译码器
        {
            ComponentInstance dec;
            dec.Rebuild(*lib->Find("decoder"));

            std::vector<LogicVector> in(dec.pins.size(), LogicVector(1, LogicSignal::Zero));
            in[2] = LogicVector(1, LogicSignal::One);  // EN = 1
            std::vector<LogicVector> out;
            const sim::CompEval e = evalPins(dec, in, &out);

            r.Check(out[3].Bit(0) == LogicSignal::One, "译码器：A1A0 = 00 → Y0 = 1");
            r.Check(out[4].Bit(0) == LogicSignal::Zero, "译码器：Y1 = 0");

            in[0] = LogicVector(1, LogicSignal::One);  // A0 = 1
            evalPins(dec, in, &out);
            r.Check(out[4].Bit(0) == LogicSignal::One && out[3].Bit(0) == LogicSignal::Zero,
                    "译码器：A1A0 = 01 → Y1 = 1");

            in[2] = LogicVector(1, LogicSignal::Zero);
            evalPins(dec, in, &out);
            r.Check(out[3].Bit(0) == LogicSignal::Zero && out[4].Bit(0) == LogicSignal::Zero,
                    "译码器：EN = 0 全部输出 0");
        }

        // 比较器
        {
            ComponentInstance cmp;
            cmp.width = 4;
            cmp.Rebuild(*lib->Find("comparator"));

            std::vector<LogicVector> in(cmp.pins.size(), LogicVector(4, LogicSignal::Zero));
            in[0] = LogicVector::FromInt(5, 4);
            in[1] = LogicVector::FromInt(3, 4);

            std::vector<LogicVector> out;
            const sim::CompEval e = evalPins(cmp, in, &out);
            r.Check(out[e.driverPins[0]].Bit(0) == LogicSignal::One, "比较器：5 > 3 → GT = 1");
            r.Check(out[e.driverPins[1]].Bit(0) == LogicSignal::Zero, "比较器：5 ≠ 3 → EQ = 0");
            r.Check(out[e.driverPins[2]].Bit(0) == LogicSignal::Zero, "比较器：5 < 3 → LT = 0");

            in[1] = LogicVector::FromInt(5, 4);
            evalPins(cmp, in, &out);
            r.Check(out[e.driverPins[1]].Bit(0) == LogicSignal::One, "比较器：5 = 5 → EQ = 1");
        }

        // 加减法器
        {
            ComponentInstance alu;
            alu.width = 4;
            alu.Rebuild(*lib->Find("addsub"));

            std::vector<LogicVector> in(alu.pins.size(), LogicVector(1, LogicSignal::Zero));
            std::vector<LogicVector> out;
            const sim::CompEval e = evalPins(alu, in, &out);

            in[0] = LogicVector::FromInt(9, 4);
            in[1] = LogicVector::FromInt(3, 4);
            in[2] = LogicVector(1, LogicSignal::Zero);
            evalPins(alu, in, &out);
            r.Check(out[e.driverPins[0]].ToUnsigned() == 12, "加：9 + 3 = 12");
            r.Check(out[e.driverPins[1]].Bit(0) == LogicSignal::Zero, "加：9 + 3 无进位");

            in[2] = LogicVector(1, LogicSignal::One);
            evalPins(alu, in, &out);
            r.Check(out[e.driverPins[0]].ToUnsigned() == 6, "减：9 − 3 = 6");

            in[0] = LogicVector::FromInt(15, 4);
            in[1] = LogicVector::FromInt(1, 4);
            in[2] = LogicVector(1, LogicSignal::Zero);
            evalPins(alu, in, &out);
            r.Check(out[e.driverPins[0]].ToUnsigned() == 0 &&
                        out[e.driverPins[1]].Bit(0) == LogicSignal::One,
                    "加：15 + 1 = 0，进位 1");
        }
    }

    // ---------------------------------------------------------------- I/O 件（按钮 / 总线引脚）
    r.Section("仿真：I/O 件（按钮 / 总线引脚）");
    {
        // 总线引脚：同宽透传 A → Y
        ComponentInstance bp;
        bp.width = 4;
        bp.Rebuild(*lib->Find("buspin"));
        const sim::CompEval bpE = sim::MakeCompEval(bp);
        r.Check(bpE.kind == sim::EvalKind::BusPin, "总线引脚：类别为 BusPin");

        std::vector<LogicVector> bpIn(bp.pins.size()), bpOut(bp.pins.size());
        for (size_t i = 0; i < bp.pins.size(); ++i)
        {
            const int w = bp.pins[i].width > 0 ? bp.pins[i].width : 1;
            bpIn[i] = LogicVector(w);
            bpOut[i] = LogicVector(w);
        }
        bpIn[0] = LogicVector::FromInt(0xA, 4);
        sim::EvalComponent(bp, bpE, bpIn, bpOut, nullptr);
        r.Check(bpOut[bpE.driverPins[0]].ToUnsigned() == 0xA, "总线引脚：4 位 A = 1010 透传到 Y");

        // 按钮：驱动源 + 不参与保持型翻转
        ComponentInstance btn;
        btn.Rebuild(*lib->Find("button"));
        const sim::CompEval btnE = sim::MakeCompEval(btn);
        r.Check(btnE.kind == sim::EvalKind::Button, "按钮：类别为 Button");
        r.Check(btnE.isSource, "按钮：是驱动源（可被按下置电平）");
        r.Check(!sim::IsToggleable(btnE), "按钮：不走保持型翻转路径（瞬时）");
    }

    // ---------------------------------------------------------------- S3 真值表
    r.Section("仿真：S3 真值表");
    {
        auto ttProj = Project::CreateNew(lib.get());
        CircuitSheet* ts = ttProj->Top();

        const auto link = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            ts->AddWire(ea, eb);
        };

        ComponentInstance* inA = ts->AddComponent(*lib->Find("input"), Point(40, 80));
        ComponentInstance* inB = ts->AddComponent(*lib->Find("input"), Point(40, 220));
        ComponentInstance* xorG = ts->AddComponent(*lib->Find("xor"), Point(320, 80));
        ComponentInstance* andG = ts->AddComponent(*lib->Find("and"), Point(320, 240));
        ComponentInstance* outS = ts->AddComponent(*lib->Find("output"), Point(640, 90));
        ComponentInstance* outC = ts->AddComponent(*lib->Find("output"), Point(640, 250));

        link(inA, 0, xorG, 0);
        link(inB, 0, xorG, 1);
        link(inA, 0, andG, 0);
        link(inB, 0, andG, 1);
        link(xorG, 2, outS, 0);
        link(andG, 2, outC, 0);

        // 当前图纸的仿真状态在生成前后必须原样不动（独立副本求值）
        sim::SimEngine liveEng;
        liveEng.Attach(ts);
        liveEng.Evaluate();
        liveEng.SetForced(inA->id, LogicVector(1, LogicSignal::One));
        const int tickBefore = liveEng.TickCount();
        const wxString statusBefore = liveEng.StatusText();
        const bool forcedBefore = liveEng.ForcedValue(inA->id, nullptr);

        const Json sheetBefore = ts->ToJson();
        const sim::TruthTableResult tt = sim::TruthTable::Build(*ts);

        r.Check(tt.ok, "半加器真值表生成成功：" + sim::TruthTable::Summary(tt));
        r.Check(tt.RowCount() == 4, wxString::Format("行数 = %d（期望 4）", tt.RowCount()));
        r.Check(tt.inputs.size() == 2 && tt.outputs.size() == 2, "2 个输入列 / 2 个输出列");

        // 行序：mask 从 0 递增，第一个输入是最低位
        bool halfOk = true;
        for (int m = 0; m < 4 && halfOk; ++m)
        {
            const int a = m & 1;
            const int b = (m >> 1) & 1;
            const auto& row = tt.rows[static_cast<size_t>(m)];
            halfOk = row.inputs.size() == 2 && row.outputs.size() == 2 &&
                     row.inputs[0].ToUnsigned() == static_cast<unsigned long long>(a) &&
                     row.inputs[1].ToUnsigned() == static_cast<unsigned long long>(b) &&
                     row.outputs[0].ToUnsigned() == static_cast<unsigned long long>(a ^ b) &&
                     row.outputs[1].ToUnsigned() == static_cast<unsigned long long>(a & b);
        }
        r.Check(halfOk, "半加器 4 行逐行正确（S = A ^ B、C = A & B）");

        const wxString csv = sim::TruthTable::ToCsv(tt);
        r.Check(csv.Contains("input"), "CSV 表头含输入列名");
        r.Check(csv.Contains("output"), "CSV 表头含输出列名");

        r.Check(ts->ToJson() == sheetBefore, "生成真值表不修改图纸数据");
        r.Check(liveEng.TickCount() == tickBefore && liveEng.StatusText() == statusBefore &&
                    liveEng.ForcedValue(inA->id, nullptr) == forcedBefore,
                "真值表使用独立副本：当前引擎的 tick / 强制电平 / 状态文案都没变");

        // 没有输入端口时明确拒绝
        auto noInProj = Project::CreateNew(lib.get());
        noInProj->Top()->AddComponent(*lib->Find("output"), Point(100, 100));
        const sim::TruthTableResult noIn = sim::TruthTable::Build(*noInProj->Top());
        r.Check(!noIn.ok && !noIn.error.IsEmpty(), "没有输入端口时拒绝并给出原因");

        // 超过 12 位上限时拒绝
        auto wideProj = Project::CreateNew(lib.get());
        for (int i = 0; i < 4; ++i)
        {
            ComponentInstance* p = wideProj->Top()->AddComponent(*lib->Find("input"), Point(40, 40 + i * 90));
            p->width = 4;
            p->Rebuild(*lib->Find("input"));
        }
        wideProj->Top()->AddComponent(*lib->Find("output"), Point(600, 120));
        const sim::TruthTableResult tooWide = sim::TruthTable::Build(*wideProj->Top());
        r.Check(!tooWide.ok && tooWide.error.Contains("上限"), "输入 16 位超过 12 位上限 → 拒绝");

        // 全加器 8 行：SUM = A ^ B ^ CIN，COUT = 多数
        auto faProj = Project::CreateNew(lib.get());
        CircuitSheet* fs = faProj->Top();

        const auto flink = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            fs->AddWire(ea, eb);
        };

        ComponentInstance* fa = fs->AddComponent(*lib->Find("input"), Point(40, 60));
        ComponentInstance* fb = fs->AddComponent(*lib->Find("input"), Point(40, 200));
        ComponentInstance* fc = fs->AddComponent(*lib->Find("input"), Point(40, 340));
        ComponentInstance* x1 = fs->AddComponent(*lib->Find("xor"), Point(260, 60));
        ComponentInstance* x2 = fs->AddComponent(*lib->Find("xor"), Point(520, 60));
        ComponentInstance* a1 = fs->AddComponent(*lib->Find("and"), Point(260, 220));
        ComponentInstance* a2 = fs->AddComponent(*lib->Find("and"), Point(260, 360));
        ComponentInstance* a3 = fs->AddComponent(*lib->Find("and"), Point(260, 500));
        ComponentInstance* co = fs->AddComponent(*lib->Find("or3"), Point(560, 320));
        ComponentInstance* fsOut = fs->AddComponent(*lib->Find("output"), Point(820, 90));
        ComponentInstance* fcOut = fs->AddComponent(*lib->Find("output"), Point(820, 350));

        // xor / and 引脚：0 = A、1 = B、2 = Y；or3：0..2 = A/B/C、3 = Y
        flink(fa, 0, x1, 0);
        flink(fb, 0, x1, 1);
        flink(x1, 2, x2, 0);
        flink(fc, 0, x2, 1);
        flink(x2, 2, fsOut, 0);

        flink(fa, 0, a1, 0);
        flink(fb, 0, a1, 1);
        flink(fb, 0, a2, 0);
        flink(fc, 0, a2, 1);
        flink(fa, 0, a3, 0);
        flink(fc, 0, a3, 1);
        flink(a1, 2, co, 0);
        flink(a2, 2, co, 1);
        flink(a3, 2, co, 2);
        flink(co, 3, fcOut, 0);

        const sim::TruthTableResult faTable = sim::TruthTable::Build(*fs);
        r.Check(faTable.ok && faTable.RowCount() == 8,
                "全加器真值表 8 行：" + sim::TruthTable::Summary(faTable));

        bool faOk = faTable.ok && faTable.rows.size() == 8;
        for (int m = 0; m < 8 && faOk; ++m)
        {
            const int a = m & 1;
            const int b = (m >> 1) & 1;
            const int cin = (m >> 2) & 1;
            const int sum = a ^ b ^ cin;
            const int carry = (a & b) | (b & cin) | (a & cin);
            const auto& row = faTable.rows[static_cast<size_t>(m)];
            faOk = row.outputs.size() == 2 &&
                   row.outputs[0].ToUnsigned() == static_cast<unsigned long long>(sum) &&
                   row.outputs[1].ToUnsigned() == static_cast<unsigned long long>(carry);
        }
        r.Check(faOk, "全加器 8 行逐行正确（SUM / COUT）");
    }

    // ---------------------------------------------------------------- 多位总线
    r.Section("总线：多位信号");
    {
        auto busProj = Project::CreateNew(lib.get());
        CircuitSheet* bs = busProj->Top();

        // 改位宽必须 Rebuild 才会重新解析引脚位宽
        const auto setWidth = [](ComponentInstance* c, int w)
        {
            c->width = w;
            if (c->def != nullptr) c->Rebuild(*c->def);
        };
        const auto link = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            bs->AddWire(ea, eb);
        };

        // ---- 4 位通路 ----
        ComponentInstance* bin = bs->AddComponent(*lib->Find("input"), Point(80, 100));
        ComponentInstance* bout = bs->AddComponent(*lib->Find("output"), Point(600, 100));
        setWidth(bin, 4);
        setWidth(bout, 4);
        link(bin, 0, bout, 0);

        sim::SimEngine be;
        be.Attach(bs);
        be.SetForced(bin->id, LogicVector::FromText("1010"));

        r.Check(be.PinWidth(bin->id, 0) == 4,
                wxString::Format("input 引脚位宽 = %d（期望 4）", be.PinWidth(bin->id, 0)));
        r.Check(be.WireBits(bs->wires[0]->id) == 4, "导线位宽 = 4");
        r.Check(be.PinValue(bout->id, 0) == LogicVector::FromText("1010"), "4 位通路传值 1010");
        r.Check(be.PinValue(bout->id, 0).ToUnsigned() == 10, "1010 读作 10");
        r.Check(be.PinValue(bout->id, 0).ToDisplay() == "0xA",
                wxString::Format("多位显示 = %s", be.PinValue(bout->id, 0).ToDisplay()));

        // ---- 4 位按位与：1100 & 1010 = 1000 ----
        ComponentInstance* ga = bs->AddComponent(*lib->Find("input"), Point(80, 300));
        ComponentInstance* gb = bs->AddComponent(*lib->Find("input"), Point(80, 500));
        ComponentInstance* gg = bs->AddComponent(*lib->Find("and"), Point(400, 380));
        ComponentInstance* gy = bs->AddComponent(*lib->Find("output"), Point(700, 390));
        setWidth(ga, 4);
        setWidth(gb, 4);
        setWidth(gg, 4);
        setWidth(gy, 4);

        link(ga, 0, gg, 0);   // and: 0=A 1=B 2=Y
        link(gb, 0, gg, 1);
        link(gg, 2, gy, 0);

        be.MarkDirty();
        be.SetForced(ga->id, LogicVector::FromText("1100"));
        be.SetForced(gb->id, LogicVector::FromText("1010"));
        r.Check(be.PinValue(gy->id, 0).ToUnsigned() == 0x8, "4 位与 1100 & 1010 = 1000");

        // ---- splitter 二路等分 ----
        ComponentInstance* sp = bs->AddComponent(*lib->Find("splitter"), Point(400, 700));
        setWidth(sp, 4);
        r.Check(sp->pins[1].width == 2 && sp->pins[2].width == 2,
                wxString::Format("splitter 4 位输入 → 输出 %d / %d 位", sp->pins[1].width,
                                 sp->pins[2].width));
    }

    // ------------------------------------------------------- 位宽不一致要报错
    r.Section("总线：位宽不一致");
    {
        auto badProj = Project::CreateNew(lib.get());
        CircuitSheet* bds = badProj->Top();

        ComponentInstance* bi = bds->AddComponent(*lib->Find("input"), Point(80, 100));
        ComponentInstance* bo = bds->AddComponent(*lib->Find("output"), Point(600, 100));

        bi->width = 4;
        if (bi->def != nullptr) bi->Rebuild(*bi->def);  // bo 保持 1 位

        WireEndpoint a;
        a.compId = bi->id;
        a.pinIndex = 0;
        a.pos = bi->PinPos(0);

        WireEndpoint b;
        b.compId = bo->id;
        b.pinIndex = 0;
        b.pos = bo->PinPos(0);

        bds->AddWire(a, b);

        sim::SimEngine badEng;
        badEng.Attach(bds);
        badEng.SetForced(bi->id, LogicVector::FromText("1010"));

        r.Check(badEng.WidthMismatchCount() >= 1,
                wxString::Format("位宽不一致被检出（%d 个网络）", badEng.WidthMismatchCount()));
        r.Check(badEng.PinValue(bi->id, 0).Bit(0) == LogicSignal::X, "位宽不一致 → 网络标 X");
    }

    // ------------------------------------------------------- 位向量运算单元
    r.Section("总线：位向量运算");
    {
        const LogicVector v = LogicVector::FromText("1010", 4);
        r.Check(v.Width() == 4 && v.ToText() == "1010", "FromText / ToText 往返");
        r.Check(v.ToUnsigned() == 10, "ToUnsigned = 10");
        r.Check(v.Slice(0, 1).ToText() == "10", "取低 2 位 = 10");
        r.Check(v.Slice(2, 3).ToText() == "10", "取高 2 位 = 10");
        r.Check(v.Resize(8).ToUnsigned() == 10, "展宽到 8 位值不变");
        r.Check(LogicVector::FromText("11", 2).Concat(LogicVector::FromText("00", 2)).ToText() == "1100",
                "拼接 11 + 00 = 1100");

        // 文本比目标位宽短时按最高位符号扩展：
        // 强制高电平必须是 1111 而不是 0001（后者其余位是 Z，显示成 ZZZ1）
        r.Check(LogicVector::FromText("1", 4).ToText() == "1111", "FromText(\"1\",4) 符号扩展成 1111");
        r.Check(LogicVector::FromText("0", 4).ToText() == "0000", "FromText(\"0\",4) 符号扩展成 0000");
        r.Check(LogicVector::FromText("X", 4).ToText() == "XXXX", "FromText(\"X\",4) 扩展成 XXXX");
        r.Check(LogicVector::FromText("10", 4).ToText() == "1110",
                "FromText(\"10\",4) 符号扩展成 1110（最高位是 1 就补 1）");
        r.Check(LogicVector::FromText("01", 4).ToText() == "0001",
                "FromText(\"01\",4) 符号扩展成 0001（最高位是 0 就补 0）");
        r.Check(LogicVector::FromText("1", 1).ToText() == "1", "位宽相同时不扩展");
        r.Check(LogicVector::FromInt(0xA5, 8).ToText() == "10100101", "FromInt 0xA5 → 10100101");

        const LogicVector ze = LogicVector::FromText("1Z");
        r.Check(!ze.AllKnown(), "含 Z 不算全确定");
        r.Check(!ze.ToInt(nullptr), "含 Z 转整数失败");

        r.Check(LogicVector::ResolveDrivers({LogicVector::FromText("0"), LogicVector::FromText("Z")}, 1) ==
                    LogicVector::FromText("0"),
                "驱动归并：0 + Z = 0");
        r.Check(LogicVector::ResolveDrivers({LogicVector::FromText("0"), LogicVector::FromText("1")}, 1) ==
                    LogicVector::FromText("X"),
                "驱动归并：0 + 1 = X");
    }

    // ---------------------------------------------------------------- 剪贴板
    r.Section("剪贴板：复制 / 粘贴");
    {
        auto clipProj = Project::CreateNew(lib.get());
        CircuitSheet* cs = clipProj->Top();

        const auto setWidth = [](ComponentInstance* c, int w)
        {
            c->width = w;
            if (c->def != nullptr) c->Rebuild(*c->def);
        };
        const auto link = [&](ComponentInstance* a, int ai, ComponentInstance* b, int bi)
        {
            WireEndpoint ea;
            ea.compId = a->id;
            ea.pinIndex = ai;
            ea.pos = a->PinPos(ai);

            WireEndpoint eb;
            eb.compId = b->id;
            eb.pinIndex = bi;
            eb.pos = b->PinPos(bi);

            return cs->AddWire(ea, eb);
        };

        // 3 个元件 + 2 根内部导线，其中一个元件是 4 位宽
        ComponentInstance* in = cs->AddComponent(*lib->Find("input"), Point(80, 100));
        ComponentInstance* ga = cs->AddComponent(*lib->Find("and"), Point(300, 100));
        ComponentInstance* out = cs->AddComponent(*lib->Find("output"), Point(520, 100));
        setWidth(in, 4);
        setWidth(ga, 4);
        setWidth(out, 4);

        // input 引脚 0 = Y；and 引脚 0=A、1=B、2=Y；output 引脚 0 = A
        link(in, 0, ga, 0);
        link(ga, 2, out, 0);

        const size_t compsBefore = cs->components.size();
        const size_t wiresBefore = cs->wires.size();
        const int inputId = in->id;

        // 只选中元件：验证「两端都在选中集内」的导线自动随行
        for (auto& c : cs->components) c->selected = true;

        const Json fragment = Clipboard::Serialize(*cs);
        r.Check(Clipboard::HasContent(fragment), "选中 3 个元件可序列化为非空片段");
        r.Check(Has(fragment, "components") && fragment["components"].size() == 3,
                wxString::Format("片段含元件 %zu 个（期望 3）",
                                 Has(fragment, "components") ? fragment["components"].size() : 0));
        r.Check(Has(fragment, "wires") && fragment["wires"].size() == 2,
                wxString::Format("片段含两端都在选中集内的导线 %zu 根（期望 2）",
                                 Has(fragment, "wires") ? fragment["wires"].size() : 0));

        // 字段完备性：元件带全 defType/pos/rotation/mirrored/label/value/width，
        // 导线带 strokeWidth 与控制点
        {
            bool fieldsOk = false;
            if (Has(fragment, "components") && !fragment["components"].empty())
            {
                const Json& ce = fragment["components"][0];
                fieldsOk = Has(ce, "defType") && Has(ce, "pos") && Has(ce, "rotation") &&
                           Has(ce, "mirrored") && Has(ce, "label") && Has(ce, "value") &&
                           Has(ce, "width");
            }
            bool wireFieldsOk = false;
            if (Has(fragment, "wires") && !fragment["wires"].empty())
            {
                const Json& we = fragment["wires"][0];
                wireFieldsOk = Has(we, "strokeWidth") && Has(we, "points") && !we["points"].empty();
            }
            r.Check(fieldsOk && wireFieldsOk,
                    "片段字段完备（defType/pos/rotation/mirrored/label/value/width + "
                    "strokeWidth/points）");
        }

        const Clipboard::PasteResult pr =
            Clipboard::Paste(*cs, fragment, lib.get(), Point(grid::kFine, grid::kFine));

        r.Check(cs->components.size() == compsBefore * 2,
                wxString::Format("粘贴后元件数翻倍 %zu → %zu", compsBefore, cs->components.size()));
        r.Check(cs->wires.size() == wiresBefore * 2,
                wxString::Format("粘贴后导线数翻倍 %zu → %zu", wiresBefore, cs->wires.size()));

        // 自检 1：全图 id 不冲突
        {
            std::set<int> compIds, wireIds;
            bool unique = true;
            for (const auto& c : cs->components)
                if (!compIds.insert(c->id).second) unique = false;
            for (const auto& w : cs->wires)
                if (!wireIds.insert(w->id).second) unique = false;
            r.Check(unique, wxString::Format("粘贴后全图 id 唯一（元件 %zu / 导线 %zu）",
                                             cs->components.size(), cs->wires.size()));
        }

        // 自检 2：内部导线连接关系保持 —— 粘贴出的导线两端都接在粘贴出的元件上
        {
            std::set<int> pastedComps(pr.compIds.begin(), pr.compIds.end());
            bool connected = pr.wireIds.size() == 2;
            for (int wid : pr.wireIds)
            {
                const Wire* w = cs->FindWire(wid);
                if (w == nullptr || !w->left.Attached() || !w->right.Attached() ||
                    pastedComps.count(w->left.compId) == 0 ||
                    pastedComps.count(w->right.compId) == 0)
                    connected = false;
            }
            r.Check(connected, "粘贴出的导线两端都接在粘贴出的元件上（连接关系保持）");
        }

        // 自检 3：位宽不丢 —— 粘贴出的 4 位元件仍是 4 位
        {
            bool widthKept = true;
            int found = 0;
            for (int cid : pr.compIds)
            {
                const ComponentInstance* c = cs->FindComponent(cid);
                if (c != nullptr && c->defType == "input")
                {
                    ++found;
                    if (c->width != 4) widthKept = false;
                }
            }
            r.Check(widthKept && found == 1,
                    wxString::Format("粘贴出的 input 位宽保持 4（找到 %d 个）", found));
        }

        // 粘贴位置带网格偏移，不与原件完全重叠
        {
            const ComponentInstance* orig = cs->FindComponent(inputId);
            const ComponentInstance* copy = nullptr;
            for (int cid : pr.compIds)
            {
                const ComponentInstance* c = cs->FindComponent(cid);
                if (c != nullptr && c->defType == "input" && c != orig) copy = c;
            }
            r.Check(orig != nullptr && copy != nullptr && copy->pos != orig->pos,
                    "粘贴件带网格偏移，不与原元件重合");
        }
    }

    // ---------------------------------------------------------------- 汇总
    r.Section("汇总");
    r.Info(wxString::Format("通过 %d 项，失败 %d 项", r.Passed(), r.Failed()));
    if (r.Failed() == 0)
        r.Info(wxString::Format("core OK: %zu components / %zu wires / roundtrip identical", compCountBefore,
                                wireCountBefore));

    if (report != nullptr) *report = r.Text();
    return r.Failed() == 0 ? 0 : 1;
}

}  // namespace sf
