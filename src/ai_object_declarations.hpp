// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_startup.hpp"
#include "vfs.hpp"
#include "ai_weapon_template.hpp"
namespace bf {
// Ordered projection of the mounted objects' AI scripts. Non-AI console
// consumers run separately. Rejected declarations retain their file and line.
std::vector<AiStartupDiagnostic> loadAiObjectDeclarations(Vfs&,AiTemplateRegistry&,AiWeaponTemplateRegistry* weapons=nullptr);
// BF1942 keeps its bots' data in folders named Ai. Battlefield Vietnam has one more file outside them,
// HandWeapons/Common/AItemplates.con, with every infantry weapon: without it no bot there can fire what he holds.
bool isAiDeclarationFile(const std::string& canonicalPath);
}
