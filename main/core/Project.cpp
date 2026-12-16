#include "Project.h"

#include "Library.h"

#include <wx/file.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

#include <climits>
#include <cstdint>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace sf
{

/// 读取整个文件为字符串。失败返回 false。
bool ReadProjectFile(const wxString& path, std::string& out, wxString* err)
{
    if (!wxFileExists(path))
    {
        if (err != nullptr) *err = "文件不存在：" + path;
        return false;
    }

    wxFile file;
    if (!file.Open(path, wxFile::read))
    {
        if (err != nullptr) *err = "无法打开文件：" + path;
        return false;
    }

    const wxFileOffset len = file.Length();
    if (len < 0 || static_cast<unsigned long long>(len) > out.max_size())
    {
        if (err != nullptr) *err = "无法读取文件长度：" + path;
        return false;
    }
    out.resize(static_cast<size_t>(len));
    if (len > 0 && file.Read(out.data(), out.size()) != len)
    {
        if (err != nullptr) *err = "读取不完整：" + path;
        return false;
    }
    return true;
}

bool WriteProjectFileAtomically(const wxString& path, const std::string& text, wxString* err)
{
    // A sibling temporary file keeps the final rename on the same volume.
    wxFile file;
    const wxString temp = wxFileName::CreateTempFileName(path + ".pending-", &file);
    if (temp.IsEmpty())
    {
        if (err != nullptr) *err = "无法创建临时文件：" + path;
        return false;
    }

    const bool written = file.Write(text.data(), text.size()) == text.size() && file.Flush();
    const bool closed = file.Close();
    std::string check;
    bool replaced = false;
    if (written && closed && ReadProjectFile(temp, check, nullptr) && check == text)
    {
#ifdef __WXMSW__
        replaced = ::MoveFileExW(temp.wc_str(), path.wc_str(),
                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        replaced = wxRenameFile(temp, path, true);
#endif
    }
    if (!replaced)
    {
        wxRemoveFile(temp);
        if (err != nullptr) *err = "未能完整写入或替换文件：" + path;
    }
    return replaced;
}

// -----------------------------------------------------------------------------
//  图纸管理
// -----------------------------------------------------------------------------
CircuitSheet* Project::Top()
{
    if (CircuitSheet* s = Sheet(topSheetName)) return s;
    return sheets.empty() ? nullptr : sheets.front().get();
}

const CircuitSheet* Project::Top() const
{
    if (const CircuitSheet* s = Sheet(topSheetName)) return s;
    return sheets.empty() ? nullptr : sheets.front().get();
}

CircuitSheet* Project::Sheet(const wxString& name) const
{
    for (const auto& s : sheets)
        if (s->name == name) return s.get();
    return nullptr;
}

CircuitSheet* Project::Active()
{
    if (CircuitSheet* s = Sheet(activeSheetName)) return s;
    return Top();
}

const CircuitSheet* Project::Active() const
{
    if (const CircuitSheet* s = Sheet(activeSheetName)) return s;
    return Top();
}

wxString Project::UniqueSheetName(const wxString& base) const
{
    if (Sheet(base) == nullptr) return base;

    for (int i = 2; i < 10000; ++i)
    {
        const wxString candidate = wxString::Format("%s%d", base, i);
        if (Sheet(candidate) == nullptr) return candidate;
    }
    return base + "_x";
}

CircuitSheet* Project::AddSheet(const wxString& name)
{
    auto sheet = std::make_unique<CircuitSheet>();
    sheet->name = UniqueSheetName(name.IsEmpty() ? wxString("sheet") : name);

    CircuitSheet* raw = sheet.get();
    sheets.push_back(std::move(sheet));
    MarkDirty();
    return raw;
}

bool Project::RemoveSheet(const wxString& name)
{
    auto it = std::find_if(sheets.begin(), sheets.end(),
                           [&name](const std::unique_ptr<CircuitSheet>& s) { return s->name == name; });
    if (it == sheets.end()) return false;

    sheets.erase(it);
    if (topSheetName == name && !sheets.empty()) topSheetName = sheets.front()->name;
    if (activeSheetName == name && !sheets.empty()) activeSheetName = sheets.front()->name;

    MarkDirty();
    return true;
}

wxString Project::DisplayName() const
{
    wxString base = name;
    if (!path.IsEmpty()) base = wxFileName(path).GetFullName();

    return wxString::Format("%s%s", base, dirty ? " *" : "");
}

// -----------------------------------------------------------------------------
//  生命周期
// -----------------------------------------------------------------------------
std::unique_ptr<Project> Project::CreateNew(Library* library)
{
    auto p = std::make_unique<Project>();
    p->library = library;
    p->name = "未命名";
    p->topSheetName = "main";

    CircuitSheet* sheet = p->AddSheet("main");
    p->activeSheetName = sheet->name;
    return p;
}

Json Project::ToJson() const
{
    Json j;
    j["format"] = "siliFlow-project";
    j["version"] = 2;  // v2 起元件带位宽（width）
    j["name"] = ToUtf8(name);
    j["top"] = ToUtf8(topSheetName);
    if (!linkedVerilogPath.IsEmpty()) j["linkedVerilog"] = ToUtf8(linkedVerilogPath);
    j["lastVerilogSync"] = static_cast<long long>(lastVerilogSync.GetValue());

    Json arr = Json::array();
    for (const auto& s : sheets) arr.push_back(s->ToJson());
    j["sheets"] = arr;

    return j;
}

namespace
{
bool Invalid(wxString* error, const wxString& context, const wxString& reason)
{
    if (error != nullptr) *error = context + "：" + reason;
    return false;
}

bool InRange(const Json& value, int64_t min, int64_t max)
{
    if (value.is_number_unsigned())
    {
        return value.get<uint64_t>() <= static_cast<uint64_t>(max) &&
               (min <= 0 || value.get<uint64_t>() >= static_cast<uint64_t>(min));
    }
    return value.is_number_integer() && value.get<int64_t>() >= min && value.get<int64_t>() <= max;
}

bool IntegerField(const Json& object, const char* key, int64_t min, int64_t max, bool required = false)
{
    const auto field = object.find(key);
    return field == object.end() ? !required : InRange(*field, min, max);
}

bool StringField(const Json& object, const char* key)
{
    return !object.contains(key) || object[key].is_string();
}

bool PointField(const Json& object, const char* key)
{
    if (!object.contains(key)) return true;
    const auto& value = object[key];
    return value.is_object() && IntegerField(value, "x", INT_MIN, INT_MAX, true) &&
           IntegerField(value, "y", INT_MIN, INT_MAX, true);
}

bool ValidateSheet(const Json& data, const Library* library, const wxString& where, wxString* error)
{
    if (!data.is_object() || !StringField(data, "name"))
        return Invalid(error, where, "图纸须为对象，名称须为字符串");
    for (const char* key : {"components", "wires", "annotations"})
        if (data.contains(key) && !data[key].is_array())
            return Invalid(error, where, wxString::FromUTF8(key) + " 必须是数组");
    for (const char* key : {"nextCompId", "nextWireId"})
        if (!IntegerField(data, key, 1, INT_MAX - 1))
            return Invalid(error, where, wxString::FromUTF8(key) + " 必须是有效的正整数");

    std::unordered_set<int> ids;
    if (data.contains("components"))
    {
        for (const auto& part : data["components"])
        {
            if (!part.is_object() || !IntegerField(part, "id", 1, INT_MAX - 2, true))
                return Invalid(error, where, "元件 id 缺失或超出允许范围");
            const int id = part["id"].get<int>();
            const wxString item = where + wxString::Format(" / 元件 %d", id);
            if (!ids.insert(id).second) return Invalid(error, item, "重复的 id");
            const wxString type = GetStr(part, "type");
            if (type.empty() || library == nullptr || library->Find(type) == nullptr)
                return Invalid(error, item, "未知或缺失的元件定义 type：" + type);
            if (!IntegerField(part, "width", 1, kMaxBusWidth))
                return Invalid(error, item, wxString::Format("width 必须为 1 至 %d 的整数", kMaxBusWidth));
            for (const char* key : {"x", "y", "rotation"})
                if (!IntegerField(part, key, INT_MIN, INT_MAX))
                    return Invalid(error, item, wxString::FromUTF8(key) + " 必须是整数");
            if (!StringField(part, "label") || !StringField(part, "value") ||
                (part.contains("mirrored") && !part["mirrored"].is_boolean() &&
                 !InRange(part["mirrored"], 0, 1)))
                return Invalid(error, item, "label、value 或 mirrored 类型不正确");
        }
    }

    ids.clear();
    if (data.contains("wires"))
    {
        for (const auto& wire : data["wires"])
        {
            if (!wire.is_object() || !IntegerField(wire, "id", 1, INT_MAX - 2, true))
                return Invalid(error, where, "导线 id 缺失或超出允许范围");
            const int id = wire["id"].get<int>();
            const wxString item = where + wxString::Format(" / 导线 %d", id);
            if (!ids.insert(id).second) return Invalid(error, item, "重复的 id");
            for (const char* key : {"left", "right"})
            {
                if (!wire.contains(key)) return Invalid(error, item, wxString::FromUTF8(key) + " 缺失");
                const auto& end = wire[key];
                if (!end.is_object() || !IntegerField(end, "comp", -1, INT_MAX - 2, true) ||
                    !IntegerField(end, "pin", -1, INT_MAX - 2, true) || !PointField(end, "pos"))
                    return Invalid(error, item, wxString::FromUTF8(key) + " 端点字段无效");
            }
            if (!IntegerField(wire, "strokeWidth", 1, INT_MAX) || !StringField(wire, "signal"))
                return Invalid(error, item, "strokeWidth 或 signal 字段无效");
            if (wire.contains("signal"))
            {
                const auto& signal = wire["signal"];
                if (signal != "0" && signal != "1" && signal != "X" && signal != "Z")
                    return Invalid(error, item, "signal 必须是 0、1、X 或 Z");
            }
            if (!wire.contains("points")) continue;
            if (!wire["points"].is_array()) return Invalid(error, item, "points 必须是数组");
            for (const auto& point : wire["points"])
                if (!point.is_object() || !PointField(point, "pos") ||
                    !IntegerField(point, "x", INT_MIN, INT_MAX) || !IntegerField(point, "y", INT_MIN, INT_MAX) ||
                    !IntegerField(point, "type", 0, static_cast<int>(CPType::Branch)))
                    return Invalid(error, item, "points 中的坐标或类型无效");
        }
    }

    if (data.contains("annotations"))
        for (const auto& annotation : data["annotations"])
        {
            const wxString kind = GetStr(annotation, "type");
            if (kind != "line" && kind != "rect" && kind != "circle" && kind != "arc" &&
                kind != "bezier" && kind != "poly" && kind != "text")
                return Invalid(error, where, "图元 annotations 含有未知或缺失的类型");
        }
    return true;
}

bool ValidateEndpoints(const CircuitSheet& sheet, const wxString& where, wxString* error)
{
    std::unordered_map<int, const ComponentInstance*> parts;
    for (const auto& part : sheet.components) parts.emplace(part->id, part.get());

    for (const auto& wire : sheet.wires)
        for (const auto& [side, end] : {std::pair{"left", &wire->left}, std::pair{"right", &wire->right}})
        {
            if (end->compId == -1 && end->pinIndex == -1) continue;
            const auto found = parts.find(end->compId);
            if (found == parts.end() || end->pinIndex < 0 ||
                static_cast<size_t>(end->pinIndex) >= found->second->pins.size())
                return Invalid(error, where + wxString::Format(" / 导线 %d", wire->id),
                               wxString::FromUTF8(side) + wxString::Format(" 引用了无效的元件 %d 或引脚 %d",
                                                                         end->compId, end->pinIndex));
        }
    return true;
}
} // namespace

bool Project::FromJson(const Json& j, Library* lib, wxString* err)
{
    if (!j.is_object()) return Invalid(err, "工程", "根节点须为对象");
    if (!StringField(j, "format") || GetStr(j, "format", "siliFlow-project") != "siliFlow-project")
        return Invalid(err, "工程", "format 不是 siliFlow-project");
    // Historical v1 files omit the format version and instance width.
    if (!IntegerField(j, "version", 1, 2))
        return Invalid(err, "工程", "version 无效，仅支持版本 1 和 2");
    if (!StringField(j, "name") || !StringField(j, "top") || !StringField(j, "linkedVerilog") ||
        !IntegerField(j, "lastVerilogSync", INT64_MIN, INT64_MAX))
        return Invalid(err, "工程", "名称、顶层图纸或 Verilog 元数据类型无效");
    if (!j.contains("sheets") || !j["sheets"].is_array() || j["sheets"].empty())
        return Invalid(err, "工程", "sheets 须为非空图纸数组");

    Project candidate;
    candidate.path = path;
    candidate.library = lib;
    candidate.name = GetStr(j, "name", "未命名");
    candidate.linkedVerilogPath = GetStr(j, "linkedVerilog");
    if (j.contains("lastVerilogSync")) candidate.lastVerilogSync = wxLongLong(j["lastVerilogSync"].get<int64_t>());

    std::set<wxString> names;
    for (const auto& data : j["sheets"])
    {
        const wxString name = GetStr(data, "name", "main");
        const wxString where = wxString::Format("图纸 %zu", candidate.sheets.size() + 1) + " / " + name;
        if (wxString(name).Trim().Trim(false).empty() || !names.insert(name).second)
            return Invalid(err, where, "名称为空或重复");
        if (!ValidateSheet(data, lib, where, err)) return false;
        auto sheet = std::make_unique<CircuitSheet>();
        sheet->FromJson(data, lib);
        if (!ValidateEndpoints(*sheet, where, err)) return false;
        candidate.sheets.push_back(std::move(sheet));
    }

    candidate.topSheetName = GetStr(j, "top", candidate.sheets.front()->name);
    if (candidate.Sheet(candidate.topSheetName) == nullptr)
        return Invalid(err, "工程", "top 引用了不存在的图纸：" + candidate.topSheetName);
    candidate.activeSheetName = candidate.topSheetName;
    *this = std::move(candidate);
    return true;
}

bool Project::Save(const wxString& savePath, wxString* err)
{
    const wxString savedName = name.IsEmpty() || name == "未命名" ? wxFileName(savePath).GetName() : name;
    Json saved = ToJson();
    saved["name"] = ToUtf8(savedName);
    if (!WriteProjectFileAtomically(savePath, saved.dump(2), err)) return false;

    path = savePath;
    name = savedName;
    MarkClean();
    return true;
}

bool Project::Load(const wxString& loadPath, Library* lib, wxString* err)
{
    std::string text;
    if (!ReadProjectFile(loadPath, text, err)) return false;

    Project loaded;
    try
    {
        if (!loaded.FromJson(Json::parse(text), lib, err)) return false;
    }
    catch (const std::exception& e)
    {
        if (err != nullptr) *err = wxString("工程解析失败：") + e.what();
        return false;
    }

    loaded.path = loadPath;
    if (loaded.name.IsEmpty() || loaded.name == "未命名") loaded.name = wxFileName(loadPath).GetName();
    *this = std::move(loaded);
    return true;
}

}  // namespace sf
