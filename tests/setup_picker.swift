// SPDX-License-Identifier: GPL-3.0-or-later
import AppKit

// Exercise the wizard's modal -> asynchronous disc copy -> modal handoff.
// Supply the chosen source in process so the check needs no accessibility control.
@main enum SetupPickerCheck {
    @MainActor static func main() {
        guard CommandLine.arguments.count == 4 else {
            fputs("Usage: setup-picker-tests DISC_IMAGE NEW_DATA_DIRECTORY CLIENT\n", stderr)
            exit(1)
        }
        let paths = CommandLine.arguments.dropFirst().map { URL(fileURLWithPath: $0) }
        guard !files.fileExists(atPath: paths[1].path) else { exit(1) }
        runSetupInterface {
            var selected = false, confirmed = false
            let timer = Timer(timeInterval: 0.1, repeats: true) { _ in
                MainActor.assumeIsolated {
                    guard let panel = NSApp.modalWindow else { return }
                    func findButton(_ view: NSView?, _ title: String) -> NSButton? {
                        if let button = view as? NSButton, button.title == title { return button }
                        return view?.subviews.lazy.compactMap { findButton($0, title) }.first
                    }
                    if !selected, let disc = findButton(panel.contentView, "Mac Disc Image…") {
                        disc.performClick(nil)
                    } else if selected, let play = findButton(panel.contentView, "Play") {
                        confirmed = true
                        play.performClick(nil)
                    } else if findButton(panel.contentView, "Back") != nil {
                        fputs("Disc import failed inside the wizard.\n", stderr)
                        exit(1)
                    }
                }
            }
            RunLoop.main.add(timer, forMode: .common)
            defer { timer.invalidate() }
            let finished = await gameSetup(data: paths[1], client: paths[2]) { disc in
                precondition(disc && !selected)
                selected = true
                return paths[0]
            }
            guard finished && confirmed else { return 1 }
            do { _ = try process(paths[2].path, ["--verify-install-data", paths[1].path]) }
            catch { fputs("\(error)\n", stderr); return 1 }
            print("Disc selection reached Play with verified data at its final destination.")
            return 0
        }
    }
}
