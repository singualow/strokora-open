#pragma once

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <string_view>
#include <vector>

namespace Strokora::Ui {

struct StartupDetailRow {
    std::string_view text;
    float width = 0;
    float top = 0;
};

struct StartupDetailLayout {
    std::vector<StartupDetailRow> rows;
    float height = 0;
};

inline StartupDetailLayout layoutStartupDetail(
    ImFont& font, float size, float wrapWidth, float gap, std::string_view detail) {
    StartupDetailLayout result;
    wrapWidth = (std::max)(1.0f, wrapWidth);
    while (!detail.empty()) {
        const auto newline = detail.find('\n');
        const auto paragraph = detail.substr(0, newline);
        const char* begin = paragraph.data();
        const char* end = begin + paragraph.size();
        while (begin < end) {
            const char* next = font.CalcWordWrapPosition(size, begin, end, wrapWidth);
            if (next <= begin) {
                next = begin + 1;
                while (next < end && (static_cast<unsigned char>(*next) & 0xc0) == 0x80)
                    ++next;
            }
            const char* visibleEnd = next;
            while (visibleEnd > begin && (visibleEnd[-1] == ' ' || visibleEnd[-1] == '\r'))
                --visibleEnd;
            if (visibleEnd > begin) {
                const ImVec2 extent = font.CalcTextSizeA(size, FLT_MAX, 0, begin, visibleEnd);
                if (!result.rows.empty())
                    result.height += gap;
                result.rows.push_back({{begin, static_cast<std::size_t>(visibleEnd - begin)},
                    extent.x, result.height});
                result.height += extent.y;
            }
            begin = next;
            while (begin < end && (*begin == ' ' || *begin == '\r'))
                ++begin;
        }
        if (newline == std::string_view::npos)
            break;
        detail.remove_prefix(newline + 1);
    }
    return result;
}

}
