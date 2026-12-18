#include <QApplication>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QCloseEvent>
#include <QDate>
#include <QDateEdit>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QSettings>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QTimer>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <curl/curl.h>
#include <functional>
#include <string>
#include <vector>

using std::string;
const double D = 3.14159265358979323846 / 180;
const int N = 721, STEP = 120;
double S(double a) { return sin(a * D); }
double C(double a) { return cos(a * D); }
double wrap(double a) { a = fmod(a, 360); return a < 0 ? a + 360 : a; }
const char* BODY[] = {"moon", "mercury", "venus", "mars", "jupiter", "saturn", "uranus", "neptune"};
const double TWILIM[] = {-18, -12, -6, -0.833};

struct Eq { double ra, dec; };
struct Night {
    time_t day;
    double alt[N], az[N], sun[N], moon[N], sep[N], illum[N];
    bool dark[N], good[N];
};
struct Params { double lat = 0, lon = 0, minel = 30, tw = -18, off = 0; bool pcTime = true; int body = -1; Eq fixed{}; string name; };

Params P;
Night cur;
bool ready = false;
int x0 = 0, x1 = N - 1;
QSettings* settings = nullptr;

Eq ecl(double lam, double bet, double eps) {
    return {wrap(atan2(S(lam) * C(eps) - tan(bet * D) * S(eps), C(lam)) / D),
            asin(S(bet) * C(eps) + C(bet) * S(eps) * S(lam)) / D};
}
Eq precess(Eq e, double T) {
    double zeta = .6406161 * T + .0000839 * T * T, z = .6406161 * T + .0003041 * T * T, th = .556753 * T - .0001185 * T * T;
    double A = C(e.dec) * S(e.ra + zeta), B = C(th) * C(e.dec) * C(e.ra + zeta) - S(th) * S(e.dec);
    double Cc = S(th) * C(e.dec) * C(e.ra + zeta) + C(th) * S(e.dec);
    return {wrap(atan2(A, B) / D + z), asin(Cc) / D};
}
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
Eq planet(int body, double T) {
    static const int idx[] = {0, 0, 1, 3, 4, 5, 6, 7};
    double p[3], e[3];
    helio(idx[body], T, p); helio(2, T, e);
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
time_t dayOf(int y, int m, int d) { tm t{}; t.tm_year = y - 1900; t.tm_mon = m - 1; t.tm_mday = d; t.tm_hour = 12; return timegm(&t); }
tm utc(time_t t) { tm out{}; gmtime_r(&t, &out); return out; }
tm local(time_t t) {
    if (P.pcTime) { tm out{}; localtime_r(&t, &out); return out; }
    return utc(t + (time_t)(P.off * 3600));
}
time_t noon(time_t day) {
    if (!P.pcTime) return day - (time_t)(P.off * 3600);
    tm t = utc(day); t.tm_isdst = -1; return mktime(&t);
}
time_t tonight() {
    tm t = local(time(nullptr) - 8 * 3600);
    return dayOf(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}
string fmt(const char* f, tm t) { char b[64]; strftime(b, sizeof b, f, &t); return b; }
string iso(time_t day) { return fmt("%Y-%m-%d", utc(day)); }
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
        n.moon[i] -= par * C(n.moon[i]);
        if (P.body == 0) { n.alt[i] = n.moon[i]; n.az[i] = maz; }
        else horiz(precess(P.body > 0 ? planet(P.body, T) : P.fixed, T), jd, n.alt[i], n.az[i]);
        n.sep[i] = angle(n.alt[i], n.az[i], n.moon[i], maz);
        n.illum[i] = (1 - C(angle(n.sun[i], saz, n.moon[i], maz))) * 50;
        n.dark[i] = n.sun[i] < P.tw;
        n.good[i] = n.dark[i] && n.alt[i] >= P.minel;
    }
}
string spans(const Night& n, const bool* mask) {
    string out;
    for (int i = 0; i < N; i++) {
        if (!mask[i]) continue;
        int a = i;
        while (i + 1 < N && mask[i + 1]) i++;
        if (!out.empty()) out += ", ";
        out += hm(n, a) + "-" + hm(n, i);
    }
    return out.empty() ? "none" : out;
}
string trim(string s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
string get(const char* key, const char* def, const char* section = "main") {
    settings->beginGroup(QString::fromUtf8(section));
    string value = settings->value(QString::fromUtf8(key), QString::fromUtf8(def)).toString().toUtf8().toStdString();
    settings->endGroup();
    return value;
}
void put(const char* key, const string& value, const char* section = "main") {
    settings->beginGroup(QString::fromUtf8(section));
    settings->setValue(QString::fromUtf8(key), QString::fromUtf8(value.c_str()));
    settings->endGroup();
}
size_t curlWrite(char* data, size_t size, size_t count, void* context) {
    static_cast<string*>(context)->append(data, size * count);
    return size * count;
}
bool sesame(const string& name, Eq& e, string& type) {
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    char* escaped = curl_easy_escape(curl, name.c_str(), (int)name.size());
    if (!escaped) { curl_easy_cleanup(curl); return false; }
    // string url = "https://cds.unistra.fr/cgi-bin/nph-sesame/-oI?" + string(escaped);
    string url = "https://vizier.idia.ac.za/viz-bin/nph-sesame/-oI?" + string(escaped);
    // string url = "https://vizier.cfa.harvard.edu/viz-bin/nph-sesame/-oI?" + string(escaped);
    // string url = "http://vizier.nao.ac.jp/viz-bin/nph-sesame/-oI?" + string(escaped);

    curl_free(escaped);
    string body;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "AstroTargets/1.0");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    CURLcode result = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    if (result != CURLE_OK) return false;
    size_t at = body.find("\n%J ");
    if (at == string::npos || sscanf(body.c_str() + at + 4, "%lf %lf", &e.ra, &e.dec) != 2) return false;
    type.clear();
    size_t t = body.find("\n%C.0 ");
    if (t != string::npos) { t += 6; type = body.substr(t, body.find_first_of("\r\n", t) - t); }
    return true;
}
string typeName(const string& code) {
    static const std::pair<const char*, const char*> types[] = {
        {"G","Galaxy"},{"GiP","Galaxy in pair"},{"GiG","Galaxy in group"},{"GiC","Galaxy in cluster"},
        {"BiC","Brightest galaxy in cluster"},{"IG","Interacting galaxies"},{"PaG","Galaxy pair"},
        {"GrG","Galaxy group"},{"CGG","Compact galaxy group"},{"ClG","Galaxy cluster"},{"SCG","Supercluster"},
        {"Sy1","Seyfert 1 galaxy"},{"Sy2","Seyfert 2 galaxy"},{"SyG","Seyfert galaxy"},{"AGN","Active galaxy"},
        {"LIN","LINER galaxy"},{"SBG","Starburst galaxy"},{"H2G","HII galaxy"},{"EmG","Emission-line galaxy"},
        {"QSO","Quasar"},{"Bla","Blazar"},{"BLL","BL Lac object"},{"SNR","Supernova remnant"},
        {"PN","Planetary nebula"},{"HII","Emission nebula (HII region)"},{"RNe","Reflection nebula"},
        {"DNe","Dark nebula"},{"OpC","Open cluster"},{"GlC","Globular cluster"},{"*","Star"},
        {"**","Double star"},{"V*","Variable star"},{"WD*","White dwarf"},{"Psr","Pulsar"},{"Neb","Nebula"}};
    string c = trim(code);
    for (auto& t : types) if (c == t.first) return t.second;
    return c;
}
int known(const string& name, int& body, Eq& e, string& type) {
    string key = name;
    for (char& c : key) c = (char)tolower((unsigned char)c);
    body = -1; type.clear();
    for (int i = 0; i < 8; i++) if (key == BODY[i]) { body = i; type = i ? "Planet" : "Moon"; return 2; }
    size_t sign = key.find_first_of("+-");
    if (!key.empty() && isdigit((unsigned char)key[0]) && sign != string::npos) {
        string t = key;
        for (char& c : t) if (!isdigit((unsigned char)c) && c != '.') c = ' ';
        double h = 0, m = 0, s = 0, d = 0, dm = 0, ds = 0;
        if (sscanf(t.substr(0, sign).c_str(), "%lf %lf %lf", &h, &m, &s) >= 1 &&
            sscanf(t.substr(sign).c_str(), "%lf %lf %lf", &d, &dm, &ds) >= 1) {
            e = {(h + m / 60 + s / 3600) * 15, (d + dm / 60 + ds / 3600) * (key[sign] == '-' ? -1 : 1)};
            return 2;
        }
    }
    string hit = get(key.c_str(), "", "cache");
    if (sscanf(hit.c_str(), "%lf %lf", &e.ra, &e.dec) != 2) return 0;
    size_t bar = hit.find('|');
    if (bar == string::npos) return 1;
    type = typeName(hit.substr(bar + 1));
    return 2;
}
void remember(const string& name, Eq e, const string& code) {
    string key = name;
    for (char& c : key) c = (char)tolower((unsigned char)c);
    put(key.c_str(), std::to_string(e.ra) + " " + std::to_string(e.dec) + "|" + code, "cache");
}

