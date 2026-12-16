// SPDX-License-Identifier: GPL-3.0-or-later
import AppKit

// Exercise both real bundled conversions through the modal UI, supplying only
// the final Finder selection. Never point this at an existing games library.
@main enum TestGameImport {
    @MainActor static func main() {
        let args = CommandLine.arguments
        guard args.count == 5 else {
            print("Usage: game-import-tests APP NEW_TEST_FOLDER CE_INSTALL BFV_INSTALL")
            exit(1)
        }
        func path(_ i: Int) -> URL { URL(fileURLWithPath: args[i]).standardizedFileURL }
        let bin = path(1).appendingPathComponent("Contents/MacOS")
        let data = path(2).appendingPathComponent("Data")
        let mods = data.appendingPathComponent("Mods")
        guard let userData = ProcessInfo.processInfo.environment["OPENBF42_DATA_DIR"],
              !files.fileExists(atPath: path(2).path) else { exit(1) }
        do {
            let host = URL(fileURLWithPath: userData).appendingPathComponent("Mods/BF1942")
            try mkdir(mods)
            try files.createSymbolicLink(at: mods.appendingPathComponent("BF1942"),withDestinationURL:host)
            for game in LocalGame.allCases {
                guard (try? game.source(mods)) == nil else { exit(1) }
                let other = mods.appendingPathComponent(game.folder)
                try mkdir(other)
                guard (try? conversionDestination(game,data: data)) == nil else { exit(1) }
                try files.removeItem(at: other)
            }
        } catch { print(error.localizedDescription);exit(1) }
        runSetupInterface {
            for game in [LocalGame.eagle,.vietnam] {
                var confirmed = false, selected = false
                let start = Date()
                let timer = Timer(timeInterval: 0.15, repeats: true) { _ in
                    MainActor.assumeIsolated {
                        if Date().timeIntervalSince(start)>300 { exit(3) }
                        guard let panel = NSApp.modalWindow else { return }
                        func button(_ view: NSView?, _ title: String) -> NSButton? {
                            if let b = view as? NSButton, b.title == title { return b }
                            return view?.subviews.lazy.compactMap { button($0, title) }.first
                        }
                        if !selected, let choice = button(panel.contentView,game.title),
                           let ok = button(panel.contentView,"Choose Folder…") {
                            choice.performClick(nil)
                            ok.performClick(nil)
                        } else if selected, let done = button(panel.contentView,"Done") {
                            confirmed = true
                            done.performClick(nil)
                        } else if button(panel.contentView,"Try Again") != nil {
                            for v in panel.contentView?.subviews ?? [] {
                                if let text = v as? NSTextField { print(text.stringValue) }
                            }
                            exit(2)
                        }
                    }
                }
                RunLoop.main.add(timer,forMode:.common)
                await importGames(data:data,bin:bin) { selection in
                    precondition(selection == game && !selected)
                    selected = true
                    return path(game == .eagle ? 3 : 4)
                }
                timer.invalidate()
                guard confirmed, selected, game.generated(mods.appendingPathComponent(game.folder)) else { return 1 }
                print("PASS \(game.title) chooser, conversion, validation and Done")
            }
            do {
                let eagle = mods.appendingPathComponent(LocalGame.eagle.folder)
                let edit = "test-local-change"
                let bytes = Data("keep".utf8)
                try bytes.write(to: eagle.appendingPathComponent(edit))
                let task = Process()
                do {
                    _ = try importInstalledGame(.eagle,selected: path(3),data: data,bin: bin,replace: true,task: task) { state in
                        if state.total > 0 && task.isRunning { task.terminate() }
                    }
                    return 1
                } catch is CancellationError {}
                guard try Data(contentsOf: eagle.appendingPathComponent(edit)) == bytes else { return 1 }
                let backup = try importInstalledGame(.eagle,selected: path(3),data: data,bin: bin,replace: true,
                                                     task: Process(),progress: { _ in })
                guard let backup, try Data(contentsOf: backup.appendingPathComponent(edit)) == bytes,
                      !files.fileExists(atPath: eagle.appendingPathComponent(edit).path),
                      LocalGame.eagle.generated(eagle) else { return 1 }
                print("PASS interrupted refresh preserves game and successful refresh keeps backup")
            } catch { print(error.localizedDescription);return 1 }
            return 0
        }
    }
}
