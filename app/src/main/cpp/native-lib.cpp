// ============================================================================
//  MagicCube - Rubik 2x2 ... 6x6 viet bang raylib (C++)
//  Chay duoc tren Windows / Linux / macOS va Android (cung mot file).
//
//  Dieu khien (desktop):
//    - Keo chuot len mat khoi: xoay 1 lop
//    - Keo chuot o nen / chuot phai: xoay camera;  con lan: zoom
//    - U D L R F B (giu Shift = nguoc chieu), M E S = lop giua (khoi le)
//    - Space: tron | Enter: tu giai | Backspace: undo | Delete: reset
//    - '-' '=' : doi kich thuoc | Tab: doi toc do | V: dat lai goc nhin
//  Dieu khien (Android): keo ngon tay, 2 ngon tay de zoom, nut o duoi man hinh.
//
//  Tinh nang them:
//    - Tu dong luu / khoi phuc trang thai (ke ca khi xoa app khoi da nhiem)
//    - Am thanh sinh bang code (khong can file am thanh)
//    - Font Poppins (fonts/Poppins-Medium.ttf), tu dong dung font mac dinh neu thieu file
//    - Tranh thanh dieu huong ao / tai tho tren Android (JNI WindowInsets)
// ============================================================================
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <string>
#include <vector>

#if defined(PLATFORM_ANDROID)
#include <android_native_app_glue.h>
#include <jni.h>
// raylib co ham nay; khai bao weak de neu thieu thi chi mat tinh nang (khong loi link)
extern "C" struct android_app *GetAndroidApp(void) __attribute__((weak));
#endif

// ----------------------------------------------------------------------------
//  Hang so
// ----------------------------------------------------------------------------
static const int MIN_N = 2;
static const int MAX_N = 6;

