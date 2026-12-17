// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_strategic_distribution.hpp"
namespace bf {
class AiBotMainOwner;
// Battle Royale has no flags, so the strategic layer is off and the match says where each bot should go. The order
// itself is the original's: the same move order a flag would give, on foot, at the wheel, in the air or in a fixed seat.
// False when the bot has nothing to move with yet.
bool royaleSendBot(AiBotMainOwner&,const AiStrategicOrderSources&,V3 place,float radius,const std::function<float()>& uniform);
}
