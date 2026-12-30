#include "DoubleArrayAttribute.h"

#include <array>    // for array
#include <string>   // for allocator, string
#include <utility>  // for move

#include "control/xml/Attribute.h"  // for XMLAttribute
#include "util/OutputStream.h"      // for OutputStream
#include "util/Util.h"              // for writeNumber, NUMBER_BUFFER_SIZE

DoubleArrayAttribute::DoubleArrayAttribute(const char* name, std::vector<double>&& values):
        XMLAttribute(name), values(std::move(values)) {}

DoubleArrayAttribute::~DoubleArrayAttribute() = default;

void DoubleArrayAttribute::writeOut(OutputStream* out) {
    std::array<char, Util::NUMBER_BUFFER_SIZE + 1> text;
    text[0] = ' ';
    char* const number = text.data() + 1;
    const char* start = number;  // There is no space in front of the first one
    for (double value: this->values) {
        const char* end = Util::writeNumber(number, value);
        out->write(start, static_cast<size_t>(end - start));
        start = text.data();
    }
}
