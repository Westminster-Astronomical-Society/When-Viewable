// Astro Targets (Win32). Build: g++ -std=c++17 -O2 -static -mwindows sky_planner.cpp -lwinhttp -lcomctl32 -lgdi32 -lcomdlg32
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <winhttp.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>
using std::string;

const double D = 3.14159265358979323846 / 180;
const int N = 721, STEP = 120;  // samples per night, seconds apart
double S(double a) { return sin(a * D); }
double C(double a) { return cos(a * D); }
double wrap(double a) { a = fmod(a, 360); return a < 0 ? a + 360 : a; }

enum { LAT = 100, LON, HGT, MINEL, TZ, OBJ, TWI, CALC, WB, DB, TONIGHT, DF, WF, DATEBOX, GO, CSV, MOON, INFO, STATUS, LIST, TABS,
       TFILE, TBROWSE, TARGETS, PNORTH, PSOUTH, PRELOAD, PSTATUS, PLIST, HELPBTN, HELPTEXT };
const UINT WM_LOOKUP = WM_APP + 1, WM_LOOKED = WM_APP + 2;  // worker thread -> targets window
const int COLS = 11;  // month, then 5 columns each for the 8th and the 22nd
const char* BODY[] = {"moon", "mercury", "venus", "mars", "jupiter", "saturn", "uranus", "neptune"};
const double TWILIM[] = {-18, -12, -6, -0.833};

struct Eq { double ra, dec; };
struct Night { time_t day; double alt[N], az[N], sun[N], moon[N], sep[N], illum[N]; bool dark[N], good[N]; };
struct Params { double lat, lon, minel, tw, off; bool pcTime; int body; Eq fixed; string name; };

HWND win, list, tabs;
Params P;
Night cur;
bool ready = false;
int tab = 0;  // 0 = 12-month schedule, 1 = nightly graph
std::vector<std::vector<string>> rows;
std::vector<std::pair<time_t, time_t>> rowDay;  // the 8th and the 22nd of each month
string ini;
RECT plot;
int x0 = 0, x1 = N - 1;  // visible samples

// ---------- astronomy ----------
Eq ecl(double lam, double bet, double eps) {
    return {wrap(atan2(S(lam) * C(eps) - tan(bet * D) * S(eps), C(lam)) / D),
            asin(S(bet) * C(eps) + C(bet) * S(eps) * S(lam)) / D};
}
Eq precess(Eq e, double T) {  // J2000 -> date
    double zeta = .6406161 * T + .0000839 * T * T, z = .6406161 * T + .0003041 * T * T, th = .556753 * T - .0001185 * T * T;
    double A = C(e.dec) * S(e.ra + zeta), B = C(th) * C(e.dec) * C(e.ra + zeta) - S(th) * S(e.dec);
    double Cc = S(th) * C(e.dec) * C(e.ra + zeta) + C(th) * S(e.dec);
    return {wrap(atan2(A, B) / D + z), asin(Cc) / D};
}
// JPL approximate Keplerian elements: a, e, I, L, perihelion, node, then rates per century
const double EL[8][12] = {
 {.38709927,.20563593,7.00497902,252.2503235,77.45779628,48.33076593,.00000037,.00001906,-.00594749,149472.67411175,.16047689,-.12534081},
 {.72333566,.00677672,3.39467605,181.9790995,131.60246718,76.67984255,.0000039,-.00004107,-.0007889,58517.81538729,.00268329,-.27769418},
 {1.00000261,.01671123,-.00001531,100.46457166,102.93768193,0,.00000562,-.00004392,-.01294668,35999.37244981,.32327364,0},
 {1.52371034,.0933941,1.84969142,-4.55343205,-23.94362959,49.55953891,.00001847,.00007882,-.00813131,19140.30268499,.44441088,-.29257343},
 {5.202887,.04838624,1.30439695,34.39644051,14.72847983,100.47390909,-.00011607,-.00013253,-.00183714,3034.74612775,.21252668,.20469106},
 {9.53667594,.05386179,2.48599187,49.95424423,92.59887831,113.66242448,-.0012506,-.00050991,.00193609,1222.49362201,-.41897216,-.28867794},
 {19.18916464,.04725744,.77263783,313.23810451,170.9542763,74.01692503,-.00196176,-.00004397,-.00242939,428.48202785,.40805281,.04240589},
 {30.06992276,.00859048,1.77004347,-55.12002969,44.96476227,131.78422574,.00026291,.00005105,.00035372,218.45945325,-.32241464,-.00508664}};
void helio(int k, double T, double* v) {
    double q[6];
    for (int i = 0; i < 6; i++) q[i] = EL[k][i] + EL[k][i + 6] * T;
    double a = q[0], e = q[1], I = q[2], w = q[4] - q[5], O = q[5], M = wrap(q[3] - q[4]) * D, E = M;
    for (int i = 0; i < 8; i++) E -= (E - e * sin(E) - M) / (1 - e * cos(E));
    double x = a * (cos(E) - e), y = a * sqrt(1 - e * e) * sin(E);
    v[0] = (C(w) * C(O) - S(w) * S(O) * C(I)) * x + (-S(w) * C(O) - C(w) * S(O) * C(I)) * y;
    v[1] = (C(w) * S(O) + S(w) * C(O) * C(I)) * x + (-S(w) * S(O) + C(w) * C(O) * C(I)) * y;
    v[2] = S(w) * S(I) * x + C(w) * S(I) * y;
}
Eq planet(int body, double T) {  // body 1..7 (Mercury..Neptune), J2000
    static const int idx[] = {0, 0, 1, 3, 4, 5, 6, 7};
    double p[3], e[3];
    helio(idx[body], T, p);
    helio(2, T, e);
    double x = p[0] - e[0], y = p[1] - e[1], z = p[2] - e[2];
    return ecl(atan2(y, x) / D, atan2(z, hypot(x, y)) / D, 23.43928);
}
void horiz(Eq e, double jd, double& alt, double& az) {
    double H = 280.46061837 + 360.98564736629 * (jd - 2451545) + P.lon - e.ra;
    alt = asin(S(P.lat) * S(e.dec) + C(P.lat) * C(e.dec) * C(H)) / D;
    az = wrap(atan2(-C(e.dec) * S(H), S(e.dec) * C(P.lat) - C(e.dec) * C(H) * S(P.lat)) / D);
}
double angle(double a1, double z1, double a2, double z2) {
    return acos(std::max(-1.0, std::min(1.0, S(a1) * S(a2) + C(a1) * C(a2) * C(z1 - z2)))) / D;
}

// ---------- time ----------
time_t dayOf(int y, int m, int d) { tm t = {}; t.tm_year = y - 1900; t.tm_mon = m - 1; t.tm_mday = d; t.tm_hour = 12; return _mkgmtime(&t); }
time_t noon(time_t day) {  // local noon of a calendar day
    if (!P.pcTime) return day - (time_t)(P.off * 3600);
    tm t = *gmtime(&day); t.tm_isdst = -1; return mktime(&t);
}
tm local(time_t u) { if (P.pcTime) return *localtime(&u); u += (time_t)(P.off * 3600); return *gmtime(&u); }
time_t tonight() { tm t = local(time(0) - 8 * 3600); return dayOf(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday); }
string fmt(const char* f, tm t) { char b[64]; strftime(b, sizeof b, f, &t); return b; }
string iso(time_t day) { return fmt("%Y-%m-%d", *gmtime(&day)); }
string hm(const Night& n, int i) { return fmt("%H:%M", local(noon(n.day) + (time_t)i * STEP)); }

