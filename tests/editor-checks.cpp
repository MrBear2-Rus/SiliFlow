#include "app/AppContext.h"
#include "canvas/CanvasRenderer.h"
#include "core/Command.h"
#include "core/Library.h"
#include "core/Project.h"
#include "core/TextConv.h"
#include "core/sim/SimEngine.h"
#include "core/sim/TruthTable.h"

#include <wx/init.h>
#include <wx/filename.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

#include <algorithm>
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
void CheckRecovery(const wxString& root, const wxString& fixture)
{
    AppContext context;
    if (!context.Initialize()) { Check("AS00", false, "Initialize application context"); return; }
    const wxString dir = wxFileName(root, "recovery").GetFullPath();
    const wxString formal = wxFileName(root, "formal.sfproj").GetFullPath();
    wxString error;

    Check("AS01", context.RecoveryFiles().Write(*context.Proj(), 60, dir, &error) &&
          context.RecoveryFiles().Snapshot().empty(), "Clean project produces no snapshot");
    context.NewProject();
    Check("AS03", context.Proj()->dirty && context.Proj()->path.empty() &&
          context.RecoveryFiles().Write(*context.Proj(), 60, dir, &error) &&
          wxFileExists(context.RecoveryFiles().Snapshot()), "Explicit new unsaved project has a recovery file");

    if (!context.OpenProject(fixture, &error) || !context.SaveProjectTo(formal, &error))
    {
        Check("AS02", false, "Prepare saved half-adder");
        return;
    }
    auto& project = *context.Proj();
    auto& sheet = *project.Top();
    const size_t historyStart = context.Undo().UndoCount();
    ScopeTransaction edit(sheet, &context.Undo(), context.Lib(), "change label");
    sheet.FindComponent(1)->label = "first";
    edit.Commit();
    auto& recovery = context.RecoveryFiles();
    std::string formalBefore, formalAfter;
    const bool readFormal = ReadProjectFile(formal, formalBefore, &error);
    const bool written = recovery.Write(project, 60, dir, &error);
    const wxString snapshot = recovery.Snapshot();
    const wxString entry = recovery.Entry();
    Check("AS02", readFormal && written && wxFileExists(snapshot) && wxFileExists(entry) &&
          wxFileName(snapshot).GetPath() == wxFileName(formal).GetPath(),
          "Edited saved project has a sibling recovery file and a local catalog entry");
    Check("AS04", project.dirty && project.path == formal, "Autosave preserves dirty and formal path");
    Check("AS05", context.Undo().UndoCount() == historyStart + 1, "Autosave leaves undo history unchanged");

    sheet.FindComponent(1)->label = "latest";
    std::string updated, afterFailure;
    Check("AS06", recovery.Write(project, 60, dir, &error) &&
          ReadProjectFile(snapshot, updated, &error) && Json::parse(updated)["project"] == project.ToJson(),
          "Second autosave contains the latest project data");
#ifdef __WXMSW__
    const HANDLE held = ::CreateFileW(snapshot.wc_str(), GENERIC_READ, FILE_SHARE_READ,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check("AS15", held != INVALID_HANDLE_VALUE && recovery.Write(project, 60, dir, &error),
          "Unchanged project does not attempt to replace a locked snapshot");
    sheet.FindComponent(1)->label = "blocked";
    const bool refused = !recovery.Write(project, 60, dir, &error);
    if (held != INVALID_HANDLE_VALUE) ::CloseHandle(held);
    Check("AS07", held != INVALID_HANDLE_VALUE && refused &&
          ReadProjectFile(snapshot, afterFailure, &error) && afterFailure == updated &&
          ReadProjectFile(formal, formalAfter, &error) && formalBefore == formalAfter,
          "Windows lock prevents replacement and preserves both previous files");
#endif
    const wxString invalidPath = wxFileName(wxFileName(root, "missing-parent").GetFullPath(), "bad.sfproj").GetFullPath();
    const Json beforeFailedSave = project.ToJson();
    Check("AS09", !context.SaveProjectTo(invalidPath, &error) && project.dirty && project.path == formal &&
          project.ToJson() == beforeFailedSave && wxFileExists(snapshot),
          "Failed formal save preserves project and recovery file");
    Check("AS09A", !context.OpenProject(invalidPath, &error) && context.Proj() == &project &&
          project.ToJson() == beforeFailedSave && wxFileExists(snapshot),
          "Failed open keeps current project and recovery file");

    const auto pendingWhileOwned = Recovery::Pending(dir);
    Check("AS14", std::find(pendingWhileOwned.begin(), pendingWhileOwned.end(), entry) == pendingWhileOwned.end(),
          "A live instance owns its snapshot");

    const wxString corrupt = wxFileName(dir, "snapshot-corrupt.sfproj.autosave").GetFullPath();
    const wxString badProject = wxFileName(root, "empty-sheets.sfproj").GetFullPath();
    Check("AS16", WriteProjectFileAtomically(badProject, R"({"sheets":[]})", &error) &&
          !project.Load(badProject, context.Lib(), &error) && project.ToJson() == beforeFailedSave &&
          project.path == formal && project.dirty, "Failed direct load preserves the existing Project object");
    Check("AS11", WriteProjectFileAtomically(corrupt, "{partial", &error) &&
          !context.RestoreProject(corrupt, &error) && context.Proj() == &project &&
          project.ToJson() == beforeFailedSave && Recovery::Discard(corrupt),
          "Corrupt recovery is rejected without replacing current project");

    wxString crashedSnapshot, crashedEntry;
    {
        Recovery simulatedCrash;
        Check("AS10A", simulatedCrash.Write(project, 60, dir, &error) &&
              (crashedSnapshot = simulatedCrash.Snapshot()) != snapshot &&
              !(crashedEntry = simulatedCrash.Entry()).empty(),
              "Two live sessions allocate distinct recovery files");
    }
    const auto pending = Recovery::Pending(dir);
    Check("AS10", std::find(pending.begin(), pending.end(), crashedEntry) != pending.end() &&
          context.RestoreProject(crashedEntry, &error) && context.Proj()->dirty &&
          context.Proj()->path == formal && context.Proj()->ToJson() == beforeFailedSave,
          "Recover valid project and connections while preserving original path and dirty state");

    Check("AS08", context.SaveProject(&error) && !context.Proj()->dirty && !wxFileExists(crashedSnapshot) && !wxFileExists(crashedEntry),
          "Successful formal save cleans its recovery file");
    context.NewProject();
    Check("AS13", recovery.Write(*context.Proj(), 0, dir, &error) && recovery.Snapshot().empty(),
          "Disabled autosave leaves no snapshot for a dirty project");
    Check("AS12", recovery.Write(*context.Proj(), 60, dir, &error) && !recovery.Snapshot().empty() &&
          recovery.Snapshot() != crashedSnapshot && !wxFileExists(snapshot),
          "Project switch keeps previous paths and recovery data isolated");
    recovery.Clear();
}

void CheckValidation(const wxString& root, const wxString& fixture)
{
    AppContext context;
    wxString error;
    if (!context.Initialize() || !context.OpenProject(fixture, &error))
    {
        Check("PV00", false, "Prepare validation fixture");
        return;
    }
    auto* current = context.Proj();
    current->MarkDirty();
    const Json original = current->ToJson();
    const wxString file = wxFileName(root, "invalid-project.sfproj").GetFullPath();
    const auto rejected = [&](const char* id, const std::string& bytes, const char* description)
    {
        error.clear();
        Check(id, WriteProjectFileAtomically(file, bytes, &error) &&
              !context.OpenProject(file, &error) && !error.empty() &&
              context.Proj() == current && context.Proj()->dirty && context.Proj()->ToJson() == original,
              description);
        // The baseline may accept invalid data. Reload so each case starts from the same state.
        if (context.Proj() != current || context.Proj()->ToJson() != original)
        {
            context.OpenProject(fixture, nullptr);
            current = context.Proj();
            current->MarkDirty();
        }
    };
    rejected("PV01", "{bad", "Reject malformed JSON and keep the current project");
    auto bad = original;
    bad["version"] = 99;
    rejected("PV02", bad.dump(), "Reject unsupported version");
    bad = original;
    bad["sheets"][0]["components"][1]["id"] = 1;
    rejected("PV03", bad.dump(), "Reject a duplicate component ID");
    bad = original;
    bad["sheets"][0]["components"][0].erase("id");
    rejected("PV04", bad.dump(), "Reject a missing component ID");
    bad = original;
    bad["sheets"][0]["components"][0]["type"] = "missing-definition";
    rejected("PV05", bad.dump(), "Reject unknown component type");
    for (const auto& [id, width] : {std::pair{"PV06", 0}, std::pair{"PV07", -1}, std::pair{"PV08", kMaxBusWidth + 1}})
    {
        bad = original;
        bad["sheets"][0]["components"][0]["width"] = width;
        rejected(id, bad.dump(), "Reject out-of-range component width");
    }
    bad = original;
    bad["sheets"][0]["wires"][1]["id"] = 1;
    rejected("PV09", bad.dump(), "Reject duplicate wire ID");
    bad = original;
    bad["sheets"][0]["wires"][0]["left"]["comp"] = 1000;
    rejected("PV10", bad.dump(), "Reject missing endpoint component");
    bad = original;
    bad["sheets"][0]["wires"][0]["left"]["pin"] = 200;
    rejected("PV11", bad.dump(), "Reject out-of-range pin index");
    bad = original;
    bad["sheets"].push_back(bad["sheets"][0]);
    rejected("PV12", bad.dump(), "Reject duplicate sheet name");
    bad = original;
    bad["sheets"][0]["wires"] = "not an array";
    rejected("PV13", bad.dump(), "Reject wrong structural field type");
    bad = original;
    bad["sheets"][0]["components"][0]["id"] = -1;
    rejected("PV17", bad.dump(), "Reject a negative component ID");
    bad = original;
    bad["sheets"][0]["components"][0]["id"] = 4294967297ULL;
    rejected("PV14", bad.dump(), "Reject oversized component ID before narrowing");

    const wxString snapshot = wxFileName(root, "invalid-snapshot.sfproj.autosave").GetFullPath();
    const Json envelope = {{"recoveryVersion", 1}, {"originalPath", ""}, {"project", bad}};
    const size_t undoCount = context.Undo().UndoCount();
    Check("PV18", WriteProjectFileAtomically(snapshot, envelope.dump(), &error) &&
          !context.RestoreProject(snapshot, &error) && context.Proj() == current &&
          current->ToJson() == original && context.Undo().UndoCount() == undoCount &&
          error.Contains("元件"), "Reject invalid recovery model with a contextual error and keep current state");
    auto legacy = original;
    legacy["version"] = 1;
    auto& sheet = legacy["sheets"][0];
    sheet.erase("nextCompId");
    sheet.erase("nextWireId");
    sheet["components"][0].erase("width");
    sheet["wires"][0]["left"]["comp"] = -1;
    sheet["wires"][0]["left"]["pin"] = -1;
    Project rebuilt;
    const bool loaded = rebuilt.FromJson(legacy, context.Lib(), &error);
    Check("PV15", loaded && rebuilt.Top()->FindComponent(1)->width == 1 &&
          rebuilt.Top()->wires[0]->left.compId == -1, "Legacy width default and dangling endpoint remain legal");
    if (loaded)
    {
        auto* added = rebuilt.Top()->AddComponent(*context.Lib()->Find("input"), Point(550, 500));
        auto* wire = rebuilt.Top()->AddWire(End(*added), End(*rebuilt.Top()->FindComponent(3)));
        Check("PV16", added->id == 7 && wire->id == 7, "Rebuild legacy allocators without collisions");
    }
}

void CheckTruthExport(Library& library, const wxString& root)
{
    const auto single = [&](int width, bool withOutput)
    {
        CircuitSheet sheet;
        auto* in = sheet.AddComponent(*library.Find("input"), Point(0, 0));
        in->width = width;
        in->Rebuild(*in->def);
        if (withOutput)
        {
            auto* out = sheet.AddComponent(*library.Find("output"), Point(100, 0));
            out->width = width;
            out->Rebuild(*out->def);
            sheet.AddWire(End(*in), End(*out));
        }
        return sim::TruthTable::Build(sheet);
    };
    const auto bus = single(3, true);
    Check("TT01", bus.ok && bus.RowCount() == 8 && bus.rows.back().outputs[0].ToText() == "111",
          "Multi-bit truth table propagates the full vector");
    const auto limit = single(12, true);
    Check("TT02", limit.ok && limit.RowCount() == 4096, "Twelve bits produce 4096 rows");
    Check("TT03", !single(13, true).ok, "Thirteen bits are rejected");
    Check("TT04", !sim::TruthTable::Build(CircuitSheet{}).ok, "No input is rejected");
    Check("TT05", !single(1, false).ok, "No output is rejected");

    sim::TruthTableResult result;
    result.ok = true;
    result.inputs = {{1, "English", 1}, {2, "中,文", 2}, {3, "双\"引号", 1}, {4, "两\n行", 1}};
    result.outputs = {{5, "重复", 1}, {6, "重复", 1}, {7, " ", 1}};
    result.rows = {{{LogicVector::FromText("0"), LogicVector::FromText("01"),
                    LogicVector::FromText("1"), LogicVector::FromText("0")},
                   {LogicVector::FromText("X"), LogicVector::FromText("Z"), LogicVector::FromText("1")}}};
    const wxString csv = sim::TruthTable::ToCsv(result);
    Check("TT06", csv.Contains("\"中,文[2]\"") && csv.Contains("\"双\"\"引号\"") &&
          csv.Contains("\"两\n行\""), "Quote comma quote and embedded line break with width suffix");
    Check("TT07", csv.Contains("重复 #5") && csv.Contains("重复 #6") && csv.Contains("#7") &&
          csv.Contains("0,01,1,0,X,Z,1"), "Identify duplicate or blank labels and preserve X and Z");

    wxString error;
    const wxString path = wxFileName(root, "truth-table.csv").GetFullPath();
    std::string bytes;
    const bool saved = sim::TruthTable::WriteCsv(result, path, &error);
    Check("TT08", saved && ReadProjectFile(path, bytes, &error) &&
          bytes == "\xEF\xBB\xBF" + ToUtf8(csv) && csv.EndsWith("\r\n"),
          "Export preserves UTF-8 BOM and CRLF records");
    const wxString invalid = wxFileName(wxFileName(root, "missing-csv-dir").GetFullPath(), "table.csv").GetFullPath();
    Check("TT09", !sim::TruthTable::WriteCsv(result, invalid, &error) && !error.empty() && !wxFileExists(invalid),
          "Missing destination directory reports an export failure");
#ifdef __WXMSW__
    const HANDLE held = ::CreateFileW(path.wc_str(), GENERIC_READ, FILE_SHARE_READ,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    const bool refused = !sim::TruthTable::WriteCsv(result, path, &error);
    if (held != INVALID_HANDLE_VALUE) ::CloseHandle(held);
    std::string afterFailure;
    Check("TT10", held != INVALID_HANDLE_VALUE && refused && !error.empty() &&
          ReadProjectFile(path, afterFailure, &error) && afterFailure == bytes,
          "Locked destination is preserved and failure is returned");
#endif

    AppContext context;
    if (!context.Initialize()) { Check("TT11", false, "Initialize state isolation fixture"); return; }
    auto& sheet = *context.Proj()->Top();
    auto* data = sheet.AddComponent(*context.Lib()->Find("input"), Point(10, 80));
    auto* clk = sheet.AddComponent(*context.Lib()->Find("clock"), Point(10, 260));
    auto* ff = sheet.AddComponent(*context.Lib()->Find("dff"), Point(260, 80));
    auto* out = sheet.AddComponent(*context.Lib()->Find("output"), Point(500, 80));
    sheet.AddWire(End(*data), End(*ff, 0));
    sheet.AddWire(End(*clk), End(*ff, 1));
    sheet.AddWire(End(*ff, 2), End(*out));
    {
        ScopeTransaction edit(sheet, &context.Undo(), context.Lib(), "rename input");
        data->label = "D";
        edit.Commit();
    }
    auto& engine = context.Sim();
    engine.Attach(&sheet);
    engine.SetForced(data->id, LogicVector::FromText("1"));
    engine.Tick();
    const auto before = sheet.ToJson();
    const auto ticks = engine.TickCount();
    const auto history = context.Undo().UndoCount();
    const auto table = sim::TruthTable::Build(sheet);
    LogicVector forced;
    Check("TT11", sim::TruthTable::HasSequentialComponents(sheet) && table.ok &&
          table.rows[0].outputs[0].ToText() == "0" && table.rows[1].outputs[0].ToText() == "0" &&
          sheet.ToJson() == before && history == 1 && context.Undo().UndoCount() == history &&
          engine.TickCount() == ticks && ticks == 1 && engine.PinSignal(ff->id, 2) == LogicSignal::One &&
          engine.ForcedValue(data->id, &forced) && forced.ToText() == "1",
          "Truth table uses power-on state and leaves live latch tick model and undo untouched");
}

void CheckExamples(Library& library, const wxString& directory)
{
    const auto level = [](int bit) { return bit ? LogicSignal::One : LogicSignal::Zero; };
    const auto check = [&](const char* id, const wxString& name, int inputs, int output, bool adder)
    {
        Project project;
        bool valid = project.Load(wxFileName(directory, name).GetFullPath(), &library);
        if (valid)
        {
            for (const auto& wire : project.Top()->wires)
                for (const auto& end : {wire->left, wire->right})
                {
                    const auto* part = project.Top()->FindComponent(end.compId);
                    valid = valid && part && end.pinIndex >= 0 &&
                            end.pinIndex < static_cast<int>(part->pins.size()) &&
                            part->PinPos(end.pinIndex) == end.pos;
                }
        }
        Check(id, valid, "Example loads and endpoints match actual pin coordinates");
        if (!valid) return;
        sim::SimEngine engine;
        engine.Attach(project.Top());
        engine.Evaluate();
        for (int row = 0; row < (1 << inputs); ++row)
        {
            int ones = 0;
            for (int i = 0; i < inputs; ++i)
            {
                const int bit = (row >> (inputs - i - 1)) & 1;
                ones += bit;
                engine.SetForced(i + 1, LogicVector::FromSignal(level(bit)));
            }
            const std::string caseId = std::string(id) + "-" + std::to_string(row);
            Check(caseId.c_str(), engine.PinSignal(output, 0) == level(adder ? ones % 2 : ones == 2) &&
                  (!adder || engine.PinSignal(output + 1, 0) == level(ones >= 2)),
                  "Example output matches its truth table row");
        }
    };
    check("EX-H", "half-adder.sfproj", 2, 5, true);
    check("EX-F", "full-adder.sfproj", 3, 5, true);
    check("EX-A", "basic-and.sfproj", 2, 4, false);

    // 4 位计数器示例：加载 + 端点对齐 + 4 拍递增 + 同步复位 + 复位释放后继续计数。
    {
        Project project;
        const wxString path = wxFileName(directory, "4位计数器.sfproj").GetFullPath();
        bool valid = project.Load(path, &library) && project.Top() != nullptr;
        if (valid)
        {
            for (const auto& wire : project.Top()->wires)
                for (const auto& end : {wire->left, wire->right})
                {
                    const auto* part = project.Top()->FindComponent(end.compId);
                    valid = valid && part && end.pinIndex >= 0 &&
                            end.pinIndex < static_cast<int>(part->pins.size()) &&
                            part->PinPos(end.pinIndex) == end.pos;
                }
        }
        Check("EX-C", valid, "4 位计数器示例加载且端点坐标与引脚一致");
        if (valid)
        {
            // 引脚约定见 docs/S2S3-时序与真值表.md：counter 的 Q 是第 4 个引脚（下标 3），
            // RST 输入端口是 3 号元件、它的输出是下标 0 的引脚。
            constexpr int kCounter = 4;
            constexpr int kCounterQ = 3;
            constexpr int kResetPort = 3;
            sim::SimEngine engine;
            engine.Attach(project.Top());
            engine.Evaluate();
            bool counting = true;
            for (int n = 1; n <= 4; ++n)
            {
                engine.Tick();
                counting = counting &&
                           engine.PinValue(kCounter, kCounterQ).ToUnsigned() == static_cast<unsigned long long>(n);
            }
            Check("EX-C-count", counting, "4 位计数器示例连续 4 拍从 0 递增到 4");

            engine.SetForced(kResetPort, LogicVector::FromSignal(level(1)));
            engine.Tick();
            const bool cleared = engine.PinValue(kCounter, kCounterQ).ToUnsigned() == 0;
            Check("EX-C-reset", cleared, "4 位计数器示例 RST 拉高后一拍同步清零");

            engine.SetForced(kResetPort, LogicVector::FromSignal(level(0)));
            engine.Tick();
            Check("EX-C-resume", engine.PinValue(kCounter, kCounterQ).ToUnsigned() == 1,
                  "4 位计数器示例复位释放后下一拍从 1 重新计数");
        }
    }
}
}

int main(int argc, char** argv)
{
    if (argc != 3 && argc != 4) return 2;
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
    if (argc == 4)
    {
        CheckRecovery(wxFileName(wxString::FromUTF8(argv[1])).GetPath(), wxString::FromUTF8(argv[2]));
        CheckExamples(*lib, wxString::FromUTF8(argv[3]));
        CheckValidation(wxFileName(wxString::FromUTF8(argv[1])).GetPath(), wxString::FromUTF8(argv[2]));
        CheckTruthExport(*lib, wxFileName(wxString::FromUTF8(argv[1])).GetPath());
    }
    return failed == 0 ? 0 : 1;
}
