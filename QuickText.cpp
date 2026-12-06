// QuickText – EuroScope plugin: a movable panel on the radar screen with alias buttons.
//
// Groups (DEL, GND, TWR, ...) are built from the sections of the vACC alias.txt
// (";*** DELIVERY ***", ...). Clicking a group opens a grid of its aliases next to the
// panel; clicking an alias types it into the EuroScope command line followed by a space,
// so EuroScope expands it with the selected aircraft's data.
// EN/PL in the header switches between ".ifr" and "..ifr" (Polish variants).
//
// QuickText.txt next to the DLL:
//   alias_file = ..\..\Alias\alias.txt        (optional, default shown)
//   group CDM = cdminfo, eobt, tobt           (custom group made of aliases, moved out of
//                                              their sections; CDM exists by default)
//   Label = text                              (buttons of the FAV group)
// Commands:  .qt reload   .qt

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#pragma warning(push, 0)  // the SDK header is noisy at /W4
#include "EuroScopePlugIn.h"
#pragma warning(pop)

using namespace EuroScopePlugIn;

namespace {

const char* kName = "QuickText";
const char* kVersion = "1.0.2";

struct Item {
    std::string label;
    std::string typeEn, typePl;  // what gets typed
    std::string tipEn, tipPl;    // full text shown as tooltip
    bool hasPl = false;
};

struct Group {
    std::string code;   // DEL, GND, ...
    std::string title;  // shown as tooltip
    std::vector<Item> items;
};

std::vector<Group> g_groups;
std::string g_aliasFile;
std::string g_loadInfo;

// ------------------------------------------------------------------ helpers
std::string DllDir() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&DllDir), &self);
    char path[MAX_PATH] = {};
    GetModuleFileNameA(self, path, MAX_PATH);
    std::string s(path);
    return s.substr(0, s.find_last_of("\\/") + 1);
}

std::string Trim(const std::string& s) {
    const char* ws = " \t\r\n";
    size_t a = s.find_first_not_of(ws);
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(ws);
    return s.substr(a, b - a + 1);
}

std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}