void compute(Night& n, time_t day) {
    n.day = day;
    time_t start = noon(day);
    for (int i = 0; i < N; i++) {
        double jd = (start + (double)i * STEP) / 86400.0 + 2440587.5, d = jd - 2451545, T = d / 36525, eps = 23.4393 - .013 * T;
        double g = 357.528 + .9856003 * d, saz, maz;
        horiz(ecl(280.46 + .9856474 * d + 1.915 * S(g) + .02 * S(2 * g), 0, eps), jd, n.sun[i], saz);
        double a = 135 + 477198.87 * T, b = 259.3 - 413335.36 * T, c = 235.7 + 890534.22 * T, e = 269.9 + 954397.74 * T;
        double lam = 218.32 + 481267.881 * T + 6.29 * S(a) - 1.27 * S(b) + .66 * S(c) + .21 * S(e) - .19 * S(357.5 + 35999.05 * T) - .11 * S(186.5 + 966404.03 * T);
        double bet = 5.13 * S(93.3 + 483202.02 * T) + .28 * S(228.2 + 960400.89 * T) - .28 * S(318.3 + 6003.15 * T) - .17 * S(217.6 - 407332.21 * T);
        double par = .9508 + .0518 * C(a) + .0095 * C(b) + .0078 * C(c) + .0028 * C(e);
        horiz(ecl(lam, bet, eps), jd, n.moon[i], maz);
        n.moon[i] -= par * C(n.moon[i]);  // topocentric parallax
        if (P.body == 0) { n.alt[i] = n.moon[i]; n.az[i] = maz; }
        else horiz(precess(P.body > 0 ? planet(P.body, T) : P.fixed, T), jd, n.alt[i], n.az[i]);
        n.sep[i] = angle(n.alt[i], n.az[i], n.moon[i], maz);
        n.illum[i] = (1 - C(angle(n.sun[i], saz, n.moon[i], maz))) * 50;
        n.dark[i] = n.sun[i] < P.tw;
        n.good[i] = n.dark[i] && n.alt[i] >= P.minel;
    }
}
string spans(const Night& n, const bool* m) {
    string s;
    for (int i = 0; i < N; i++) {
        if (!m[i]) continue;
        int a = i;
        while (i + 1 < N && m[i + 1]) i++;
        s += (s.empty() ? "" : ", ") + hm(n, a) + "-" + hm(n, i);
    }
    return s.empty() ? "none" : s;
}

// ---------- settings and lookup ----------
string get(const char* k, const char* def, const char* sec = "main") { char b[1024]; GetPrivateProfileStringA(sec, k, def, b, sizeof b, ini.c_str()); return b; }
void put(const char* k, const string& v, const char* sec = "main") { WritePrivateProfileStringA(sec, k, v.c_str(), ini.c_str()); }
string text(int id) { char b[1024]; GetDlgItemTextA(win, id, b, sizeof b); return b; }
void say(int id, const string& s) { SetDlgItemTextA(win, id, s.c_str()); }

// Online name lookup (CDS Sesame). Safe to call from a worker thread. Gets coordinates and the SIMBAD object-type code.
bool sesame(const string& name, Eq& e, string& type) {
    std::wstring path = L"/cgi-bin/nph-sesame/-oI?";
    for (unsigned char c : name) { wchar_t b[8]; swprintf(b, 8, L"%%%02X", c); path += b; }
    string body;
    HINTERNET s = WinHttpOpen(L"SkyPlanner", 0, NULL, NULL, 0);
    WinHttpSetTimeouts(s, 10000, 10000, 15000, 15000);
    HINTERNET c = WinHttpConnect(s, L"cds.unistra.fr", 443, 0);
    HINTERNET r = WinHttpOpenRequest(c, L"GET", path.c_str(), NULL, NULL, NULL, WINHTTP_FLAG_SECURE);
    if (r && WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(r, NULL)) {
        char b[2048]; DWORD got = 0;  // the server may hold the connection open after "====Done", so stop there
        while (body.find("====Done") == string::npos && WinHttpReadData(r, b, sizeof b, &got) && got) body.append(b, got);
    }
    WinHttpCloseHandle(r); WinHttpCloseHandle(c); WinHttpCloseHandle(s);
    size_t at = body.find("\n%J ");
    if (at == string::npos || sscanf(body.c_str() + at + 4, "%lf %lf", &e.ra, &e.dec) != 2) return false;
    type.clear();
    size_t t = body.find("\n%C.0 ");
    if (t != string::npos) { t += 6; type = body.substr(t, body.find_first_of("\r\n", t) - t); }
    return true;
}
string typeName(const string& code) {  // SIMBAD object-type codes, most common ones for imaging
    static const char* T[][2] = {
        {"G", "Galaxy"}, {"GiP", "Galaxy in pair"}, {"GiG", "Galaxy in group"}, {"GiC", "Galaxy in cluster"},
        {"BiC", "Brightest galaxy in cluster"}, {"IG", "Interacting galaxies"}, {"PaG", "Galaxy pair"}, {"GrG", "Galaxy group"},
        {"CGG", "Compact galaxy group"}, {"ClG", "Galaxy cluster"}, {"SCG", "Supercluster"}, {"Sy1", "Seyfert 1 galaxy"},
        {"Sy2", "Seyfert 2 galaxy"}, {"SyG", "Seyfert galaxy"}, {"AGN", "Active galaxy"}, {"LIN", "LINER galaxy"},
        {"SBG", "Starburst galaxy"}, {"H2G", "HII galaxy"}, {"EmG", "Emission-line galaxy"}, {"bCG", "Blue compact galaxy"},
        {"LSB", "Low surface brightness galaxy"}, {"rG", "Radio galaxy"}, {"QSO", "Quasar"}, {"Bla", "Blazar"},
        {"BLL", "BL Lac object"}, {"LeG", "Gravitationally lensed galaxy"}, {"LeQ", "Gravitationally lensed quasar"},
        {"LeI", "Gravitationally lensed image"}, {"gLe", "Gravitational lens"}, {"SNR", "Supernova remnant"},
        {"PN", "Planetary nebula"}, {"HII", "Emission nebula (HII region)"}, {"RNe", "Reflection nebula"}, {"DNe", "Dark nebula"},
        {"MoC", "Molecular cloud"}, {"Cld", "Cloud"}, {"ISM", "Interstellar matter"}, {"EmO", "Emission object"},
        {"bub", "Bubble"}, {"OpC", "Open cluster"}, {"GlC", "Globular cluster"}, {"Cl*", "Star cluster"},
        {"As*", "Stellar association"}, {"*", "Star"}, {"**", "Double star"}, {"PM*", "High proper-motion star"},
        {"BY*", "Variable star (BY Dra)"}, {"V*", "Variable star"}, {"WD*", "White dwarf"}, {"LM*", "Low-mass star"},
        {"Em*", "Emission-line star"}, {"Or*", "Young variable star"}, {"Y*O", "Young stellar object"},
        {"HH", "Herbig-Haro object"}, {"WR*", "Wolf-Rayet star"}, {"C*", "Carbon star"}, {"Psr", "Pulsar"},
        {"Rad", "Radio source"}, {"Ae*", "Herbig Ae/Be star"}, {"SB*", "Spectroscopic binary star"}, {"EB*", "Eclipsing binary star"},
        {"Neb", "Nebula"}, {"GNe", "Nebula"}, {"PoG", "Part of a galaxy"}, {"SFR", "Star-forming region"}, {"X", "X-ray source"}};
    string c = code;  // the service pads the code with spaces
    c.erase(c.find_last_not_of(" \t") + 1);
    c.erase(0, c.find_first_not_of(" \t"));
    for (auto& t : T) if (c == t[0]) return t[1];
    return c;
}
// Resolve without the network: Moon/planets, typed RA/Dec, or the cache.
// Returns 2 = fully known, 1 = cached coordinates but no type yet, 0 = needs an online lookup.
int known(const string& name, int& body, Eq& e, string& type) {
    string key = name;
    for (auto& c : key) c = tolower((unsigned char)c);
    body = -1;
    type.clear();
    for (int i = 0; i < 8; i++) if (key == BODY[i]) { body = i; type = i ? "Planet" : "Moon"; return 2; }
    size_t sg = key.find_first_of("+-");
    if (isdigit((unsigned char)key[0]) && sg != string::npos) {  // typed "h m s +d m s"
        string t = key;
        for (auto& c : t) if (!isdigit((unsigned char)c) && c != '.') c = ' ';
        double h = 0, m = 0, s = 0, d = 0, dm = 0, ds = 0;
        if (sscanf(t.substr(0, sg).c_str(), "%lf %lf %lf", &h, &m, &s) >= 1 && sscanf(t.substr(sg).c_str(), "%lf %lf %lf", &d, &dm, &ds) >= 1) {
            e = {(h + m / 60 + s / 3600) * 15, (d + dm / 60 + ds / 3600) * (key[sg] == '-' ? -1 : 1)};
            return 2;
        }
    }
    string hit = get(key.c_str(), "", "cache");  // "ra dec|type"
    if (sscanf(hit.c_str(), "%lf %lf", &e.ra, &e.dec) != 2) return 0;
    size_t bar = hit.find('|');
    if (bar == string::npos) return 1;
    type = typeName(hit.substr(bar + 1));
    return 2;
}
void remember(const string& name, Eq e, const string& code) {
    string key = name;
    for (auto& c : key) c = tolower((unsigned char)c);
    put(key.c_str(), std::to_string(e.ra) + " " + std::to_string(e.dec) + "|" + code, "cache");
}
string objType;  // type of the main window's object, for the info line
bool resolve() {
    if (known(P.name, P.body, P.fixed, objType)) return true;
    string code;
    if (!sesame(P.name, P.fixed, code)) return false;
    remember(P.name, P.fixed, code);
    objType = typeName(code);
    return true;
}

