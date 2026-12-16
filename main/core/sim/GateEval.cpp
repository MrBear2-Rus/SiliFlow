#include "GateEval.h"

namespace sf
{
namespace sim
{

// -----------------------------------------------------------------------------
//  类别判定
// -----------------------------------------------------------------------------
bool IsSequentialKind(EvalKind k)
{
    switch (k)
    {
    case EvalKind::Dff:
    case EvalKind::Dffe:
    case EvalKind::Register:
    case EvalKind::Counter: return true;
    default:                return false;
    }
}

EvalKind KindOf(const ComponentDef& def)
{
    // 先看 kind —— 它是「结构性」标签，比 gate 更具体
    if (def.kind == "const")    return EvalKind::Constant;
    if (def.kind == "clock")    return EvalKind::Clock;
    if (def.kind == "switch")   return EvalKind::Switch;
    if (def.kind == "button")   return EvalKind::Button;
    if (def.kind == "dff")      return EvalKind::Dff;
    if (def.kind == "dffe")     return EvalKind::Dffe;
    if (def.kind == "register") return EvalKind::Register;
    if (def.kind == "counter")  return EvalKind::Counter;
    if (def.kind == "probe")    return EvalKind::Probe;
    if (def.kind == "7seg")     return EvalKind::SevenSeg;
    if (def.kind == "hex")      return EvalKind::HexDisplay;
    if (def.kind == "buspin")   return EvalKind::BusPin;
    if (def.kind == "decoder")  return EvalKind::Decoder;
    if (def.kind == "comparator") return EvalKind::Comparator;
    if (def.kind == "addsub")   return EvalKind::AddSub;
    if (def.kind == "splitter") return EvalKind::Splitter;
    if (def.kind == "tunnel")   return EvalKind::Tunnel;
    if (def.kind == "led")      return EvalKind::None;  // 只显示，不驱动

    if (def.kind == "port")
    {
        // 有输出引脚的是「输入端口」（向外驱动），否则是「输出端口」（只观察）
        return def.outputs.empty() ? EvalKind::None : EvalKind::InputPort;
    }

    // 再看 gate
    if (def.gate == "mux2") return EvalKind::Mux;
    if (def.gate == "mux4") return EvalKind::Mux4;
    if (def.gate == "add")  return EvalKind::FullAdder;
    if (!def.gate.IsEmpty()) return EvalKind::Gate;

    return EvalKind::None;
}

GateOp GateOpOf(const wxString& gate)
{
    wxString g = gate;

    // 去掉 3 入变体的数字后缀：and3 → and、nand3 → nand
    while (!g.IsEmpty())
    {
        const wxUniChar c = g.Last();
        if (c < '0' || c > '9') break;
        g.RemoveLast();
    }

    if (g == "and")  return GateOp::And;
    if (g == "or")   return GateOp::Or;
    if (g == "not")  return GateOp::Not;
    if (g == "nand") return GateOp::Nand;
    if (g == "nor")  return GateOp::Nor;
    if (g == "xor")  return GateOp::Xor;
    if (g == "xnor") return GateOp::Xnor;
    if (g == "buf")  return GateOp::Buf;
    return GateOp::None;
}

// -----------------------------------------------------------------------------
//  静态信息
// -----------------------------------------------------------------------------
CompEval MakeCompEval(const ComponentInstance& inst)
{
    CompEval e;
    const ComponentDef* def = inst.def;
    if (def == nullptr) return e;

    e.kind = KindOf(*def);
    e.op = (e.kind == EvalKind::Gate) ? GateOpOf(def->gate) : GateOp::None;

    const size_t nPins = inst.pins.size();
    e.roles.assign(nPins, PinRole::Unused);

    // pins 的顺序约定是 inputs…outputs…inouts（见 Component.h）
    const size_t nIn = def->inputs.size();
    const size_t nOut = def->outputs.size();

    for (size_t i = 0; i < nIn && i < nPins; ++i)
    {
        e.roles[i] = PinRole::Load;
        e.loadPins.push_back(static_cast<int>(i));
    }

    for (size_t i = 0; i < nOut; ++i)
    {
        const size_t pi = nIn + i;
        if (pi >= nPins) break;
        e.roles[pi] = PinRole::Driver;
        e.driverPins.push_back(static_cast<int>(pi));
    }

    e.isSource = (e.kind == EvalKind::Constant || e.kind == EvalKind::InputPort ||
                  e.kind == EvalKind::Clock || e.kind == EvalKind::Switch ||
                  e.kind == EvalKind::Button);

    // 「没有仿真行为」只针对真正没定义的元件：led / output 端口 / 探针 / 数码管
    // 都是纯显示，不驱动是设计如此，不该报警。
    const bool displayOnly = (def->kind == "led" || def->kind == "port" || def->kind == "probe" ||
                              def->kind == "7seg" || def->kind == "hex");
    e.unknownBehaviour =
        (e.kind == EvalKind::None && !e.loadPins.empty() && !displayOnly);

    return e;
}

bool IsToggleable(const CompEval& e)
{
    return e.kind == EvalKind::InputPort || e.kind == EvalKind::Switch;
}

// -----------------------------------------------------------------------------
//  求值
// -----------------------------------------------------------------------------
namespace
{

/// 位宽 w 的掩码（w 最大 32）。
unsigned long long MaskOfWidth(int w)
{
    if (w >= 64) return ~0ULL;
    return (w <= 0) ? 0ULL : ((1ULL << w) - 1ULL);
}

/// 无符号加法：结果按 w 位截断，carry 写出最高位进位。
LogicVector AddWidth(const LogicVector& a, const LogicVector& b, int w, bool subtract, bool* carry)
{
    // 只对全确定的输入做整数运算；含 X / Z 的位一律输出 X，
    // 这样真值表里不会出现「看起来对的假值」。
    if (!a.AllKnown() || !b.AllKnown())
    {
        if (carry != nullptr) *carry = false;
        return LogicVector(w, LogicSignal::X);
    }

    const unsigned long long mask = MaskOfWidth(w);
    const unsigned long long x = a.ToUnsigned() & mask;
    const unsigned long long y = b.ToUnsigned() & mask;
    const unsigned long long rhs = subtract ? (((~y) & mask) + 1ULL) : y;
    const unsigned long long sum = (x + rhs) & mask;

    if (carry != nullptr) *carry = ((x + rhs) >> w) != 0ULL;
    return LogicVector::FromInt(static_cast<long long>(sum), w);
}

}  // namespace

void EvalComponent(const ComponentInstance& inst, const CompEval& e,
                   const std::vector<LogicVector>& inPins, std::vector<LogicVector>& outPins,
                   const SeqState* seq)
{
    (void)inst;

    // 读第 loadIdx 个输入引脚。悬空（Z）逐位按不定处理 —— 见 SimTypes 的说明。
    const auto in = [&](int loadIdx) -> LogicVector
    {
        if (loadIdx < 0 || loadIdx >= static_cast<int>(e.loadPins.size())) return LogicVector(1);
        const int pi = e.loadPins[loadIdx];
        if (pi < 0 || pi >= static_cast<int>(inPins.size())) return LogicVector(1);

        const LogicVector& src = inPins[pi];
        LogicVector v(src.Width());
        for (int b = 0; b < src.Width(); ++b)
        {
            const LogicSignal s = src.Bit(b);
            v.SetBit(b, (s == LogicSignal::Z) ? LogicSignal::X : s);
        }
        return v;
    };

    // 只取最低位，用于使能 / 选择 / 进制控制这类 1 位控制脚。
    const auto inSignal = [&](int loadIdx) -> LogicSignal
    {
        const LogicVector v = in(loadIdx);
        return v.Width() > 0 ? v.Bit(0) : LogicSignal::X;
    };

    // 写第 driverIdx 个输出引脚，并按该引脚自身位宽收口
    const auto set = [&](int driverIdx, const LogicVector& v)
    {
        if (driverIdx < 0 || driverIdx >= static_cast<int>(e.driverPins.size())) return;
        const int pi = e.driverPins[driverIdx];
        if (pi < 0 || pi >= static_cast<int>(outPins.size())) return;

        const int w = outPins[pi].Width();
        outPins[pi] = (v.Width() == w) ? v : v.Resize(w);
    };

    const int nIn = static_cast<int>(e.loadPins.size());

    switch (e.kind)
    {
    case EvalKind::Gate:
    {
        if (nIn <= 0)
        {
            set(0, LogicVector(1, LogicSignal::X));
            break;
        }

        LogicVector acc = in(0);
        switch (e.op)
        {
        case GateOp::And:
        case GateOp::Nand:
            for (int i = 1; i < nIn; ++i) acc = acc.And(in(i));
            if (e.op == GateOp::Nand) acc = acc.Not();
            break;
        case GateOp::Or:
        case GateOp::Nor:
            for (int i = 1; i < nIn; ++i) acc = acc.Or(in(i));
            if (e.op == GateOp::Nor) acc = acc.Not();
            break;
        case GateOp::Xor:
        case GateOp::Xnor:
            for (int i = 1; i < nIn; ++i) acc = acc.Xor(in(i));
            if (e.op == GateOp::Xnor) acc = acc.Not();
            break;
        case GateOp::Not: acc = acc.Not(); break;
        case GateOp::Buf: break;
        default:          acc = LogicVector(1, LogicSignal::X); break;
        }
        set(0, acc);
        break;
    }

    case EvalKind::Mux:
    {
        // 引脚顺序：A(0) B(1) S(2)
        const LogicVector av = in(0);
        const LogicVector bv = in(1);
        const LogicSignal sel = inSignal(2);

        const int w = av.Width() > bv.Width() ? av.Width() : bv.Width();
        LogicVector r(w);
        for (int b = 0; b < w; ++b)
        {
            const LogicSignal a = av.Bit(b);
            const LogicSignal bb = bv.Bit(b);
            LogicSignal v = LogicSignal::X;
            if (sel == LogicSignal::One)
                v = bb;
            else if (sel == LogicSignal::Zero)
                v = a;
            else
                v = (a == bb) ? a : LogicSignal::X;
            r.SetBit(b, v);
        }
        set(0, r);
        break;
    }

    case EvalKind::Mux4:
    {
        // 引脚顺序：A0(0) A1(1) A2(2) A3(3) S0(4) S1(5)
        const LogicVector a[4] = {in(0), in(1), in(2), in(3)};
        const LogicSignal s0 = inSignal(4);
        const LogicSignal s1 = inSignal(5);

        const int w = a[0].Width();
        LogicVector r(w);
        for (int b = 0; b < w; ++b)
        {
            const bool s0Known = (s0 == LogicSignal::Zero || s0 == LogicSignal::One);
            const bool s1Known = (s1 == LogicSignal::Zero || s1 == LogicSignal::One);

            if (s0Known && s1Known)
            {
                const int idx = (s1 == LogicSignal::One ? 2 : 0) + (s0 == LogicSignal::One ? 1 : 0);
                r.SetBit(b, a[idx].Bit(b));
            }
            else
            {
                // 选择端不定：四路都相等时才敢给确定值
                const LogicSignal v0 = a[0].Bit(b);
                bool same = true;
                for (int i = 1; i < 4; ++i)
                    if (a[i].Bit(b) != v0)
                    {
                        same = false;
                        break;
                    }
                r.SetBit(b, same ? v0 : LogicSignal::X);
            }
        }
        set(0, r);
        break;
    }

    case EvalKind::FullAdder:
    {
        // 全加器固定 1 位（多位加法器由 addsub 承担）
        const AdderResult r = FullAdd(inSignal(0), inSignal(1), inSignal(2));
        set(0, LogicVector::FromSignal(r.sum));
        set(1, LogicVector::FromSignal(r.carry));
        break;
    }

    case EvalKind::Decoder:
    {
        // 引脚顺序：A0(0) A1(1) EN(2)；输出 Y0..Y3
        const LogicSignal a0 = inSignal(0);
        const LogicSignal a1 = inSignal(1);
        const LogicSignal en = inSignal(2);

        const bool addrKnown = (a0 == LogicSignal::Zero || a0 == LogicSignal::One) &&
                               (a1 == LogicSignal::Zero || a1 == LogicSignal::One);
        const int sel = (a1 == LogicSignal::One ? 2 : 0) + (a0 == LogicSignal::One ? 1 : 0);

        for (int i = 0; i < 4; ++i)
        {
            LogicSignal v = LogicSignal::X;
            if (en == LogicSignal::Zero)
                v = LogicSignal::Zero;
            else if (en == LogicSignal::One && addrKnown)
                v = (i == sel) ? LogicSignal::One : LogicSignal::Zero;
            set(i, LogicVector::FromSignal(v));
        }
        break;
    }

    case EvalKind::Comparator:
    {
        // 引脚顺序：A(0) B(1)；输出 GT(0) EQ(1) LT(2)
        const LogicVector av = in(0);
        const LogicVector bv = in(1);

        if (av.AllKnown() && bv.AllKnown())
        {
            const unsigned long long x = av.ToUnsigned();
            const unsigned long long y = bv.ToUnsigned();
            set(0, LogicVector::FromSignal(x > y ? LogicSignal::One : LogicSignal::Zero));
            set(1, LogicVector::FromSignal(x == y ? LogicSignal::One : LogicSignal::Zero));
            set(2, LogicVector::FromSignal(x < y ? LogicSignal::One : LogicSignal::Zero));
        }
        else
        {
            // 有不定位时只有「位宽不同的高位」能给出确定结论，这里统一判 X。
            set(0, LogicVector::FromSignal(LogicSignal::X));
            set(1, LogicVector::FromSignal(LogicSignal::X));
            set(2, LogicVector::FromSignal(LogicSignal::X));
        }
        break;
    }

    case EvalKind::AddSub:
    {
        // 引脚顺序：A(0) B(1) SUB(2)；输出 S(0) COUT(1)
        const LogicVector av = in(0);
        const LogicVector bv = in(1);
        const LogicSignal sub = inSignal(2);

        const int w = av.Width() > 1 ? av.Width() : 1;
        bool carry = false;

        if (sub != LogicSignal::Zero && sub != LogicSignal::One)
        {
            set(0, LogicVector(w, LogicSignal::X));
            set(1, LogicVector::FromSignal(LogicSignal::X));
            break;
        }

        const LogicVector sum = AddWidth(av, bv, w, sub == LogicSignal::One, &carry);
        set(0, sum);
        set(1, LogicVector::FromSignal(carry ? LogicSignal::One : LogicSignal::Zero));
        break;
    }

    case EvalKind::BusPin:
    {
        // 同宽透传：Y = A。位宽由 set() 按输出引脚夹齐。
        set(0, in(0));
        break;
    }

    case EvalKind::Splitter:
    {
        const LogicVector v = in(0);
        const int w = v.Width();

        if (w <= 1)
        {
            // 1 位输入是退化情形：两路都给同一位，免得老图纸突然变成悬空
            set(0, v);
            set(1, v);
            break;
        }

        // 二路等分：低位走 Y0，高位走 Y1（余数归低位那侧，和 Rebuild 的算法必须一致）
        const int lo = w / 2;
        set(0, v.Slice(0, lo - 1));
        set(1, v.Slice(lo, w - 1));
        break;
    }

    case EvalKind::Dff:
    case EvalKind::Dffe:
    case EvalKind::Register:
    case EvalKind::Counter:
    {
        // 时序元件的输出只来自锁存状态；没有状态（真值表等纯组合场景）判 X。
        // 顺序：Q 在前，QN 在后（counter / register 只有一个 Q）。
        if (e.driverPins.empty()) break;
        if (seq == nullptr)
        {
            set(0, LogicVector(outPins[e.driverPins[0]].Width(), LogicSignal::X));
            if (e.driverPins.size() > 1)
                set(1, LogicVector(outPins[e.driverPins[1]].Width(), LogicSignal::X));
            break;
        }

        const LogicVector q = seq->q;
        set(0, q);
        if (e.driverPins.size() > 1) set(1, q.Not());
        break;
    }

    default:
        // None / Constant / Clock / Switch / Button / Tunnel / Probe / 7seg / hex：
        // 驱动值由引擎喂或只做显示，这里不动。
        break;
    }
}

void LatchSequential(const ComponentInstance& inst, const CompEval& e,
                     const std::vector<LogicVector>& inPins, SeqState* seq)
{
    (void)inst;
    if (seq == nullptr) return;

    const auto in = [&](int loadIdx) -> LogicVector
    {
        if (loadIdx < 0 || loadIdx >= static_cast<int>(e.loadPins.size())) return LogicVector(1);
        const int pi = e.loadPins[loadIdx];
        if (pi < 0 || pi >= static_cast<int>(inPins.size())) return LogicVector(1);

        const LogicVector& src = inPins[pi];
        LogicVector v(src.Width());
        for (int b = 0; b < src.Width(); ++b)
        {
            const LogicSignal s = src.Bit(b);
            v.SetBit(b, (s == LogicSignal::Z) ? LogicSignal::X : s);
        }
        return v;
    };

    const auto inSignal = [&](int loadIdx) -> LogicSignal
    {
        const LogicVector v = in(loadIdx);
        return v.Width() > 0 ? v.Bit(0) : LogicSignal::X;
    };

    const int qw = seq->q.Width() > 0 ? seq->q.Width() : 1;

    switch (e.kind)
    {
    case EvalKind::Dff:
        seq->q = in(0).Resize(qw);
        break;

    case EvalKind::Dffe:
    {
        // 引脚顺序：D(0) CLK(1) EN(2)
        const LogicSignal en = inSignal(2);
        if (en == LogicSignal::One)
            seq->q = in(0).Resize(qw);
        else if (en == LogicSignal::X || en == LogicSignal::Z)
            seq->q = LogicVector(qw, LogicSignal::X);
        // EN = 0：保持
        break;
    }

    case EvalKind::Register:
    {
        // 引脚顺序：D(0) CLK(1) RST(2)，同步复位、高有效
        const LogicSignal rst = inSignal(2);
        if (rst == LogicSignal::One)
            seq->q = LogicVector(qw, LogicSignal::Zero);
        else if (rst == LogicSignal::X || rst == LogicSignal::Z)
            seq->q = LogicVector(qw, LogicSignal::X);
        else
            seq->q = in(0).Resize(qw);
        break;
    }

    case EvalKind::Counter:
    {
        // 引脚顺序：CLK(0) RST(1) EN(2)
        const LogicSignal rst = inSignal(1);
        const LogicSignal en = inSignal(2);

        if (rst == LogicSignal::One)
        {
            seq->q = LogicVector(qw, LogicSignal::Zero);
        }
        else if (rst == LogicSignal::X || rst == LogicSignal::Z)
        {
            seq->q = LogicVector(qw, LogicSignal::X);
        }
        else if (en == LogicSignal::Zero)
        {
            // EN = 0：保持
        }
        else if (!seq->q.AllKnown())
        {
            seq->q = LogicVector(qw, LogicSignal::X);
        }
        else
        {
            // EN = 1 / X / 悬空都按计数处理（悬空使能默认打开，画布上更直观）
            const unsigned long long next = (seq->q.ToUnsigned() + 1ULL) & MaskOfWidth(qw);
            seq->q = LogicVector::FromInt(static_cast<long long>(next), qw);
        }
        break;
    }

    default:
        break;
    }
}

}  // namespace sim
}  // namespace sf
