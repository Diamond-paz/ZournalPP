#include "PenTablet.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <deque>
#include <map>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace zournal {

namespace {

/**
 * Measured with the same handwriting on an Inspiroy Dial Q620M (8192 levels) and an Inspiroy Frego (16384 levels): the
 * pressure of the older pen, and the pressure that the newer pen reports equally often. While writing, the older pen covers
 * 0.08 to 0.53 and rises slowly, the newer one 0.15 to 0.44. Above that range the line still gets wider.
 */
constexpr std::array<std::pair<double, double>, 9> EVEN_PRESSURE = {{{0.00, 0.06},
                                                                     {0.045, 0.15},
                                                                     {0.08, 0.22},
                                                                     {0.16, 0.30},
                                                                     {0.29, 0.35},
                                                                     {0.44, 0.40},
                                                                     {0.53, 0.435},
                                                                     {0.56, 0.45},
                                                                     {1.00, 0.90}}};

double evenPressure(double pressure) {
    auto next = std::find_if(EVEN_PRESSURE.begin() + 1, EVEN_PRESSURE.end() - 1,
                             [pressure](const auto& point) { return pressure < point.first; });
    auto prev = next - 1;
    return prev->second + (next->second - prev->second) * (pressure - prev->first) / (next->first - prev->first);
}

/// The four digits after e.g. "VID_". Bluetooth devices have "VID&02256C" instead: two more digits for the kind of number
std::string findNumber(const std::string& path, const std::string& name) {
    if (auto pos = path.find(name + "_"); pos != std::string::npos) {
        return path.substr(pos + name.size() + 1, 4);
    }
    if (auto pos = path.find(name + "&"); pos != std::string::npos) {
        const auto start = pos + name.size() + 1;
        const auto digits = path.substr(start, path.find_first_not_of("0123456789ABCDEF", start) - start);
        return digits.size() > 4 ? digits.substr(digits.size() - 4) : digits;
    }
    return "";
}

}  // namespace

namespace {

/// @param curve 2 to MAX_POINTS points
double evaluateCurve(std::span<const PressurePoint> curve, double pressure) {
    constexpr size_t MAX_POINTS = 5;
    const size_t N = std::min(curve.size(), MAX_POINTS);
    const double x = std::clamp(pressure, 0.0, 1.0) * 100;

    // Cubic between the points, with slopes that keep it between their values (Fritsch and Carlson)
    std::array<double, MAX_POINTS - 1> width{};
    std::array<double, MAX_POINTS - 1> slope{};
    for (size_t i = 0; i + 1 < N; ++i) {
        width[i] = std::max(1, curve[i + 1].pen - curve[i].pen);
        slope[i] = (curve[i + 1].line - curve[i].line) / width[i];
    }
    std::array<double, MAX_POINTS> tangent{};
    tangent[0] = slope[0];
    tangent[N - 1] = slope[N - 2];
    for (size_t i = 1; i + 1 < N; ++i) {
        if (slope[i - 1] * slope[i] > 0) {
            const double a = 2 * width[i] + width[i - 1];
            const double b = width[i] + 2 * width[i - 1];
            tangent[i] = (a + b) / (a / slope[i - 1] + b / slope[i]);
        }
    }

    size_t i = 0;
    while (i + 2 < N && x >= curve[i + 1].pen) {
        ++i;
    }
    const double t = std::clamp((x - curve[i].pen) / width[i], 0.0, 1.0);
    const double u = 1 - t;
    return ((1 + 2 * t) * u * u * curve[i].line + t * u * u * width[i] * tangent[i] +
            t * t * (3 - 2 * t) * curve[i + 1].line - t * t * u * width[i] * tangent[i + 1]) /
           100;
}

}  // namespace

double evaluatePressureCurve(const PressureCurve& curve, double pressure) { return evaluateCurve(curve, pressure); }

PressureCurve simplifyPressureCurve(std::span<const PressurePoint> points) {
    if (points.size() < std::tuple_size_v<PressureCurve>) {
        return STRAIGHT_PRESSURE_CURVE;
    }
    // Keep the ends, and of the points in between the one that changes the curve least
    PressureCurve best = STRAIGHT_PRESSURE_CURVE;
    double bestError = -1;
    for (size_t middle = 1; middle + 1 < points.size(); ++middle) {
        const PressureCurve curve = cleanPressureCurve({points.front(), points[middle], points.back()});
        double error = 0;
        for (int pen = 0; pen <= 100; pen += 5) {
            error = std::max(error, std::abs(evaluateCurve(curve, pen / 100.0) - evaluateCurve(points, pen / 100.0)));
        }
        // Of two that are equally good, the one in the middle
        if (bestError < 0 || error < bestError - 1e-6 ||
            (error < bestError + 1e-6 && std::abs(curve[1].pen - 50) < std::abs(best[1].pen - 50))) {
            best = curve;
            bestError = error;
        }
    }
    return best;
}

PressureCurve cleanPressureCurve(PressureCurve curve) {
    constexpr int LAST = static_cast<int>(std::tuple_size_v<PressureCurve>) - 1;
    for (int i = 0; i <= LAST; ++i) {
        auto& point = curve[static_cast<size_t>(i)];
        const int min = i == 0 ? 0 : curve[static_cast<size_t>(i - 1)].pen + MIN_PRESSURE_CURVE_STEP;
        const int max = i == 0 ? 0 : 100 - (LAST - i) * MIN_PRESSURE_CURVE_STEP;
        point.pen = i == LAST ? 100 : std::clamp(point.pen, min, max);
        point.line = std::clamp(point.line, 0, MAX_PRESSURE_CURVE_WIDTH);
    }
    return curve;
}