void save() {
    const char* k[] = {"lat", "lon", "height", "minel", "tz", "object"};
    for (int i = 0; i < 6; i++) put(k[i], text(LAT + i));
    put("twilight", std::to_string(SendDlgItemMessageA(win, TWI, CB_GETCURSEL, 0, 0)));
    put("moon", IsDlgButtonChecked(win, MOON) ? "1" : "0");
    put("targets", text(TFILE));
    RECT r; GetWindowRect(win, &r);
    if (!IsIconic(win) && !IsZoomed(win)) put("size", std::to_string(r.right - r.left) + " " + std::to_string(r.bottom - r.top));
}
bool number(int id, double lo, double hi, double& v) {
    string s = text(id); char* end;
    v = strtod(s.c_str(), &end);
    return end != s.c_str() && !*end && v >= lo && v <= hi;
}

void show(time_t day) {
    compute(cur, day);
    say(DATEBOX, iso(day));
    x0 = 0; x1 = N - 1;
    int a = -1, b = -1;
    for (int i = 0; i < N; i++) if (cur.sun[i] < 0) { if (a < 0) a = i; b = i; }
    if (a >= 0) { x0 = std::max(0, a - 30); x1 = std::min(N - 1, b + 30); }
    InvalidateRect(win, NULL, TRUE);
}

string trim(string s) {
    s.erase(0, s.find_first_not_of(" \t\r\n"));
    s.erase(s.find_last_not_of(" \t\r\n") + 1);
    return s;
}
bool readSite(Params& q) {  // location, time zone, minimum elevation and twilight from the main window
    double h;
    q = P;
    q.pcTime = text(TZ).empty();
    q.off = 0;
    if (!number(LAT, -90, 90, q.lat) || !number(LON, -180, 180, q.lon) || !number(HGT, -500, 10000, h) ||
        !number(MINEL, -90, 90, q.minel) || (!q.pcTime && !number(TZ, -14, 14, q.off))) return false;
    q.tw = TWILIM[std::max(0, (int)SendDlgItemMessageA(win, TWI, CB_GETCURSEL, 0, 0))];
    return true;
}

void calculate() {
    Params q;
    bool ok = readSite(q);
    q.name = trim(text(OBJ));
    if (!ok || q.name.empty()) {
        MessageBoxA(win, "Check the inputs: all must be in range, and an object is required.", "Astro Targets", MB_ICONWARNING);
        return;
    }
    Params old = P;
    P = q;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    if (!resolve()) {
        P = old;
        MessageBoxA(win, "Object not found, or no internet connection.\nYou can also type RA and Dec: 05 34 31 +22 00 52", "Astro Targets", MB_ICONERROR);
        return;
    }
    save();
    // recent objects, newest first
    string recent = P.name, rest = get("recent", "") + "|";
    SendDlgItemMessageA(win, OBJ, CB_RESETCONTENT, 0, 0);
    int count = 1;
    for (size_t a = 0, b; (b = rest.find('|', a)) != string::npos; a = b + 1) {
        string s = rest.substr(a, b - a);
        if (!s.empty() && s != P.name && count < 15) { recent += "|" + s; count++; }
    }
    put("recent", recent);
    recent += "|";
    for (size_t a = 0, b; (b = recent.find('|', a)) != string::npos; a = b + 1)
        SendDlgItemMessageA(win, OBJ, CB_ADDSTRING, 0, (LPARAM)recent.substr(a, b - a).c_str());
    say(OBJ, P.name);

    Eq e = P.body > 0 ? planet(P.body, (time(0) / 86400.0 + 2440587.5 - 2451545) / 36525) : P.fixed;
    char info[300];
    if (P.body == 0) snprintf(info, sizeof info, "Moon: position changes hourly; see graph.");
    else {
        int r = (int)llround(e.ra * 240) % 86400, d = (int)llround(fabs(e.dec) * 3600);
        string label = P.name + (objType.empty() ? "" : " (" + objType + ")");
        snprintf(info, sizeof info, "%s:  RA %02dh %02dm %02ds   Dec %c%02d deg %02d' %02d\" (J2000%s)", label.c_str(),
                 r / 3600, r / 60 % 60, r % 60, e.dec < 0 ? '-' : '+', d / 3600, d / 60 % 60, d % 60, P.body > 0 ? ", now" : "");
    }
    say(INFO, info);

    time_t now = tonight();
    tm t = *gmtime(&now);
    rows.clear(); rowDay.clear();
    ListView_DeleteAllItems(list);
    static Night n;
    for (int i = 0; i < 12; i++) {
        int m = t.tm_mon + i, y = t.tm_year + 1900 + m / 12;
        time_t days[2] = {dayOf(y, m % 12 + 1, 8), dayOf(y, m % 12 + 1, 22)};
        std::vector<string> row = {fmt("%b %Y", *gmtime(&days[0]))};
        for (time_t day : days) {
            compute(n, day);
            int best = -1;
            for (int j = 0; j < N; j++)
                if (n.dark[j] && (best < 0 || n.alt[j] > n.alt[best])) best = j;
            int mid = best < 0 ? N / 2 : best;
            char hi[32] = "none", lit[16], sep[16];
            if (best >= 0) snprintf(hi, 32, "%.0f deg at %s", n.alt[best], hm(n, best).c_str());
            snprintf(lit, 16, "%.0f%%", n.illum[mid]);
            snprintf(sep, 16, "%.0f deg", n.sep[mid]);
            for (const string& s : {spans(n, n.dark), spans(n, n.good), string(hi), string(lit), string(sep)}) row.push_back(s);
        }
        rows.push_back(row);
        rowDay.push_back({days[0], days[1]});
        LVITEMA it = {};
        it.mask = LVIF_TEXT; it.iItem = i; it.pszText = (LPSTR)rows[i][0].c_str();
        SendMessageA(list, LVM_INSERTITEMA, 0, (LPARAM)&it);
        for (int c = 1; c < COLS; c++) {
            it.iSubItem = c; it.pszText = (LPSTR)rows[i][c].c_str();
            SendMessageA(list, LVM_SETITEMTEXTA, i, (LPARAM)&it);
        }
    }
    int sy, sm, sd;
    bool typed = ready && sscanf(text(DATEBOX).c_str(), "%d-%d-%d", &sy, &sm, &sd) == 3;
    ready = true;
    show(typed ? dayOf(sy, sm, sd) : now);
}

