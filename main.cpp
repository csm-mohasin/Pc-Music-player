// CSM Player - lightweight native video player (C++ / Win32 / libmpv)
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <string>
#include <vector>
#include <utility>
#include <cstdlib>
#include <cstdint>
#include <mpv/client.h>

static HWND g_hwnd;
static mpv_handle* g_mpv;
static bool g_ontop = false;

static std::string u8(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, 0, 0, 0, 0);
    std::string r(n ? n - 1 : 0, 0);
    if (n) WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, &r[0], n, 0, 0);
    return r;
}
static std::wstring wide(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, 0, 0);
    std::wstring r(n ? n - 1 : 0, 0);
    if (n) MultiByteToWideChar(CP_UTF8, 0, s, -1, &r[0], n);
    return r;
}
static void cmd(std::vector<std::string> a) {
    std::vector<const char*> p;
    for (auto& s : a) p.push_back(s.c_str());
    p.push_back(nullptr);
    mpv_command(g_mpv, p.data());
}
static void cs(const char* s) { mpv_command_string(g_mpv, s); }
static void setp(const char* k, const std::string& v) { mpv_set_property_string(g_mpv, k, v.c_str()); }
static void osd(const std::string& t) { cmd({"show-text", t, "1500"}); }

// ---------- Audio state / filters ----------
static const double FREQ[10] = {32, 64, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
struct Preset { const wchar_t* n; double g[10]; };
static const Preset PRESETS[] = {
    {L"Flat", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {L"Bass Boost", {8, 7, 5, 3, 1, 0, 0, 0, 0, 0}},
    {L"Treble Boost", {0, 0, 0, 0, 0, 1, 3, 5, 7, 8}},
    {L"Vocal", {-3, -2, 0, 3, 5, 5, 3, 1, -1, -2}},
    {L"Rock", {5, 4, 2, -1, -2, -1, 2, 4, 5, 6}},
    {L"Pop", {-1, 2, 4, 5, 3, 0, -1, -1, 1, 2}},
    {L"Jazz", {3, 2, 0, 2, -2, -2, 0, 2, 3, 4}},
    {L"Classical", {4, 3, 2, 1, -1, -1, 0, 2, 3, 4}},
    {L"Electronic", {6, 5, 1, 0, -2, 2, 1, 2, 5, 6}},
    {L"Hip-Hop", {6, 5, 2, 3, -1, -1, 2, 0, 2, 3}},
    {L"Movie", {4, 3, 1, 0, 0, 2, 3, 2, 2, 3}},
    {L"Dance", {7, 6, 4, 0, 2, 3, 4, 3, 0, 0}},
    {L"Acoustic", {4, 3, 2, 1, 2, 2, 3, 3, 3, 2}},
    {L"Loudness", {6, 4, 0, 0, -1, 0, -1, 0, 4, 2}},
};
static const int NPRE = sizeof(PRESETS) / sizeof(PRESETS[0]);
static int eqIdx = 0, bassDb = 0, trebDb = 0, revLvl = 0;
static bool fNorm = false, fNight = false, fMono = false;

static void applyAF() {
    std::string c;
    auto add = [&](const std::string& s) { if (!c.empty()) c += ","; c += s; };
    if (eqIdx > 0)
        for (int i = 0; i < 10; i++)
            if (PRESETS[eqIdx].g[i] != 0)
                add("equalizer=f=" + std::to_string((int)FREQ[i]) + ":width_type=o:w=1:g=" + std::to_string(PRESETS[eqIdx].g[i]));
    if (bassDb) add("bass=g=" + std::to_string(bassDb) + ":f=100");
    if (trebDb) add("treble=g=" + std::to_string(trebDb) + ":f=6000");
    if (revLvl == 1) add("aecho=0.8:0.85:50|90:0.3|0.2");
    if (revLvl == 2) add("aecho=0.8:0.8:60|120|200:0.5|0.4|0.3");
    if (fNorm) add("dynaudnorm");
    if (fNight) add("acompressor=threshold=0.03:ratio=12:attack=5:release=200:makeup=4");
    if (fMono) add("pan=stereo|c0=0.5*c0+0.5*c1|c1=0.5*c0+0.5*c1");
    if (c.empty()) cmd({"af", "clear", ""});
    else cmd({"af", "set", "lavfi=[" + c + "]"});
}

// ---------- Visualizer (lightweight, native, via mpv/ffmpeg showfreqs) ----------
static const int VIS_BARCOUNTS[] = {16, 24, 32, 48, 64, 96};
static const wchar_t* VIS_BAR_LABELS[] = {L"16 bars", L"24 bars", L"32 bars", L"48 bars", L"64 bars", L"96 bars"};
static const char* VIS_COLORS[] = {"cyan", "magenta", "lime", "gold", "red", "white", "deepskyblue"};
static const wchar_t* VIS_COLOR_LABELS[] = {L"Cyan", L"Magenta", L"Lime", L"Gold", L"Red", L"White", L"Sky Blue"};
static const char* VIS_SIZES[] = {"640x180", "960x240", "1280x320", "1920x400"};
static const wchar_t* VIS_SIZE_LABELS[] = {L"Small", L"Medium", L"Large", L"Extra Large"};
static const char* VIS_MODES[] = {"bar", "dot", "line"};
static const wchar_t* VIS_STYLE_LABELS[] = {L"Sharp Bars (no radius)", L"Rounded Dots (radius)", L"Line Wave"};
static bool visOn = false;
static int visBarIdx = 2, visColorIdx = 0, visSizeIdx = 1, visStyleIdx = 0;
static HMENU g_vizMenu = 0;

struct VisPreset { const wchar_t* n; int bar, col, sty, sz; };
static const VisPreset VIS_PRESETS[] = {
    {L"Neon Pulse",     2, 0, 0, 1}, // 32 bars, Cyan, Sharp, Medium
    {L"Fire Wave",      4, 4, 2, 2}, // 64 bars, Red, Line, Large
    {L"Club Night",     5, 1, 0, 2}, // 96 bars, Magenta, Sharp, Large
    {L"Soft Glow",      1, 6, 1, 1}, // 24 bars, Sky Blue, Dots, Medium
    {L"Minimal White",  0, 5, 0, 0}, // 16 bars, White, Sharp, Small
    {L"Gold Rush",      3, 3, 1, 2}, // 48 bars, Gold, Dots, Large
    {L"Matrix",         5, 2, 2, 3}, // 96 bars, Lime, Line, Extra Large
};
static const int NVISPRE = sizeof(VIS_PRESETS) / sizeof(VIS_PRESETS[0]);

static void applyVis() {
    if (!visOn) { setp("lavfi-complex", ""); return; }
    int winSize = VIS_BARCOUNTS[visBarIdx] * 2;
    std::string lc = "[aid1]asplit[ao][a1];[a1]showfreqs=size=" + std::string(VIS_SIZES[visSizeIdx]) +
        ":mode=" + VIS_MODES[visStyleIdx] + ":ascale=sqrt:fscale=log:win_size=" + std::to_string(winSize) +
        ":win_func=hann:overlap=0.8:averaging=6:colors=" + VIS_COLORS[visColorIdx] + "[vo]";
    setp("lavfi-complex", lc);
}

// ---------- Sleep timer ----------
static ULONGLONG sleepEnd = 0;
static double baseVol = 100;
static bool fading = false;
static void stopSleep(bool restore) {
    sleepEnd = 0;
    if (fading && restore) setp("volume", std::to_string(baseVol));
    fading = false;
}
static void startSleep(int min) {
    stopSleep(true);
    sleepEnd = GetTickCount64() + (ULONGLONG)min * 60000;
    osd("Sleep in " + std::to_string(min) + " min");
}
static void sleepTick() {
    if (!sleepEnd) return;
    ULONGLONG now = GetTickCount64();
    long long r = (long long)(sleepEnd - now) / 1000;
    if (now >= sleepEnd) {
        setp("pause", "yes");
        stopSleep(true);
        osd("Good night!");
        return;
    }
    if (r <= 30) {
        if (!fading) {
            fading = true;
            char* v = mpv_get_property_string(g_mpv, "volume");
            if (v) { baseVol = atof(v); mpv_free(v); }
        }
        setp("volume", std::to_string(baseVol * r / 30.0));
    }
}

// ---------- File helpers ----------
static void openFiles(const std::vector<std::wstring>& f, bool append) {
    for (size_t i = 0; i < f.size(); i++)
        cmd({"loadfile", u8(f[i]), (i == 0 && !append) ? "replace" : "append-play"});
}
static void openDialog() {
    std::vector<wchar_t> buf(65536, 0);
    OPENFILENAMEW o = {};
    o.lStructSize = sizeof(o);
    o.hwndOwner = g_hwnd;
    o.lpstrFile = buf.data();
    o.nMaxFile = (DWORD)buf.size();
    o.lpstrFilter = L"Media\0*.mp4;*.mkv;*.webm;*.avi;*.mov;*.flv;*.ts;*.mp3;*.m4a;*.flac;*.wav;*.ogg;*.opus\0All\0*.*\0";
    o.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST;
    if (!GetOpenFileNameW(&o)) return;
    std::wstring first = buf.data();
    wchar_t* p = buf.data() + first.size() + 1;
    std::vector<std::wstring> files;
    if (*p == 0) files.push_back(first);
    else while (*p) { std::wstring n = p; files.push_back(first + L"\\" + n); p += n.size() + 1; }
    openFiles(files, false);
}
static void subDialog() {
    wchar_t buf[MAX_PATH] = {};
    OPENFILENAMEW o = {};
    o.lStructSize = sizeof(o);
    o.hwndOwner = g_hwnd;
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH;
    o.lpstrFilter = L"Subtitles\0*.srt;*.vtt;*.ass;*.ssa;*.sub\0All\0*.*\0";
    o.Flags = OFN_FILEMUSTEXIST;
    if (GetOpenFileNameW(&o)) cmd({"sub-add", u8(buf), "select"});
}

// ---------- Menus ----------
typedef std::vector<std::pair<const wchar_t*, const char*>> Tbl;
static std::vector<std::string> g_cmds;
enum { ID_OPEN = 100, ID_SUB, ID_EXIT, ID_TOP, ID_VRESET, ID_SLEEP_OFF, ID_SLEEP_ADD,
       ID_SPEED = 200, ID_EQ = 300, ID_BASS = 340, ID_TREB = 350, ID_REV = 360, ID_VOL = 370,
       ID_NORM = 380, ID_NIGHT, ID_MONO, ID_SLEEP = 400,
       ID_VIS_ON = 500, ID_VIS_BARS = 510, ID_VIS_COLOR = 520, ID_VIS_STYLE = 530, ID_VIS_SIZE = 540,
       ID_VIS_PRESET = 550,
       ID_CSMCMD = 1000 };
static const double SPEEDS[] = {0.5, 0.75, 1, 1.25, 1.5, 2, 3};
static const int BASS[] = {0, 6, 12, 18}, TREB[] = {0, 4, 8}, VOLS[] = {100, 150, 200, 300, 400},
                 SLP[] = {10, 20, 30, 45, 60, 90};

static void addTbl(HMENU m, const Tbl& t) {
    for (auto& e : t) {
        g_cmds.push_back(e.second);
        AppendMenuW(m, MF_STRING, ID_CSMCMD + g_cmds.size() - 1, e.first);
    }
}
static HMENU sub(HMENU parent, const wchar_t* name) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(parent, MF_POPUP, (UINT_PTR)m, name);
    return m;
}
static void buildMenu(HWND h) {
    HMENU bar = CreateMenu();
    HMENU f = sub(bar, L"File");
    AppendMenuW(f, MF_STRING, ID_OPEN, L"Open files...");
    AppendMenuW(f, MF_STRING, ID_SUB, L"Add subtitle...");
    AppendMenuW(f, MF_STRING, ID_TOP, L"Always on top");
    AppendMenuW(f, MF_SEPARATOR, 0, 0);
    AppendMenuW(f, MF_STRING, ID_EXIT, L"Exit");

    HMENU p = sub(bar, L"Playback");
    addTbl(p, {{L"Play / Pause", "cycle pause"}, {L"Next", "playlist-next"}, {L"Previous", "playlist-prev"},
               {L"Back 10s", "seek -10"}, {L"Forward 10s", "seek 10"}, {L"Skip intro (85s)", "seek 85"},
               {L"A-B loop", "ab-loop"}, {L"Loop file", "cycle-values loop-file inf no"},
               {L"Loop playlist", "cycle-values loop-playlist inf no"}, {L"Shuffle playlist", "playlist-shuffle"},
               {L"Frame step", "frame-step"}, {L"Playlist (show)", "script-binding select/select-playlist"}});
    HMENU sp = sub(p, L"Speed");
    for (int i = 0; i < 7; i++) {
        wchar_t b[16]; swprintf(b, 16, L"%gx", SPEEDS[i]);
        AppendMenuW(sp, MF_STRING, ID_SPEED + i, b);
    }

    HMENU a = sub(bar, L"Audio");
    HMENU eq = sub(a, L"Equalizer");
    for (int i = 0; i < NPRE; i++) AppendMenuW(eq, MF_STRING, ID_EQ + i, PRESETS[i].n);
    HMENU b = sub(a, L"Bass boost");
    for (int i = 0; i < 4; i++) { wchar_t t[16]; swprintf(t, 16, i ? L"+%d dB" : L"Off", BASS[i]); AppendMenuW(b, MF_STRING, ID_BASS + i, t); }
    HMENU tr = sub(a, L"Clarity (treble)");
    for (int i = 0; i < 3; i++) { wchar_t t[16]; swprintf(t, 16, i ? L"+%d dB" : L"Off", TREB[i]); AppendMenuW(tr, MF_STRING, ID_TREB + i, t); }
    HMENU rv = sub(a, L"Reverb");
    AppendMenuW(rv, MF_STRING, ID_REV, L"Off");
    AppendMenuW(rv, MF_STRING, ID_REV + 1, L"Light");
    AppendMenuW(rv, MF_STRING, ID_REV + 2, L"Hall");
    HMENU vb = sub(a, L"Volume boost");
    for (int i = 0; i < 5; i++) { wchar_t t[16]; swprintf(t, 16, L"%d%%", VOLS[i]); AppendMenuW(vb, MF_STRING, ID_VOL + i, t); }
    AppendMenuW(a, MF_STRING, ID_NORM, L"Normalizer");
    AppendMenuW(a, MF_STRING, ID_NIGHT, L"Night mode");
    AppendMenuW(a, MF_STRING, ID_MONO, L"Mono");
    addTbl(a, {{L"Audio only (toggle video)", "cycle-values vid no auto"}, {L"Audio delay +0.1s", "add audio-delay 0.1"},
               {L"Audio delay -0.1s", "add audio-delay -0.1"}, {L"Next audio track", "cycle audio"}});

    HMENU viz = sub(bar, L"Visualizer");
    g_vizMenu = viz;
    AppendMenuW(viz, MF_STRING, ID_VIS_ON, L"Enable visualizer");
    AppendMenuW(viz, MF_SEPARATOR, 0, 0);
    HMENU vtpl = sub(viz, L"Templates");
    for (int i = 0; i < NVISPRE; i++) AppendMenuW(vtpl, MF_STRING, ID_VIS_PRESET + i, VIS_PRESETS[i].n);
    AppendMenuW(viz, MF_SEPARATOR, 0, 0);
    HMENU vbar = sub(viz, L"Bar count");
    for (int i = 0; i < 6; i++) AppendMenuW(vbar, MF_STRING, ID_VIS_BARS + i, VIS_BAR_LABELS[i]);
    HMENU vcol = sub(viz, L"Color");
    for (int i = 0; i < 7; i++) AppendMenuW(vcol, MF_STRING, ID_VIS_COLOR + i, VIS_COLOR_LABELS[i]);
    HMENU vsty = sub(viz, L"Style / Radius");
    for (int i = 0; i < 3; i++) AppendMenuW(vsty, MF_STRING, ID_VIS_STYLE + i, VIS_STYLE_LABELS[i]);
    HMENU vsz = sub(viz, L"Size");
    for (int i = 0; i < 4; i++) AppendMenuW(vsz, MF_STRING, ID_VIS_SIZE + i, VIS_SIZE_LABELS[i]);

    HMENU v = sub(bar, L"Video");
    addTbl(v, {{L"Brightness +", "add brightness 5"}, {L"Brightness -", "add brightness -5"},
               {L"Contrast +", "add contrast 5"}, {L"Contrast -", "add contrast -5"},
               {L"Saturation +", "add saturation 5"}, {L"Saturation -", "add saturation -5"},
               {L"Hue +", "add hue 10"}, {L"Hue -", "add hue -10"}, {L"Zoom +", "add video-zoom 0.1"},
               {L"Zoom -", "add video-zoom -0.1"}, {L"Rotate", "cycle-values video-rotate 90 180 270 0"},
               {L"Mirror", "vf toggle hflip"}, {L"Black && white", "cycle-values saturation -100 0"},
               {L"Fill / Fit", "cycle-values panscan 1 0"}, {L"Fullscreen", "cycle fullscreen"}});
    AppendMenuW(v, MF_STRING, ID_VRESET, L"Reset video");

    HMENU t = sub(bar, L"Tools");
    HMENU sl = sub(t, L"Sleep timer");
    for (int i = 0; i < 6; i++) { wchar_t x[16]; swprintf(x, 16, L"%d min", SLP[i]); AppendMenuW(sl, MF_STRING, ID_SLEEP + i, x); }
    AppendMenuW(sl, MF_STRING, ID_SLEEP_ADD, L"+10 min");
    AppendMenuW(sl, MF_STRING, ID_SLEEP_OFF, L"Cancel");
    addTbl(t, {{L"Screenshot", "screenshot"}, {L"Next subtitle", "cycle sub"}, {L"Subtitle delay +0.5s", "add sub-delay 0.5"},
               {L"Subtitle delay -0.5s", "add sub-delay -0.5"}, {L"Show stats", "script-binding stats/display-stats-toggle"}});
    SetMenu(h, bar);
}

static void onCommand(int id) {
    if (id >= ID_CSMCMD) { if (id - ID_CSMCMD < (int)g_cmds.size()) cs(g_cmds[id - ID_CSMCMD].c_str()); return; }
    if (id == ID_OPEN) openDialog();
    else if (id == ID_SUB) subDialog();
    else if (id == ID_EXIT) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
    else if (id == ID_TOP) {
        g_ontop = !g_ontop;
        SetWindowPos(g_hwnd, g_ontop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        CheckMenuItem(GetSubMenu(GetMenu(g_hwnd), 0), ID_TOP, g_ontop ? MF_CHECKED : MF_UNCHECKED);
    }
    else if (id == ID_VRESET) {
        for (const char* k : {"brightness", "contrast", "saturation", "hue", "video-zoom", "panscan"}) setp(k, "0");
        setp("video-rotate", "0"); osd("Video reset");
    }
    else if (id >= ID_SPEED && id < ID_SPEED + 7) setp("speed", std::to_string(SPEEDS[id - ID_SPEED]));
    else if (id >= ID_EQ && id < ID_EQ + NPRE) { eqIdx = id - ID_EQ; applyAF(); osd(std::string("EQ: ") + u8(PRESETS[eqIdx].n)); }
    else if (id >= ID_BASS && id < ID_BASS + 4) { bassDb = BASS[id - ID_BASS]; applyAF(); osd("Bass " + std::to_string(bassDb) + " dB"); }
    else if (id >= ID_TREB && id < ID_TREB + 3) { trebDb = TREB[id - ID_TREB]; applyAF(); osd("Treble " + std::to_string(trebDb) + " dB"); }
    else if (id >= ID_REV && id < ID_REV + 3) { revLvl = id - ID_REV; applyAF(); osd("Reverb " + std::to_string(revLvl)); }
    else if (id >= ID_VOL && id < ID_VOL + 5) { setp("volume", std::to_string(VOLS[id - ID_VOL])); }
    else if (id == ID_NORM) { fNorm = !fNorm; applyAF(); osd(fNorm ? "Normalizer ON" : "Normalizer OFF"); }
    else if (id == ID_NIGHT) { fNight = !fNight; applyAF(); osd(fNight ? "Night mode ON" : "Night mode OFF"); }
    else if (id == ID_MONO) { fMono = !fMono; applyAF(); osd(fMono ? "Mono ON" : "Mono OFF"); }
    else if (id >= ID_SLEEP && id < ID_SLEEP + 6) startSleep(SLP[id - ID_SLEEP]);
    else if (id == ID_SLEEP_ADD) { if (sleepEnd) { ULONGLONG e = sleepEnd + 600000; stopSleep(true); sleepEnd = e; osd("+10 min"); } else startSleep(10); }
    else if (id == ID_SLEEP_OFF) { stopSleep(true); osd("Sleep timer off"); }
    else if (id == ID_VIS_ON) {
        visOn = !visOn; applyVis();
        CheckMenuItem(g_vizMenu, ID_VIS_ON, visOn ? MF_CHECKED : MF_UNCHECKED);
        osd(visOn ? "Visualizer ON" : "Visualizer OFF");
    }
    else if (id >= ID_VIS_BARS && id < ID_VIS_BARS + 6) { visBarIdx = id - ID_VIS_BARS; applyVis(); osd(u8(VIS_BAR_LABELS[visBarIdx])); }
    else if (id >= ID_VIS_COLOR && id < ID_VIS_COLOR + 7) { visColorIdx = id - ID_VIS_COLOR; applyVis(); osd(u8(VIS_COLOR_LABELS[visColorIdx])); }
    else if (id >= ID_VIS_STYLE && id < ID_VIS_STYLE + 3) { visStyleIdx = id - ID_VIS_STYLE; applyVis(); osd(u8(VIS_STYLE_LABELS[visStyleIdx])); }
    else if (id >= ID_VIS_SIZE && id < ID_VIS_SIZE + 4) { visSizeIdx = id - ID_VIS_SIZE; applyVis(); osd(u8(VIS_SIZE_LABELS[visSizeIdx])); }
    else if (id >= ID_VIS_PRESET && id < ID_VIS_PRESET + NVISPRE) {
        const VisPreset& p = VIS_PRESETS[id - ID_VIS_PRESET];
        visBarIdx = p.bar; visColorIdx = p.col; visStyleIdx = p.sty; visSizeIdx = p.sz;
        visOn = true; applyVis();
        CheckMenuItem(g_vizMenu, ID_VIS_ON, MF_CHECKED);
        osd("Template: " + u8(p.n));
    }
}

// ---------- Window ----------
static void onMpvEvents() {
    for (;;) {
        mpv_event* e = mpv_wait_event(g_mpv, 0);
        if (e->event_id == MPV_EVENT_NONE) break;
        if (e->event_id == MPV_EVENT_SHUTDOWN) { DestroyWindow(g_hwnd); return; }
        if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            mpv_event_property* p = (mpv_event_property*)e->data;
            if (p->format == MPV_FORMAT_STRING && p->data) {
                char* s = *(char**)p->data;
                std::wstring t = s ? wide(s) + L" - CSM Player" : L"CSM Player";
                SetWindowTextW(g_hwnd, t.c_str());
            }
        }
    }
}
static void wakeup(void*) { PostMessageW(g_hwnd, WM_APP + 1, 0, 0); }

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND: onCommand(LOWORD(w)); return 0;
    case WM_APP + 1: onMpvEvents(); return 0;
    case WM_TIMER:
        if (w == 1) sleepTick();
        else if (w == 99) DestroyWindow(h);
        return 0;
    case WM_HOTKEY:
        if (w == 1) cs("cycle pause");
        else if (w == 2) cs("playlist-next");
        else if (w == 3) cs("playlist-prev");
        else if (w == 4) cs("stop");
        return 0;
    case WM_DROPFILES: {
        HDROP d = (HDROP)w;
        UINT n = DragQueryFileW(d, 0xFFFFFFFF, 0, 0);
        std::vector<std::wstring> f;
        for (UINT i = 0; i < n; i++) {
            wchar_t b[MAX_PATH * 2];
            DragQueryFileW(d, i, b, MAX_PATH * 2);
            f.push_back(b);
        }
        DragFinish(d);
        openFiles(f, GetKeyState(VK_SHIFT) < 0);
        return 0;
    }
    case WM_CLOSE:
        cs("quit-watch-later");   // saves position, then mpv shuts down
        SetTimer(h, 99, 2000, 0); // fallback
        return 0;
    case WM_DESTROY:
        for (int i = 1; i <= 4; i++) UnregisterHotKey(h, i);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.lpszClassName = L"CSMPlayer";
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hIcon = LoadIcon(0, IDI_APPLICATION);
    RegisterClassW(&wc);
    g_hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, L"CSMPlayer", L"CSM Player", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, 1100, 660, 0, 0, hi, 0);
    buildMenu(g_hwnd);

    g_mpv = mpv_create();
    mpv_set_option_string(g_mpv, "wid", std::to_string((long long)(intptr_t)g_hwnd).c_str());
    mpv_set_option_string(g_mpv, "osc", "yes");
    mpv_set_option_string(g_mpv, "input-default-bindings", "yes");
    mpv_set_option_string(g_mpv, "input-vo-keyboard", "yes");
    mpv_set_option_string(g_mpv, "input-media-keys", "no"); // handled globally below
    mpv_set_option_string(g_mpv, "keep-open", "yes");
    mpv_set_option_string(g_mpv, "idle", "yes");
    mpv_set_option_string(g_mpv, "force-window", "yes");
    mpv_set_option_string(g_mpv, "hwdec", "auto-safe");
    mpv_set_option_string(g_mpv, "volume-max", "400");
    mpv_set_option_string(g_mpv, "save-position-on-quit", "yes");
    mpv_set_option_string(g_mpv, "resume-playback", "yes");
    mpv_set_option_string(g_mpv, "audio-display", "embedded-first");
    mpv_set_option_string(g_mpv, "screenshot-directory", "~~desktop/");
    mpv_set_option_string(g_mpv, "config", "no");
    mpv_set_option_string(g_mpv, "osd-font-size", "32");
    if (mpv_initialize(g_mpv) < 0) { MessageBoxW(0, L"libmpv init failed", L"CSM Player", MB_ICONERROR); return 1; }
    mpv_observe_property(g_mpv, 0, "media-title", MPV_FORMAT_STRING);
    mpv_set_wakeup_callback(g_mpv, wakeup, 0);

    cs("keybind i seek 85");
    cs("keybind LEFT seek -10");
    cs("keybind RIGHT seek 10");
    cs("keybind > add speed 0.1");
    cs("keybind < add speed -0.1");

    RegisterHotKey(g_hwnd, 1, 0, VK_MEDIA_PLAY_PAUSE);
    RegisterHotKey(g_hwnd, 2, 0, VK_MEDIA_NEXT_TRACK);
    RegisterHotKey(g_hwnd, 3, 0, VK_MEDIA_PREV_TRACK);
    RegisterHotKey(g_hwnd, 4, 0, VK_MEDIA_STOP);
    SetTimer(g_hwnd, 1, 1000, 0);
    DragAcceptFiles(g_hwnd, TRUE);
    ShowWindow(g_hwnd, SW_SHOW);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> files;
    for (int i = 1; i < argc; i++) files.push_back(argv[i]);
    if (!files.empty()) openFiles(files, false);
    LocalFree(argv);

    MSG msg;
    while (GetMessageW(&msg, 0, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    mpv_terminate_destroy(g_mpv);
    return 0;
}
