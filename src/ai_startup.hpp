// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <stdexcept>
#include <vector>
namespace bf {
// An established original-console error is recorded without admitting an
// unknown native implementation or aborting the surrounding source file.
struct OriginalConsoleError:std::runtime_error{using std::runtime_error::runtime_error;};
struct AiStartupInvocation {std::string file;std::array<std::string,8> args{};};
struct AiStartupModeProviders {
    std::function<void(const AiStartupInvocation&)> run;
    std::function<void(const std::string&)> setModeScript;
    std::function<void(int)> setGameMode;
};
// Only the original mode/script selection phase, not the whole Setup/network
// startup. Single-player team is already resolved from Setup's saved preference.
void originalAiConfigureMode(bool singlePlayer,int multiplayerMode,int singlePlayerTeam,
    const AiStartupModeProviders&);
struct AiObjectConEntry {std::string relativeName;bool isFile=false;};
// Game::loadAllConFiles receives FileManager's recursive listing. This does
// not invent archive/loose-file precedence or use a new global file scanner.
std::vector<std::string> originalAiObjectConOrder(const std::string& prefix,
    const std::vector<AiObjectConEntry>&,bool isAiLevel);
// Calls getCrcActive afresh for each /ai/ file; all other files leave CRC alone.
void originalAiRunObjectDeclarations(const std::vector<std::string>&,
    const std::function<bool()>& getCrcActive,const std::function<void(bool)>& setCrcActive,
    const std::function<void(const AiStartupInvocation&)>& run);
struct AiStartupSource {std::string file;size_t line=0;};
struct AiStartupCommand {AiStartupSource source;std::string name;std::vector<std::string> args;};
enum class AiStartupCommandStatus {Applied,Unsupported,Rejected};
struct AiStartupCommandResult {AiStartupCommandStatus status=AiStartupCommandStatus::Unsupported;std::string diagnostic;};
struct AiStartupDiagnostic {
    AiStartupSource source;std::string message;
    // Verified original statement rejection, distinct from an unbound native
    // consumer or a missing entry in our partial engine constant registry.
    bool originalError=false;
};
// Recovered engine constant subset needed by the admitted AI startup graph.
// Compose with other registered modules; unknown constants remain unknown.
std::optional<std::string> originalAiStartupConstant(const std::string&);
// Bounded shared CON execution needed by the AI startup graph. Admits run/include,
// scoped constants, quoted arguments, rem blocks and equality if/else.
// Other syntax/engine commands must have real consumers or report diagnostics.
// Not a complete console, mod resolver or game startup implementation.
class AiStartupConsole {
public:
    using Reader=std::function<std::optional<std::string>(const std::string&)>;
    using Dispatcher=std::function<AiStartupCommandResult(const AiStartupCommand&)>;
    AiStartupConsole(Reader,Dispatcher);
    bool relativePaths=false; // OldConsole ctor, not an assumed game setup value.
    std::string workingPath;
    // Engine console registrations supply constants before scripts run. Missing
    // values are reported, never passed through or replaced with guessed values.
    std::function<std::optional<std::string>(const std::string&)> constant;
    // Only an investigated complete registration namespace can establish that
    // an unresolved identifier was also absent from the original engine.
    std::function<bool(const std::string&)> knownMissingConstant;
    // Optional bounded consumer projection. Internal console control always
    // executes; excluded external commands are not parsed or substituted.
    std::function<bool(const std::string& lowerName)> projectCommand;
    // Some typed asset projections bind registered engine constants themselves.
    // Script-local constants, conditions, variables and returned values still use console scope.
    bool retainExternalConstantNames=false;
    // Registered property getters used by scripts which redirect the console output.
    std::function<std::optional<std::string>(const std::string& lowerName)> readProperty;
    // Where echo's text goes when it isn't redirected (the in-game console prints it; scripts drop it).
    std::function<void(const std::string&)> echoed;
    // The original owns this map on OldConsole, outside run/include scopes.
    std::map<std::string,std::string> aliases;
    std::vector<AiStartupDiagnostic> diagnostics;
    std::vector<AiStartupInvocation> opened;
    // Successful raw source bytes, before parsing and before run/include scope
    // changes. Original OldConsole CRC consumes nonempty bytes plus one LF at
    // this boundary; observers must not substitute projected command text.
    std::function<void(const std::string&,const std::string&,bool included)> sourceOpened;
    // Original run returns file-open/read success, not aggregate command success.
    // Consumers must also inspect diagnostics before claiming usable startup.
    bool run(const AiStartupInvocation&);
    bool include(const AiStartupInvocation&);
    // Share the current scope when a host already owns the source iteration.
    void executeLine(AiStartupSource,const std::string&);
    // Host-owned file traversal uses the same run scope push/unwind, retaining
    // parent visibility and discarding only the child's declarations.
    size_t pushSourceScope();
    void popSourceScope(size_t previousDepth);
    static std::string resolveRunPath(const std::string&,bool relative,const std::string& working,bool included=false);
private:
    struct Scope {std::map<std::string,std::string> variables,constants;bool condition=false,execute=true,matched=false,hadElse=false,returned=false;unsigned skippedIf=0,remDepth=0;};
    Reader read_;Dispatcher dispatch_;std::vector<Scope> scopes_{1};
    bool expandingAlias_=false;
    bool executeFile(const AiStartupInvocation&,bool included);
    void line(AiStartupSource,const std::string&);
    std::string substitute(const std::string&,bool retainExternal=false)const;
    bool setVariable(const std::string& key,const std::string& value);
    bool expression(const std::vector<std::string>&)const;
};
}