void exportCsv() {
    if (rows.empty()) return;
    char file[MAX_PATH] = "visibility.csv";
    OPENFILENAMEA o = {};
    o.lStructSize = sizeof o; o.hwndOwner = win; o.lpstrFilter = "CSV\0*.csv\0"; o.lpstrFile = file;
    o.nMaxFile = MAX_PATH; o.lpstrDefExt = "csv"; o.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameA(&o)) return;
    FILE* f = fopen(file, "w");
    if (!f) { MessageBoxA(win, "Could not write that file.", "Astro Targets", MB_ICONERROR); return; }
    fputs("Month,8th dark,8th above min elevation,8th highest in dark,8th moon lit,8th moon distance,"
          "22nd dark,22nd above min elevation,22nd highest in dark,22nd moon lit,22nd moon distance\n", f);
    for (auto& r : rows) { for (auto& c : r) fprintf(f, "\"%s\",", c.c_str()); fputc('\n', f); }
    fclose(f);
}

// ---------- drawing ----------
void line(HDC dc, int ax, int ay, int bx, int by) { MoveToEx(dc, ax, ay, 0); LineTo(dc, bx, by); }
void label(HDC dc, int x, int y, const string& s, COLORREF c = 0) { SetTextColor(dc, c); TextOutA(dc, x, y, s.c_str(), (int)s.size()); }
void paint(HDC dc) {
    if (!ready || tab != 1) return;
    int L = plot.left, R = plot.right, T = plot.top, B = plot.bottom;
    auto X = [&](int i) { return L + (int)((double)(i - x0) * (R - L) / (x1 - x0)); };
    auto Y = [&](double v, double top) { return B - (int)(v / top * (B - T)); };
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    HBRUSH br = (HBRUSH)GetStockObject(DC_BRUSH);
    for (int i = x0; i < x1; i++) {
        double s = cur.sun[i];
        SelectObject(dc, br);
        SetDCBrushColor(dc, s < -18 ? RGB(190,195,220) : s < -12 ? RGB(205,210,232) : s < -6 ? RGB(220,224,240) : s < -.833 ? RGB(235,238,248) : RGB(255,252,235));
        RECT r = {X(i), T, X(i + 1), B};
        FillRect(dc, &r, br);
        if (cur.good[i] && cur.alt[i] > 0) { SetDCBrushColor(dc, RGB(165,225,165)); r.top = Y(cur.alt[i], 90); FillRect(dc, &r, br); }
    }
    HPEN grid = CreatePen(PS_DOT, 1, RGB(140,140,140));
    HGDIOBJ oldPen = SelectObject(dc, grid);
    const char* dirs[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW", "N"};
    for (int k = 0; k <= 6; k++) label(dc, L - 30, Y(k * 15, 90) - 7, std::to_string(k * 15), RGB(0,100,0));
    for (int k = 0; k <= 8; k++) {
        line(dc, L, Y(k * 45, 360), R, Y(k * 45, 360));
        label(dc, R + 5, Y(k * 45, 360) - 7, std::to_string(k * 45) + " " + dirs[k], RGB(200,100,0));
    }
    for (int i = x0; i <= x1; i++) {
        tm t = local(noon(cur.day) + (time_t)i * STEP);
        if (t.tm_min < STEP / 60 && t.tm_hour % 2 == 0) { line(dc, X(i), T, X(i), B); label(dc, X(i) - 14, B + 4, hm(cur, i)); }
    }
    auto curve = [&](const double* v, double top, COLORREF c, int width, int style, bool azim) {
        HPEN p = CreatePen(style, width, c);
        SelectObject(dc, p);
        for (int i = x0; i < x1; i++) {
            if (azim ? fabs(v[i + 1] - v[i]) > 180 : (v[i] < 0 || v[i + 1] < 0)) continue;
            line(dc, X(i), Y(v[i], top), X(i + 1), Y(v[i + 1], top));
        }
        SelectObject(dc, grid);
        DeleteObject(p);
    };
    curve(cur.alt, 90, RGB(0,110,0), 3, PS_SOLID, false);
    curve(cur.az, 360, RGB(230,120,0), 2, PS_SOLID, true);
    if (IsDlgButtonChecked(win, MOON)) curve(cur.moon, 90, RGB(100,100,100), 1, PS_SOLID, false);
    if (P.minel >= 0) {
        HPEN red = CreatePen(PS_DASH, 1, RGB(210,0,0));
        SelectObject(dc, red);
        line(dc, L, Y(P.minel, 90), R, Y(P.minel, 90));
        SelectObject(dc, grid);
        DeleteObject(red);
    }
    SelectObject(dc, oldPen);
    DeleteObject(grid);
    label(dc, L, T - 32, P.name + ", night of " + iso(cur.day) + "   Observable: " + spans(cur, cur.good));
    label(dc, L, T - 17, "Elevation (green, left)", RGB(0,110,0));
    label(dc, L + 150, T - 17, "Azimuth (orange, right)", RGB(200,100,0));
    label(dc, L + 310, T - 17, "Moon (gray)   Min elevation (red)", RGB(90,90,90));
}

HWND add(const char* cls, const char* s, DWORD style, int x, int y, int w, int h, int id = -1) {
    HWND c = CreateWindowExA(0, cls, s, WS_CHILD | WS_VISIBLE | style, x, y, w, h, win, (HMENU)(INT_PTR)id, 0, 0);
    SendMessageA(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 1);
    return c;
}
void build() {
    const DWORD ED = WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, BT = WS_TABSTOP;
    const char* lab[] = {"Latitude (N+)", "Longitude (E+)", "Altitude (m)", "Min elevation", "UTC offset (blank=PC)"};
    const char* key[] = {"lat", "lon", "height", "minel", "tz"};
    const char* def[] = {"39.58", "-77.00", "230", "30", ""};
    for (int i = 0; i < 5; i++) {
        add("STATIC", lab[i], 0, 10 + i * 130, 6, 125, 16);
        add("EDIT", get(key[i], def[i]).c_str(), ED, 10 + i * 130, 23, 115, 22, LAT + i);
    }
    add("STATIC", "Object (name or RA Dec)", 0, 10, 50, 240, 16);
    add("COMBOBOX", "", CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_TABSTOP | WS_VSCROLL, 10, 67, 245, 240, OBJ);
    say(OBJ, get("object", "M1"));
    add("STATIC", "Night means", 0, 270, 50, 120, 16);
    add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP, 270, 67, 160, 200, TWI);
    for (const char* s : {"Astronomical (-18)", "Nautical (-12)", "Civil (-6)", "Sunset/sunrise"}) SendDlgItemMessageA(win, TWI, CB_ADDSTRING, 0, (LPARAM)s);
    SendDlgItemMessageA(win, TWI, CB_SETCURSEL, atoi(get("twilight", "0").c_str()), 0);
    add("BUTTON", "Calculate", BT, 445, 66, 100, 25, CALC);
    add("BUTTON", "Export CSV", BT, 555, 66, 100, 25, CSV);
    add("STATIC", "Targets file", 0, 670, 6, 200, 16);
    add("EDIT", get("targets", "Astro Targets.txt").c_str(), ED, 670, 23, 220, 22, TFILE);
    add("BUTTON", "...", BT, 895, 22, 28, 24, TBROWSE);
    add("BUTTON", "Tonight's targets...", BT, 670, 66, 140, 25, TARGETS);
    add("BUTTON", "Help (F1)", BT, 820, 66, 75, 25, HELPBTN);
    add("STATIC", "", 0, 10, 98, 900, 18, INFO);
    tabs = add(WC_TABCONTROLA, "", WS_TABSTOP, 10, 120, 100, 24, TABS);
    TCITEMA ti = {};
    ti.mask = TCIF_TEXT;
    for (const char* s : {"12-month schedule", "Nightly graph"}) {
        ti.pszText = (LPSTR)s;
        SendMessageA(tabs, TCM_INSERTITEMA, SendMessageA(tabs, TCM_GETITEMCOUNT, 0, 0), (LPARAM)&ti);
    }
    const int NY = 150;  // graph-tab controls
    const char* nav[] = {"<< Week", "< Day", "Tonight", "Day >", "Week >>"};
    for (int i = 0; i < 5; i++) add("BUTTON", nav[i], BT, 10 + i * 75, NY, 70, 24, WB + i);
    add("EDIT", "", ED, 395, NY + 1, 90, 22, DATEBOX);
    add("BUTTON", "Go", BT, 490, NY, 40, 24, GO);
    add("BUTTON", "Show Moon", BS_AUTOCHECKBOX | BT, 545, NY + 1, 100, 22, MOON);
    CheckDlgButton(win, MOON, get("moon", "1") == "1");
    add("STATIC", "Press Calculate. Dates are evenings. Double-click a date's cells to graph that night.", 0, 10, 0, 900, 18, STATUS);
    list = add(WC_LISTVIEWA, "", LVS_REPORT | LVS_SINGLESEL | WS_BORDER | WS_TABSTOP, 10, 0, 100, 100, LIST);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    const char* cols[] = {"Month", "8th: Dark", "8th: Above min el. (dark)", "8th: Highest", "8th: Moon lit", "8th: Moon dist.",
                          "22nd: Dark", "22nd: Above min el. (dark)", "22nd: Highest", "22nd: Moon lit", "22nd: Moon dist."};
    int widths[] = {70, 90, 170, 110, 75, 90, 90, 170, 110, 75, 90};
    for (int i = 0; i < COLS; i++) {
        LVCOLUMNA c = {};
        c.mask = LVCF_TEXT | LVCF_WIDTH; c.pszText = (LPSTR)cols[i]; c.cx = widths[i];
        SendMessageA(list, LVM_INSERTCOLUMNA, i, (LPARAM)&c);
    }
}

