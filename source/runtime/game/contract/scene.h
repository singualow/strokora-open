#pragma once

#include <string_view>

namespace Strokora::Game::Internal {

enum class ScenePhase : int {
    Unknown = -1,
    Room,
    Waiting,
    Choosing,
    Drawing,
    Guessing,
    Presentation,
    Results,
    Voting,
    Confirmation,
    Playing,
};

inline constexpr ScenePhase scenePhaseFromRoundState(
        int gameMode,
        int roundPhase,
        bool isLocalActivePlayer) noexcept {
    if (gameMode == 3)
        return ScenePhase::Drawing;
    if (roundPhase < 0)
        return gameMode == 4 ? ScenePhase::Playing : ScenePhase::Unknown;

    switch (gameMode) {
    case 0:
        switch (roundPhase) {
        case 1: return ScenePhase::Waiting;
        case 2: return ScenePhase::Guessing;
        case 3: return ScenePhase::Drawing;
        case 4: return ScenePhase::Presentation;
        case 5: return ScenePhase::Choosing;
        case 6: return ScenePhase::Confirmation;
        case 7: return ScenePhase::Results;
        case 8: return ScenePhase::Voting;
        case 9: return ScenePhase::Choosing;
        default: return ScenePhase::Unknown;
        }
    case 1:
        switch (roundPhase) {
        case 1: return ScenePhase::Waiting;
        case 2: return ScenePhase::Choosing;
        case 3: return isLocalActivePlayer
            ? ScenePhase::Drawing
            : ScenePhase::Guessing;
        case 4: return ScenePhase::Presentation;
        case 5: return ScenePhase::Results;
        case 6: return ScenePhase::Voting;
        default: return ScenePhase::Unknown;
        }
    case 2:
        switch (roundPhase) {
        case 1: return ScenePhase::Waiting;
        case 2: return ScenePhase::Drawing;
        case 3: return ScenePhase::Presentation;
        case 4: return ScenePhase::Choosing;
        case 5: return ScenePhase::Results;
        default: return ScenePhase::Unknown;
        }
    case 5:
        switch (roundPhase) {
        case 1: return ScenePhase::Waiting;
        case 2: case 5: case 6: return ScenePhase::Presentation;
        case 3: return ScenePhase::Choosing;
        case 4: return ScenePhase::Drawing;
        case 7: return ScenePhase::Results;
        default: return ScenePhase::Unknown;
        }
    default:
        return ScenePhase::Playing;
    }
}

inline constexpr std::string_view scenePhaseText(ScenePhase phase) noexcept {
    switch (phase) {
    case ScenePhase::Room: return "房间环节";
    case ScenePhase::Waiting: return "等待环节";
    case ScenePhase::Choosing: return "选词环节";
    case ScenePhase::Drawing: return "绘画环节";
    case ScenePhase::Guessing: return "竞猜环节";
    case ScenePhase::Presentation: return "展示环节";
    case ScenePhase::Results: return "结算环节";
    case ScenePhase::Voting: return "投票环节";
    case ScenePhase::Confirmation: return "确认环节";
    case ScenePhase::Playing: return "游戏环节";
    default: return "识别中";
    }
}

static_assert(scenePhaseText(ScenePhase::Drawing) == "绘画环节");
static_assert(scenePhaseText(ScenePhase::Guessing) == "竞猜环节");
static_assert(scenePhaseText(ScenePhase::Presentation) == "展示环节");


}
