// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "original_console_float.hpp"
#include <cctype>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
namespace bf {
// addTransitionOne expands either endpoint independently (BF1942 0x615560,
// BFV 0x72ebe0). addToLatestTransition stores its second condition literally.
inline float animationPrimaryTransitionBound(float value){
    if(value==-1.f)return -999999.f;
    if(value==1.f)return 999999.f;
    return value;
}
inline bool animationUsesVietnamSoldierPhysics(const std::string& command){
    // The second spelling is present in existing imports.
    return command=="animationstatemachine.usebattlefieldvietnamsoldierphysics"||
        command=="animationstatemachine.useabsolutemovementspeeds";
}
// The original shake setters extract each float from a separate stringstream.
// A trailing nonnumeric character leaves the successfully extracted value intact.
inline float animationCameraShakeValue(const std::string& text){
    std::istringstream argument(text);
    float value;
    if(!readOriginalConsoleFloat(argument,value)||!std::isfinite(value))
        throw std::runtime_error("Invalid camera shake argument: "+text);
    return value;
}
// Console registrations 0x3adc00..0x3add4c set both named speed commands'
// minimum and maximum to two arguments. OldConsole checks both bounds before
// the setter (0x296c6c..0x296f34). executeLine reports and continues.
inline const char* animationScriptNamedSpeedArgumentError(const std::string& key,size_t words){
    if(words==3||(key!="animationstatemachine.set3panimationspeed"&&key!="animationstatemachine.set1panimationspeed"))return nullptr;
    return words<3?"Too few arguments, the min no of arguments is 2!":"Too many arguments, the max no of arguments is 2!";
}
// The same bounds check applies to every registered command; createState and setActiveState
// take exactly one name. BF1918 3.4b's AnimationStatesCameraShakesDrunk.con:202 reads
// "AnimationStateMachine.setactiveState Ub_LieBottleHeal ." (a stray full stop): the original
// reports it and the next lines go on to the state that was already active.
inline const char* animationScriptArgumentCountError(const std::string& key,size_t words){
    if(const auto* speed=animationScriptNamedSpeedArgumentError(key,words))return speed;
    if(words==2||(key!="animationstatemachine.createstate"&&key!="animationstatemachine.setactivestate"))return nullptr;
    return words<2?"Too few arguments, the min no of arguments is 1!":"Too many arguments, the max no of arguments is 1!";
}
enum class AnimationScriptSeparator { None, Decoration, WrongSyntax, WrongHeading, UnknownNumericMethod, WrongRem };
// Keep the existing stock decorative-line dialect. OldConsole::handleCommand
// 0x296418..0x29649c sends a bare dash token to Wrong syntax!/status 2;
// executeLine 0x2997dc..0x299bd0 reports it and proceeds to the next line.
// This bounded classifier never accepts an unknown qualified engine command.
inline AnimationScriptSeparator animationScriptSeparator(const std::vector<std::string>& words){
    if(words.empty()||words.front().empty())return AnimationScriptSeparator::None;
    if(words.front().rfind("---",0)==0)return AnimationScriptSeparator::Decoration;
    // An unqualified asterisk heading is not a registered control command;
    // the original missing-dot branch 0x296418..0x29649c reports Wrong syntax.
    if(words.front().front()=='*'&&words.front().find('.')==std::string::npos)
        return AnimationScriptSeparator::WrongHeading;
    if(words.front().front()=='-'&&words.front().find('.')==std::string::npos)
        return AnimationScriptSeparator::WrongSyntax;
    // "rem" run into punctuation is not the rem keyword (BF1918 3.4b 1panimationstweaking.con:1918
    // reads "rem-------"); with no dot it takes the same missing-dot branch: Wrong syntax.
    if(const auto& w=words.front();w.size()>3&&w.find('.')==std::string::npos&&(w[0]|32)=='r'&&(w[1]|32)=='e'&&(w[2]|32)=='m'
        &&!std::isalnum(static_cast<unsigned char>(w[3]))&&w[3]!='_')
        return AnimationScriptSeparator::WrongRem;
    // A decimal on a line by itself is split at the dot for a console
    // object/method lookup (e.g. object "0", method "86" on Forgotten Hope).
    const auto& token=words.front();
    if(words.size()==1&&token.find_first_not_of("0123456789.")==std::string::npos){
        const auto dot=token.find('.');
        if(dot!=std::string::npos&&dot>0&&dot+1<token.size()&&token.find('.',dot+1)==std::string::npos)
            return AnimationScriptSeparator::UnknownNumericMethod;
    }
    return AnimationScriptSeparator::None;
}
}