void setTab(int t) {
    tab = t;
    SendMessageA(tabs, TCM_SETCURSEL, t, 0);
    ShowWindow(list, t == 0 ? SW_SHOW : SW_HIDE);
    for (int id = WB; id <= GO; id++) ShowWindow(GetDlgItem(win, id), t == 1 ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(win, MOON), t == 1 ? SW_SHOW : SW_HIDE);
    InvalidateRect(win, NULL, TRUE);
}

// ---------- tonight's targets window ----------
struct Target {
    string name, notes, type, code;
    int body = -1, state = 0;  // state: as returned by known(); after lookup 2 = found, -1 = not found
    Eq eq{};
    int transit = -1;
    double tAlt = 0, tAz = 0, hours = 0, peak = -90;
    bool daylight = false;
};
struct Lookup { HWND to; std::vector<string> names; std::vector<Eq> eq; std::vector<string> code; std::vector<char> ok; };
HWND pop, plist;
std::vector<Target> targets;
time_t popDay;
Params popSite;  // site settings the list was computed with
bool looking = false;

DWORD WINAPI lookupThread(void* arg) {
    Lookup* j = (Lookup*)arg;
    for (size_t i = 0; i < j->names.size(); i++) {
        PostMessageA(j->to, WM_LOOKUP, i, 0);
        j->ok[i] = sesame(j->names[i], j->eq[i], j->code[i]);
    }
    if (!PostMessageA(j->to, WM_LOOKED, 0, (LPARAM)j)) delete j;  // window gone
    return 0;
}
string utf8ToAnsi(const string& s) {  // Notepad saves UTF-8; the window uses the ANSI code page
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), (int)s.size(), NULL, 0);
    if (n <= 0) return s;  // not UTF-8: already ANSI
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    int m = WideCharToMultiByte(CP_ACP, 0, w.c_str(), n, NULL, 0, NULL, NULL);
    string a(m, 0);
    WideCharToMultiByte(CP_ACP, 0, w.c_str(), n, &a[0], m, NULL, NULL);
    return a;
}
string targetsPath() {  // a relative name means next to the program
    string f = trim(text(TFILE));
    if (f.empty()) f = "Astro Targets.txt";
    if (f.size() > 1 && (f[1] == ':' || f[0] == '\\' || f[0] == '/')) return f;
    char exe[MAX_PATH];
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    string dir = exe;
    return dir.substr(0, dir.find_last_of("\\/") + 1) + f;
}
void popSay(const string& s) { SetDlgItemTextA(pop, PSTATUS, s.c_str()); }