class Plot : public QWidget {
public:
    QCheckBox* moon = nullptr;
    QLabel* status = nullptr;
    std::function<void(int)> selectDay;
    explicit Plot(QWidget* parent = nullptr) : QWidget(parent) { setMouseTracking(true); setMinimumHeight(300); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), Qt::white);
        if (!ready) return;
        const int L = 55, R = width() - 55, T = 55, B = height() - 35;
        if (R <= L || B <= T) return;
        auto X = [&](int i) { return L + (i - x0) * (R - L) / std::max(1, x1 - x0); };
        auto Y = [&](double value, double top) { return B - (int)(value / top * (B - T)); };
        for (int i = x0; i < x1; i++) {
            double sun = cur.sun[i];
            QColor bg = sun < -18 ? QColor(190,195,220) : sun < -12 ? QColor(205,210,232) :
                        sun < -6 ? QColor(220,224,240) : sun < -.833 ? QColor(235,238,248) : QColor(255,252,235);
            p.fillRect(QRect(X(i), T, std::max(1, X(i + 1) - X(i)), B - T), bg);
            if (cur.good[i] && cur.alt[i] > 0) {
                int y = Y(cur.alt[i], 90);
                p.fillRect(QRect(X(i), y, std::max(1, X(i + 1) - X(i)), B - y), QColor(165,225,165));
            }
        }
        p.setPen(QPen(QColor(140,140,140), 1, Qt::DotLine));
        const char* dirs[] = {"N","NE","E","SE","S","SW","W","NW","N"};
        for (int k = 0; k <= 6; k++) {
            int y = Y(k * 15, 90); p.drawText(8, y + 5, QString::number(k * 15));
        }
        for (int k = 0; k <= 8; k++) {
            int y = Y(k * 45, 360); p.drawLine(L, y, R, y);
            p.setPen(QColor(200,100,0)); p.drawText(R + 5, y + 5, QString("%1 %2").arg(k * 45).arg(dirs[k])); p.setPen(QPen(QColor(140,140,140), 1, Qt::DotLine));
        }
        auto curve = [&](const double* values, double top, QColor color, int width, bool azimuth) {
            p.setPen(QPen(color, width));
            for (int i = x0; i < x1; i++) {
                if (azimuth ? fabs(values[i + 1] - values[i]) > 180 : (values[i] < 0 || values[i + 1] < 0)) continue;
                p.drawLine(X(i), Y(values[i], top), X(i + 1), Y(values[i + 1], top));
            }
        };
        curve(cur.alt, 90, QColor(0,110,0), 3, false);
        curve(cur.az, 360, QColor(230,120,0), 2, true);
        if (moon && moon->isChecked()) curve(cur.moon, 90, QColor(100,100,100), 1, false);
        if (P.minel >= 0) { p.setPen(QPen(QColor(210,0,0), 1, Qt::DashLine)); p.drawLine(L, Y(P.minel, 90), R, Y(P.minel, 90)); }
        p.setPen(Qt::black);
        p.drawText(L, 18, QString::fromStdString(P.name + ", night of " + iso(cur.day) + "   Observable: " + spans(cur, cur.good)));
        p.setPen(QColor(0,110,0)); p.drawText(L, 37, "Elevation (green, left)");
        p.setPen(QColor(200,100,0)); p.drawText(L + 160, 37, "Azimuth (orange, right)");
        p.setPen(QColor(90,90,90)); p.drawText(L + 345, 37, "Moon (gray)   Min elevation (red)");
        p.setPen(Qt::black);
        for (int i = x0; i <= x1; i++) {
            tm t = local(noon(cur.day) + (time_t)i * STEP);
            if (t.tm_min < STEP / 60 && t.tm_hour % 2 == 0) {
                p.drawLine(X(i), T, X(i), B); p.drawText(X(i) - 18, B + 20, QString::fromStdString(hm(cur, i)));
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!ready || !status) return;
        const int L = 55, R = width() - 55, T = 55, B = height() - 35;
        QPoint pos = e->position().toPoint();
        if (pos.x() < L || pos.x() >= R || pos.y() < T || pos.y() > B) return;
        int i = std::clamp(x0 + (pos.x() - L) * (x1 - x0) / std::max(1, R - L), 0, N - 1);
        status->setText(QString("%1   El %2   Az %3   Sun %4   Moon %5 (%6% lit, %7 deg away)")
            .arg(QString::fromStdString(hm(cur, i))).arg(cur.alt[i], 0, 'f', 1).arg(cur.az[i], 0, 'f', 1)
            .arg(cur.sun[i], 0, 'f', 1).arg(cur.moon[i], 0, 'f', 1).arg(cur.illum[i], 0, 'f', 0).arg(cur.sep[i], 0, 'f', 0));
    }
};

