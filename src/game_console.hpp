// SPDX-License-Identifier: GPL-3.0-or-later
// The in-game console (0.15.0), as the original's: ~ opens it, a line typed is run by the game's own
// console language (AiStartupConsole: run, include, alias, var, const, if, echo) against the commands
// the client can change while a round runs; Tab completes a command, twice lists what matches (every
// object on an empty line); Up and Down walk the history; Page Up and Down the output. A command given
// no value shows its current one. Plain C++, so it is tested anywhere; the view draws and feeds it
// (client_console.inc). docs/superpowers/specs/2026-12-05-ios-weather-design.md (0.15.0)
#pragma once
#include "ai_startup.hpp"
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace bf {
// One live command: its name as the game spells it, what it takes, and what it does. A result's
// diagnostic is printed: an Applied one as output (a value shown), others as the error they are.
struct GameConsoleCommand {
    std::string name,usage;
    std::function<AiStartupCommandResult(const std::vector<std::string>&)> run;
};
class GameConsole {
public:
    static constexpr size_t kept=300,remembered=50;
    explicit GameConsole(AiStartupConsole::Reader read);
    bool open=false;
    bool showFps=false; // console.showFPS: the frame rate in the corner
    std::map<std::string,std::string> binds; // bind (0.18.0): a key's name (client_switches.hpp) to the line it runs
    std::function<void()> changed;            // what's bound or typed changed: the app saves it
    void toggle();
    // The input line.
    void insert(const std::string& text); // printable ASCII only, as the original's line
    void backspace();void erase();void left();void right();void home();void end();
    void previous();void next();          // the history
    void complete();                      // Tab
    void scroll(int lines);               // further back when positive
    void submit();                        // Enter
    void run(const std::string& line);    // a bound key's line: run, not remembered as typed
    const std::vector<std::string>& history() const {return history_;}
    void setHistory(std::vector<std::string> lines);
    void print(const std::string& text);
    void add(GameConsoleCommand command);
    void alias(const std::string& shortName,const std::string& command);
    const std::string& line() const {return line_;}
    size_t cursor() const {return cursor_;}
    std::vector<std::string> visible(size_t rows) const; // oldest first, ending where the view is scrolled to
    std::vector<std::string> matches(const std::string& prefix) const; // the commands' names, as spelt
private:
    AiStartupConsole console_;
    std::map<std::string,GameConsoleCommand> commands_; // by lower-case name
    std::string line_;size_t cursor_=0;
    std::vector<std::string> history_;size_t historyAt_=0;
    std::deque<std::string> output_;size_t scroll_=0;
    bool tabbed_=false;
    AiStartupCommandResult dispatch(const AiStartupCommand&);
    void execute(const std::string& line);
};
// The one console of the app: its history and settings outlive a map. Its run and include read files
// through gameConsoleFiles (the view points it at the active mod's).
GameConsole& theGameConsole();
std::function<std::optional<std::string>(const std::string&)>& gameConsoleFiles();
}