void fillTargets() {
    SendMessageA(plist, LVM_DELETEALLITEMS, 0, 0);
    bool north = IsDlgButtonChecked(pop, PNORTH), south = IsDlgButtonChecked(pop, PSOUTH);
    int row = 0, shown = 0;
    for (size_t k = 0; k < targets.size(); k++) {
        Target& t = targets[k];
        bool found = t.state > 0;
        if (found && t.transit >= 0) {
            bool isNorth = t.tAz < 90 || t.tAz > 270;
            if (isNorth ? !north : !south) continue;
        }
        string cells[7];
        cells[0] = t.name;
        cells[1] = found ? t.type : "Not found online";
        if (found && t.transit >= 0) {
            static Night n;  // only the clock time is needed here
            n.day = popDay;
            Params saved = P;
            P = popSite;  // local time as the list was computed
            cells[2] = hm(n, t.transit) + (t.daylight ? " (daylight)" : "");
            P = saved;
            char b[32];
            snprintf(b, sizeof b, "%.0f deg", t.tAlt); cells[3] = b;
            cells[4] = (t.tAz < 90 || t.tAz > 270) ? "North" : "South";
            snprintf(b, sizeof b, "%.1f h", t.hours); cells[5] = b;
        }
        cells[6] = t.notes;
        LVITEMA it = {};
        it.mask = LVIF_TEXT | LVIF_PARAM; it.iItem = row; it.lParam = (LPARAM)k; it.pszText = (LPSTR)cells[0].c_str();
        SendMessageA(plist, LVM_INSERTITEMA, 0, (LPARAM)&it);
        it.mask = LVIF_TEXT;
        for (int c = 1; c < 7; c++) { it.iSubItem = c; it.pszText = (LPSTR)cells[c].c_str(); SendMessageA(plist, LVM_SETITEMTEXTA, row, (LPARAM)&it); }
        row++;
        shown += found;
    }
    char b[200];
    snprintf(b, sizeof b, "Night of %s: %d object(s) shown, best first. Double-click one to graph it.", iso(popDay).c_str(), shown);
    popSay(b);
}

void rankTargets() {  // compute tonight for every target with the main window's site settings, then sort
    Params site;
    if (!readSite(site)) { popSay("Check the location inputs in the main window, then press Reload."); return; }
    Params saved = P;
    static Night n;
    P = popSite = site;
    popDay = tonight();
    for (Target& t : targets) {
        if (t.state <= 0) continue;
        P = site; P.body = t.body; P.fixed = t.eq;
        compute(n, popDay);
        t.transit = 0; t.hours = 0; t.peak = -90;
        for (int i = 0; i < N; i++) {
            if (n.alt[i] > n.alt[t.transit]) t.transit = i;  // upper transit = highest point
            if (n.good[i]) t.hours += STEP / 3600.0;
            if (n.dark[i]) t.peak = std::max(t.peak, n.alt[i]);
        }
        t.tAlt = n.alt[t.transit]; t.tAz = n.az[t.transit]; t.daylight = !n.dark[t.transit];
    }
    P = saved;
    std::stable_sort(targets.begin(), targets.end(), [](const Target& a, const Target& b) {
        if ((a.state > 0) != (b.state > 0)) return a.state > 0;  // not-found ones last
        if (fabs(a.hours - b.hours) > 0.01) return a.hours > b.hours;  // most usable dark time above min elevation
        return a.peak > b.peak;  // then highest in the dark
    });
    fillTargets();
}

void loadTargets() {
    if (looking) return;
    string path = targetsPath();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { popSay("Can't open " + path); return; }
    targets.clear();
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        string s = line;
        if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3);  // UTF-8 byte-order mark
        s = utf8ToAnsi(s);
        size_t comma = s.find(',');
        Target t;
        t.name = trim(s.substr(0, comma));
        if (comma != string::npos) t.notes = trim(s.substr(comma + 1));
        if (t.name.empty() || t.name[0] == '#') continue;  // blank line or comment
        t.state = known(t.name, t.body, t.eq, t.type);
        targets.push_back(t);
    }
    fclose(f);
    if (targets.empty()) { popSay("No objects in " + path); return; }
    Lookup* j = new Lookup{pop, {}, {}, {}, {}};
    for (Target& t : targets) if (t.state < 2) { j->names.push_back(t.name); j->eq.push_back(t.eq); }
    if (j->names.empty()) { delete j; rankTargets(); return; }
    j->code.resize(j->names.size()); j->ok.resize(j->names.size());
    looking = true;
    EnableWindow(GetDlgItem(pop, PRELOAD), FALSE);
    CloseHandle(CreateThread(NULL, 0, lookupThread, j, 0, NULL));
}

LRESULT CALLBACK popProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE: {
        int w = LOWORD(lp), ht = HIWORD(lp);
        MoveWindow(plist, 10, 40, w - 20, ht - 70, TRUE);
        MoveWindow(GetDlgItem(h, PSTATUS), 10, ht - 24, w - 20, 18, TRUE);
        return 0;
    }
    case WM_LOOKUP: {
        char b[300];
        int need = 0;
        for (Target& t : targets) need += t.state < 2;
        snprintf(b, sizeof b, "Looking up objects online: %d of %d...", (int)wp + 1, need);
        popSay(b);
        return 0;
    }
    case WM_LOOKED: {
        Lookup* j = (Lookup*)lp;
        for (size_t i = 0; i < j->names.size(); i++)
            for (Target& t : targets)
                if (t.state < 2 && t.name == j->names[i]) {
                    if (j->ok[i]) { t.eq = j->eq[i]; t.type = typeName(j->code[i]); t.state = 2; remember(t.name, t.eq, j->code[i]); }
                    else if (t.state == 0) t.state = -1;  // keep cached coordinates if only the type lookup failed
                }
        delete j;
        looking = false;
        EnableWindow(GetDlgItem(h, PRELOAD), TRUE);
        rankTargets();
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == PRELOAD) loadTargets();
        else if (LOWORD(wp) == PNORTH || LOWORD(wp) == PSOUTH) {
            put(LOWORD(wp) == PNORTH ? "north" : "south", IsDlgButtonChecked(h, LOWORD(wp)) ? "1" : "0");
            if (!looking) fillTargets();
        }
        return 0;
    case WM_NOTIFY: {
        NMITEMACTIVATE* a = (NMITEMACTIVATE*)lp;
        if (a->hdr.idFrom == PLIST && a->hdr.code == NM_DBLCLK && a->iItem >= 0) {
            LVITEMA it = {};
            it.mask = LVIF_PARAM; it.iItem = a->iItem;
            SendMessageA(plist, LVM_GETITEMA, 0, (LPARAM)&it);
            Target& t = targets[it.lParam];
            if (t.state <= 0) return 0;
            say(OBJ, t.name);
            say(DATEBOX, iso(tonight()));
            calculate();  // fills the 12-month table and graphs tonight
            setTab(1);
            SetForegroundWindow(win);
        }
        return 0;
    }
    case WM_CLOSE: {
        RECT r; GetWindowRect(h, &r);
        put("targetsize", std::to_string(r.right - r.left) + " " + std::to_string(r.bottom - r.top));
        DestroyWindow(h);
        return 0;
    }
    case WM_DESTROY: pop = NULL; looking = false; return 0;  // a running lookup finds the window gone and frees itself
    }
    return DefWindowProcA(h, msg, wp, lp);
}

