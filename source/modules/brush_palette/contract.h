#pragma once

#include "runtime/game/contract/objects.h"
#include "runtime/contract/settings.h"
#include <array>
#include <cstdint>

namespace Strokora::Game::BrushPalette {

enum class Kind : int { Ordinary, Nib, Pencil, Liner, Marker, Ink, Flat, Spray, Push, Count };
inline constexpr int ConCount = static_cast<int>(Kind::Count);
inline constexpr int ConGradient = ConCount, ConRegionGradient = ConCount+1, ConSelection = ConCount+2;
inline constexpr int ConLasso = ConSelection+1, ConStripCount = ConLasso+1;
inline constexpr int ConFields = 7;
inline constexpr int ConTintColumn = 6;
inline constexpr Core::SettingKey<int> ConLastBrush{{256}};
using Profile = std::array<int, ConFields>;

struct Option {
    const char* key = nullptr;
    const char* label = nullptr;
    int initial = 0;
    int minimum = 0;
    int maximum = 100;
};

struct Preset {
    const char* key;
    const char* title;
    int width, pressure, smoothing;
    std::array<Option, 4> options;

    constexpr Option field(int column) const noexcept {
        if (column == 0) return {"size", "大小", width, width == 0 ? 0 : 1, 99};
        if (column == 1) return {"pressure", "压感响应", pressure};
        if (column == 2) return {"smoothing", "平滑强度", smoothing, smoothing < 0 ? -1 : 0};
        return options[column - 3];
    }
    constexpr Profile defaults() const noexcept {
        Profile result{};
        for (int i = 0; i < ConFields; ++i) result[i] = field(i).initial;
        return result;
    }
};

inline constexpr std::array<Preset, ConCount> ConPresets{{
    {"ordinary", "普通画笔", 0, 100, -1, {{{"start","起笔优化",-1,-1,1}, {"end","收笔优化",-1,-1,1},
        {}, {nullptr,"透色笔色",100}}}},
    {"nib", "锋笔", 18, 100, 38, {{{"start","起锋长度",0}, {"end","收锋长度",0},
        {"minimum","最小笔宽",0,0,99}, {"threshold","压感阈值",15,0,90}}}},
    {"pencil", "铅笔", 4, 70, 18, {{{"tip","笔尖粗细",76,15,100}, {"taper","端部渐细",28}}}},
    {"liner", "勾线笔", 8, 0, 68, {{{"roundness","圆头程度",100}, {"minimum","最小宽度",70}}}},
    {"marker", "马克笔", 28, 20, 32, {{{"angle","笔尖角度",45,0,179}, {"flatness","扁平度",68,0,95}}}},
    {"ink", "毛笔", 32, 100, 48, {{{"elasticity","弹性",55}, {"speed","速度响应",78},
        {"start","起锋长度",36}, {"end","收锋长度",72}}}},
    {"flat", "平头笔", 24, 0, 35, {{{"flatness","扁平度",50,0,95}, {"corners","圆滑转角",0,0,1}}}},
    {"spray", "喷枪", 60, 65, 20, {{{"flow","流量",55,1,100}, {"density","密度",80,1,100},
        {"grain","颗粒大小",15,0,100}}}},
    {"push", "液化", 65, 70, 12, {{{"strength","推移力度",55,1,100}, {"falloff","边缘衰减",58}}}}
}};

constexpr Core::SettingKey<int> key(int row, int column) noexcept {
    return {{static_cast<std::uint16_t>(1 + row * ConFields + column)}};
}

struct Anchor {
    int session = 0, mode = 0, width = 0, height = 0;
    int left = 0, top = 0, right = 0, bottom = 0;
    int railRight = 0, safeTop = 0, safeBottom = 0;
    int size = 0, rgb = 0, flags = 0, scopeHint = 0;
    bool visible() const { return session && width > 0 && height > 0 && bottom > top && right > left; }
    bool brush() const { return (flags & 1) != 0; }
    bool clicked() const { return (flags & 2) != 0; }
    bool busy() const { return (flags & 4) != 0; }
    bool belowWidth() const { return (flags & 8) != 0; }

    bool shows(int kind) const {
        if (kind == ConSelection || kind == ConLasso) return (flags & 256) != 0;
        if (kind == ConGradient || kind == ConRegionGradient) return (flags & 128) != 0;
        return kind != static_cast<int>(Kind::Spray) || mode == 1;
    }
    bool canPush() const { return (flags & 16) != 0; }
    int activeTool() const {
        if (shape()) return (flags & 2048) ? ConLasso : ConSelection;
        if (flags & 512) return (flags & 1024) ? ConRegionGradient : ConGradient;
        return -1;
    }
    void selectTool(int kind) {
        flags &= ~(1 | 64 | 512 | 1024 | 2048);
        if (kind == ConLasso || kind == ConSelection) flags |= 64 | (kind == ConLasso ? 2048 : 0);
        else if (kind == ConGradient || kind == ConRegionGradient) flags |= 512 | (kind == ConRegionGradient ? 1024 : 0);
        else flags |= 1;
    }
    bool shape() const { return (flags & 64) != 0; }
    bool extended() const { return (flags & 32) != 0; }
};

struct Model {
    Anchor anchor;
    int selected = 0;
    bool open = false, details = false;
    Profile values{};
};

struct ToolPosition { int kind = -1, x = 0, y = 0; };

struct Command {
    enum class Action { None, Pick, Set, Reset, Back } action = Action::None;
    int column = 0, value = 0;
    ToolPosition options{};
};

class Overlay {
public:
    virtual ~Overlay() = default;
    virtual void publishBrushPalette(const Model& frame) noexcept = 0;
    virtual Command consumeBrushCommand() noexcept = 0;
};

class Backend {
public:
    virtual ~Backend() = default;
    virtual bool ready() = 0;
    virtual Anchor tick(bool available, bool expanded, ToolPosition options) = 0;
    virtual bool configure(int session, int selected, const Profile& profile, bool activate) = 0;
    virtual bool push(Events::DrawModuleRef module, bool available) = 0;
    virtual void start(Events::DrawModuleRef module) = 0;
    virtual void stop() = 0;
};

}
