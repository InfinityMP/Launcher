// The UI kit's icons (kit_icons.h): path data on a 24 x 24 grid (M L H V C A Z), flattened once and stroked or filled.
// Ported from MKWMP (github.com/anarqz/mkwmp, native/probe/src/ingame/kit.cpp for the parser and the drawing,
// launcher/src/Mkwmp.App/Themes/Icons.xaml for the paths, commit 77bbef6), released under MIT in this repo by its
// author. The drawings are MKWMP's own (no icon font, no third-party glyphs).
#include "kit_icons.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace kit {

namespace {

using SubPath = IconFigure;

// SVG path data: M L H V C S Q A Z, absolute or relative (lower case), numbers as SVG packs them (".5.5", "-1-2", the
// arc's flags with no space after them: "a1 1 0 00.5.5").
std::vector<SubPath> ParsePath(const char *d) {
    std::vector<SubPath> paths;
    ImVec2 at(0, 0), start(0, 0), control(0, 0); // control: the last curve's second point (S and Q reflect it)
    char command = 0, last = 0;
    bool rel = false;
    auto skip = [&d]() {
        while (*d == ' ' || *d == ',' || *d == '\n' || *d == '\t') ++d;
    };
    auto number = [&]() {
        skip();
        char *stop = nullptr;
        const float v = strtof(d, &stop);
        if (stop == d) ++d; // not a number: never stuck
        else d = stop;
        return v;
    };
    auto flag = [&]() { // one digit
        skip();
        return *d ? *d++ == '1' : false;
    };
    auto point = [&]() {
        const float x = number(), y = number();
        return rel ? ImVec2(at.x + x, at.y + y) : ImVec2(x, y);
    };
    auto add = [&paths](ImVec2 p, bool corner) {
        if (paths.empty()) paths.push_back({});
        paths.back().points.push_back(p);
        paths.back().corner.push_back(corner);
    };
    auto cubic = [&](ImVec2 c1, ImVec2 c2, ImVec2 to) {
        const ImVec2 p0 = at;
        for (int i = 1; i <= 16; ++i) {
            const float t = static_cast<float>(i) / 16.0f, u = 1 - t;
            add(ImVec2(u * u * u * p0.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * to.x,
                       u * u * u * p0.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * to.y), i == 16);
        }
        control = c2;
        at = to;
    };
    auto quad = [&](ImVec2 c, ImVec2 to) {
        const ImVec2 p0 = at;
        for (int i = 1; i <= 12; ++i) {
            const float t = static_cast<float>(i) / 12.0f, u = 1 - t;
            add(ImVec2(u * u * p0.x + 2 * u * t * c.x + t * t * to.x, u * u * p0.y + 2 * u * t * c.y + t * t * to.y), i == 12);
        }
        control = c;
        at = to;
    };
    auto reflected = [&](char a, char b) { // the control point S / T start with: the last one mirrored, after a curve of their kind
        return last == a || last == b ? ImVec2(2 * at.x - control.x, 2 * at.y - control.y) : at;
    };
    while (*d) {
        skip();
        if (!*d) break;
        if ((*d >= 'A' && *d <= 'Z') || (*d >= 'a' && *d <= 'z')) {
            command = static_cast<char>(*d >= 'a' ? *d - 32 : *d);
            rel = *d >= 'a';
            ++d;
        } else if (!command) {
            ++d;
            continue;
        }
        switch (command) {
        case 'M': {
            at = start = point();
            paths.push_back({});
            add(at, true);
            command = 'L'; // more pairs after it are lines
            break;
        }
        case 'L': at = point(); add(at, true); break;
        case 'H': { const float x = number(); at.x = rel ? at.x + x : x; add(at, true); break; }
        case 'V': { const float y = number(); at.y = rel ? at.y + y : y; add(at, true); break; }
        case 'C': {
            const ImVec2 c1 = point(), c2 = point(), to = point();
            cubic(c1, c2, to);
            break;
        }
        case 'S': {
            const ImVec2 c1 = reflected('C', 'S'), c2 = point(), to = point();
            cubic(c1, c2, to);
            break;
        }
        case 'Q': {
            const ImVec2 c = point(), to = point();
            quad(c, to);
            break;
        }
        case 'T': {
            const ImVec2 c = reflected('Q', 'T'), to = point();
            quad(c, to);
            break;
        }
        case 'A': { // the endpoint arc (circular here: rx == ry, no rotation)
            float r = number();
            number(); // ry (== rx in these icons)
            number(); // the rotation (0)
            const bool large = flag(), sweep = flag();
            const ImVec2 to = point();
            const float x1 = at.x, y1 = at.y, x2 = to.x, y2 = to.y;
            if (r <= 0 || (x1 == x2 && y1 == y2)) { // no arc: a line, as SVG draws it
                at = to;
                add(at, true);
                break;
            }
            const float hx = (x1 - x2) / 2, hy = (y1 - y2) / 2;
            const float lambda = (hx * hx + hy * hy) / (r * r);
            if (lambda > 1) r *= std::sqrt(lambda);
            const float num = r * r * r * r - r * r * hy * hy - r * r * hx * hx, den = r * r * hy * hy + r * r * hx * hx;
            const float coef = (large != sweep ? 1.0f : -1.0f) * std::sqrt(std::max(0.0f, den > 0 ? num / den : 0.0f));
            const float cxp = coef * hy, cyp = -coef * hx;
            const float cx = cxp + (x1 + x2) / 2, cy = cyp + (y1 + y2) / 2;
            const float a1 = std::atan2((hy - cyp) / r, (hx - cxp) / r);
            float da = std::atan2((-hy - cyp) / r, (-hx - cxp) / r) - a1;
            const float pi = 3.14159265f;
            if (!sweep && da > 0) da -= 2 * pi;
            if (sweep && da < 0) da += 2 * pi;
            const int steps = std::max(8, static_cast<int>(std::fabs(da) / (pi / 24)));
            for (int i = 1; i <= steps; ++i) {
                const float a = a1 + da * static_cast<float>(i) / static_cast<float>(steps);
                add(ImVec2(cx + r * std::cos(a), cy + r * std::sin(a)), i == steps);
            }
            at = to;
            break;
        }
        case 'Z':
            if (!paths.empty()) {
                paths.back().closed = true;
                auto &p = paths.back().points;
                if (p.size() > 1 && std::fabs(p.back().x - start.x) < 1e-3f && std::fabs(p.back().y - start.y) < 1e-3f) {
                    p.pop_back();
                    paths.back().corner.pop_back();
                }
            }
            at = start;
            command = 0;
            break;
        default: ++d; break;
        }
        last = command;
    }
    return paths;
}

struct Source {
    const char *name;
    const char *path;
};

const Source kSources[] = {
    {"home", "M3,11 L12,3 L21,11 M5.5,9.5 V20 H18.5 V9.5 M10,20 V14 H14 V20"},
    {"play", "M8,5 L19,12 L8,19 Z"},
    {"user", "M8,8 A4,4 0 1 0 16,8 A4,4 0 1 0 8,8 Z M4,21 C4,16.5 7.5,14.5 12,14.5 C16.5,14.5 20,16.5 20,21"},
    {"friends", "M5.5,7.5 A3.5,3.5 0 1 0 12.5,7.5 A3.5,3.5 0 1 0 5.5,7.5 Z M2.5,20 C2.5,16 5.5,14 9,14 C12.5,14 15.5,16 15.5,20 "
                "M15.5,4.3 A3.5,3.5 0 0 1 15.5,10.7 M17.5,14.3 C19.8,15 21.5,17 21.5,20"},
    {"userPlus", "M5.5,8 A3.5,3.5 0 1 0 12.5,8 A3.5,3.5 0 1 0 5.5,8 Z M2.5,20 C2.5,16 5.5,14.5 9,14.5 C12.5,14.5 15.5,16 15.5,20 M19,8 V14 M16,11 H22"},
    {"mic", "M12,3 A3,3 0 0 1 15,6 V11 A3,3 0 0 1 9,11 V6 A3,3 0 0 1 12,3 Z M5.5,11 A6.5,6.5 0 0 0 18.5,11 M12,17.5 V21 M8.5,21 H15.5"},
    {"micOff", "M12,3 A3,3 0 0 1 15,6 V11 A3,3 0 0 1 9,11 V6 A3,3 0 0 1 12,3 Z M5.5,11 A6.5,6.5 0 0 0 18.5,11 M12,17.5 V21 M8.5,21 H15.5 M4,3.5 L20,20.5"},
    {"camera", "M3.5,6.5 H14 A1.5,1.5 0 0 1 15.5,8 V16 A1.5,1.5 0 0 1 14,17.5 H3.5 A1.5,1.5 0 0 1 2,16 V8 A1.5,1.5 0 0 1 3.5,6.5 Z M15.5,10.5 L22,7 V17 L15.5,13.5"},
    {"cameraOff", "M3.5,6.5 H14 A1.5,1.5 0 0 1 15.5,8 V16 A1.5,1.5 0 0 1 14,17.5 H3.5 A1.5,1.5 0 0 1 2,16 V8 A1.5,1.5 0 0 1 3.5,6.5 Z M15.5,10.5 L22,7 V17 L15.5,13.5 "
                  "M3.5,3 L20.5,21"},
    {"volume", "M3,9.5 H7 L12,5 V19 L7,14.5 H3 Z M15.5,9 A4.5,4.5 0 0 1 15.5,15 M18,6 A8.5,8.5 0 0 1 18,18"},
    {"volumeOff", "M3,9.5 H7 L12,5 V19 L7,14.5 H3 Z M16,9.5 L21,14.5 M21,9.5 L16,14.5"},
    {"gamepad", "M7,7 H17 A5,5 0 0 1 22,12 V15 A3,3 0 0 1 16.6,16.8 L15.4,15 H8.6 L7.4,16.8 A3,3 0 0 1 2,15 V12 A5,5 0 0 1 7,7 Z M7.5,10 V13 M6,11.5 H9 "
                "M15.5,10.6 L15.5,10.7 M17.8,12.6 L17.8,12.7"},
    {"headset", "M4.5,14 V12 A7.5,7.5 0 0 1 19.5,12 V14 M4.5,13.5 H7 V19 H5.5 A1,1 0 0 1 4.5,18 Z M19.5,13.5 H17 V19 H18.5 A1,1 0 0 0 19.5,18 Z"},
    {"settings", "M10.66,2.49 L13.34,2.49 L13.86,5.05 L15.6,5.76 L17.78,4.33 L19.67,6.22 L18.24,8.4 L18.95,10.14 L21.51,10.66 L21.51,13.34 L18.95,13.86 "
                 "L18.24,15.6 L19.67,17.78 L17.78,19.67 L15.6,18.24 L13.86,18.95 L13.34,21.51 L10.66,21.51 L10.14,18.95 L8.4,18.24 L6.22,19.67 L4.33,17.78 "
                 "L5.76,15.6 L5.05,13.86 L2.49,13.34 L2.49,10.66 L5.05,10.14 L5.76,8.4 L4.33,6.22 L6.22,4.33 L8.4,5.76 L10.14,5.05 Z M8.8,12 A3.2,3.2 0 1 0 15.2,12 "
                 "A3.2,3.2 0 1 0 8.8,12 Z"},
    {"power", "M12,3 V12 M7,5.8 A8,8 0 1 0 17,5.8"},
    {"download", "M12,3.5 V15 M7,10.5 L12,15.5 L17,10.5 M4,20 H20"},
    {"toolbox", "M3.5,9 H20.5 V19.5 H3.5 Z M9,9 V5.5 H15 V9 M3.5,13.5 H20.5 M12,12 V15.5"},
    {"phone", "M7.5,3 H16.5 C17.4,3 18,3.6 18,4.5 V19.5 C18,20.4 17.4,21 16.5,21 H7.5 C6.6,21 6,20.4 6,19.5 V4.5 C6,3.6 6.6,3 7.5,3 Z M10.5,17.8 H13.5"},
    {"map", "M3,6 L9,3.5 L15,6.5 L21,4 V18 L15,20.5 L9,17.5 L3,20 Z M9,3.5 V17.5 M15,6.5 V20.5"},
    {"chart", "M4,4 V20 H20 M8.5,16 V12 M12.5,16 V7 M16.5,16 V10"},
    {"book", "M12,6 C10,4.5 7,4 3.5,4.5 V18.5 C7,18 10,18.5 12,20 C14,18.5 17,18 20.5,18.5 V4.5 C17,4 14,4.5 12,6 Z M12,6 V20"},
    {"link", "M13.5,4 H20 V10.5 M20,4 L11,13 M9,5.5 H4 V20 H18.5 V15"},
    {"refresh", "M20,12 A8,8 0 1 1 17.6,6.3 M18.5,2.8 V7 H14.3"},
    {"fullscreen", "M4,9 V4 H9 M15,4 H20 V9 M20,15 V20 H15 M9,20 H4 V15"},
    {"window", "M9,4 V9 H4 M20,9 H15 V4 M15,20 V15 H20 M4,15 H9 V20"},
    {"globe", "M3,12 A9,9 0 1 0 21,12 A9,9 0 1 0 3,12 Z M3,12 H21 M12,3 C8.5,6 8.5,18 12,21 M12,3 C15.5,6 15.5,18 12,21"},
    {"signal", "M2.5,9.5 A13.5,13.5 0 0 1 21.5,9.5 M5.8,13 A8.8,8.8 0 0 1 18.2,13 M9,16.5 A4.3,4.3 0 0 1 15,16.5 M12,20 L12,20.1"},
    {"signal0", "M12,20 L12,20.1"},
    {"signal1", "M9,16.5 A4.3,4.3 0 0 1 15,16.5 M12,20 L12,20.1"},
    {"signal2", "M5.8,13 A8.8,8.8 0 0 1 18.2,13 M9,16.5 A4.3,4.3 0 0 1 15,16.5 M12,20 L12,20.1"},
    {"ethernet", "M3,9 H21 V16.5 H16.5 V19.5 H7.5 V16.5 H3 Z M7,9 V12 M10.3,9 V12 M13.7,9 V12 M17,9 V12"},
    {"plug", "M9,3 V7.5 M15,3 V7.5 M6.5,7.5 H17.5 V11 A5.5,5.5 0 0 1 6.5,11 Z M12,16.5 V21"},
    {"signalOff", "M2.5,9.5 A13.5,13.5 0 0 1 21.5,9.5 M5.8,13 A8.8,8.8 0 0 1 18.2,13 M9,16.5 A4.3,4.3 0 0 1 15,16.5 M12,20 L12,20.1 M4,3.5 L20,21.5"},
    {"chevronRight", "M9,5 L16,12 L9,19"},
    {"chevronLeft", "M15,5 L8,12 L15,19"},
    {"chevronDown", "M5,9 L12,16 L19,9"},
    {"check", "M4.5,12.5 L10,18 L19.5,6.5"},
    {"close", "M5,5 L19,19 M19,5 L5,19"},
    {"plus", "M12,5 V19 M5,12 H19"},
    {"minus", "M5,12 H19"},
    {"menu", "M4,7 H20 M4,12 H20 M4,17 H20"},
    {"info", "M3,12 A9,9 0 1 0 21,12 A9,9 0 1 0 3,12 Z M12,11 V17 M12,7.4 L12,7.5"},
    {"warning", "M12,3.5 L22,20.5 H2 Z M12,10 V15 M12,17.7 L12,17.8"},
    {"error", "M3,12 A9,9 0 1 0 21,12 A9,9 0 1 0 3,12 Z M9,9 L15,15 M15,9 L9,15"},
    {"bell", "M6,17 V11 A6,6 0 0 1 18,11 V17 L20,19 H4 Z M10,21.5 H14"},
    {"flag", "M5,21.5 V3.5 M5,4.5 H19 L16,9 L19,13.5 H5"},
    {"folder", "M2.5,6.5 A1.5,1.5 0 0 1 4,5 H9 L11.5,7.5 H20 A1.5,1.5 0 0 1 21.5,9 V18 A1.5,1.5 0 0 1 20,19.5 H4 A1.5,1.5 0 0 1 2.5,18 Z"},
    {"moon", "M20,14.5 A8.5,8.5 0 1 1 9.5,4 A7,7 0 0 0 20,14.5 Z"},
    {"sun", "M7.5,12 A4.5,4.5 0 1 0 16.5,12 A4.5,4.5 0 1 0 7.5,12 Z M12,2.5 V4.5 M12,19.5 V21.5 M2.5,12 H4.5 M19.5,12 H21.5 M5.3,5.3 L6.7,6.7 M17.3,17.3 L18.7,18.7 "
            "M5.3,18.7 L6.7,17.3 M17.3,6.7 L18.7,5.3"},
    {"trash", "M4,6.5 H20 M9,6.5 V4 H15 V6.5 M6,6.5 L7,20.5 H17 L18,6.5 M10,10.5 V16.5 M14,10.5 V16.5"},
    {"exit", "M14,4 H19.5 V20 H14 M4,12 H15 M8,8 L4,12 L8,16"},
    {"star", "M12,2.5 L14.47,8.6 L21.04,9.06 L15.99,13.3 L17.58,19.69 L12,16.2 L6.42,19.69 L8.01,13.3 L2.96,9.06 L9.53,8.6 Z"},
    {"lock", "M6,10.5 H18 A1.5,1.5 0 0 1 19.5,12 V19.5 A1.5,1.5 0 0 1 18,21 H6 A1.5,1.5 0 0 1 4.5,19.5 V12 A1.5,1.5 0 0 1 6,10.5 Z M8,10.5 V7.5 A4,4 0 0 1 16,7.5 V10.5"},
    {"eye", "M2,12 C5,6.5 8.5,5 12,5 C15.5,5 19,6.5 22,12 C19,17.5 15.5,19 12,19 C8.5,19 5,17.5 2,12 Z M9,12 A3,3 0 1 0 15,12 A3,3 0 1 0 9,12 Z"},
    {"eyeOff", "M9.6,5.3 C10.4,5.1 11.2,5 12,5 C15.5,5 19,6.5 22,12 C21.1,13.6 20.2,14.9 19.2,15.9 M16.3,17.9 C14.9,18.7 13.5,19 12,19 C8.5,19 5,17.5 2,12 "
               "C3.3,9.6 4.8,8 6.3,6.9 M9.9,9.9 A3,3 0 0 0 14.1,14.1 M4,4 L20,20"},
    {"search", "M4,10.5 A6.5,6.5 0 1 0 17,10.5 A6.5,6.5 0 1 0 4,10.5 Z M15.5,15.5 L21,21"},
    {"filter", "M3.5,5 H20.5 L14,12.5 V19 L10,21 V12.5 Z"},
    {"shield", "M12,3 L20,6 V11.5 C20,16.5 16.5,19.8 12,21.5 C7.5,19.8 4,16.5 4,11.5 V6 Z"},
    {"clock", "M3,12 A9,9 0 1 0 21,12 A9,9 0 1 0 3,12 Z M12,7 V12 L15.5,14"},
    {"block", "M3,12 A9,9 0 1 0 21,12 A9,9 0 1 0 3,12 Z M5.6,5.6 L18.4,18.4"},
    {"keyboard", "M3.5,6 H20.5 A1.5,1.5 0 0 1 22,7.5 V16.5 A1.5,1.5 0 0 1 20.5,18 H3.5 A1.5,1.5 0 0 1 2,16.5 V7.5 A1.5,1.5 0 0 1 3.5,6 Z M6,10 H6.1 "
                 "M9.9,10 H10 M13.9,10 H14 M17.9,10 H18 M7.5,14 H16.5"},
    {"kart", "M3,15.5 L5,10.5 H12.5 L15.5,13.5 H19.5 A1.5,1.5 0 0 1 21,15 V16 M9.5,16.5 H14.5 M4.5,17 A2.5,2.5 0 1 0 9.5,17 A2.5,2.5 0 1 0 4.5,17 Z "
             "M14.5,17 A2.5,2.5 0 1 0 19.5,17 A2.5,2.5 0 1 0 14.5,17 Z M9,10.5 V7.5 H11.5"},
    {"trophy", "M7.5,4 H16.5 V10 A4.5,4.5 0 0 1 7.5,10 Z M7.5,5.5 H4.5 V7 A3,3 0 0 0 7.5,10 M16.5,5.5 H19.5 V7 A3,3 0 0 1 16.5,10 M12,14.5 V18 M8,20.5 H16 M9.5,18 H14.5"},
    {"backspace", "M8.5,5 H20 A1.5,1.5 0 0 1 21.5,6.5 V17.5 A1.5,1.5 0 0 1 20,19 H8.5 L2.5,12 Z M11,9.5 L16,14.5 M16,9.5 L11,14.5"},
    {"shift", "M12,3.5 L20.5,12.5 H16 V20 H8 V12.5 H3.5 Z"},
    {"stop", "M7,5.5 H17 A1.5,1.5 0 0 1 18.5,7 V17 A1.5,1.5 0 0 1 17,18.5 H7 A1.5,1.5 0 0 1 5.5,17 V7 A1.5,1.5 0 0 1 7,5.5 Z"},
    {"tray", "M4,13 V18.5 A1.5,1.5 0 0 0 5.5,20 H18.5 A1.5,1.5 0 0 0 20,18.5 V13 M12,3.5 V14 M8,10 L12,14 L16,10"},
    {"file", "M6.5,3 H14 L19,8 V19.5 A1.5,1.5 0 0 1 17.5,21 H6.5 A1.5,1.5 0 0 1 5,19.5 V4.5 A1.5,1.5 0 0 1 6.5,3 Z M14,3 V8 H19"},
    {"package", "M12,2.5 L20.5,7 V17 L12,21.5 L3.5,17 V7 Z M3.5,7 L12,11.5 L20.5,7 M12,11.5 V21.5 M7.7,4.8 L16.3,9.3"},
    {"program", "M4,4.5 H20 A1.5,1.5 0 0 1 21.5,6 V18 A1.5,1.5 0 0 1 20,19.5 H4 A1.5,1.5 0 0 1 2.5,18 V6 A1.5,1.5 0 0 1 4,4.5 Z M2.5,8.5 H21.5 "
                "M7,12 L10,14.25 L7,16.5 M12.5,16.5 H16.5"},
    {"drive", "M4,13 H20 A1.5,1.5 0 0 1 21.5,14.5 V18.5 A1.5,1.5 0 0 1 20,20 H4 A1.5,1.5 0 0 1 2.5,18.5 V14.5 A1.5,1.5 0 0 1 4,13 Z "
              "M2.8,13.8 L5.6,5.1 A1.5,1.5 0 0 1 7,4 H17 A1.5,1.5 0 0 1 18.4,5.1 L21.2,13.8 M17.5,16.5 L17.5,16.6 M6,16.5 H11"},
    {"server", "M4.5,3.5 H19.5 A1.5,1.5 0 0 1 21,5 V9.5 A1.5,1.5 0 0 1 19.5,11 H4.5 A1.5,1.5 0 0 1 3,9.5 V5 A1.5,1.5 0 0 1 4.5,3.5 Z "
               "M4.5,13 H19.5 A1.5,1.5 0 0 1 21,14.5 V19 A1.5,1.5 0 0 1 19.5,20.5 H4.5 A1.5,1.5 0 0 1 3,19 V14.5 A1.5,1.5 0 0 1 4.5,13 Z "
               "M7,7.25 L7,7.35 M7,16.75 L7,16.85 M11,7.25 H17 M11,16.75 H17"},
    {"card", "M7,3 H14.5 L18.5,7 V19.5 A1.5,1.5 0 0 1 17,21 H7 A1.5,1.5 0 0 1 5.5,19.5 V4.5 A1.5,1.5 0 0 1 7,3 Z M9,6.5 V10 M12,6.5 V10 M15,8 V10"},
    {"arrowUp", "M12,20 V4.5 M5.5,11 L12,4.5 L18.5,11"},
    {"monitor", "M4,4.5 H20 A1.5,1.5 0 0 1 21.5,6 V15 A1.5,1.5 0 0 1 20,16.5 H4 A1.5,1.5 0 0 1 2.5,15 V6 A1.5,1.5 0 0 1 4,4.5 Z M12,16.5 V20 M8,20 H16"},
    {"computer", "M5.5,5 H18.5 A1.5,1.5 0 0 1 20,6.5 V15.5 H4 V6.5 A1.5,1.5 0 0 1 5.5,5 Z M2,19 H22 M4,15.5 L2,19 M20,15.5 L22,19"},
    {"library", "M4.5,4 H8 V20 H4.5 Z M8,6.5 H11.5 V20 H8 Z M13.6,7.2 L16.9,6.2 L20.6,19 L17.3,20 Z"},
    {"copy", "M9,8.5 H19.5 V20.5 H9 Z M5.5,15.5 H4.5 V3.5 H15 V5"},
    // solid ones: the first figure is the shape, the others are its holes
    {"fill.gamepad", "M7,5.5 H17 C20,5.5 21.6,8 22.1,11.5 L22.9,16.8 C23.2,19.4 20.4,20.6 18.9,18.7 L16.7,16 H7.3 L5.1,18.7 C3.6,20.6 0.8,19.4 1.1,16.8 "
                     "L1.9,11.5 C2.4,8 4,5.5 7,5.5 Z M6.6,8.4 H8.4 V9.8 H9.8 V11.6 H8.4 V13 H6.6 V11.6 H5.2 V9.8 H6.6 Z M15.6,9.2 A0.95,0.95 0 1 0 17.5,9.2 "
                     "A0.95,0.95 0 1 0 15.6,9.2 Z M17.5,10.7 A0.95,0.95 0 1 0 19.4,10.7 A0.95,0.95 0 1 0 17.5,10.7 Z M13.7,10.7 A0.95,0.95 0 1 0 15.6,10.7 "
                     "A0.95,0.95 0 1 0 13.7,10.7 Z M15.6,12.2 A0.95,0.95 0 1 0 17.5,12.2 A0.95,0.95 0 1 0 15.6,12.2 Z"},
    {"fill.handheld", "M4.5,5.5 H19.5 A4,4 0 0 1 23.5,9.5 V14.5 A4,4 0 0 1 19.5,18.5 H4.5 A4,4 0 0 1 0.5,14.5 V9.5 A4,4 0 0 1 4.5,5.5 Z M6.8,7.7 H17.2 V16.3 H6.8 Z "
                      "M2.4,10 A1.25,1.25 0 1 0 4.9,10 A1.25,1.25 0 1 0 2.4,10 Z M19.1,14 A1.25,1.25 0 1 0 21.6,14 A1.25,1.25 0 1 0 19.1,14 Z"},
    {"fill.play", "M8,4.5 L20,12 L8,19.5 Z"},
    {"fill.star", "M12,2.5 L14.47,8.6 L21.04,9.06 L15.99,13.3 L17.58,19.69 L12,16.2 L6.42,19.69 L8.01,13.3 L2.96,9.06 L9.53,8.6 Z"},
    {"fill.user", "M8,8 A4,4 0 1 0 16,8 A4,4 0 1 0 8,8 Z M4,21 C4,16.5 7.5,14.5 12,14.5 C16.5,14.5 20,16.5 20,21 Z"},
    // the GitHub and Discord marks, from Simple Icons 13.21.0 (github.com/simple-icons/simple-icons, CC0-1.0)
    {"brand.github", "M12 .297c-6.63 0-12 5.373-12 12 0 5.303 3.438 9.8 8.205 11.385.6.113.82-.258.82-.577 0-.285-.01-1.04-.015-2.04-3.338.724-4.042-1.61"
                     "-4.042-1.61C4.422 18.07 3.633 17.7 3.633 17.7c-1.087-.744.084-.729.084-.729 1.205.084 1.838 1.236 1.838 1.236 "
                     "1.07 1.835 2.809 1.305 3.495.998.108-.776.417-1.305.76-1.605-2.665-.3-5.466-1.332-5.466-5.93 0-1.31.465-2.38 "
                     "1.235-3.22-.135-.303-.54-1.523.105-3.176 0 0 1.005-.322 3.3 1.23.96-.267 1.98-.399 3-.405 1.02.006 2.04.138 3 "
                     ".405 2.28-1.552 3.285-1.23 3.285-1.23.645 1.653.24 2.873.12 3.176.765.84 1.23 1.91 1.23 3.22 0 4.61-2.805 "
                     "5.625-5.475 5.92.42.36.81 1.096.81 2.22 0 1.606-.015 2.896-.015 3.286 0 .315.21.69.825.57C20.565 22.092 24 "
                     "17.592 24 12.297c0-6.627-5.373-12-12-12Z"},
    {"brand.discord", "M20.317 4.3698a19.7913 19.7913 0 00-4.8851-1.5152.0741.0741 0 00-.0785.0371c-.211.3753-.4447.8648-.6083 1.2495-1.8447-.2762-3.68-.2762"
                      "-5.4868 0-.1636-.3933-.4058-.8742-.6177-1.2495a.077.077 0 00-.0785-.037 19.7363 19.7363 0 00-4.8852 1.515.0699"
                      ".0699 0 00-.0321.0277C.5334 9.0458-.319 13.5799.0992 18.0578a.0824.0824 0 00.0312.0561c2.0528 1.5076 4.0413 "
                      "2.4228 5.9929 3.0294a.0777.0777 0 00.0842-.0276c.4616-.6304.8731-1.2952 1.226-1.9942a.076.076 0 00-.0416-.1057"
                      "c-.6528-.2476-1.2743-.5495-1.8722-.8923a.077.077 0 01-.0076-.1277c.1258-.0943.2517-.1923.3718-.2914a.0743.0743 "
                      "0 01.0776-.0105c3.9278 1.7933 8.18 1.7933 12.0614 0a.0739.0739 0 01.0785.0095c.1202.099.246.1981.3728.2924a.077"
                      ".077 0 01-.0066.1276 12.2986 12.2986 0 01-1.873.8914.0766.0766 0 00-.0407.1067c.3604.698.7719 1.3628 1.225 "
                      "1.9932a.076.076 0 00.0842.0286c1.961-.6067 3.9495-1.5219 6.0023-3.0294a.077.077 0 00.0313-.0552c.5004-5.177-"
                      ".8382-9.6739-3.5485-13.6604a.061.061 0 00-.0312-.0286zM8.02 15.3312c-1.1825 0-2.1569-1.0857-2.1569-2.419 0-1.3332"
                      ".9555-2.4189 2.157-2.4189 1.2108 0 2.1757 1.0952 2.1568 2.419 0 1.3332-.9555 2.4189-2.1569 2.4189zm7.9748 0c"
                      "-1.1825 0-2.1569-1.0857-2.1569-2.419 0-1.3332.9554-2.4189 2.1569-2.4189 1.2108 0 2.1757 1.0952 2.1568 2.419 0 "
                      "1.3332-.946 2.4189-2.1568 2.4189Z"},};

// A figure of a solid icon, cut into triangles once (ImGui's own concave fill gives up on some, as GitHub's mark).
struct Solid {
    std::vector<ImVec2> points;
    std::vector<int> triangles; // three indices each
    ImVec2 lo, hi;              // its box
};

float Cross(ImVec2 a, ImVec2 b, ImVec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

// Ear clipping of a simple polygon (either winding): points on top of each other or in a line are left out first.
Solid Triangulate(const SubPath &figure) {
    Solid s;
    for (const ImVec2 &q : figure.points)
        if (s.points.empty() || std::fabs(q.x - s.points.back().x) + std::fabs(q.y - s.points.back().y) > 1e-3f) s.points.push_back(q);
    if (s.points.size() > 1 && std::fabs(s.points.front().x - s.points.back().x) + std::fabs(s.points.front().y - s.points.back().y) <= 1e-3f)
        s.points.pop_back();
    if (s.points.size() < 3) return s;
    s.lo = s.hi = s.points[0];
    for (const ImVec2 &q : s.points) s.lo = ImVec2(std::min(s.lo.x, q.x), std::min(s.lo.y, q.y)), s.hi = ImVec2(std::max(s.hi.x, q.x), std::max(s.hi.y, q.y));
    float area = 0;
    for (size_t i = 0, j = s.points.size() - 1; i < s.points.size(); j = i++) area += s.points[j].x * s.points[i].y - s.points[i].x * s.points[j].y;
    std::vector<int> left(s.points.size());
    for (size_t i = 0; i < left.size(); ++i) left[i] = static_cast<int>(area > 0 ? i : left.size() - 1 - i); // turning one way: convex is a positive cross
    const auto &p = s.points;
    auto inside = [&](int a, int b, int c, int v) {
        const ImVec2 &q = p[static_cast<size_t>(v)];
        return Cross(p[static_cast<size_t>(a)], p[static_cast<size_t>(b)], q) >= 0 && Cross(p[static_cast<size_t>(b)], p[static_cast<size_t>(c)], q) >= 0 &&
               Cross(p[static_cast<size_t>(c)], p[static_cast<size_t>(a)], q) >= 0;
    };
    while (left.size() > 3) {
        bool cut = false;
        const size_t n = left.size();
        for (size_t i = 0; i < n && !cut; ++i) {
            const int a = left[(i + n - 1) % n], b = left[i], c = left[(i + 1) % n];
            const float turn = Cross(p[static_cast<size_t>(a)], p[static_cast<size_t>(b)], p[static_cast<size_t>(c)]);
            if (std::fabs(turn) < 1e-7f) { // in a line: not a corner at all
                left.erase(left.begin() + static_cast<std::ptrdiff_t>(i));
                cut = true;
                break;
            }
            if (turn < 0) continue;
            bool ear = true;
            for (const int v : left)
                if (v != a && v != b && v != c && inside(a, b, c, v)) {
                    ear = false;
                    break;
                }
            if (!ear) continue;
            s.triangles.insert(s.triangles.end(), {a, b, c});
            left.erase(left.begin() + static_cast<std::ptrdiff_t>(i));
            cut = true;
        }
        if (!cut) break; // not a simple polygon: what is left stays empty
    }
    if (left.size() == 3) s.triangles.insert(s.triangles.end(), {left[0], left[1], left[2]});
    return s;
}

struct Icon {
    const char *name;
    std::vector<SubPath> parsed;
    std::vector<Solid> solids; // the "fill." and "brand." ones
};

// Flattened once, on first use (a function-local static: safe from two threads), never changed afterwards.
const std::vector<Icon> &Icons() {
    static const std::vector<Icon> icons = [] {
        std::vector<Icon> all;
        all.reserve(sizeof kSources / sizeof kSources[0]);
        for (const Source &s : kSources) {
            Icon icon{s.name, ParsePath(s.path), {}};
            if (!strncmp(s.name, "fill.", 5) || !strncmp(s.name, "brand.", 6))
                for (const SubPath &figure : icon.parsed) icon.solids.push_back(Triangulate(figure));
            all.push_back(std::move(icon));
        }
        return all;
    }();
    return icons;
}

const Icon *FindIcon(const char *name) {
    if (!name) return nullptr;
    for (const Icon &i : Icons())
        if (!strcmp(name, i.name)) return &i;
    return nullptr;
}

} // namespace

std::vector<IconFigure> ParseIconPath(const char *d) { return ParsePath(d ? d : ""); }

bool HasIcon(const char *name) { return FindIcon(name) != nullptr; }
int IconCount() { return static_cast<int>(Icons().size()); }
const char *IconName(int index) { return index >= 0 && index < IconCount() ? Icons()[static_cast<size_t>(index)].name : ""; }

void DrawIcon(ImDrawList *dl, const char *name, ImVec2 origin, float size, ImU32 color, float thickness) {
    const Icon *icon = FindIcon(name);
    if (!icon) icon = FindIcon("info");
    if (!icon || !dl) return;
    const float k = size / 24.0f, w = thickness * k;
    for (const SubPath &p : icon->parsed) {
        if (p.points.empty()) continue;
        for (const ImVec2 &q : p.points) dl->PathLineTo(ImVec2(origin.x + q.x * k, origin.y + q.y * k));
        dl->PathStroke(color, p.closed ? ImDrawFlags_Closed : ImDrawFlags_None, w);
        for (size_t i = 0; i < p.points.size(); ++i) {
            const bool end = !p.closed && (i == 0 || i + 1 == p.points.size());
            if (end || p.corner[i]) dl->AddCircleFilled(ImVec2(origin.x + p.points[i].x * k, origin.y + p.points[i].y * k), w / 2, color, 12);
        }
    }
}

void FillIcon(ImDrawList *dl, const char *name, ImVec2 origin, float size, ImU32 color, ImU32 hole) {
    const Icon *icon = FindIcon(name);
    if (!icon || !dl) return;
    const float k = size / 24.0f;
    bool first = true;
    ImVec2 lo(0, 0), hi(0, 0); // the first figure's box: a later figure inside it is a hole, one beside it is solid too
    std::vector<ImVec2> points;
    for (const Solid &s : icon->solids) {
        if (s.triangles.empty()) continue;
        if (first) lo = s.lo, hi = s.hi;
        const bool inside = !first && s.lo.x >= lo.x && s.lo.y >= lo.y && s.hi.x <= hi.x && s.hi.y <= hi.y;
        first = false;
        const ImU32 c = inside ? hole : color;
        if (!(c & IM_COL32_A_MASK)) continue;
        points.clear();
        for (const ImVec2 &q : s.points) points.emplace_back(origin.x + q.x * k, origin.y + q.y * k);
        const ImDrawListFlags flags = dl->Flags;
        dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        for (size_t t = 0; t + 2 < s.triangles.size(); t += 3)
            dl->AddTriangleFilled(points[static_cast<size_t>(s.triangles[t])], points[static_cast<size_t>(s.triangles[t + 1])],
                                  points[static_cast<size_t>(s.triangles[t + 2])], c);
        dl->Flags = flags;
        dl->AddPolyline(points.data(), static_cast<int>(points.size()), c, ImDrawFlags_Closed, 1.0f); // the edge, smooth
    }
}

} // namespace kit