struct Target {
    string name, notes, type;
    int body = -1, state = 0, transit = -1;
    Eq eq{};
    double tAlt = 0, tAz = 0, hours = 0, peak = -90;
    bool daylight = false;
};
struct LookupResult { Eq eq{}; string code; bool ok = false; };

class App : public QMainWindow {
public:
    QLineEdit *lat, *lon, *altitude, *minel, *tz, *targetFile;
    QComboBox* object;
    QComboBox *twilight;
    QLabel *info, *status;
    QTableWidget *schedule;
    QTabWidget *tabs;
    QDateEdit *date;
    QCheckBox *showMoon;
    Plot* plot;
    std::vector<std::vector<string>> rows;
    std::vector<std::pair<time_t,time_t>> rowDay;
    QDialog* targetDialog = nullptr;
    QTableWidget* targetTable = nullptr;
    QLabel* targetStatus = nullptr;
    QCheckBox *north = nullptr, *south = nullptr;
    QPushButton* reload = nullptr;
    std::vector<Target> targets;
    time_t popDay = 0;
    Params popSite;
    bool looking = false;
    QFutureWatcher<std::vector<LookupResult>>* lookupWatcher = nullptr;
    string objType;
    explicit App() {
        setWindowTitle("Astro Targets");
        resize(1200, 780);
        build();
        QTimer::singleShot(0, this, [this] { calculate(); });
    }
    QLineEdit* edit(const char* key, const char* def) { return new QLineEdit(QString::fromStdString(get(key, def))); }
    bool number(QLineEdit* field, double lo, double hi, double& value) {
        bool ok = false; value = field->text().toDouble(&ok); return ok && value >= lo && value <= hi;
    }
    bool readSite(Params& q) {
        double h;
        q = P; q.pcTime = tz->text().trimmed().isEmpty(); q.off = 0;
        if (!number(lat,-90,90,q.lat) || !number(lon,-180,180,q.lon) || !number(altitude,-500,10000,h) ||
            !number(minel,-90,90,q.minel) || (!q.pcTime && !number(tz,-14,14,q.off))) return false;
        q.tw = TWILIM[std::max(0,twilight->currentIndex())];
        return true;
    }
    bool resolve() {
        if (known(P.name, P.body, P.fixed, objType)) return true;
        string code;
        if (!sesame(P.name, P.fixed, code)) return false;
        remember(P.name, P.fixed, code); objType = typeName(code);
        return true;
    }
    void save() {
        const char* keys[] = {"lat","lon","height","minel","tz"};
        QLineEdit* fields[] = {lat,lon,altitude,minel,tz};
        for (int i=0;i<5;i++) put(keys[i], fields[i]->text().toUtf8().toStdString());
        put("object", object->currentText().toUtf8().toStdString());
        put("twilight", std::to_string(twilight->currentIndex()));
        put("moon", showMoon->isChecked() ? "1" : "0");
        put("targets", targetFile->text().toUtf8().toStdString());
        put("size", std::to_string(width()) + " " + std::to_string(height()));
    }
    void build() {
        auto* root = new QWidget; auto* layout = new QVBoxLayout(root); auto* grid = new QGridLayout;
        const char* labels[] = {"Latitude (N+)","Longitude (E+)","Altitude (m)","Min elevation","UTC offset (blank=PC)"};
        const char* keys[] = {"lat","lon","height","minel","tz"};
        const char* defs[] = {"39.58","-77.00","230","30",""};
        QLineEdit** fields[] = {&lat,&lon,&altitude,&minel,&tz};
        for (int i=0;i<5;i++) { grid->addWidget(new QLabel(labels[i]),0,i); *fields[i]=edit(keys[i],defs[i]); grid->addWidget(*fields[i],1,i); }
        grid->addWidget(new QLabel("Object (name or RA Dec)"),2,0,1,2);
        object = new QComboBox; object->setEditable(true);
        string previous=get("recent","");
        for(size_t a=0;a<previous.size();){
            size_t b=previous.find('|',a);if(b==string::npos)b=previous.size();
            if(b>a)object->addItem(QString::fromUtf8(previous.substr(a,b-a).c_str()));
            a=b+1;
        }
        object->setEditText(QString::fromStdString(get("object","M1"))); grid->addWidget(object,3,0,1,2);
        grid->addWidget(new QLabel("Night means"),2,2);
        twilight = new QComboBox; twilight->addItems({"Astronomical (-18)","Nautical (-12)","Civil (-6)","Sunset/sunrise"});
        twilight->setCurrentIndex(std::clamp(atoi(get("twilight","0").c_str()),0,3)); grid->addWidget(twilight,3,2);
        auto* calc = new QPushButton("Calculate"); grid->addWidget(calc,3,3);
        auto* csv = new QPushButton("Export CSV"); grid->addWidget(csv,3,4);
        grid->addWidget(new QLabel("Targets file"),0,5);
        targetFile = edit("targets","Astro Targets.txt"); grid->addWidget(targetFile,1,5);
        auto* browse = new QPushButton("..."); grid->addWidget(browse,1,6);
        auto* targetsButton = new QPushButton("Tonight's targets..."); grid->addWidget(targetsButton,3,5);
        auto* helpButton = new QPushButton("Help (F1)"); grid->addWidget(helpButton,3,6);
        info = new QLabel; grid->addWidget(info,4,0,1,7);
        layout->addLayout(grid);
        tabs = new QTabWidget;
        schedule = new QTableWidget(12,11);
        QStringList heads = {"Month","8th: Dark","8th: Above min el. (dark)","8th: Highest","8th: Moon lit","8th: Moon dist.",
                             "22nd: Dark","22nd: Above min el. (dark)","22nd: Highest","22nd: Moon lit","22nd: Moon dist."};
        schedule->setHorizontalHeaderLabels(heads); schedule->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        schedule->setEditTriggers(QAbstractItemView::NoEditTriggers); schedule->setSelectionBehavior(QAbstractItemView::SelectRows);
        tabs->addTab(schedule,"12-month schedule");
        auto* graphPage = new QWidget; auto* graphLayout = new QVBoxLayout(graphPage); auto* nav = new QHBoxLayout;
        const char* navNames[] = {"<< Week","< Day","Tonight","Day >","Week >>"};
        const int steps[] = {-7,-1,0,1,7};
        for(int i=0;i<5;i++) { auto* b=new QPushButton(navNames[i]); nav->addWidget(b); connect(b,&QPushButton::clicked,this,[this,step=steps[i]] { if(ready) showNight(step==0?tonight():cur.day+(time_t)step*86400); }); }
        date = new QDateEdit(QDate::currentDate()); date->setDisplayFormat("yyyy-MM-dd"); date->setCalendarPopup(true); nav->addWidget(date);
        auto* go = new QPushButton("Go"); nav->addWidget(go);
        showMoon = new QCheckBox("Show Moon"); showMoon->setChecked(get("moon","1")=="1"); nav->addWidget(showMoon);
        graphLayout->addLayout(nav);
        plot = new Plot; plot->moon=showMoon; graphLayout->addWidget(plot);
        tabs->addTab(graphPage,"Nightly graph");
        layout->addWidget(tabs,1);
        status = new QLabel("Press Calculate. Dates are evenings. Double-click a date's cells to graph that night.");
        layout->addWidget(status); setCentralWidget(root);
        connect(calc,&QPushButton::clicked,this,[this]{calculate();});
        connect(object->lineEdit(),&QLineEdit::returnPressed,this,[this]{calculate();});
        connect(csv,&QPushButton::clicked,this,[this]{exportCsv();});
        connect(targetsButton,&QPushButton::clicked,this,[this]{save();openTargets();});
        connect(helpButton,&QPushButton::clicked,this,[this]{openHelp();});
        connect(browse,&QPushButton::clicked,this,[this]{
            QString f=QFileDialog::getOpenFileName(this,"Choose targets file",targetFile->text(),"Text files (*.txt);;All files (*)");
            if(!f.isEmpty()) targetFile->setText(f);
        });
        connect(go,&QPushButton::clicked,this,[this]{showDate();});
        connect(date,&QDateEdit::dateChanged,this,[this](const QDate&){});
        connect(showMoon,&QCheckBox::toggled,plot,qOverload<>(&QWidget::update));
        connect(schedule,&QTableWidget::cellDoubleClicked,this,[this](int r,int c){
            if(r>=0 && r<(int)rowDay.size()) { showNight(c>=6?rowDay[r].second:rowDay[r].first); tabs->setCurrentIndex(1); }
        });
        plot->status=status;
        plot->selectDay=[this](int i){ if(i>=0&&i<(int)rowDay.size()){showNight(rowDay[i].first);tabs->setCurrentIndex(1);} };
        QShortcut* f1=new QShortcut(QKeySequence(Qt::Key_F1),this); connect(f1,&QShortcut::activated,this,[this]{openHelp();});
    }
    void showNight(time_t day) {
        compute(cur,day); date->setDate(QDate::fromString(QString::fromStdString(iso(day)),"yyyy-MM-dd"));
        x0=0;x1=N-1; int a=-1,b=-1;
        for(int i=0;i<N;i++) if(cur.sun[i]<0){if(a<0)a=i;b=i;}
        if(a>=0){x0=std::max(0,a-30);x1=std::min(N-1,b+30);}
        ready=true;plot->update();
    }
    void showDate() {
        if(!date->date().isValid()){QMessageBox::warning(this,"Astro Targets","Use a valid date.");return;}
        showNight(dayOf(date->date().year(),date->date().month(),date->date().day()));
    }
    void calculate() {
        Params q;
        bool validSite=readSite(q);
        q.name=trim(object->currentText().toUtf8().toStdString());
        if(!validSite||q.name.empty()){QMessageBox::warning(this,"Astro Targets","Check the inputs: all must be in range, and an object is required.");return;}
        Params old=P;P=q;setCursor(Qt::WaitCursor);
        if(!resolve()){P=old;unsetCursor();QMessageBox::critical(this,"Astro Targets","Object not found, or no internet connection.\nYou can also type RA and Dec: 05 34 31 +22 00 52");return;}
        unsetCursor(); save();
        QStringList recent; recent<<QString::fromStdString(P.name);
        for(const string& s : [&]{
            std::vector<string> v; string prev=get("recent","");size_t a=0;
            while(a<prev.size()){size_t b=prev.find('|',a);if(b==string::npos)b=prev.size();string x=prev.substr(a,b-a);if(!x.empty()&&x!=P.name&&v.size()<14)v.push_back(x);a=b+1;}
            return v;
        }()) recent<<QString::fromStdString(s);
        string savedRecent; for(const auto& item:recent){if(!savedRecent.empty())savedRecent+='|';savedRecent+=item.toUtf8().toStdString();}
        put("recent",savedRecent);
        object->clear();object->addItems(recent);object->setEditText(QString::fromStdString(P.name));
        Eq e=P.body>0?planet(P.body,(time(nullptr)/86400.0+2440587.5-2451545)/36525):P.fixed;
        if(P.body==0) info->setText("Moon: position changes hourly; see graph.");
        else {
            int r=(int)llround(e.ra*240)%86400,d=(int)llround(fabs(e.dec)*3600);
            QString label=QString::fromStdString(P.name+(objType.empty()?"":" ("+objType+")"));
            info->setText(QString("%1: RA %2h %3m %4s   Dec %5%6 deg %7' %8\" (J2000%9)")
                .arg(label).arg(r/3600,2,10,QChar('0')).arg(r/60%60,2,10,QChar('0')).arg(r%60,2,10,QChar('0'))
                .arg(e.dec<0?"-":"+").arg(d/3600,2,10,QChar('0')).arg(d/60%60,2,10,QChar('0')).arg(d%60,2,10,QChar('0')).arg(P.body>0?", now":""));
        }
        time_t now=tonight();tm t=utc(now);rows.clear();rowDay.clear();schedule->clearContents();
        static Night n;
        for(int i=0;i<12;i++){
            int m=t.tm_mon+i,y=t.tm_year+1900+m/12;
            time_t days[2]={dayOf(y,m%12+1,8),dayOf(y,m%12+1,22)};
            std::vector<string> row={fmt("%b %Y",utc(days[0]))};
            for(time_t day:days){
                compute(n,day);int best=-1;
                for(int j=0;j<N;j++)if(n.dark[j]&&(best<0||n.alt[j]>n.alt[best]))best=j;
                int mid=best<0?N/2:best;char hi[32]="none",lit[16],sep[16];
                if(best>=0)snprintf(hi,sizeof hi,"%.0f deg at %s",n.alt[best],hm(n,best).c_str());
                snprintf(lit,sizeof lit,"%.0f%%",n.illum[mid]);snprintf(sep,sizeof sep,"%.0f deg",n.sep[mid]);
                row.push_back(spans(n,n.dark));row.push_back(spans(n,n.good));row.push_back(hi);row.push_back(lit);row.push_back(sep);
            }
            rows.push_back(row);rowDay.push_back({days[0],days[1]});
            for(int c=0;c<11;c++)schedule->setItem(i,c,new QTableWidgetItem(QString::fromStdString(row[c])));
        }
        int y,m,d;bool typed=ready&&sscanf(date->text().toUtf8().constData(),"%d-%d-%d",&y,&m,&d)==3;
        showNight(typed?dayOf(y,m,d):now);
    }
    void exportCsv() {
        if(rows.empty())return;
        QString file=QFileDialog::getSaveFileName(this,"Export visibility","visibility.csv","CSV files (*.csv)");
        if(file.isEmpty())return;
        QFile out(file);
        if(!out.open(QIODevice::WriteOnly|QIODevice::Text)){QMessageBox::critical(this,"Astro Targets","Could not write that file.");return;}
        out.write("Month,8th dark,8th above min elevation,8th highest in dark,8th moon lit,8th moon distance,22nd dark,22nd above min elevation,22nd highest in dark,22nd moon lit,22nd moon distance\n");
        for(const auto& row:rows){for(size_t i=0;i<row.size();i++){if(i)out.write(",");string cell=row[i];out.write("\"");for(char c:cell){if(c=='"')out.write("\"\"");else out.putChar(c);}out.write("\"");}out.write("\n");}
    }
    string targetsPath() const {
        string file=trim(targetFile->text().toUtf8().toStdString());
        if(file.empty())file="Astro Targets.txt";
        QFileInfo info(QString::fromStdString(file));
        return info.isAbsolute()?file:(QCoreApplication::applicationDirPath()+"/"+QString::fromStdString(file)).toUtf8().toStdString();
    }
    void openTargets() {
        if(targetDialog){targetDialog->showNormal();targetDialog->raise();loadTargets();return;}
        targetDialog=new QDialog(this);targetDialog->setAttribute(Qt::WA_DeleteOnClose);targetDialog->setWindowTitle("Tonight's Targets");
        targetDialog->resize(1000,560);
        auto* layout=new QVBoxLayout(targetDialog);auto* bar=new QHBoxLayout;
        north=new QCheckBox("Include objects that transit north");south=new QCheckBox("Include objects that transit south");
        north->setChecked(get("north","1")=="1");south->setChecked(get("south","1")=="1");
        reload=new QPushButton("Reload file");targetStatus=new QLabel;
        bar->addWidget(north);bar->addWidget(south);bar->addWidget(reload);layout->addLayout(bar);
        targetTable=new QTableWidget(0,7);targetTable->setHorizontalHeaderLabels({"Object","Type","Transit","El. at transit","Transits","Usable tonight","Notes"});
        targetTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        targetTable->setEditTriggers(QAbstractItemView::NoEditTriggers);targetTable->setSelectionBehavior(QAbstractItemView::SelectRows);layout->addWidget(targetTable);
        layout->addWidget(targetStatus);
        connect(reload,&QPushButton::clicked,this,[this]{loadTargets();});
        connect(north,&QCheckBox::toggled,this,[this](bool on){put("north",on?"1":"0");if(!looking)fillTargets();});
        connect(south,&QCheckBox::toggled,this,[this](bool on){put("south",on?"1":"0");if(!looking)fillTargets();});
        connect(targetTable,&QTableWidget::cellDoubleClicked,this,[this](int r,int){if(r<0||r>=targetTable->rowCount())return;int idx=targetTable->item(r,0)->data(Qt::UserRole).toInt();if(idx<0||idx>=(int)targets.size()||targets[idx].state<=0)return;object->setEditText(QString::fromStdString(targets[idx].name));date->setDate(QDate::fromString(QString::fromStdString(iso(tonight())),"yyyy-MM-dd"));calculate();tabs->setCurrentIndex(1);});
        connect(targetDialog,&QObject::destroyed,this,[this]{targetDialog=nullptr;targetTable=nullptr;targetStatus=nullptr;north=nullptr;south=nullptr;reload=nullptr;lookupWatcher=nullptr;looking=false;});
        targetDialog->show();loadTargets();
    }
    void loadTargets() {
        if(looking||!targetDialog)return;
        QFile f(QString::fromStdString(targetsPath()));
        if(!f.open(QIODevice::ReadOnly|QIODevice::Text)){targetStatus->setText("Can't open "+f.fileName());return;}
        targets.clear();
        while(!f.atEnd()){
            string line=f.readLine().toStdString();
            if(line.compare(0,3,"\xEF\xBB\xBF")==0)line.erase(0,3);
            size_t comma=line.find(',');Target t;t.name=trim(line.substr(0,comma));
            if(comma!=string::npos)t.notes=trim(line.substr(comma+1));
            if(t.name.empty()||t.name[0]=='#')continue;
            t.state=known(t.name,t.body,t.eq,t.type);targets.push_back(t);
        }
        if(targets.empty()){targetStatus->setText("No objects in "+f.fileName());return;}
        std::vector<size_t> indices;
        std::vector<string> names;
        for(size_t i=0;i<targets.size();i++)if(targets[i].state<2){indices.push_back(i);names.push_back(targets[i].name);}
        if(names.empty()){rankTargets();return;}
        looking=true;reload->setEnabled(false);
        targetStatus->setText(QString("Looking up %1 object(s) online...").arg(names.size()));
        auto* watcher=new QFutureWatcher<std::vector<LookupResult>>(targetDialog);
        lookupWatcher=watcher;
        connect(watcher,&QFutureWatcher<std::vector<LookupResult>>::finished,targetDialog,[this,watcher,indices]{
            std::vector<LookupResult> results=watcher->result();
            for(size_t i=0;i<indices.size()&&i<results.size();i++){
                Target& t=targets[indices[i]];
                if(results[i].ok){t.eq=results[i].eq;t.type=typeName(results[i].code);t.state=2;remember(t.name,t.eq,results[i].code);}
                else if(t.state==0)t.state=-1;
            }
            lookupWatcher=nullptr;looking=false;reload->setEnabled(true);rankTargets();watcher->deleteLater();
        });
        watcher->setFuture(QtConcurrent::run([names]{
            std::vector<LookupResult> results(names.size());
            for(size_t i=0;i<names.size();i++)results[i].ok=sesame(names[i],results[i].eq,results[i].code);
            return results;
        }));
    }
    void rankTargets() {
        Params site;if(!readSite(site)){targetStatus->setText("Check the location inputs in the main window, then press Reload.");return;}
        Params saved=P;P=popSite=site;popDay=tonight();static Night n;
        for(Target& t:targets){
            if(t.state<=0)continue;
            P=site;P.body=t.body;P.fixed=t.eq;compute(n,popDay);t.transit=0;t.hours=0;t.peak=-90;
            for(int i=0;i<N;i++){if(n.alt[i]>n.alt[t.transit])t.transit=i;if(n.good[i])t.hours+=STEP/3600.0;if(n.dark[i])t.peak=std::max(t.peak,n.alt[i]);}
            t.tAlt=n.alt[t.transit];t.tAz=n.az[t.transit];t.daylight=!n.dark[t.transit];
        }
        P=saved;
        std::stable_sort(targets.begin(),targets.end(),[](const Target&a,const Target&b){
            if((a.state>0)!=(b.state>0))return a.state>0;
            if(fabs(a.hours-b.hours)>.01)return a.hours>b.hours;
            return a.peak>b.peak;
        });
        fillTargets();
    }
    void fillTargets() {
        if(!targetTable) return;
        targetTable->setRowCount(0);int shown=0;
        for(size_t k=0;k<targets.size();k++){
            Target&t=targets[k];bool found=t.state>0;
            if(found&&t.transit>=0){bool isNorth=t.tAz<90||t.tAz>270;if(isNorth?!north->isChecked():!south->isChecked())continue;}
            int row=targetTable->rowCount();targetTable->insertRow(row);
            QString cells[7];cells[0]=QString::fromStdString(t.name);cells[1]=found?QString::fromStdString(t.type):"Not found online";
            if(found&&t.transit>=0){
                Night n{};n.day=popDay;Params saved=P;P=popSite;cells[2]=QString::fromStdString(hm(n,t.transit)+(t.daylight?" (daylight)":""));P=saved;
                cells[3]=QString("%1 deg").arg(t.tAlt,0,'f',0);cells[4]=(t.tAz<90||t.tAz>270)?"North":"South";cells[5]=QString("%1 h").arg(t.hours,0,'f',1);
            }
            cells[6]=QString::fromStdString(t.notes);
            for(int c=0;c<7;c++){auto* item=new QTableWidgetItem(cells[c]);if(c==0)item->setData(Qt::UserRole,(int)k);targetTable->setItem(row,c,item);}
            shown+=found;
        }
        targetStatus->setText(QString("Night of %1: %2 object(s) shown, best first. Double-click one to graph it.").arg(QString::fromStdString(iso(popDay))).arg(shown));
    }
    void openHelp() {
        auto* dialog=new QDialog(this);dialog->setAttribute(Qt::WA_DeleteOnClose);dialog->setWindowTitle("Astro Targets Help");dialog->resize(720,760);
        auto* layout=new QVBoxLayout(dialog);auto* text=new QTextEdit;text->setReadOnly(true);text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        text->setPlainText(
            "ASTRO TARGETS - HELP\n"
            "====================\n\n"
            "YOUR SITE\n"
            "---------\n"
            "Latitude and longitude are in degrees; north and east are positive. Altitude is meters above sea level. Minimum elevation is the lowest elevation you can image over obstructions. Set UTC offset to hours from UTC, or leave it blank to follow the computer's time zone and daylight saving time. Choose the twilight definition in Night means.\n\n"
            "ONE OBJECT\n"
            "----------\n"
            "Type a catalog name (M51, NGC 7293, IC 342, Sh2-216, Abell 2218, or a star name), a planet, Moon, or J2000 coordinates such as `05 34 31 +22 00 52`, then press Calculate. Catalog names use CDS Sesame; resolved positions are cached. The object box keeps recent entries.\n\n"
            "12-MONTH SCHEDULE\n"
            "-----------------\n"
            "Each month shows dark hours and usable hours (dark and above minimum elevation) for the 8th and 22nd, plus highest elevation while dark, Moon illumination, and Moon distance. Double-click a date's cells to graph that night. Export CSV saves the table.\n\n"
            "NIGHTLY GRAPH\n"
            "-------------\n"
            "Elevation is green, azimuth orange, the Moon gray, and minimum elevation is a red dashed line. Background shading shows daylight and twilight; green fill marks usable time. Move the pointer over the graph to read values. Use the day/week buttons or enter a date as YYYY-MM-DD.\n\n"
            "TONIGHT'S TARGETS\n"
            "-----------------\n"
            "The target file has one object per line as `name, notes`. Notes are optional and may contain commas. Blank lines and lines beginning with # are ignored. The list ranks targets by usable hours tonight and then highest elevation in the dark. Use the north/south checkboxes to filter by transit direction, reload after editing the file, or double-click a target to show its graph.\n\n"
            "Moon, planets, and typed coordinates work offline. Settings, recent objects, and cached lookups are stored in SkyPlanner.ini in the application configuration directory.\n");
        layout->addWidget(text);dialog->show();
    }
protected:
    void keyPressEvent(QKeyEvent* event) override {
        if(event->key()==Qt::Key_F1){openHelp();return;}
        QMainWindow::keyPressEvent(event);
    }
    void closeEvent(QCloseEvent* event) override {save();QMainWindow::closeEvent(event);}
};

int main(int argc,char**argv) {
    QApplication app(argc,argv);
    QCoreApplication::setOrganizationName("Westminster Astronomical Society");
    QCoreApplication::setApplicationName("Astro Targets");
    QString config=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if(!QDir().mkpath(config)){QMessageBox::critical(nullptr,"Astro Targets","Could not create the settings directory: "+config);return 1;}
    settings=new QSettings(config+"/SkyPlanner.ini",QSettings::IniFormat);
    if(curl_global_init(CURL_GLOBAL_DEFAULT)!=CURLE_OK){
        QMessageBox::critical(nullptr,"Astro Targets","Could not initialize the network library.");
        delete settings;
        return 1;
    }
    App window;
    int w=1200,h=780;sscanf(get("size","").c_str(),"%d %d",&w,&h);window.resize(w,h);
    window.show();
    int result=app.exec();
    QThreadPool::globalInstance()->waitForDone();
    curl_global_cleanup();
    delete settings;
    return result;
}
