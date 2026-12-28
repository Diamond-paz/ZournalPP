#include "PenTablet.h"

#include <algorithm>
#include <array>
#include <cctype>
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

double PenPressure::apply(double pressure) const {
    if (*this == PenPressure{} || pressure <= 0) {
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