double PenPressure::apply(double pressure) const {
    if (pressure < 0) {
        return pressure;  // There is none
    }
    if (mode == Mode::CURVE) {
        return evaluatePressureCurve(curve, pressure);
    }
    if (mode == Mode::BEZIER) {
        return bezier.evaluate(pressure);
    }
    if ((evenness == 0 && thickness == 100) || pressure <= 0) {
        return pressure;
    }
    return (pressure + (evenPressure(pressure) - pressure) * evenness / 100.0) * thickness / 100.0;
}

PenTablet identifyPenTablet(const std::string& devicePath, long maxPressure) {
    std::string path = devicePath;
    std::transform(path.begin(), path.end(), path.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    // The Huion driver passes the pens on through devices of its own: one for each number of pressure levels
    const std::string vendor = findNumber(path, "VID");
    const bool huion = vendor == "256C" || path.find("HID#TABLETHID") != std::string::npos;
    const std::string levels = maxPressure > 0 ? std::to_string(maxPressure + 1) : "unknown";

    PenTablet tablet;
    if (huion) {
        tablet.id = "huion-" + levels;
        tablet.label = "Huion pen, " + levels + " pressure levels";
        if (maxPressure == 8191) {
            tablet.label += " (such as Inspiroy Dial Q620M)";
            tablet.defaultPressure.evenness = 100;
        } else if (maxPressure == 16383) {
            tablet.label += " (such as Inspiroy Frego)";
        }
    } else {
        const std::string product = findNumber(path, "PID");
        const std::string number = vendor.empty() ? "" : vendor + (product.empty() ? "" : ":" + product);
        tablet.id = "pen-" + (vendor.empty() ? "" : vendor + "-" + product + "-") + levels;
        tablet.label = "Pen " + (number.empty() ? "" : number + " ") + "with " + levels + " pressure levels";
    }
    return tablet;
}

namespace win32 {

#ifdef _WIN32

namespace {

struct PenMessage {
    guint32 time = 0;
    const PenTablet* tablet = nullptr;
};

std::deque<PenTablet> tablets;  // Never shrinks, so that pointers to its elements stay valid
std::map<void*, const PenTablet*> tabletOfDevice;
std::array<PenMessage, 64> messages;  // Events can be handled later than the messages they are made of
size_t lastMessage = 0;

std::string getDevicePath(HANDLE device) {
    UINT length = 0;
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, nullptr, &length) != 0 || length == 0) {
        return "";
    }
    std::vector<wchar_t> name(length + 1, L'\0');
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, name.data(), &length) == static_cast<UINT>(-1)) {
        return "";
    }
    std::string path;
    for (const wchar_t* c = name.data(); *c; ++c) {
        path += *c < 128 ? static_cast<char>(*c) : '?';
    }
    return path;
}

long getMaxPressure(HANDLE device) {
    constexpr USHORT USAGE_PAGE_DIGITIZER = 0x0D;
    constexpr USHORT USAGE_TIP_PRESSURE = 0x30;
    UINT32 count = 0;
    if (!GetPointerDeviceProperties(device, &count, nullptr) || count == 0) {
        return 0;
    }
    std::vector<POINTER_DEVICE_PROPERTY> properties(count);
    if (!GetPointerDeviceProperties(device, &count, properties.data())) {
        return 0;
    }
    for (const auto& p: properties) {
        if (p.usagePageId == USAGE_PAGE_DIGITIZER && p.usageId == USAGE_TIP_PRESSURE) {
            return p.logicalMax;
        }
    }
    return 0;
}

const PenTablet* findTablet(void* device) {
    if (auto it = tabletOfDevice.find(device); it != tabletOfDevice.end()) {
        return it->second;
    }
    const std::string path = getDevicePath(device);
    const PenTablet* result = nullptr;
    if (!path.empty()) {
        PenTablet tablet = identifyPenTablet(path, getMaxPressure(device));
        auto it = std::find_if(tablets.begin(), tablets.end(), [&](const auto& t) { return t.id == tablet.id; });
        result = it != tablets.end() ? &*it : &tablets.emplace_back(std::move(tablet));
    }
    tabletOfDevice.emplace(device, result);
    return result;
}

}  // namespace

void recordPenTablet(void* sourceDevice, guint32 time) {
    lastMessage = (lastMessage + 1) % messages.size();
    messages[lastMessage] = {time, sourceDevice ? findTablet(sourceDevice) : nullptr};
}

void forgetPenDevices() { tabletOfDevice.clear(); }

const PenTablet* getPenTabletAt(guint32 time) {
    for (size_t i = 0; i < messages.size(); ++i) {
        const auto& message = messages[(lastMessage + messages.size() - i) % messages.size()];
        if (message.time == time) {
            return message.tablet;
        }
    }
    return messages[lastMessage].tablet;
}

const PenTablet* getLastPenTablet() { return messages[lastMessage].tablet; }

#else

void recordPenTablet(void*, guint32) {}
void forgetPenDevices() {}
const PenTablet* getPenTabletAt(guint32) { return nullptr; }
const PenTablet* getLastPenTablet() { return nullptr; }

#endif

}  // namespace win32

}  // namespace zournal