void openTargets() {
    if (pop) { ShowWindow(pop, SW_RESTORE); SetForegroundWindow(pop); loadTargets(); return; }
    int w = 1000, ht = 560;
    sscanf(get("targetsize", "").c_str(), "%d %d", &w, &ht);
    pop = CreateWindowExA(0, "SkyTargets", "Tonight's Targets", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, w, ht, win, 0, 0, 0);
    auto ctl = [](const char* cls, const char* s, DWORD style, int x, int y, int cw, int chh, int id) {
        HWND c = CreateWindowExA(0, cls, s, WS_CHILD | WS_VISIBLE | style, x, y, cw, chh, pop, (HMENU)(INT_PTR)id, 0, 0);
        SendMessageA(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 1);
        return c;
    };
    ctl("BUTTON", "Include objects that transit north", BS_AUTOCHECKBOX | WS_TABSTOP, 10, 10, 210, 22, PNORTH);
    ctl("BUTTON", "Include objects that transit south", BS_AUTOCHECKBOX | WS_TABSTOP, 230, 10, 210, 22, PSOUTH);
    ctl("BUTTON", "Reload file", WS_TABSTOP, 460, 9, 90, 24, PRELOAD);
    ctl("STATIC", "", 0, 10, 0, 100, 18, PSTATUS);
    CheckDlgButton(pop, PNORTH, get("north", "1") == "1");
    CheckDlgButton(pop, PSOUTH, get("south", "1") == "1");
    plist = ctl(WC_LISTVIEWA, "", LVS_REPORT | LVS_SINGLESEL | WS_BORDER | WS_TABSTOP, 10, 40, 100, 100, PLIST);
    ListView_SetExtendedListViewStyle(plist, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    const char* cols[] = {"Object", "Type", "Transit", "El. at transit", "Transits", "Usable tonight", "Notes"};
    int widths[] = {130, 170, 110, 85, 65, 95, 330};
    for (int i = 0; i < 7; i++) {
        LVCOLUMNA c = {};
        c.mask = LVCF_TEXT | LVCF_WIDTH; c.pszText = (LPSTR)cols[i]; c.cx = widths[i];
        SendMessageA(plist, LVM_INSERTCOLUMNA, i, (LPARAM)&c);
    }
    RECT r; GetClientRect(pop, &r);
    SendMessageA(pop, WM_SIZE, 0, MAKELPARAM(r.right, r.bottom));
    ShowWindow(pop, SW_SHOW);
    loadTargets();
}

// ---------- help window ----------
const char* HELP = R"HELP(ASTRO TARGETS - HELP
====================

Astro Targets shows when objects are well placed in a dark sky from your
site. It has three parts: a 12-month schedule for one object, a graph of one
night, and Tonight's Targets, which reads your own list of objects from a
text file and ranks them for tonight.

Press F1 or the Help button at any time to open this window.


YOUR SITE (top row of the main window)
--------------------------------------
  Latitude (N+)    Degrees, north is positive.          Example: 39.58
  Longitude (E+)   Degrees, east is positive, so west
                   longitudes are negative.             Example: -77.00
  Altitude (m)     Height above sea level, in meters.
  Min elevation    The lowest elevation, in degrees, you can image at
                   (trees, houses, haze). Dark time above it is "usable".
  UTC offset       Hours from UTC, such as -5. Leave it blank to use the
                   PC's time zone, which also follows daylight saving time.
  Night means      When the sky counts as dark: Astronomical (Sun 18 deg
                   below the horizon), Nautical (12), Civil (6), or plain
                   sunset to sunrise.

These settings are saved when you press Calculate and when you close the
program.


ONE OBJECT
----------
Type a name in the Object box and press Calculate (or Enter).

  - Catalog names are looked up online (the CDS Sesame service, which
    searches SIMBAD, NED and VizieR): M51, NGC 7293, IC 342, Sh2-216,
    Abell 2218, LDN 1235, Arp 316, HCG 44, 3C 273, Barnard's Star...
  - Moon, Mercury, Venus, Mars, Jupiter, Saturn, Uranus and Neptune work
    without the internet.
  - Or type J2000 coordinates: RA as hours minutes seconds, then Dec as
    degrees minutes seconds with its + or - sign:
        05 34 31 +22 00 52

The line under the inputs shows the coordinates and the object's type. The
Object box's drop-down holds your 15 most recent objects.

12-month schedule tab
  One row per month, for the evenings of the 8th and of the 22nd:
    Dark                   when the sky is dark (see "Night means")
    Above min el. (dark)   dark AND above your minimum elevation: the
                           usable time
    Highest                highest elevation while dark, and when
    Moon lit               how much of the Moon is lit, in percent
    Moon dist.             distance from the Moon to the object, in degrees
  Double-click a row to graph that night: on the 8th's columns for the 8th,
  on the 22nd's columns for the 22nd.
  Export CSV saves the table for a spreadsheet.

Nightly graph tab
  Green line     the object's elevation (left scale, degrees)
  Orange line    its azimuth (right scale, degrees and compass points)
  Gray line      the Moon's elevation (turn off with Show Moon)
  Red dashes     your minimum elevation
  The background darkens from daylight through twilight to full night, and
  green fill marks the usable time. Move the mouse over the graph to read
  the exact values at that time in the bottom line.
  Step with the Day and Week buttons, or type a date as YYYY-MM-DD and
  press Go (or Enter). Dates are evenings: the night of 2026-12-15 runs
  into the morning of the 16th.


TONIGHT'S TARGETS
-----------------
"Tonight's targets..." reads your targets file (see below), looks up each
object, and ranks the list for tonight using the main window's site
settings. Best first means:
  1. most usable hours tonight (dark and above your minimum elevation),
  2. then the highest elevation reached in the dark.

  Object           the name from the file
  Type             galaxy, planetary nebula, quasar, ... from the lookup
  Transit          when the object is highest; "(daylight)" if the Sun is
                   up then
  El. at transit   its elevation at that time
  Transits         North or South: which half of the sky it is in when it
                   is highest
  Usable tonight   hours dark and above your minimum elevation
  Notes            your notes from the file

The two check boxes hide objects that transit in the north or in the south.
Names that could not be found are listed last as "Not found online".
Double-click a row to load that object into the main window and graph it
for tonight.

You can edit the file while the program is open: save it, then press
Reload file.


THE TARGETS FILE
----------------
Which file
  The "Targets file" box at the top right of the main window names it. Click
  "..." to choose a file. A name with no folder, such as the default
  "Astro Targets.txt", means that file in the same folder as the program.

Format
  A plain text file with one object per line, written as:

      name, notes

  - The name is everything before the FIRST comma. It is what gets looked
    up, so it can be anything the Object box accepts: a catalog name, a
    planet, the Moon, or coordinates. Capital letters don't matter.
  - The notes are everything after the first comma. They are shown as
    written in the Notes column and are not used otherwise, so use them for
    the telescope, filters, framing ideas, anything. Notes may contain
    more commas.
  - The comma and notes are optional: a line can be just a name.
  - Spaces before and after the name and the notes are ignored.
  - A line whose first non-blank character is # is a comment. Blank lines
    are skipped. A # later in a line does NOT start a comment; it becomes
    part of the name or the notes.
  - Since the first comma ends the name, a name or a pair of coordinates
    cannot contain a comma.
  - Keep each line under 2,000 characters.
  - Save it as plain text, ANSI or UTF-8; Notepad's default is fine.
  - The order of the lines doesn't matter, because the list is sorted when
    it is shown. A name listed twice is shown twice.

Example
      # My winter list - lines starting with # are ignored
      M42, Both scopes. Great Orion Nebula
      NGC 2264, AT72, RGB
      Barnard's Star
      Jupiter, Watch for the Great Red Spot
      05 34 31 +22 00 52, M1 again, by coordinates

Online lookups
  The first time a name is used it is looked up online, which takes a few
  seconds per object; the status line counts them off. The result is saved,
  so after that the list opens at once and works without the internet.
  Planets, the Moon and coordinates never need a lookup.


SAVED SETTINGS
--------------
Your site, window sizes, recent objects and saved lookups are kept in
SkyPlanner.ini in your %APPDATA% folder. Delete that file to start fresh.
)HELP";
HWND helpWin;