// Internally every string is UTF-8. Files may be ANSI (alias.txt from AeroNav) or UTF-8.
std::wstring Widen(const std::string& s, UINT cp = CP_UTF8) {
    int n = MultiByteToWideChar(cp, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    if (n) MultiByteToWideChar(cp, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string Narrow(const std::wstring& w, UINT cp = CP_UTF8) {
    int n = WideCharToMultiByte(cp, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    if (n) WideCharToMultiByte(cp, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

std::string ToUtf8(const std::string& raw) {
    if (raw.empty() ||
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.c_str(), static_cast<int>(raw.size()), nullptr, 0) > 0)
        return raw;
    return Narrow(Widen(raw, CP_ACP));
}

std::string ToAnsi(const std::string& utf8) { return Narrow(Widen(utf8), CP_ACP); }

std::string FullPath(const std::string& p) {
    char buf[MAX_PATH] = {};
    std::string in = (p.size() > 1 && (p[1] == ':' || p[0] == '\\')) ? p : DllDir() + p;
    GetFullPathNameA(in.c_str(), MAX_PATH, buf, nullptr);
    return buf;
}

// section of the EPWW alias file -> short code + description
struct SectionName { const char* code; const char* title; };
SectionName NameFor(const std::string& section) {
    static const std::map<std::string, SectionName> names = {
        {"DELIVERY", {"DEL", "Delivery – clearances"}},
        {"GROUND", {"GND", "Ground – pushback, taxi"}},
        {"TWR", {"TWR", "Tower – take-off, landing"}},
        {"RADAR", {"RAD", "Radar – APP / ACC"}},
        {"VFR", {"VFR", "VFR flights"}},
        {"GENERAL", {"GEN", "General"}},
        {"HELP AND ADDITIONAL", {"HELP", "Help and additional messages"}},
        {"AUTO", {"AUTO", "Aliases with a parameter ($1)"}},
    };
    auto it = names.find(Upper(section));
    if (it != names.end()) return it->second;
    return {nullptr, nullptr};
}

const std::vector<std::string> kOrder = {"FAV", "DEL", "CDM", "GND", "TWR", "RAD", "VFR", "GEN", "HELP", "AUTO"};
const char* kDefaultCdm = "cdminfo, eobt, tobt, tsat, vdgs, flscdm, flsnra";

// ------------------------------------------------------------------ loading
void WriteDefaultConfig(const std::string& file) {
    std::ofstream out(file);
    out << "# QuickText\n"
           "# Groups are built automatically from the sections of the vACC alias file.\n"
           "# Path to the alias file (relative to this folder, or absolute):\n"
           "alias_file = ..\\..\\Alias\\alias.txt\n"
           "\n"
           "# Custom group made of aliases (moved out of their sections):  group CODE = alias, alias\n"
           "group CDM = " << kDefaultCdm << "\n"
           "\n"
           "# FAV - your own buttons:   Label = text\n"
           "# The text is typed into the command line, followed by a space.\n"
           "# After editing, type in EuroScope:  .qt reload\n"
           "IFR     = .ifr\n"
           "IFR PL  = ..ifr\n"
           "RDY CPY = .rdclr\n"
           "RBC     = .rbc\n"
           "NO FP   = .nofp\n";
}

Group& GroupByCode(const std::string& code, const std::string& title) {
    for (Group& g : g_groups)
        if (g.code == code) return g;
    g_groups.push_back({code, title, {}});
    return g_groups.back();
}

// custom: group code -> alias names (lower case), in the order given
void LoadAliasFile(const std::string& file, const std::vector<std::pair<std::string, std::vector<std::string>>>& custom) {
    std::ifstream in(file);
    if (!in) {
        g_loadInfo += " | alias file not found: " + file;
        return;
    }
    std::map<std::string, std::string> pl;               // name -> Polish text
    std::vector<std::pair<std::string, std::string>> en;  // file order: name, text
    std::vector<std::string> sectionOf;
    std::string section = "Other", line;
    while (std::getline(in, line)) {
        std::string t = Trim(ToUtf8(line));
        if (t.empty()) continue;
        if (t[0] == ';') {
            size_t a = t.find("***"), b = t.rfind("***");
            if (a != std::string::npos && b > a) {
                std::string s = Trim(t.substr(a + 3, b - a - 3));
                if (!s.empty()) section = s;
            }
            continue;
        }
        if (t[0] != '.') continue;
        size_t sp = t.find_first_of(" \t");
        if (sp == std::string::npos) continue;
        std::string name = t.substr(0, sp), text = Trim(t.substr(sp + 1));
        if (name.rfind("..", 0) == 0) {
            pl[Lower(name.substr(2))] = text;
        } else {
            en.emplace_back(name.substr(1), text);
            sectionOf.push_back(section);
        }
    }

    auto make = [&](size_t i) {
        const std::string& name = en[i].first;
        Item it;
        it.label = Upper(name);
        it.typeEn = "." + name;
        it.tipEn = en[i].second;
        auto p = pl.find(Lower(name));
        it.hasPl = p != pl.end();
        it.typePl = it.hasPl ? ".." + name : it.typeEn;
        it.tipPl = it.hasPl ? p->second : it.tipEn + "   (no Polish version)";
        return it;
    };

    std::map<std::string, size_t> index;  // lower name -> position in en
    for (size_t i = 0; i < en.size(); ++i) index.emplace(Lower(en[i].first), i);

    std::set<size_t> taken;
    for (const auto& c : custom) {
        Group& g = GroupByCode(c.first, c.first == "CDM" ? "A-CDM – slots, TOBT, TSAT" : c.first);
        for (const std::string& n : c.second) {
            auto f = index.find(n);
            if (f == index.end() || taken.count(f->second)) continue;
            g.items.push_back(make(f->second));
            taken.insert(f->second);
        }
    }
    for (size_t i = 0; i < en.size(); ++i) {
        if (taken.count(i)) continue;
        SectionName sn = NameFor(sectionOf[i]);
        std::string code = sn.code ? sn.code : Upper(sectionOf[i]).substr(0, 4);
        GroupByCode(code, sn.title ? sn.title : sectionOf[i]).items.push_back(make(i));
    }
    g_loadInfo += " | aliases: " + std::to_string(en.size());
}

// AUTOCLIMBLEVEL, AUTOCLIMBALTITUDE, ... -> CLIMBLEVEL, CLIMBALTITUDE: when every alias of a
// group starts with the same word, the button only shows the part that differs.
// Only the label changes; the full alias is still typed.
void StripCommonPrefixes() {
    for (Group& g : g_groups) {
        if (g.code == "FAV" || g.items.size() < 2) continue;
        std::string prefix = g.items[0].label;
        for (const Item& it : g.items) {
            size_t n = 0;
            while (n < prefix.size() && n < it.label.size() && prefix[n] == it.label[n]) ++n;
            prefix.resize(n);
        }
        if (prefix.size() < 3) continue;
        bool ok = std::all_of(g.items.begin(), g.items.end(),
                              [&](const Item& it) { return it.label.size() >= prefix.size() + 2; });
        if (!ok) continue;
        for (Item& it : g.items) it.label = it.label.substr(prefix.size());
    }
}

void LoadAll() {
    g_groups.clear();
    g_loadInfo.clear();
    std::string cfg = DllDir() + "QuickText.txt";
    std::ifstream in(cfg);
    if (!in) {
        WriteDefaultConfig(cfg);
        in.open(cfg);
    }
    Group fav{"FAV", "Favourites (QuickText.txt)", {}};
    std::vector<std::pair<std::string, std::vector<std::string>>> custom;
    std::string aliasFile = "..\\..\\Alias\\alias.txt", line;
    bool first = true;
    while (std::getline(in, line)) {
        if (first && line.rfind("\xEF\xBB\xBF", 0) == 0) line = line.substr(3);  // BOM from Notepad
        first = false;
        line = Trim(ToUtf8(line));
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = Trim(line.substr(0, eq)), v = Trim(line.substr(eq + 1));
        if (k.empty() || v.empty()) continue;
        if (_stricmp(k.c_str(), "alias_file") == 0) { aliasFile = ToAnsi(v); continue; }
        if (_strnicmp(k.c_str(), "group ", 6) == 0) {
            std::string code = Upper(Trim(k.substr(6)));
            std::vector<std::string> names;
            std::string cur;
            for (char ch : v + ",") {
                if (ch == ',' || ch == ' ' || ch == ';') {
                    cur = Lower(Trim(cur));
                    while (!cur.empty() && cur[0] == '.') cur.erase(0, 1);
                    if (!cur.empty()) names.push_back(cur);
                    cur.clear();
                } else {
                    cur += ch;
                }
            }
            if (!code.empty()) custom.emplace_back(code, names);
            continue;
        }
        Item it;
        it.label = k;
        it.typeEn = it.typePl = v;
        it.tipEn = it.tipPl = v;
        it.hasPl = true;
        fav.items.push_back(it);
    }
    // CDM exists even with an older QuickText.txt
    bool hasCdm = std::any_of(custom.begin(), custom.end(), [](const auto& c) { return c.first == "CDM"; });
    if (!hasCdm) {
        std::vector<std::string> names;
        std::string s = kDefaultCdm, cur;
        for (char ch : s + ",") {
            if (ch == ',') { cur = Trim(cur); if (!cur.empty()) names.push_back(cur); cur.clear(); }
            else cur += ch;
        }
        custom.emplace_back("CDM", names);
    }

    if (!fav.items.empty()) g_groups.push_back(fav);
    g_aliasFile = FullPath(aliasFile);
    LoadAliasFile(g_aliasFile, custom);
    g_groups.erase(std::remove_if(g_groups.begin(), g_groups.end(), [](const Group& g) { return g.items.empty(); }),
                   g_groups.end());
    StripCommonPrefixes();
    auto rank = [](const Group& g) {
        auto it = std::find(kOrder.begin(), kOrder.end(), g.code);
        return it == kOrder.end() ? 100 : static_cast<int>(it - kOrder.begin());
    };
    std::stable_sort(g_groups.begin(), g_groups.end(), [&](const Group& a, const Group& b) { return rank(a) < rank(b); });
    g_loadInfo = "groups: " + std::to_string(g_groups.size()) + g_loadInfo;
}

// ------------------------------------------------------------------ typing
// Simulates typing, like the controller would on the keyboard. Characters go as
// Unicode; spaces (and the trailing one) are real VK_SPACE so alias expansion runs.
void TypeIntoEuroScope(const std::string& utf8Text) {
    std::wstring w = Widen(utf8Text);
    std::vector<INPUT> in;
    auto key = [&](WORD vk) {
        INPUT d{}; d.type = INPUT_KEYBOARD; d.ki.wVk = vk;
        INPUT u = d; u.ki.dwFlags = KEYEVENTF_KEYUP;
        in.push_back(d); in.push_back(u);
    };
    auto uni = [&](wchar_t c) {
        INPUT d{}; d.type = INPUT_KEYBOARD; d.ki.wScan = c; d.ki.dwFlags = KEYEVENTF_UNICODE;
        INPUT u = d; u.ki.dwFlags |= KEYEVENTF_KEYUP;
        in.push_back(d); in.push_back(u);
    };
    for (wchar_t c : w) {
        if (c == L' ') key(VK_SPACE); else uni(c);
    }
    key(VK_SPACE);
    SendInput(static_cast<UINT>(in.size()), in.data(), sizeof(INPUT));
}

// Empties the command line like a user would: End, Shift+Home (select all), Delete.
// End first also drops EuroScope's selection of a $1 parameter.
void ClearEuroScopeLine() {
    std::vector<INPUT> in;
    auto ev = [&](WORD vk, bool up) {
        INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wVk = vk;
        if (up) i.ki.dwFlags = KEYEVENTF_KEYUP;
        if (vk == VK_END || vk == VK_HOME || vk == VK_DELETE) i.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        in.push_back(i);
    };
    ev(VK_END, false); ev(VK_END, true);
    ev(VK_SHIFT, false); ev(VK_HOME, false); ev(VK_HOME, true); ev(VK_SHIFT, true);
    ev(VK_DELETE, false); ev(VK_DELETE, true);
    SendInput(static_cast<UINT>(in.size()), in.data(), sizeof(INPUT));
}

// ------------------------------------------------------------------ icons (GDI+, antialiased)
using namespace Gdiplus;

Color C(COLORREF c, BYTE a = 255) { return Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }

// Draws a 16x16 pictogram for a group, top-left at (x, y).
void DrawGroupIcon(HDC dc, const std::string& code, int x, int y, COLORREF color) {
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.TranslateTransform(static_cast<REAL>(x), static_cast<REAL>(y));
    Pen pen(C(color), 1.4f);
    pen.SetLineJoin(LineJoinRound);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    SolidBrush fill(C(color));

    if (code == "FAV") {  // star
        PointF p[10];
        for (int i = 0; i < 10; ++i) {
            double a = -3.14159265 / 2 + i * 3.14159265 / 5;
            double r = i % 2 ? 3.0 : 7.0;
            p[i] = PointF(static_cast<REAL>(8 + r * cos(a)), static_cast<REAL>(8.6 + r * sin(a)));
        }
        g.FillPolygon(&fill, p, 10);
    } else if (code == "DEL") {  // clearance sheet
        PointF sheet[] = {{3.5f, 1.5f}, {10, 1.5f}, {12.5f, 4}, {12.5f, 14.5f}, {3.5f, 14.5f}};
        g.DrawPolygon(&pen, sheet, 5);
        g.DrawLine(&pen, 6.0f, 7.0f, 10.0f, 7.0f);
        g.DrawLine(&pen, 6.0f, 9.5f, 10.0f, 9.5f);
        g.DrawLine(&pen, 6.0f, 12.0f, 8.5f, 12.0f);
    } else if (code == "CDM") {  // clock
        g.DrawEllipse(&pen, 1.5f, 1.5f, 13.0f, 13.0f);
        g.DrawLine(&pen, 8.0f, 8.0f, 8.0f, 4.0f);
        g.DrawLine(&pen, 8.0f, 8.0f, 11.0f, 9.8f);
    } else if (code == "GND") {  // aircraft seen from above
        PointF plane[] = {{8, 1}, {9, 2.5f}, {9, 6}, {15, 9.5f}, {15, 11}, {9, 9.5f}, {9, 12.5f}, {11, 14},
                          {11, 15}, {8, 14.2f}, {5, 15}, {5, 14}, {7, 12.5f}, {7, 9.5f}, {1, 11}, {1, 9.5f},
                          {7, 6}, {7, 2.5f}};
        g.FillPolygon(&fill, plane, 18);
    } else if (code == "TWR") {  // control tower
        PointF cab[] = {{3, 2.5f}, {13, 2.5f}, {11.5f, 7}, {4.5f, 7}};
        g.FillPolygon(&fill, cab, 4);
        PointF stem[] = {{6, 7}, {10, 7}, {10.8f, 14.5f}, {5.2f, 14.5f}};
        g.FillPolygon(&fill, stem, 4);
        SolidBrush glass(C(RGB(28, 32, 37)));
        g.FillRectangle(&glass, 5.2f, 3.7f, 5.6f, 1.6f);
    } else if (code == "RAD") {  // radar scope
        g.DrawEllipse(&pen, 1.5f, 1.5f, 13.0f, 13.0f);
        g.DrawEllipse(&pen, 5.0f, 5.0f, 6.0f, 6.0f);
        g.DrawLine(&pen, 8.0f, 8.0f, 13.0f, 4.0f);
        g.FillEllipse(&fill, 3.2f, 9.6f, 2.6f, 2.6f);
    } else if (code == "VFR") {  // eye – visual flight
        GraphicsPath eye;
        eye.AddBezier(1.0f, 8.0f, 4.0f, 2.5f, 12.0f, 2.5f, 15.0f, 8.0f);
        eye.AddBezier(15.0f, 8.0f, 12.0f, 13.5f, 4.0f, 13.5f, 1.0f, 8.0f);
        g.DrawPath(&pen, &eye);
        g.FillEllipse(&fill, 5.6f, 5.6f, 4.8f, 4.8f);
    } else if (code == "GEN") {  // speech bubble
        GraphicsPath b;
        b.AddArc(1.5f, 2.0f, 4.0f, 4.0f, 180, 90);
        b.AddArc(10.5f, 2.0f, 4.0f, 4.0f, 270, 90);
        b.AddArc(10.5f, 7.5f, 4.0f, 4.0f, 0, 90);
        b.AddLine(12.5f, 11.5f, 7.0f, 11.5f);
        b.AddLine(7.0f, 11.5f, 4.0f, 14.5f);
        b.AddLine(4.0f, 14.5f, 4.5f, 11.5f);
        b.AddArc(1.5f, 7.5f, 4.0f, 4.0f, 90, 90);
        b.CloseFigure();
        g.DrawPath(&pen, &b);
    } else if (code == "HELP") {  // question mark in a circle
        g.DrawEllipse(&pen, 1.5f, 1.5f, 13.0f, 13.0f);
        GraphicsPath q;
        q.AddArc(5.5f, 4.0f, 5.0f, 4.6f, 180, 225);
        g.DrawPath(&pen, &q);
        g.DrawLine(&pen, 8.0f, 8.6f, 8.0f, 9.6f);
        g.FillEllipse(&fill, 7.2f, 11.2f, 1.6f, 1.6f);
    } else if (code == "CLR") {  // backspace key with a cross
        PointF key[] = {{5.5f, 3}, {14.5f, 3}, {14.5f, 13}, {5.5f, 13}, {1.5f, 8}};
        g.DrawPolygon(&pen, key, 5);
        g.DrawLine(&pen, 8.0f, 5.8f, 12.0f, 10.2f);
        g.DrawLine(&pen, 12.0f, 5.8f, 8.0f, 10.2f);
    } else if (code == "AUTO") {  // lightning
        PointF bolt[] = {{9.5f, 1}, {3.5f, 9}, {7.5f, 9}, {6, 15}, {12.5f, 6.5f}, {8.5f, 6.5f}};
        g.FillPolygon(&fill, bolt, 6);
    } else {  // generic: rounded square
        g.DrawRectangle(&pen, 2.5f, 2.5f, 11.0f, 11.0f);
    }
}

// ------------------------------------------------------------------ panel painting
const int kObjHandle = 7301;
const int kObjGroup = 7302;
const int kObjItem = 7303;
const int kObjLang = 7304;
const int kObjClear = 7305;

const COLORREF kPanel = RGB(28, 32, 37);
const COLORREF kBorder = RGB(70, 78, 88);
const COLORREF kButton = RGB(44, 50, 58);
const COLORREF kOpen = RGB(52, 70, 92);
const COLORREF kHover = RGB(58, 92, 128);
const COLORREF kFlash = RGB(58, 117, 80);
const COLORREF kText = RGB(222, 226, 230);
const COLORREF kMuted = RGB(130, 138, 146);
const COLORREF kAccent = RGB(111, 156, 201);
const COLORREF kDanger = RGB(122, 52, 48);
const COLORREF kDangerText = RGB(226, 140, 128);

void Fill(HDC dc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

void Frame(HDC dc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FrameRect(dc, &r, b);
    DeleteObject(b);
}

void Text(HDC dc, const std::string& utf8, RECT r, COLORREF c, UINT align) {
    SetTextColor(dc, c);
    std::wstring w = Widen(utf8);
    DrawTextW(dc, w.c_str(), -1, &r, align | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

HFONT MakeFont(int px, int weight) {
    return CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
}

struct View {
    POINT pos{20, 140};
    bool collapsed = false;
    bool polish = false;
    int open = -1;
    int hoverType = 0;
    std::string hoverId;
    std::string flashId;
    DWORD flashAt = 0;
};

using AddObject = std::function<void(int type, const std::string& id, RECT r, bool moveable, const std::string& tip)>;

void PaintGrid(HDC dc, const View& v, const RECT& panel, const RECT& row, const RECT& area, const AddObject& add) {
    const Group& g = g_groups[v.open];
    int n = static_cast<int>(g.items.size());
    if (n == 0) return;
    const int bw = 84, bh = 20, gap = 2, pad = 3, head = 18;
    int cols = n <= 10 ? 1 : n <= 24 ? 2 : n <= 45 ? 3 : 4;
    int rows = (n + cols - 1) / cols;
    // buttons as wide as the longest label (within reason), so labels are not cut
    int bwide = bw;
    for (const Item& it : g.items) {
        std::wstring wl = Widen(it.label);
        SIZE ls{};
        GetTextExtentPoint32W(dc, wl.c_str(), static_cast<int>(wl.size()), &ls);
        bwide = (std::max)(bwide, (std::min)(static_cast<int>(ls.cx) + 12, 150));  // () dodge windows.h macros
    }
    int gw = pad * 2 + cols * bwide + (cols - 1) * gap;
    // the title (icon + description) must fit: widen the buttons if needed
    std::wstring wt = Widen(g.title);
    SIZE ts{};
    GetTextExtentPoint32W(dc, wt.c_str(), static_cast<int>(wt.size()), &ts);
    if (26 + ts.cx + 8 > gw) {
        bwide = (26 + ts.cx + 8 - pad * 2 - (cols - 1) * gap + cols - 1) / cols;
        gw = pad * 2 + cols * bwide + (cols - 1) * gap;
    }
    int gh = head + pad + rows * bh + (rows - 1) * gap + pad;

    int x = panel.right + 3;
    if (x + gw > area.right && panel.left - 3 - gw >= area.left) x = panel.left - 3 - gw;  // flip left
    int y = row.top - head - pad;
    if (y + gh > area.bottom) y = area.bottom - gh;
    if (y < area.top) y = area.top;

    RECT box{x, y, x + gw, y + gh};
    Fill(dc, box, kPanel);
    Frame(dc, box, kBorder);
    // title: icon + description
    DrawGroupIcon(dc, g.code, x + 6, y + 2, kAccent);
    RECT tt{x + 26, y + 1, box.right - 6, y + head + 1};
    Text(dc, g.title, tt, kMuted, DT_LEFT);

    for (int i = 0; i < n; ++i) {
        const Item& it = g.items[i];
        int c = i / rows, r = i % rows;  // column-major: reads top-down like a list
        RECT b{x + pad + c * (bwide + gap), y + head + pad + r * (bh + gap), 0, 0};
        b.right = b.left + bwide;
        b.bottom = b.top + bh;
        std::string id = std::to_string(v.open) + ":" + std::to_string(i);
        COLORREF bg = kButton;
        if (v.flashId == id && GetTickCount() - v.flashAt < 400) bg = kFlash;
        else if (v.hoverType == kObjItem && v.hoverId == id) bg = kHover;
        Fill(dc, b, bg);
        bool fallback = v.polish && !it.hasPl;  // PL selected but only EN exists
        RECT tb = b; tb.left += 4; tb.right -= 3;
        Text(dc, it.label, tb, fallback ? kMuted : kText, DT_CENTER);
        add(kObjItem, id, b, false, v.polish ? it.tipPl : it.tipEn);
    }
}

void PaintPanel(HDC dc, View& v, const RECT& area, const AddObject& add) {
    if (v.open >= static_cast<int>(g_groups.size())) v.open = -1;
    HFONT font = MakeFont(12, FW_SEMIBOLD);
    HFONT fontSmall = MakeFont(11, FW_NORMAL);
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);

    const int w = 100, bh = 24, gap = 2, head = 18;
    int ng = v.collapsed ? 0 : static_cast<int>(g_groups.size());
    const int clrH = v.collapsed ? 0 : bh + 6;  // CLR row below the groups, a bit apart
    RECT panel{v.pos.x, v.pos.y, v.pos.x + w, v.pos.y + head + 2 + ng * (bh + gap) + (ng ? 3 : 0) + clrH};
    Fill(dc, panel, kPanel);
    Frame(dc, panel, kBorder);

    // header: drag handle + language switch
    RECT lang{panel.right - 28, panel.top + 3, panel.right - 4, panel.top + head - 1};
    RECT h{panel.left + 1, panel.top + 1, lang.left - 2, panel.top + head + 1};
    SelectObject(dc, fontSmall);
    RECT ht = h; ht.left += 6;
    Text(dc, v.collapsed ? "QT +" : "QUICKTEXT", ht, kMuted, DT_LEFT);
    add(kObjHandle, "handle", h, true, "Drag to move. Right-click: collapse / expand");
    Fill(dc, lang, v.hoverType == kObjLang ? kHover : kButton);
    Text(dc, v.polish ? "PL" : "EN", lang, v.polish ? kAccent : kText, DT_CENTER);
    add(kObjLang, "lang", lang, false, "Alias language: EN (.ifr) / PL (..ifr)");

    // groups: icon + code + count
    int y = panel.top + head + 3;
    RECT openRow{};
    for (int i = 0; i < ng; ++i) {
        const Group& g = g_groups[i];
        RECT r{panel.left + 3, y, panel.right - 3, y + bh};
        std::string id = std::to_string(i);
        bool hover = v.hoverType == kObjGroup && v.hoverId == id;
        Fill(dc, r, hover ? kHover : i == v.open ? kOpen : kButton);
        if (i == v.open) { RECT bar{r.left, r.top, r.left + 2, r.bottom}; Fill(dc, bar, kAccent); }
        DrawGroupIcon(dc, g.code, r.left + 6, r.top + (bh - 16) / 2, i == v.open || hover ? kText : kAccent);
        SelectObject(dc, font);
        RECT tr = r; tr.left += 28; tr.right -= 20;
        Text(dc, g.code, tr, kText, DT_LEFT);
        SelectObject(dc, fontSmall);
        RECT cr = r; cr.right -= 5;
        Text(dc, std::to_string(g.items.size()), cr, kMuted, DT_RIGHT);
        add(kObjGroup, id, r, false, g.title);
        if (i == v.open) openRow = r;
        y += bh + gap;
    }

    if (!v.collapsed) {
        y += 4;
        RECT sep{panel.left + 3, y - 3, panel.right - 3, y - 2};
        Fill(dc, sep, kBorder);
        RECT r{panel.left + 3, y, panel.right - 3, y + bh};
        bool hover = v.hoverType == kObjClear;
        bool flash = v.flashId == "clear" && GetTickCount() - v.flashAt < 400;
        Fill(dc, r, flash ? kFlash : hover ? kDanger : kButton);
        DrawGroupIcon(dc, "CLR", r.left + 6, r.top + (bh - 16) / 2, hover ? kText : kDangerText);
        SelectObject(dc, font);
        RECT tr = r; tr.left += 28;
        Text(dc, "CLR", tr, kText, DT_LEFT);
        add(kObjClear, "clear", r, false, "Clear the command line (nothing is sent until you press Enter)");
    }

    SelectObject(dc, fontSmall);
    if (v.open >= 0 && !v.collapsed) PaintGrid(dc, v, panel, openRow, area, add);
    v.hoverType = 0;  // re-armed by OnOverScreenObject while the mouse stays on an object
    v.hoverId.clear();

    SelectObject(dc, oldFont);
    DeleteObject(font);
    DeleteObject(fontSmall);
}

// ------------------------------------------------------------------ EuroScope glue
class QuickTextScreen : public CRadarScreen {
public:
    void OnAsrContentLoaded(bool) override {
        if (const char* x = GetDataFromAsr("QuickTextX")) v_.pos.x = atoi(x);
        if (const char* y = GetDataFromAsr("QuickTextY")) v_.pos.y = atoi(y);
        if (const char* c = GetDataFromAsr("QuickTextCollapsed")) v_.collapsed = atoi(c) != 0;
        if (const char* l = GetDataFromAsr("QuickTextLang")) v_.polish = _stricmp(l, "PL") == 0;
    }

    void OnAsrContentToBeClosed() override { delete this; }

    void OnRefresh(HDC dc, int phase) override {
        if (phase != REFRESH_PHASE_AFTER_LISTS) return;
        PaintPanel(dc, v_, GetRadarArea(), [this](int type, const std::string& id, RECT r, bool mov, const std::string& tip) {
            std::string t = ToAnsi(tip);  // ES tooltips are ANSI
            AddScreenObject(type, id.c_str(), r, mov, t.c_str());
        });
    }

    void OnOverScreenObject(int type, const char* id, POINT, RECT) override {
        if (type != v_.hoverType || v_.hoverId != id) {
            v_.hoverType = type;
            v_.hoverId = id;
            RequestRefresh();
        }
    }

    void OnClickScreenObject(int type, const char* id, POINT, RECT, int button) override {
        if (type == kObjHandle && button == BUTTON_RIGHT) {
            v_.collapsed = !v_.collapsed;
            SaveDataToAsr("QuickTextCollapsed", "QuickText collapsed", v_.collapsed ? "1" : "0");
        } else if (type == kObjLang) {
            v_.polish = !v_.polish;
            SaveDataToAsr("QuickTextLang", "QuickText alias language", v_.polish ? "PL" : "EN");
        } else if (type == kObjClear && button == BUTTON_LEFT) {
            v_.flashId = "clear";
            v_.flashAt = GetTickCount();
            ClearEuroScopeLine();
        } else if (type == kObjGroup && button == BUTTON_LEFT) {
            int g = atoi(id);
            v_.open = v_.open == g ? -1 : g;
        } else if (type == kObjItem && button == BUTTON_LEFT) {
            int g = -1, i = -1;
            if (sscanf_s(id, "%d:%d", &g, &i) == 2 && g >= 0 && g < static_cast<int>(g_groups.size()) &&
                i >= 0 && i < static_cast<int>(g_groups[g].items.size())) {
                const Item& it = g_groups[g].items[i];
                v_.flashId = id;
                v_.flashAt = GetTickCount();
                TypeIntoEuroScope(v_.polish ? it.typePl : it.typeEn);
            }
        }
        RequestRefresh();
    }

    void OnMoveScreenObject(int type, const char*, POINT pt, RECT, bool released) override {
        if (type != kObjHandle) return;
        if (!dragging_) {
            dragging_ = true;
            grab_.x = pt.x - v_.pos.x;
            grab_.y = pt.y - v_.pos.y;
        }
        v_.pos.x = pt.x - grab_.x;
        v_.pos.y = pt.y - grab_.y;
        if (released) {
            dragging_ = false;
            char buf[16];
            sprintf_s(buf, "%ld", v_.pos.x);
            SaveDataToAsr("QuickTextX", "QuickText position X", buf);
            sprintf_s(buf, "%ld", v_.pos.y);
            SaveDataToAsr("QuickTextY", "QuickText position Y", buf);
        }
        RequestRefresh();
    }

private:
    View v_;
    POINT grab_{0, 0};
    bool dragging_ = false;
};

class QuickTextPlugin : public CPlugIn {
public:
    QuickTextPlugin() : CPlugIn(COMPATIBILITY_CODE, kName, kVersion, "QuickText contributors", "MIT License") {
        LoadAll();
        Say(("Loaded - " + g_loadInfo).c_str());
    }

    CRadarScreen* OnRadarScreenCreated(const char*, bool, bool, bool, bool) override {
        return new QuickTextScreen();
    }

    bool OnCompileCommand(const char* cmd) override {
        std::string c = Trim(cmd);
        if (_stricmp(c.c_str(), ".qt reload") == 0) {
            LoadAll();
            Say(("Reloaded - " + g_loadInfo).c_str());
            return true;
        }
        if (_stricmp(c.c_str(), ".qt") == 0) {
            Say(("Config: " + DllDir() + "QuickText.txt | aliases: " + g_aliasFile +
                 " | .qt reload - read it again").c_str());
            return true;
        }
        return false;
    }

private:
    void Say(const char* utf8) {
        std::string msg = ToAnsi(utf8);
        DisplayUserMessage(kName, kName, msg.c_str(), true, false, false, false, false);
    }
};

QuickTextPlugin* g_plugin = nullptr;
ULONG_PTR g_gdiplus = 0;

void StartGdiplus() {
    GdiplusStartupInput in;
    GdiplusStartup(&g_gdiplus, &in, nullptr);
}

}  // namespace

void __declspec(dllexport) EuroScopePlugInInit(EuroScopePlugIn::CPlugIn** instance) {
    StartGdiplus();
    *instance = g_plugin = new QuickTextPlugin();
}

void __declspec(dllexport) EuroScopePlugInExit() {
    delete g_plugin;
    g_plugin = nullptr;
    if (g_gdiplus) GdiplusShutdown(g_gdiplus);
    g_gdiplus = 0;
}

#ifdef QT_SELFTEST
// Test harness (not part of the plugin): parses alias.txt and renders the panel to a BMP.
//   selftest.exe <alias.txt> <out.bmp> [open group code] [PL]
int main(int argc, char** argv) {
    if (argc < 3) return 2;
    StartGdiplus();
    std::vector<std::pair<std::string, std::vector<std::string>>> custom = {
        {"CDM", {"cdminfo", "eobt", "tobt", "tsat", "vdgs", "flscdm", "flsnra"}}};
    Group fav{"FAV", "Favourites (QuickText.txt)", {}};
    for (const char* s : {"IFR", "RBC", "NO FP"}) { Item it; it.label = s; it.hasPl = true; fav.items.push_back(it); }
    g_groups.push_back(fav);
    LoadAliasFile(argv[1], custom);
    StripCommonPrefixes();
    auto rank = [](const Group& g) {
        auto it = std::find(kOrder.begin(), kOrder.end(), g.code);
        return it == kOrder.end() ? 100 : static_cast<int>(it - kOrder.begin());
    };
    std::stable_sort(g_groups.begin(), g_groups.end(), [&](const Group& a, const Group& b) { return rank(a) < rank(b); });
    for (const Group& g : g_groups) printf("%-5s %3zu  %s\n", g.code.c_str(), g.items.size(), g.title.c_str());

    const int W = 760, H = 560;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB};
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    SelectObject(dc, bmp);
    RECT all{0, 0, W, H};
    Fill(dc, all, RGB(12, 40, 52));  // something like a radar background
    View v;
    v.pos = {20, 20};
    v.polish = argc > 4 && _stricmp(argv[4], "PL") == 0;
    if (argc > 3)
        for (size_t i = 0; i < g_groups.size(); ++i)
            if (g_groups[i].code == argv[3]) v.open = static_cast<int>(i);
    v.hoverType = kObjItem;
    v.hoverId = std::to_string(v.open) + ":1";
    PaintPanel(dc, v, all, [](int, const std::string&, RECT, bool, const std::string&) {});
    GdiFlush();

    FILE* f = nullptr;
    fopen_s(&f, argv[2], "wb");
    BITMAPFILEHEADER fh{0x4D42, static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + W * H * 4), 0, 0,
                        sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f);
    fwrite(bits, 4, W * H, f);
    fclose(f);
    return 0;
}
#endif
