#include "Tool.h"

#include <algorithm>
#include <optional>
#include <utility>

Tool::Tool(std::string name, ToolType type, Color color, std::optional<std::array<double, toolSizes>> thickness):
        name{std::move(name)},
        type{type},
        sizeType{type},
        thickness{std::move(thickness)},
        capabilities{xoj::tool::typeToCapabilities(type)} {
    setColor(color);
}

Tool::Tool(const Tool& t):
        name{t.name},
        type{t.type},
        sizeType{t.sizeType},
        thickness{t.thickness},
        capabilities{t.capabilities} {
    setColor(t.getColor());
}

Tool::~Tool() {}

auto Tool::getName() const -> std::string { return this->name; }

auto Tool::getToolType() const -> ToolType { return this->type; }

void Tool::setCapability(ToolCapabilities capability, bool enabled) {
    if (enabled) {
        this->capabilities = static_cast<ToolCapabilities>(this->capabilities | capability);
    } else {
        this->capabilities = static_cast<ToolCapabilities>(this->capabilities & ~capability);
    }
}

auto Tool::hasCapability(ToolCapabilities cap) const -> bool { return (this->capabilities & cap) != 0; }

auto Tool::getThickness(ToolSize size) const -> double { return this->thickness.value()[size - TOOL_SIZE_VERY_FINE]; }

auto Tool::getSizes(ToolType type) -> std::span<const ToolSize> {
    static constexpr std::array ALL = {TOOL_SIZE_VERY_FINE, TOOL_SIZE_FINE, TOOL_SIZE_MEDIUM, TOOL_SIZE_THICK,
                                       TOOL_SIZE_VERY_THICK};
    static constexpr std::array HIGHLIGHTER = {TOOL_SIZE_FINE, TOOL_SIZE_MEDIUM, TOOL_SIZE_THICK};
    return type == TOOL_HIGHLIGHTER ? std::span<const ToolSize>(HIGHLIGHTER) : std::span<const ToolSize>(ALL);
}

auto Tool::getSizes() const -> std::span<const ToolSize> { return getSizes(this->sizeType); }

auto Tool::getSizeType() const -> ToolType { return this->sizeType; }

void Tool::setSizeType(ToolType type) { this->sizeType = type; }

void Tool::setSize(ToolSize size) {
    if (size != TOOL_SIZE_NONE) {
        size = std::clamp(size, getSizes().front(), getSizes().back());
    }
    ToolBase::setSize(size);
}

auto Tool::isDrawingTool() const -> bool {
    return this->type == TOOL_PEN || this->type == TOOL_HIGHLIGHTER || this->type == TOOL_ERASER;
}
