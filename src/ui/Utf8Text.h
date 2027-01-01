#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace leeos::ui_text
{

inline juce::String fromUtf8(const char* text)
{
    return juce::String::fromUTF8(text);
}

inline juce::String fromUtf8(const std::string& text)
{
    return juce::String::fromUTF8(text.c_str());
}

struct CodePoint
{
    juce::juce_wchar value = 0;
    std::size_t byteOffset = 0;
    std::size_t byteLength = 0;
};

inline std::vector<CodePoint> codePoints(const std::string& text)
{
    std::vector<CodePoint> result;
    auto cursor = juce::CharPointer_UTF8(text.c_str());
    while (!cursor.isEmpty())
    {
        const char* const start = cursor.getAddress();
        const auto value = cursor.getAndAdvance();
        const auto byteOffset = static_cast<std::size_t>(start - text.c_str());
        const auto byteLength = static_cast<std::size_t>(cursor.getAddress() - start);
        result.push_back({value, byteOffset, byteLength});
    }
    return result;
}

inline bool isCodePointHighlighted(const std::vector<uint16_t>& matchBytePositions,
                                  std::size_t byteOffset,
                                  std::size_t byteLength) noexcept
{
    const auto first = std::lower_bound(matchBytePositions.begin(), matchBytePositions.end(), byteOffset);
    return first != matchBytePositions.end()
        && static_cast<std::size_t>(*first) < byteOffset + byteLength;
}

} // namespace leeos::ui_text