LRESULT CALLBACK helpProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    static HFONT font;
    switch (msg) {
    case WM_CREATE: {
        font = CreateFontA(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, "Consolas");
        HWND e = CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                 0, 0, 100, 100, h, (HMENU)(INT_PTR)HELPTEXT, 0, 0);
        SendMessageA(e, WM_SETFONT, (WPARAM)font, 1);
        string s;  // the edit control needs CR LF line ends
        for (const char* p = HELP; *p; p++) { if (*p == '\n') s += '\r'; s += *p; }
        SetWindowTextA(e, s.c_str());
        return 0;
    }
    case WM_SIZE: MoveWindow(GetDlgItem(h, HELPTEXT), 8, 8, LOWORD(lp) - 8, HIWORD(lp) - 8, TRUE); return 0;
    case WM_SETFOCUS: SetFocus(GetDlgItem(h, HELPTEXT)); return 0;
    case WM_CTLCOLORSTATIC:  // read-only edits are gray by default; keep the page white
        SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_ERASEBKGND: {
        RECT r; GetClientRect(h, &r);
        FillRect((HDC)wp, &r, GetSysColorBrush(COLOR_WINDOW));
        return 1;
    }
    case WM_CLOSE: {
        RECT r; GetWindowRect(h, &r);
        put("helpsize", std::to_string(r.right - r.left) + " " + std::to_string(r.bottom - r.top));
        DestroyWindow(h);
        return 0;
    }
    case WM_DESTROY: helpWin = NULL; DeleteObject(font); return 0;
    }
    return DefWindowProcA(h, msg, wp, lp);
}
void openHelp() {
    if (helpWin) { ShowWindow(helpWin, SW_RESTORE); SetForegroundWindow(helpWin); return; }
    int w = 720, ht = 760;
    sscanf(get("helpsize", "").c_str(), "%d %d", &w, &ht);
    helpWin = CreateWindowExA(0, "SkyHelp", "Astro Targets Help", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, w, ht, win, 0, 0, 0);
    ShowWindow(helpWin, SW_SHOW);
    SendDlgItemMessageA(helpWin, HELPTEXT, EM_SETSEL, 0, 0);
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: win = h; build(); setTab(0); return 0;
    case WM_SIZE: {
        int w = LOWORD(lp), ht = HIWORD(lp);
        MoveWindow(tabs, 10, 120, w - 20, 24, TRUE);
        MoveWindow(list, 10, 148, w - 20, std::max(60, ht - 148 - 24), TRUE);
        MoveWindow(GetDlgItem(h, STATUS), 10, ht - 20, w - 20, 18, TRUE);
        plot = {45, 216, w - 55, std::max(260, ht - 46)};
        InvalidateRect(h, NULL, TRUE);
        return 0;
    }
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(dc); EndPaint(h, &ps); return 0; }
    case WM_MOUSEMOVE: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        if (ready && tab == 1 && x >= plot.left && x < plot.right && y >= plot.top && y <= plot.bottom) {
            int i = x0 + (int)((double)(x - plot.left) * (x1 - x0) / (plot.right - plot.left));
            char b[200];
            snprintf(b, sizeof b, "%s   El %.1f   Az %.1f   Sun %.1f   Moon %.1f (%.0f%% lit, %.0f deg away)", hm(cur, i).c_str(), cur.alt[i], cur.az[i], cur.sun[i], cur.moon[i], cur.illum[i], cur.sep[i]);
            say(STATUS, b);
        }
        return 0;
    }
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        if (n->idFrom == TABS && n->code == TCN_SELCHANGE) setTab((int)SendMessageA(tabs, TCM_GETCURSEL, 0, 0));
        if (n->idFrom == LIST && n->code == NM_DBLCLK) {
            NMITEMACTIVATE* a = (NMITEMACTIVATE*)lp;
            if (a->iItem >= 0 && a->iItem < (int)rowDay.size()) {  // columns 6+ belong to the 22nd
                show(a->iSubItem >= 6 ? rowDay[a->iItem].second : rowDay[a->iItem].first);
                setTab(1);
            }
        }
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == IDOK) id = GetFocus() == GetDlgItem(h, DATEBOX) ? GO : CALC;  // Enter key
        if (id == CALC) calculate();
        else if (id == CSV) exportCsv();
        else if (id == TARGETS) { save(); openTargets(); }
        else if (id == HELPBTN) openHelp();
        else if (id == TBROWSE) {
            char file[MAX_PATH] = "";
            OPENFILENAMEA o = {};
            o.lStructSize = sizeof o; o.hwndOwner = h; o.lpstrFilter = "Text files\0*.txt\0All files\0*.*\0"; o.lpstrFile = file;
            o.nMaxFile = MAX_PATH; o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameA(&o)) say(TFILE, file);
        }
        else if (id == MOON) InvalidateRect(h, NULL, TRUE);
        else if (ready && id >= WB && id <= WF) {
            const int step[] = {-7, -1, 0, 1, 7};
            show(id == TONIGHT ? tonight() : cur.day + step[id - WB] * 86400);
        } else if (ready && id == GO) {
            int y, m, d;
            if (sscanf(text(DATEBOX).c_str(), "%d-%d-%d", &y, &m, &d) == 3 && y > 1970 && y < 2100) show(dayOf(y, m, d));
            else MessageBoxA(h, "Use the format YYYY-MM-DD.", "Astro Targets", MB_ICONWARNING);
        }
        return 0;
    }
    case WM_CLOSE: save(); DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE, LPSTR, int sw) {
    const char* app = getenv("APPDATA");
    ini = string(app ? app : ".") + "\\SkyPlanner.ini";
    INITCOMMONCONTROLSEX ic = {sizeof ic, ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES};
    InitCommonControlsEx(&ic);
    WNDCLASSA wc = {};
    wc.lpfnWndProc = proc; wc.hInstance = hi; wc.lpszClassName = "SkyPlanner";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
    wc.lpfnWndProc = popProc; wc.lpszClassName = "SkyTargets";
    RegisterClassA(&wc);
    wc.lpfnWndProc = helpProc; wc.lpszClassName = "SkyHelp";
    RegisterClassA(&wc);
    int w = 1200, h = 780;
    sscanf(get("size", "").c_str(), "%d %d", &w, &h);
    CreateWindowA("SkyPlanner", "Astro Targets", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, w, h, 0, 0, hi, 0);
    ShowWindow(win, sw);
    PostMessageA(win, WM_COMMAND, CALC, 0);
    MSG m;
    while (GetMessageA(&m, 0, 0, 0) > 0)
        if (m.message == WM_KEYDOWN && m.wParam == VK_F1) openHelp();  // F1 from any of the program's windows
        else if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE && helpWin && (m.hwnd == helpWin || IsChild(helpWin, m.hwnd)))
            SendMessageA(helpWin, WM_CLOSE, 0, 0);  // Esc closes help
        else if (!IsDialogMessageA(win, &m) && !(pop && IsDialogMessageA(pop, &m))) { TranslateMessage(&m); DispatchMessageA(&m); }
    return 0;
}
