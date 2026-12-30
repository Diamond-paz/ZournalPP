#include "DoubleAttribute.h"

#include <array>   // for array
#include <string>  // for allocator, string

#include "control/xml/Attribute.h"  // for XMLAttribute
#include "util/OutputStream.h"      // for OutputStream
#include "util/Util.h"              // for writeNumber, NUMBER_BUFFER_SIZE

DoubleAttribute::DoubleAttribute(const char* name, double value): XMLAttribute(name) { this->value = value; }

DoubleAttribute::~DoubleAttribute() = default;

void DoubleAttribute::writeOut(OutputStream* out) {
    std::array<char, Util::NUMBER_BUFFER_SIZE> text;
    const char* end = Util::writeNumber(text.data(), value);
    out->write(text.data(), static_cast<size_t>(end - text.data()));
}