// Chi so mat: 0:+X 1:-X 2:+Y 3:-Y 4:+Z 5:-Z
static const Vector3 DIRV[6] = {
        {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

// Mau chuan: +X do, -X cam, +Y trang, -Y vang, +Z xanh la, -Z xanh duong
static const Color FACE_COL[6] = {
        {196, 30, 58, 255},   {255, 88, 0, 255},  {245, 245, 245, 255},
        {255, 213, 0, 255},   {0, 155, 72, 255},  {0, 70, 173, 255}};

// Do sang gia lap theo huong mat (khong dung shader)
static const float SHADE[6] = {0.88f, 0.80f, 1.00f, 0.70f, 0.94f, 0.82f};

static const float SPEED_DUR[3] = {0.40f, 0.22f, 0.11f};
static const char *SPEED_NAME[3] = {"Slow", "Normal", "Fast"};

// ----------------------------------------------------------------------------
//  Font chu
// ----------------------------------------------------------------------------
static Font gFont;

static void LoadUiFont() {
    int cps[95];
    for (int i = 0; i < 95; i++) cps[i] = 32 + i; // ASCII
    // Tren Android file nam trong app/src/main/assets/fonts/
    gFont = LoadFontEx("fonts/Poppins-Medium.ttf", 80, cps, 95);
    if (gFont.texture.id == 0) gFont = GetFontDefault();
    if (gFont.texture.id != GetFontDefault().texture.id)
        SetTextureFilter(gFont.texture, TEXTURE_FILTER_BILINEAR);
}

static int MeasureTextF(const char *t, int fs) {
    return (int)MeasureTextEx(gFont, t, (float)fs, fs * 0.02f).x;
}

static void DrawTextF(const char *t, int x, int y, int fs, Color c) {
    DrawTextEx(gFont, t, Vector2{(float)x, (float)y}, (float)fs, fs * 0.02f, c);
}

// ----------------------------------------------------------------------------
//  Am thanh (tao song am bang code, khong can file)
// ----------------------------------------------------------------------------
enum Sfx { SFX_SNAP, SFX_CLICK, SFX_SCRAMBLE, SFX_WIN, SFX_COUNT };
static Sound gSfx[SFX_COUNT];
static bool gAudioOk = false;
static bool gSoundOn = true;
static const int SFX_RATE = 44100;
static const float PI2 = 6.2831853f;

static float Noise(unsigned int &seed) {
    seed = seed * 1664525u + 1013904223u;
    return (float)((seed >> 9) & 0xFFFF) / 32768.0f - 1.0f;
}

static Sound MakeSfx(const std::vector<float> &s) {
    Wave w = {};
    w.frameCount = (unsigned int)s.size();
    w.sampleRate = SFX_RATE;
    w.sampleSize = 16;
    w.channels = 1;
    short *d = (short *)malloc(s.size() * sizeof(short));
    for (size_t i = 0; i < s.size(); i++) {
        float v = s[i];
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        d[i] = (short)(v * 30000.0f);
    }
    w.data = d;
    Sound snd = LoadSoundFromWave(w);
    UnloadWave(w); // giai phong w.data
    return snd;
}

static float Note(float t, float ts, float f, float decay, float amp) {
    if (t < ts) return 0.0f;
    float x = t - ts;
    float env = (x < 0.004f ? x / 0.004f : 1.0f) * expf(-x * decay);
    return amp * env * (sinf(PI2 * f * x) + 0.30f * sinf(PI2 * 2.0f * f * x) +
                        0.12f * sinf(PI2 * 3.0f * f * x));
}

static void InitSfx() {
    gAudioOk = IsAudioDeviceReady();
    if (!gAudioOk) return;
    unsigned int seed = 12345u;

    { // "tach" khi xoay xong 1 lop: tieng nhua tram + tieng tick cao
        int n = (int)(0.10f * SFX_RATE);
        std::vector<float> s(n);
        for (int i = 0; i < n; i++) {
            float t = (float)i / SFX_RATE;
            s[i] = 0.9f * (0.55f * Noise(seed) * expf(-t * 90.0f) +
                           0.65f * sinf(PI2 * 170.0f * t) * expf(-t * 48.0f) +
                           0.30f * sinf(PI2 * 1100.0f * t) * expf(-t * 130.0f));
        }
        gSfx[SFX_SNAP] = MakeSfx(s);
    }
    { // bam nut
        int n = (int)(0.06f * SFX_RATE);
        std::vector<float> s(n);
        for (int i = 0; i < n; i++) {
            float t = (float)i / SFX_RATE;
            s[i] = 0.5f * sinf(PI2 * 880.0f * t) * expf(-t * 80.0f) +
                   0.3f * sinf(PI2 * 1320.0f * t) * expf(-t * 100.0f);
        }
        gSfx[SFX_CLICK] = MakeSfx(s);
    }
    { // tron: tieng "vut" tang dan
        const float T = 0.5f;
        int n = (int)(T * SFX_RATE);
        std::vector<float> s(n);
        float phase = 0.0f, lp = 0.0f;
        for (int i = 0; i < n; i++) {
            float t = (float)i / SFX_RATE, u = t / T;
            float env = powf(sinf(3.14159265f * u), 1.5f);
            phase += PI2 * (260.0f + 700.0f * u * u) / SFX_RATE;
            lp += (0.12f + 0.5f * u) * (Noise(seed) - lp);
            s[i] = (0.8f * lp + 0.25f * sinf(phase)) * env;
        }
        gSfx[SFX_SCRAMBLE] = MakeSfx(s);
    }
    { // thang: arpeggio Do-Mi-Sol-Do roi hop am
        const float T = 1.4f;
        int n = (int)(T * SFX_RATE);
        std::vector<float> s(n);
        for (int i = 0; i < n; i++) {
            float t = (float)i / SFX_RATE;
            float v = Note(t, 0.00f, 523.25f, 5.0f, 0.28f) + Note(t, 0.11f, 659.25f, 5.0f, 0.28f) +
                      Note(t, 0.22f, 783.99f, 5.0f, 0.28f) + Note(t, 0.33f, 1046.5f, 5.0f, 0.28f) +
                      Note(t, 0.50f, 1046.5f, 2.2f, 0.26f) + Note(t, 0.50f, 1318.5f, 2.2f, 0.22f) +
                      Note(t, 0.50f, 1568.0f, 2.2f, 0.22f);
            float fade = fminf(1.0f, (T - t) / 0.15f);
            s[i] = v * fade;
        }
        gSfx[SFX_WIN] = MakeSfx(s);
    }
}

static void PlaySfx(Sfx id, float vol = 1.0f, float pitch = 1.0f) {
    if (!gAudioOk || !gSoundOn) return;
    SetSoundVolume(gSfx[id], vol);
    SetSoundPitch(gSfx[id], pitch);
    PlaySound(gSfx[id]);
}

// ----------------------------------------------------------------------------
//  Du lieu
// ----------------------------------------------------------------------------
struct Cubie {
    int p[3];   // vi tri theo toa do gap doi: 2*i - (N-1)
    int col[6]; // mau (chi so FACE_COL) cua nhan dan theo huong the gioi, -1 = khong co
};

struct Move {
    int axis;  // 0,1,2
    int layer; // 0..N-1 theo truc
    int dir;   // +1: quay +90 do quanh truc (quy tac ban tay phai), -1: nguoc lai
    int kind;  // 0 = nguoi choi, 1 = tron, 2 = tu dong (undo / giai)
};

static Move MakeMove(int a, int l, int d, int k) {
    Move m;
    m.axis = a;
    m.layer = l;
    m.dir = d;
    m.kind = k;
    return m;
}

enum State { ST_IDLE, ST_SCRAMBLING, ST_READY, ST_RUNNING, ST_SOLVED };

struct Game {
    int N = 3;
    std::vector<Cubie> cubies;
    std::deque<Move> queue;
    std::vector<Move> history;
    bool animating = false;
    Move cur = MakeMove(0, 0, 1, 0);
    float t = 0.0f;
    float dur = 0.2f;
    int moves = 0;
    int speed = 1;
    State state = ST_IDLE;
    double startTime = 0.0;
    double finalTime = 0.0;
    bool newBest = false;
    bool dirty = false; // can luu lai trang thai
    double best[MAX_N + 1] = {0};
};

// ----------------------------------------------------------------------------
//  Phep quay so nguyen
// ----------------------------------------------------------------------------
static void RotVec(int v[3], int axis, int dir) {
    int b = (axis + 1) % 3, c = (axis + 2) % 3;
    int ob = v[b], oc = v[c];
    if (dir > 0) {
        v[b] = -oc;
        v[c] = ob;
    } else {
        v[b] = oc;
        v[c] = -ob;
    }
}

static void ApplyTurn(Cubie &cb, int axis, int dir) {
    RotVec(cb.p, axis, dir);
    int nc[6];
    for (int f = 0; f < 6; f++) {
        int v[3] = {0, 0, 0};
        v[f / 2] = (f % 2) ? -1 : 1;
        RotVec(v, axis, dir);
        int ax = 0;
        for (int k = 0; k < 3; k++)
            if (v[k] != 0) ax = k;
        int nf = ax * 2 + (v[ax] < 0 ? 1 : 0);
        nc[nf] = cb.col[f];
    }
    for (int f = 0; f < 6; f++) cb.col[f] = nc[f];
}

// ----------------------------------------------------------------------------
//  Logic game
// ----------------------------------------------------------------------------
static bool Busy(const Game &g) { return g.animating || !g.queue.empty(); }

static void BuildCube(Game &g, int n) {
    g.N = n;
    g.cubies.clear();
    g.queue.clear();
    g.history.clear();
    g.animating = false;
    g.moves = 0;
    g.state = ST_IDLE;
    g.newBest = false;
    g.dirty = true;
    int e = n - 1;
    for (int x = 0; x < n; x++)
        for (int y = 0; y < n; y++)
            for (int z = 0; z < n; z++) {
                Cubie c;
                c.p[0] = 2 * x - e;
                c.p[1] = 2 * y - e;
                c.p[2] = 2 * z - e;
                bool any = false;
                for (int f = 0; f < 6; f++) c.col[f] = -1;
                for (int a = 0; a < 3; a++) {
                    if (c.p[a] == e) {
                        c.col[a * 2] = a * 2;
                        any = true;
                    }
                    if (c.p[a] == -e) {
                        c.col[a * 2 + 1] = a * 2 + 1;
                        any = true;
                    }
                }
                if (any) g.cubies.push_back(c); // bo cac khoi ben trong
            }
}

static bool IsSolved(const Game &g) {
    int faceCol[6] = {-1, -1, -1, -1, -1, -1};
    for (const Cubie &c : g.cubies)
        for (int f = 0; f < 6; f++) {
            if (c.col[f] < 0) continue;
            if (faceCol[f] == -1)
                faceCol[f] = c.col[f];
            else if (faceCol[f] != c.col[f])
                return false;
        }
    return true;
}

static void StartNext(Game &g) {
    if (g.animating || g.queue.empty()) return;
    g.cur = g.queue.front();
    g.queue.pop_front();
    g.t = 0.0f;
    g.animating = true;
    float d = SPEED_DUR[g.speed];
    if (g.cur.kind != 0)
        d = fmaxf(0.05f, d * 0.45f);
    else
        d /= (1.0f + 0.6f * (float)g.queue.size()); // bam phim nhanh thi quay nhanh hon
    g.dur = d;
}

static void FinishMove(Game &g) {
    int target = 2 * g.cur.layer - (g.N - 1);
    for (Cubie &c : g.cubies)
        if (c.p[g.cur.axis] == target) ApplyTurn(c, g.cur.axis, g.cur.dir);

    g.dirty = true;
    PlaySfx(SFX_SNAP, g.cur.kind == 0 ? 1.0f : 0.55f, 0.92f + 0.016f * (float)GetRandomValue(0, 10));

    if (g.cur.kind != 2) g.history.push_back(g.cur);

    if (g.cur.kind == 0) {
        g.moves++;
        if (g.state == ST_SOLVED) g.state = ST_IDLE;
        if (g.state == ST_READY) {
            g.state = ST_RUNNING;
            g.startTime = GetTime();
        }
        if (g.state == ST_RUNNING && IsSolved(g)) {
            g.state = ST_SOLVED;
            g.finalTime = GetTime() - g.startTime;
            g.newBest = (g.best[g.N] <= 0.0 || g.finalTime < g.best[g.N]);
            if (g.newBest) g.best[g.N] = g.finalTime;
            PlaySfx(SFX_WIN);
        }
    }
    g.animating = false;
    StartNext(g);
}

static void UpdateGame(Game &g, float dt) {
    if (!g.animating) StartNext(g);
    if (g.animating) {
        g.t += dt / g.dur;
        if (g.t >= 1.0f) FinishMove(g);
    }
    if (g.state == ST_SCRAMBLING && !Busy(g)) g.state = ST_READY;
}

static void UserMove(Game &g, int axis, int layer, int dir) {
    if (g.queue.size() < 6) g.queue.push_back(MakeMove(axis, layer, dir, 0));
}

static void StartScramble(Game &g) {
    if (Busy(g)) return;
    int len = (g.N == 2) ? 11 : (g.N == 3 ? 25 : 25 + (g.N - 3) * 15);
    int pa = -1, pl = -1;
    for (int i = 0; i < len; i++) {
        int a, l;
        do {
            a = GetRandomValue(0, 2);
            l = GetRandomValue(0, g.N - 1);
        } while (a == pa && l == pl);
        int d = GetRandomValue(0, 1) ? 1 : -1;
        g.queue.push_back(MakeMove(a, l, d, 1));
        pa = a;
        pl = l;
    }
    g.moves = 0;
    g.newBest = false;
    g.state = ST_SCRAMBLING;
    g.dirty = true;
    PlaySfx(SFX_SCRAMBLE, 0.9f);
}

static void DoUndo(Game &g) {
    if (Busy(g) || g.history.empty()) return;
    Move m = g.history.back();
    g.history.pop_back();
    if (m.kind == 0 && g.moves > 0) g.moves--;
    if (g.state == ST_SOLVED) g.state = ST_IDLE;
    g.queue.push_back(MakeMove(m.axis, m.layer, -m.dir, 2));
    g.dirty = true;
}

// "Giai" = quay nguoc toan bo lich su cac nuoc di (khong phai thuat toan giai tong quat)
static void DoSolve(Game &g) {
    if (Busy(g) || g.history.empty()) return;
    while (!g.history.empty()) {
        Move m = g.history.back();
        g.history.pop_back();
        g.queue.push_back(MakeMove(m.axis, m.layer, -m.dir, 2));
    }
    g.moves = 0;
    g.state = ST_IDLE;
    g.dirty = true;
}

// ----------------------------------------------------------------------------
//  Ve
// ----------------------------------------------------------------------------
static Color Shade(Color c, float k) {
    return Color{(unsigned char)(c.r * k), (unsigned char)(c.g * k),
                 (unsigned char)(c.b * k), c.a};
}

static void DrawCubie(const Cubie &c) {
    Vector3 pos = {c.p[0] * 0.5f, c.p[1] * 0.5f, c.p[2] * 0.5f};
    DrawCube(pos, 0.98f, 0.98f, 0.98f, Color{18, 18, 18, 255});
    for (int f = 0; f < 6; f++) {
        if (c.col[f] < 0) continue;
        Vector3 d = DIRV[f];
        Vector3 sp = {pos.x + d.x * 0.5f, pos.y + d.y * 0.5f, pos.z + d.z * 0.5f};
        float sx = (d.x != 0) ? 0.04f : 0.84f;
        float sy = (d.y != 0) ? 0.04f : 0.84f;
        float sz = (d.z != 0) ? 0.04f : 0.84f;
        DrawCube(sp, sx, sy, sz, Shade(FACE_COL[c.col[f]], SHADE[f]));
    }
}

static float Smooth(float t) {
    t = Clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static void DrawCube3D(const Game &g) {
    int target = 2 * g.cur.layer - (g.N - 1);
    float ang = g.cur.dir * 90.0f * Smooth(g.t);
    for (const Cubie &c : g.cubies) {
        if (g.animating && c.p[g.cur.axis] == target) {
            rlPushMatrix();
            rlRotatef(ang, (float)(g.cur.axis == 0), (float)(g.cur.axis == 1),
                      (float)(g.cur.axis == 2));
            DrawCubie(c);
            rlPopMatrix();
        } else {
            DrawCubie(c);
        }
    }
}

static const char *FmtTime(double s) {
    int cs = (int)(s * 100.0);
    return TextFormat("%02d:%02d.%02d", cs / 6000, (cs / 100) % 60, cs % 100);
}

// ----------------------------------------------------------------------------
//  Chon khoi bang tia & doi thao tac keo -> nuoc xoay
// ----------------------------------------------------------------------------
struct Pick {
    int idx = -1;
    Vector3 pt = {0, 0, 0};
    int nAxis = 0;
    int nSign = 1;
};

static bool PickCubie(const Game &g, const Camera3D &cam, Vector2 m, Pick &out) {
    Ray ray = GetMouseRay(m, cam);
    float best = 1e9f;
    bool hit = false;
    for (int i = 0; i < (int)g.cubies.size(); i++) {
        const Cubie &c = g.cubies[i];
        Vector3 p = {c.p[0] * 0.5f, c.p[1] * 0.5f, c.p[2] * 0.5f};
        BoundingBox bb = {{p.x - 0.5f, p.y - 0.5f, p.z - 0.5f},
                          {p.x + 0.5f, p.y + 0.5f, p.z + 0.5f}};
        RayCollision rc = GetRayCollisionBox(ray, bb);
        if (rc.hit && rc.distance < best) {
            best = rc.distance;
            hit = true;
            out.idx = i;
            out.pt = rc.point;
            float ax = fabsf(rc.normal.x), ay = fabsf(rc.normal.y), az = fabsf(rc.normal.z);
            if (ax >= ay && ax >= az) {
                out.nAxis = 0;
                out.nSign = rc.normal.x > 0 ? 1 : -1;
            } else if (ay >= az) {
                out.nAxis = 1;
                out.nSign = rc.normal.y > 0 ? 1 : -1;
            } else {
                out.nAxis = 2;
                out.nSign = rc.normal.z > 0 ? 1 : -1;
            }
        }
    }
    return hit;
}

static bool DragToMove(const Game &g, const Camera3D &cam, const Pick &pk,
                       Vector2 dragVec, Move &out) {
    float len = Vector2Length(dragVec);
    if (len < 1e-3f) return false;
    Vector2 dn = {dragVec.x / len, dragVec.y / len};
    int n = pk.nAxis;
    int bestT = -1;
    float bestD = 0.0f;
    Vector2 s0 = GetWorldToScreen(pk.pt, cam);
    for (int k = 1; k <= 2; k++) {
        int t = (n + k) % 3;
        Vector3 q = pk.pt;
        float *qa = &q.x;
        qa[t] += 1.0f;
        Vector2 s1 = GetWorldToScreen(q, cam);
        Vector2 sd = {s1.x - s0.x, s1.y - s0.y};
        float sl = Vector2Length(sd);
        if (sl < 1e-3f) continue;
        sd.x /= sl;
        sd.y /= sl;
        float d = dn.x * sd.x + dn.y * sd.y;
        if (bestT < 0 || fabsf(d) > fabsf(bestD)) {
            bestT = t;
            bestD = d;
        }
    }
    if (bestT < 0) return false;
    int t = bestT;
    int r = 3 - n - t;                       // truc quay
    int sgn = bestD > 0 ? 1 : -1;            // chieu keo doc theo truc t
    int eps = ((n - r + 3) % 3 == 1) ? 1 : -1;
    int k = pk.nSign * eps;                  // r x n = k * t
    out.axis = r;
    out.dir = (sgn * k > 0) ? 1 : -1;
    out.layer = (g.cubies[pk.idx].p[r] + g.N - 1) / 2;
    out.kind = 0;
    return true;
}

// ----------------------------------------------------------------------------
//  Phim tat quay lop
// ----------------------------------------------------------------------------
struct KeyMove {
    int key, axis, where, dir; // where: 0 = lop dau, 1 = lop cuoi, 2 = lop giua
};
static const KeyMove KEYMOVES[] = {
        {KEY_U, 1, 1, -1}, {KEY_D, 1, 0, +1}, {KEY_R, 0, 1, -1},
        {KEY_L, 0, 0, +1}, {KEY_F, 2, 1, -1}, {KEY_B, 2, 0, +1},
        {KEY_M, 0, 2, +1}, {KEY_E, 1, 2, +1}, {KEY_S, 2, 2, -1}};

// ----------------------------------------------------------------------------
//  Main
// ----------------------------------------------------------------------------
enum DragMode { DM_NONE, DM_ORBIT, DM_PENDING, DM_DONE, DM_PINCH };

static float DefaultDist(int n) { return n * 2.3f + 3.5f; }

// Huong camera ban dau (nhin thay mat tren, mat truoc, mat phai)
static Quaternion InitialOrient() {
    Quaternion qy = QuaternionFromAxisAngle(Vector3{0, 1, 0}, 0.75f);
    Quaternion qx = QuaternionFromAxisAngle(Vector3{1, 0, 0}, -0.5f);
    return QuaternionMultiply(qy, qx);
}

// Xoay camera tu do 360 do quanh truc doc / ngang cua MAN HINH (khong bi khoa o hai cuc)
static void OrbitBy(Quaternion &q, float dx, float dy) {
    Vector3 up = Vector3RotateByQuaternion(Vector3{0, 1, 0}, q);
    Vector3 right = Vector3RotateByQuaternion(Vector3{1, 0, 0}, q);
    Quaternion ry = QuaternionFromAxisAngle(up, -dx * 0.008f);
    Quaternion rx = QuaternionFromAxisAngle(right, -dy * 0.008f);
    q = QuaternionNormalize(QuaternionMultiply(rx, QuaternionMultiply(ry, q)));
}

// ----------------------------------------------------------------------------
//  Luu / khoi phuc trang thai (khong mat khi xoa app khoi da nhiem)
// ----------------------------------------------------------------------------
static const int SAVE_MAGIC = 0x4D435542; // "MCUB"
static const int SAVE_VER = 1;

static std::string SavePath() {
#if defined(PLATFORM_ANDROID)
    // Thu muc rieng cua app (ghi duoc khong can xin quyen)
    if (GetAndroidApp) {
        struct android_app *app = GetAndroidApp();
        if (app && app->activity && app->activity->internalDataPath)
            return std::string(app->activity->internalDataPath) + "/magiccube.sav";
    }
    char name[256] = {0};
    FILE *f = fopen("/proc/self/cmdline", "rb"); // ten tien trinh = ten package
    if (f) {
        size_t n = fread(name, 1, sizeof(name) - 1, f);
        name[n] = 0;
        fclose(f);
    }
    std::string pkg = name[0] ? std::string(name) : std::string("com.example.mygame");
    return "/data/data/" + pkg + "/files/magiccube.sav";
#else
    return "magiccube.sav";
#endif
}

static bool SaveGame(const Game &g, const Quaternion &q, float dist) {
    std::string path = SavePath(), tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    auto wi = [&](int v) { fwrite(&v, sizeof(int), 1, f); };
    auto wd = [&](double v) { fwrite(&v, sizeof(double), 1, f); };
    auto wf = [&](float v) { fwrite(&v, sizeof(float), 1, f); };

    wi(SAVE_MAGIC);
    wi(SAVE_VER);
    wi(g.N);
    wi(g.moves);
    wi(g.speed);
    wi((int)g.state);
    wi(g.newBest ? 1 : 0);
    wi(gSoundOn ? 1 : 0);
    wd(g.state == ST_RUNNING ? GetTime() - g.startTime : 0.0); // thoi gian da troi qua
    wd(g.finalTime);
    for (int i = 0; i <= MAX_N; i++) wd(g.best[i]);
    wf(q.x);
    wf(q.y);
    wf(q.z);
    wf(q.w);
    wf(dist);
    wi((int)g.cubies.size());
    for (const Cubie &c : g.cubies) {
        for (int k = 0; k < 3; k++) wi(c.p[k]);
        for (int k = 0; k < 6; k++) wi(c.col[k]);
    }
    wi((int)g.history.size());
    for (const Move &m : g.history) {
        wi(m.axis);
        wi(m.layer);
        wi(m.dir);
        wi(m.kind);
    }
    bool ok = (fflush(f) == 0) && !ferror(f);
    fclose(f);
    if (!ok) {
        remove(tmp.c_str());
        return false;
    }
#if defined(_WIN32)
    remove(path.c_str()); // Windows khong cho rename de len file cu
#endif
    return rename(tmp.c_str(), path.c_str()) == 0;
}

static bool LoadGame(Game &g, Quaternion &q, float &dist) {
    FILE *f = fopen(SavePath().c_str(), "rb");
    if (!f) return false;
    bool ok = true;
    auto ri = [&](int &v) {
        if (fread(&v, sizeof(int), 1, f) != 1) ok = false;
    };
    auto rd = [&](double &v) {
        if (fread(&v, sizeof(double), 1, f) != 1) ok = false;
    };
    auto rf = [&](float &v) {
        if (fread(&v, sizeof(float), 1, f) != 1) ok = false;
    };

    Game t;
    int magic = 0, ver = 0, n = 0, st = 0, nb = 0, snd = 1;
    ri(magic);
    ri(ver);
    if (!ok || magic != SAVE_MAGIC || ver != SAVE_VER) {
        fclose(f);
        return false;
    }
    ri(n);
    ri(t.moves);
    ri(t.speed);
    ri(st);
    ri(nb);
    ri(snd);
    double elapsed = 0.0;
    rd(elapsed);
    rd(t.finalTime);
    for (int i = 0; i <= MAX_N; i++) rd(t.best[i]);
    Quaternion nq = {0, 0, 0, 1};
    float nd = 0.0f;
    rf(nq.x);
    rf(nq.y);
    rf(nq.z);
    rf(nq.w);
    rf(nd);

    if (!ok || n < MIN_N || n > MAX_N || st < 0 || st > (int)ST_SOLVED || t.speed < 0 ||
        t.speed > 2 || t.moves < 0) {
        fclose(f);
        return false;
    }

    Game ref;
    BuildCube(ref, n);
    int cnt = 0;
    ri(cnt);
    if (!ok || cnt != (int)ref.cubies.size()) {
        fclose(f);
        return false;
    }
    t.cubies.resize(cnt);
    for (int i = 0; i < cnt && ok; i++) {
        Cubie &c = t.cubies[i];
        for (int k = 0; k < 3; k++) {
            ri(c.p[k]);
            if (c.p[k] < -(n - 1) || c.p[k] > (n - 1) || ((c.p[k] + n - 1) & 1)) ok = false;
        }
        for (int k = 0; k < 6; k++) {
            ri(c.col[k]);
            if (c.col[k] < -1 || c.col[k] > 5) ok = false;
        }
    }
    int hc = 0;
    ri(hc);
    if (!ok || hc < 0 || hc > 200000) {
        fclose(f);
        return false;
    }
    t.history.resize(hc);
    for (int i = 0; i < hc && ok; i++) {
        Move &m = t.history[i];
        ri(m.axis);
        ri(m.layer);
        ri(m.dir);
        ri(m.kind);
        if (m.axis < 0 || m.axis > 2 || m.layer < 0 || m.layer >= n || (m.dir != 1 && m.dir != -1) ||
            m.kind < 0 || m.kind > 2)
            ok = false;
    }
    fclose(f);
    if (!ok) return false;

    t.N = n;
    t.state = (State)st;
    t.newBest = (nb != 0);
    if (t.state == ST_SCRAMBLING) t.state = ST_IDLE;
    if (!std::isfinite(elapsed) || elapsed < 0.0) elapsed = 0.0;
    if (t.state == ST_RUNNING) t.startTime = GetTime() - elapsed; // tiep tuc bam gio
    if (!std::isfinite(t.finalTime) || t.finalTime < 0.0) t.finalTime = 0.0;
    for (int i = 0; i <= MAX_N; i++)
        if (!std::isfinite(t.best[i]) || t.best[i] < 0.0) t.best[i] = 0.0;

    float ql = sqrtf(nq.x * nq.x + nq.y * nq.y + nq.z * nq.z + nq.w * nq.w);
    if (std::isfinite(ql) && ql > 0.5f) q = QuaternionNormalize(nq);
    if (std::isfinite(nd) && nd > 0.0f) dist = nd;
    gSoundOn = (snd != 0);

    t.dirty = false;
    g = t;
    return true;
}

// ----------------------------------------------------------------------------
//  Vung an toan tren Android (thanh dieu huong ao, tai tho, thanh trang thai)
// ----------------------------------------------------------------------------
#if defined(PLATFORM_ANDROID)
static bool QueryAndroidInsets(int &l, int &t, int &r, int &b) {
    if (!GetAndroidApp) return false;
    struct android_app *app = GetAndroidApp();
    if (!app || !app->activity || !app->activity->vm || !app->activity->clazz) return false;

    JavaVM *vm = app->activity->vm;
    JNIEnv *env = nullptr;
    bool attached = false;
    if (vm->GetEnv((void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
        attached = true;
    }

    bool ok = false;
    if (env->PushLocalFrame(32) == 0) {
        jobject act = app->activity->clazz;
        jclass actCls = env->GetObjectClass(act);
        jmethodID mWin = env->GetMethodID(actCls, "getWindow", "()Landroid/view/Window;");
        jobject window = mWin ? env->CallObjectMethod(act, mWin) : nullptr;
        jobject decor = nullptr;
        if (window) {
            jclass winCls = env->GetObjectClass(window);
            jmethodID mDecor = env->GetMethodID(winCls, "getDecorView", "()Landroid/view/View;");
            if (mDecor) decor = env->CallObjectMethod(window, mDecor);
        }
        jobject ins = nullptr;
        if (decor) {
            jclass viewCls = env->GetObjectClass(decor);
            jmethodID mIns = env->GetMethodID(viewCls, "getRootWindowInsets",
                                              "()Landroid/view/WindowInsets;");
            if (mIns) ins = env->CallObjectMethod(decor, mIns);
        }
        if (ins) {
            jclass insCls = env->GetObjectClass(ins);
            jmethodID mL = env->GetMethodID(insCls, "getSystemWindowInsetLeft", "()I");
            jmethodID mT = env->GetMethodID(insCls, "getSystemWindowInsetTop", "()I");
            jmethodID mR = env->GetMethodID(insCls, "getSystemWindowInsetRight", "()I");
            jmethodID mB = env->GetMethodID(insCls, "getSystemWindowInsetBottom", "()I");
            if (mL && mT && mR && mB) {
                l = env->CallIntMethod(ins, mL);
                t = env->CallIntMethod(ins, mT);
                r = env->CallIntMethod(ins, mR);
                b = env->CallIntMethod(ins, mB);
                ok = true;
            }
        }
        env->PopLocalFrame(nullptr);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        ok = false;
    }
    if (attached) vm->DetachCurrentThread();
    return ok;
}
#endif

// Thu nho co chu cho vua be rong cho phep
static int FitFont(const char *text, int fs, float maxW) {
    while (fs > 8 && MeasureTextF(text, fs) > maxW) fs--;
    return fs;
}

int main() {
#if defined(PLATFORM_ANDROID)
    InitWindow(0, 0, "MagicCube");
#else
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(1100, 700, "MagicCube");
#endif
    SetTargetFPS(60);
    SetRandomSeed((unsigned int)time(NULL));
    InitAudioDevice();
    InitSfx();
    LoadUiFont();

    Game g;
    BuildCube(g, 3);

    Quaternion orient = InitialOrient();
    float dist = DefaultDist(3);
    Camera3D cam = {};
    cam.target = {0, 0, 0};
    cam.up = {0, 1, 0};
    cam.fovy = 45.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    // Khoi phuc van choi dang do (neu co)
    LoadGame(g, orient, dist);
    double lastSave = GetTime();

    // Vung an toan (px): trai, tren, phai, duoi
    float insL = 0, insT = 0, insR = 0, insB = 0;
    double lastInsetQuery = -1.0;
    (void)lastInsetQuery; // chi dung tren Android

    DragMode mode = DM_NONE;
    Pick pick;
    Vector2 lastM = GetMousePosition();
    Vector2 startM = {0, 0};
    float pinchPrev = -1.0f;

    auto UpdateCam = [&]() {
        dist = Clamp(dist, g.N * 1.5f + 2.5f, g.N * 6.0f + 12.0f);
        // man hinh doc (dien thoai): lui camera ra de khoi khong bi cat hai ben
        float aspect = (float)GetScreenWidth() / (float)GetScreenHeight();
        float fit = (aspect < 1.0f) ? 1.0f + (1.0f / aspect - 1.0f) * 0.45f : 1.0f;
        orient = QuaternionNormalize(orient);
        cam.position = Vector3RotateByQuaternion(Vector3{0, 0, dist * fit}, orient);
        cam.up = Vector3RotateByQuaternion(Vector3{0, 1, 0}, orient);
    };

    auto DoAction = [&](int id) {
        switch (id) {
            case 0: StartScramble(g); break;
            case 1: DoUndo(g); break;
            case 2: DoSolve(g); break;
            case 3: BuildCube(g, g.N); break;
            case 4:
                if (g.N > MIN_N) {
                    BuildCube(g, g.N - 1);
                    dist = DefaultDist(g.N);
                }
                break;
            case 5:
                if (g.N < MAX_N) {
                    BuildCube(g, g.N + 1);
                    dist = DefaultDist(g.N);
                }
                break;
            case 6: g.speed = (g.speed + 1) % 3; break;
            case 7:
                orient = InitialOrient();
                dist = DefaultDist(g.N);
                break;
            case 8:
                gSoundOn = !gSoundOn;
                PlaySfx(SFX_CLICK);
                break;
        }
        g.dirty = true;
    };

    while (!WindowShouldClose()) {
        const float W = (float)GetScreenWidth();
        const float H = (float)GetScreenHeight();
        const float ui = Clamp(fminf(W, H) / 560.0f, 0.8f, 3.0f);
        const float dt = GetFrameTime();

        UpdateCam();

        Vector2 m = GetMousePosition();
        bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        bool rdown = IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
        Vector2 delta = pressed ? Vector2{0, 0} : Vector2{m.x - lastM.x, m.y - lastM.y};
        lastM = m;

        // ---- Vung an toan (thanh dieu huong ao / tai tho) ----------------------
#if defined(PLATFORM_ANDROID)
        if (GetTime() - lastInsetQuery > 0.5) {
            lastInsetQuery = GetTime();
            int il, it, ir, ib;
            if (QueryAndroidInsets(il, it, ir, ib)) {
                insL = (float)il;
                insT = (float)it;
                insR = (float)ir;
                insB = (float)ib;
            }
        }
        insB = fmaxf(insB, 0.035f * H); // phong khi he thong bao 0 nhung van bi che
#endif
        const float availW = W - insL - insR;
        const float contentW = availW - 28.0f * ui;

        // ---- Bo cuc nut bam -------------------------------------------------
        const int NB = 9;
        float gap = 8.0f * ui, bh = 46.0f * ui;
        float bwOne = (availW - gap * (NB + 1)) / NB;
        int cols = (bwOne >= 80.0f * ui) ? NB : (NB + 1) / 2; // man hinh hep -> 2 hang
        int rows = (NB + cols - 1) / cols;
        float bw = fminf(170.0f * ui, (availW - gap * (cols + 1)) / cols);
        float bottomPad = 14.0f * ui + insB + (rows > 1 ? 6.0f * ui : 0.0f);
        float by0 = H - bottomPad - rows * bh - (rows - 1) * gap;
        Rectangle br[NB];
        for (int i = 0; i < NB; i++) {
            int r = i / cols, c = i % cols;
            int cnt = std::min(cols, NB - r * cols);
            float rowW = cnt * bw + (cnt - 1) * gap;
            float xr = insL + (availW - rowW) * 0.5f;
            br[i] = {xr + c * (bw + gap), by0 + r * (bh + gap), bw, bh};
        }
        float stripY = by0 - gap;
        bool uiClick = pressed && m.y >= stripY;

        bool busy = Busy(g);
        bool enabled[NB] = {!busy, !busy && !g.history.empty(), !busy && !g.history.empty(),
                            true, g.N > MIN_N, g.N < MAX_N, true, true, true};
        if (pressed)
            for (int i = 0; i < NB; i++)
                if (CheckCollisionPointRec(m, br[i])) {
                    if (enabled[i] && i != 0 && i != 8) PlaySfx(SFX_CLICK);
                    DoAction(i);
                }

        // ---- Phim tat -------------------------------------------------------
        if (IsKeyPressed(KEY_SPACE)) DoAction(0);
        if (IsKeyPressed(KEY_BACKSPACE)) DoAction(1);
        if (IsKeyPressed(KEY_ENTER)) DoAction(2);
        if (IsKeyPressed(KEY_DELETE)) DoAction(3);
        if (IsKeyPressed(KEY_MINUS)) DoAction(4);
        if (IsKeyPressed(KEY_EQUAL)) DoAction(5);
        if (IsKeyPressed(KEY_TAB)) DoAction(6);
        if (IsKeyPressed(KEY_V)) DoAction(7);

        bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        for (const KeyMove &km : KEYMOVES) {
            if (!IsKeyPressed(km.key)) continue;
            int layer;
            if (km.where == 0) layer = 0;
            else if (km.where == 1) layer = g.N - 1;
            else {
                if (g.N % 2 == 0) continue; // khong co lop giua o khoi chan
                layer = (g.N - 1) / 2;
            }
            UserMove(g, km.axis, layer, shift ? -km.dir : km.dir);
        }

        // ---- Zoom -----------------------------------------------------------
        float wheel = GetMouseWheelMove();
        if (wheel != 0.0f) {
            dist *= (1.0f - wheel * 0.08f);
            g.dirty = true;
        }

        int tc = GetTouchPointCount();
        if (tc >= 2) {
            float d = Vector2Distance(GetTouchPosition(0), GetTouchPosition(1));
            if (pinchPrev > 0.0f && d > 1.0f) dist *= pinchPrev / d;
            pinchPrev = d;
            mode = DM_PINCH;
        } else {
            pinchPrev = -1.0f;
            if (mode == DM_PINCH && !down) {
                mode = DM_NONE;
                g.dirty = true;
            }
        }

        // ---- Cu chi keo -----------------------------------------------------
        if (mode == DM_NONE && pressed && !uiClick && tc < 2) {
            if (!Busy(g) && PickCubie(g, cam, m, pick)) {
                mode = DM_PENDING;
                startM = m;
            } else {
                mode = DM_ORBIT;
            }
        }

        if (rdown && mode != DM_PINCH) {
            OrbitBy(orient, delta.x, delta.y);
        } else if (down) {
            if (mode == DM_ORBIT) {
                OrbitBy(orient, delta.x, delta.y);
            } else if (mode == DM_PENDING) {
                Vector2 dv = {m.x - startM.x, m.y - startM.y};
                if (Vector2Length(dv) > 12.0f * ui) {
                    Move mv;
                    if (DragToMove(g, cam, pick, dv, mv))
                        UserMove(g, mv.axis, mv.layer, mv.dir);
                    mode = DM_DONE;
                }
            }
        }
        if (!down && mode != DM_PINCH) {
            if (mode == DM_ORBIT) g.dirty = true; // luu goc nhin
            mode = DM_NONE;
        }
        if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) g.dirty = true;

        UpdateCam();
        UpdateGame(g, dt);

        // ---- Tu dong luu (chi luu khi khong con nuoc di dang cho -> luon nhat quan) ----
        if (g.state == ST_RUNNING && GetTime() - lastSave > 1.0) g.dirty = true;
        if (g.dirty && !Busy(g)) {
            SaveGame(g, orient, dist);
            g.dirty = false;
            lastSave = GetTime();
        }

        // ---- Ve -------------------------------------------------------------
        BeginDrawing();
        ClearBackground(Color{14, 15, 22, 255});
        DrawRectangleGradientV(0, 0, (int)W, (int)H, Color{34, 38, 56, 255},
                               Color{10, 11, 18, 255});

        BeginMode3D(cam);
        DrawCube3D(g);
        EndMode3D();

        // HUD
        int fsBig = (int)(26 * ui), fs = (int)(20 * ui), fsSm = (int)(15 * ui);
        float hx = 14 * ui + insL, hy = 24 * ui + insT; // tranh thanh trang thai / tai tho
        const char *title = TextFormat("MagicCube %dx%dx%d", g.N, g.N, g.N);
        fsBig = FitFont(title, fsBig, contentW);
        DrawTextF(title, (int)hx, (int)hy, fsBig, RAYWHITE);
        hy += fsBig + 6 * ui;
        DrawTextF(TextFormat("Moves: %d", g.moves), (int)hx, (int)hy, fs, LIGHTGRAY);
        hy += fs + 4 * ui;

        double elapsed = 0.0;
        if (g.state == ST_RUNNING) elapsed = GetTime() - g.startTime;
        else if (g.state == ST_SOLVED) elapsed = g.finalTime;
        DrawTextF(TextFormat("Time: %s", FmtTime(elapsed)), (int)hx, (int)hy, fs, LIGHTGRAY);
        hy += fs + 4 * ui;
        if (g.best[g.N] > 0.0)
            DrawTextF(TextFormat("Best: %s", FmtTime(g.best[g.N])), (int)hx, (int)hy, fs,
                      Color{255, 213, 0, 255});
        else
            DrawTextF("Best: --", (int)hx, (int)hy, fs, GRAY);

        const char *status = "";
        switch (g.state) {
            case ST_IDLE: status = "Free play - press Scramble to start"; break;
            case ST_SCRAMBLING: status = "Scrambling..."; break;
            case ST_READY: status = "Make a move to start the timer"; break;
            case ST_RUNNING: status = ""; break;
            case ST_SOLVED: status = ""; break;
        }
        float statusY = hy + fs + 12 * ui; // ngay duoi dong Best, khong con de len tieu de
        int sf = FitFont(status, fs, contentW);
        DrawTextF(status, (int)hx, (int)statusY, sf, Color{170, 180, 210, 255});

        if (g.state == ST_SOLVED) {
            const char *s1 = "SOLVED!";
            int f1 = FitFont(s1, (int)(54 * ui), contentW);
            DrawTextF(s1, (int)(insL + (availW - MeasureTextF(s1, f1)) / 2), (int)statusY, f1,
                      Color{120, 255, 150, 255});
            const char *s2 = TextFormat("%s   %d moves%s", FmtTime(g.finalTime), g.moves,
                                        g.newBest ? "   NEW BEST!" : "");
            int f2 = FitFont(s2, fs, contentW);
            DrawTextF(s2, (int)(insL + (availW - MeasureTextF(s2, f2)) / 2), (int)(statusY + f1 + 6 * ui), f2,
                      RAYWHITE);
        }

#if !defined(PLATFORM_ANDROID)
        const char *h1 = "Drag cube: turn layer | Drag background / RMB: rotate view | Wheel: zoom";
        const char *h2 = "U D L R F B (+Shift reverse), M E S slices | Space scramble | Enter solve | Backspace undo | Del reset | - = size | Tab speed";
        int fh = FitFont(h2, fsSm, W - 28 * ui);
        DrawTextF(h1, (int)(14 * ui), (int)(stripY - 2 * fh - 12 * ui), fh,
                 Color{130, 140, 170, 255});
        DrawTextF(h2, (int)(14 * ui), (int)(stripY - fh - 6 * ui), fh,
                 Color{130, 140, 170, 255});
#endif

        // Nut bam
        const char *labels[NB] = {"Scramble", "Undo", "Solve", "Reset", "Size -",
                                  "Size +",   "",     "View",  ""};
        const char *speedLabel = TextFormat("Speed: %s", SPEED_NAME[g.speed]);
        const char *soundLabel = TextFormat("Sound: %s", gSoundOn ? "On" : "Off");
        for (int i = 0; i < NB; i++) {
            const char *txt = (i == 6) ? speedLabel : (i == 8 ? soundLabel : labels[i]);
            bool hov = CheckCollisionPointRec(m, br[i]);
            Color bg = !enabled[i] ? Color{46, 48, 58, 255}
                                   : (hov ? Color{92, 112, 175, 255} : Color{60, 76, 122, 255});
            DrawRectangleRounded(br[i], 0.25f, 8, bg);
            int f = (int)(18 * ui);
            while (f > 8 && MeasureTextF(txt, f) > br[i].width - 10) f--;
            int tw = MeasureTextF(txt, f);
            DrawTextF(txt, (int)(br[i].x + (br[i].width - tw) / 2),
                      (int)(br[i].y + (br[i].height - f) / 2), f,
                      enabled[i] ? RAYWHITE : GRAY);
        }

        EndDrawing();
    }

    if (!Busy(g)) SaveGame(g, orient, dist); // luu lan cuoi khi thoat binh thuong
    if (gFont.texture.id != GetFontDefault().texture.id) UnloadFont(gFont);
    CloseAudioDevice();
    CloseWindow();
    return 0;
}