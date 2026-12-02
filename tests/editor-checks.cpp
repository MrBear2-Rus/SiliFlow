#include "canvas/CanvasRenderer.h"
#include "core/Command.h"
#include "core/Library.h"
#include "core/Project.h"
#include "core/TextConv.h"
#include "core/sim/SimEngine.h"

#include <wx/init.h>

#include <cmath>
#include <iostream>

using namespace sf;

namespace
{
int failed = 0;

void Check(const char* id, bool passed, const char* description)
{
    std::cout << id << ',' << (passed ? "PASS" : "FAIL") << ',' << description << '\n';
    failed += !passed;
}

void Zoom(ViewInfo& view, double scale, const Point& anchor)
{
    view.SetScaleAt(scale, anchor);
}

wxColour WireColour(const LogicVector* simulated, LogicSignal fallback)
{
    return CanvasRenderer::WireColour(simulated, fallback);
}

WireEndpoint End(const ComponentInstance& part, int pin = 0)
{
    WireEndpoint value;
    value.compId = part.id;
    value.pinIndex = pin;
    value.pos = part.PinPos(pin);
    return value;
}

void CheckView()
{
    ViewInfo view;
    view.offset.x = 40;
    view.offset.y = 40;
    view.scale = 0.6;
    const Point anchor(118, 213);
    const double canvasX = (anchor.x - view.offset.x) / view.scale;
    const double canvasY = (anchor.y - view.offset.y) / view.scale;
    Zoom(view, 2.4, anchor);
    Check("V01", std::abs(canvasX * view.scale + view.offset.x - anchor.x) < 1e-9 &&
                 std::abs(canvasY * view.scale + view.offset.y - anchor.y) < 1e-9,
          "Fractional canvas anchor stays under the cursor");
    for (int i = 0; i < 25; ++i)
    {
        Zoom(view, 0.6, anchor);
        Zoom(view, 2.4, anchor);
    }
    Zoom(view, 0.6, anchor);
    Check("V02", std::abs(view.offset.x - 40.0) < 1e-9 && std::abs(view.offset.y - 40.0) < 1e-9,
          "Repeated inverse zooms restore the original projection");
    view.offset.x -= 73;
    view.offset.y += 17;
    Zoom(view, 4.0, Point(-19, 70));
    const Point sample(-26, 127);
    Check("V03", view.DeviceToCanvas(view.CanvasToDevice(sample)) == sample,
          "Negative canvas coordinate round trips after pan and zoom");
    const Point center(483, 327);
    const double centerX = (center.x - view.offset.x) / view.scale;
    const double centerY = (center.y - view.offset.y) / view.scale;
    Zoom(view, 1.0, center);
    Check("V04", std::abs(centerX + view.offset.x - center.x) < 1e-9 &&
                 std::abs(centerY + view.offset.y - center.y) < 1e-9,
          "Reset to 100 percent retains the viewport center");
}

void CheckColours(const Library& lib)
{
    Check("S01", WireColour(nullptr, LogicSignal::One) == palette::kLogicOne &&
                 WireColour(nullptr, LogicSignal::Z) == palette::kWireIdle,
          "Unsimulated wires retain model fallback colours");
    CircuitSheet sheet;
    const auto* input = sheet.AddComponent(*lib.Find("input"), Point(0, 0));
    const auto* output = sheet.AddComponent(*lib.Find("output"), Point(200, 0));
    const int wireId = sheet.AddWire(End(*input), End(*output))->id;
    sim::SimEngine engine;
    engine.Attach(&sheet);
    engine.Evaluate();
    struct LevelCase { const char* id; LogicSignal signal; wxColour colour; };
    const LevelCase levels[] = {
        {"S02", LogicSignal::Zero, palette::kLogicZero}, {"S03", LogicSignal::One, palette::kLogicOne},
        {"S04", LogicSignal::X, palette::kLogicX}, {"S05", LogicSignal::Z, palette::kLogicZ},
    };
    for (const auto& test : levels)
    {
        engine.SetForced(input->id, LogicVector::FromSignal(test.signal));
        LogicVector actual;
        const bool available = engine.TryWireValue(wireId, actual);
        Check(test.id, available && actual.Width() == 1 && actual.Bit(0) == test.signal &&
                       WireColour(&actual, LogicSignal::Z) == test.colour,
              "Reported scalar simulation level maps to the matching legend colour");
    }
    const auto knownBus = LogicVector::FromText("0101");
    const auto floatingBus = LogicVector::FromText("0Z1Z");
    const auto unknownBus = LogicVector::FromText("0X1Z");
    Check("S06", WireColour(&knownBus, LogicSignal::One) == palette::kWireIdle &&
                 WireColour(&floatingBus, LogicSignal::One) == palette::kWireIdle,
          "Known and high impedance bus bits use the neutral bus colour");
    Check("S07", WireColour(&unknownBus, LogicSignal::Z) == palette::kLogicX,
          "An unknown bit highlights a bus");
}

void CheckHistory(const Library& lib)
{
    CircuitSheet first;
    CircuitSheet second;
    first.name = "A";
    second.name = "B";
    second.AddComponent(*lib.Find("clock"), Point(500, 300));
    const auto otherBefore = second.ToJson();
    UndoStack history;
    ScopeTransaction move(first, &history, &lib, "place");
    first.AddComponent(*lib.Find("and"), Point(10, 20));
    move.Commit();
    first.name = "renamed";
    const bool crossUndo = history.Undo(second);
    Check("U01", !crossUndo && second.ToJson() == otherBefore && history.UndoCount() == 1,
          "Undo on the other sheet preserves its data and the undo entry");

    UndoStack redo;
    ScopeTransaction insertion(first, &redo, &lib, "place");
    const int id = first.AddComponent(*lib.Find("xor"), Point(90, 70))->id;
    insertion.Commit();
    first.name = "renamed again";
    const bool rightUndo = redo.Undo(first);
    Check("U02", rightUndo && first.FindComponent(id) == nullptr && first.name == "renamed again",
          "Owner undo restores its edit and preserves a later sheet rename");
    const auto beforeRedo = second.ToJson();
    const bool crossRedo = redo.Redo(second);
    Check("U03", !crossRedo && second.ToJson() == beforeRedo && redo.RedoCount() == 1,
          "Redo on the other sheet preserves its data and the redo entry");
    Check("U04", redo.Redo(first) && first.FindComponent(id) != nullptr && first.name == "renamed again",
          "Owner redo restores the edit to the original sheet");
    ScopeTransaction another(second, &redo, &lib, "place on B");
    second.AddComponent(*lib.Find("input"), Point(230, 70));
    another.Commit();
    redo.ForgetSheet(second);
    Check("U05", redo.UndoCount() == 1 && redo.CanUndo(first) && redo.Undo(first),
          "Removing a sheet forgets its undo entries and preserves other history");
    ScopeTransaction removal(second, &redo, &lib, "redo on B");
    second.AddComponent(*lib.Find("input"), Point(330, 70));
    removal.Commit();
    const bool undoSecond = redo.Undo(second);
    redo.ForgetSheet(second);
    Check("U06", undoSecond && redo.RedoCount() == 0 && !redo.Redo(second),
          "Removing a sheet forgets its redo entries");
}

void CheckEditing(Library& lib, const wxString& path)
{
    auto project = Project::CreateNew(&lib);
    CircuitSheet* sheet = project->Top();
    auto* part = sheet->AddComponent(*lib.Find("and"), Point(100, 100));
    const int partId = part->id;
    const auto* input = sheet->AddComponent(*lib.Find("input"), Point(10, 100));
    const int wireId = sheet->AddWire(End(*input), End(*part, 1))->id;
    const auto before = sheet->ToJson();
    UndoStack history;
    ScopeTransaction movement(*sheet, &history, &lib, "move");
    for (int x = 110; x <= 150; x += 10)
    {
        part->pos.x = x;
        sheet->SyncWireEndpoints(partId);
    }
    movement.Commit();
    const auto after = sheet->ToJson();
    Check("E01", history.UndoCount() == 1 && sheet->FindWire(wireId)->right.pos == part->PinPos(1),
          "Multiple model positions in one gesture synchronize the endpoint and create one entry");
    const bool recovered = history.Undo(*sheet) && sheet->ToJson() == before &&
                           history.Redo(*sheet) && sheet->ToJson() == after;
    Check("E02", recovered, "One undo and redo recover the complete gesture and wire");
    part = sheet->FindComponent(partId);
    part->rotation = 1;
    part->mirrored = true;
    sheet->SyncWireEndpoints(partId);
    const Point transformed = part->PinPos(1);
    WireEndpoint snapped;
    Check("E03", sheet->FindWire(wireId)->right.pos == transformed &&
                 sheet->SnapToPin(transformed, 2, snapped) && snapped.compId == partId && snapped.pinIndex == 1,
          "Rotation and mirror keep the connected pin in sync and hittable");
    wxString error;
    Project reopened;
    const bool loaded = project->Save(path, &error) && reopened.Load(path, &lib, &error);
    Check("E04", loaded && reopened.Top() != nullptr && reopened.Top()->ToJson() == sheet->ToJson(),
          "Saving and reopening preserves the transformed part and connected wire");
    Check("E05", sheet->RemoveComponent(partId) && sheet->FindWire(wireId) == nullptr,
          "Deleting the component removes its attached wire");
}
void CheckHalfAdder(Library& lib, const wxString& path)
{
    Project project;
    wxString error;
    if (!project.Load(path, &lib, &error) || project.Top() == nullptr)
    {
        Check("H00", false, "Load the half-adder acceptance fixture");
        return;
    }
    CircuitSheet* sheet = project.Top();
    sim::SimEngine engine;
    engine.Attach(sheet);
    engine.Evaluate();
    struct Inputs { const char* id; bool a; bool b; bool sum; bool carry; };
    const Inputs cases[] = {
        {"H01", false, false, false, false}, {"H02", false, true, true, false},
        {"H03", true, false, true, false}, {"H04", true, true, false, true},
    };
    for (const auto& test : cases)
    {
        const auto level = [](bool high) { return high ? LogicSignal::One : LogicSignal::Zero; };
        engine.SetForced(1, LogicVector::FromSignal(level(test.a)));
        engine.SetForced(2, LogicVector::FromSignal(level(test.b)));
        Check(test.id, engine.PinSignal(5, 0) == level(test.sum) &&
                       engine.PinSignal(6, 0) == level(test.carry),
              "Half-adder fixture preserves SUM and CARRY for the selected input pair");
    }
}
}


int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    wxInitializer wx;
    if (!wx.IsOk()) return 3;
    UseUtf8NarrowStrings();
    auto lib = Library::CreateBuiltin();
    std::cout << "case,result,assertion\n";
    CheckView();
    CheckColours(*lib);
    CheckHistory(*lib);
    CheckEditing(*lib, wxString::FromUTF8(argv[1]));
    CheckHalfAdder(*lib, wxString::FromUTF8(argv[2]));
    return failed == 0 ? 0 : 1;
}
