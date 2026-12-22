import Foundation
import CryptoKit
import Darwin

let german = Locale.preferredLanguages.first?.hasPrefix("de") == true
func tr(_ de: String, _ en: String) -> String { german ? de : en }

enum Part: String, CaseIterable {
    case standalone = "Filterlabor.app", instrument = "Filterlabor.vst3", fx = "Filterlabor FX.vst3"
    var id: String { self == .fx ? "com.filterlabor.fx" : "com.filterlabor.synth" }
    var folder: String { self == .standalone ? "Applications" : "Library/Audio/Plug-Ins/VST3" }
    var symbol: String { self == .standalone ? "macwindow" : self == .instrument ? "pianokeys" : "slider.horizontal.3" }
}

struct Problem: LocalizedError {
    let message: String
    init(_ text: String) { message = text }
    var errorDescription: String? { message }
}

struct Installation {
    static let release = "Filterlabor-v1.1.2-macOS-arm64"
    static let digest = "843581d6dff4fdb06c22a2ba50d542cb1f9466570e22f2a3d0a4c49893f49b0c"
    let home: URL
    let archive: URL
    let parts: [Part]
    let allow: Bool
    private let fm = FileManager.default

    private func run(_ path: String, _ args: [String]) throws {
        let task = Process()
        task.executableURL = URL(fileURLWithPath: path)
        task.arguments = args
        try task.run()
        task.waitUntilExit()
        guard task.terminationStatus == 0 else {
            throw Problem(tr("Fehler bei der Installation mit ", "Installation failed while running ") + task.executableURL!.lastPathComponent)
        }
    }

    private func check(_ url: URL, _ part: Part) throws {
        let values = try url.resourceValues(forKeys: [.isDirectoryKey, .isSymbolicLinkKey])
        guard values.isDirectory == true, values.isSymbolicLink != true,
              let info = NSDictionary(contentsOf: url.appendingPathComponent("Contents/Info.plist")),
              info["CFBundleIdentifier"] as? String == part.id else {
            throw Problem(tr("Unbekanntes Installationsziel – bitte prüfen. ", "Unexpected item at destination. Check ") + url.path)
        }
    }

    private func clearQuarantine(_ root: URL) throws {
        func clear(_ file: URL) throws {
            if removexattr(file.path, "com.apple.quarantine", XATTR_NOFOLLOW) != 0 && errno != ENOATTR {
                throw Problem(tr("Freigabe fehlgeschlagen. ", "Could not remove quarantine. ") + file.path)
            }
        }
        try clear(root)
        var failure: Error?
        guard let items = fm.enumerator(at: root, includingPropertiesForKeys: nil, options: [], errorHandler: { _, e in
            failure = e
            return false
        }) else { throw Problem(root.path) }
        for case let file as URL in items { try clear(file) }
        if let failure = failure { throw failure }
    }

    func install(_ progress: (Double, String) -> Void) throws -> URL? {
        guard !parts.isEmpty else { throw Problem(tr("Keine Auswahl", "No selection")) }
        let support = home.appendingPathComponent("Library/Application Support/Filterlabor")
        try fm.createDirectory(at: support, withIntermediateDirectories: true)
        let work = support.appendingPathComponent(".setup-" + UUID().uuidString)
        try fm.createDirectory(at: work, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
        defer { try? fm.removeItem(at: work) }
        progress(0.06, tr("Prüfe SHA-256 …", "Checking SHA-256 …"))
        let zip = work.appendingPathComponent("package.zip")
        try fm.copyItem(at: archive, to: zip)
        let hash = SHA256.hash(data: try Data(contentsOf: zip, options: .mappedIfSafe))
        guard hash.map({ String(format: "%02x", $0) }).joined() == Self.digest else {
            throw Problem(tr("Die Prüfsumme stimmt nicht. Bitte lade die DMG erneut.", "Checksum mismatch. Please download the disk image again."))
        }
        progress(0.21, tr("Entpacke Filterlabor 1.1.2 …", "Extracting Filterlabor 1.1.2 …"))
        try run("/usr/bin/ditto", ["-x", "-k", zip.path, work.path])
        let source = work.appendingPathComponent(Self.release)
        let backup = support.appendingPathComponent("Backups/" + ISO8601DateFormatter().string(from: Date()).replacingOccurrences(of: ":", with: "-") + "-" + UUID().uuidString.prefix(6))
        var saved: [(URL, URL)] = []
        var installed: [URL] = []
        func target(_ p: Part) -> URL { home.appendingPathComponent(p.folder).appendingPathComponent(p.rawValue) }
        for (index, p) in parts.enumerated() {
            progress(0.4 + 0.25 * Double(index) / Double(parts.count), tr("Prüfe ", "Verifying ") + p.rawValue)
            let src = source.appendingPathComponent(p.rawValue)
            try check(src, p)
            try run("/usr/bin/codesign", ["--verify", "--deep", "--strict", src.path])
            if allow { try clearQuarantine(src) }
            let dst = target(p)
            try fm.createDirectory(at: dst.deletingLastPathComponent(), withIntermediateDirectories: true)
            if fm.fileExists(atPath: dst.path) { try check(dst, p) }
        }
        do {
            for (index, p) in parts.enumerated() {
                progress(0.67 + 0.3 * Double(index) / Double(parts.count), tr("Installiere ", "Installing ") + p.rawValue)
                let dst = target(p)
                if fm.fileExists(atPath: dst.path) {
                    try check(dst, p)
                    try fm.createDirectory(at: backup, withIntermediateDirectories: true)
                    let old = backup.appendingPathComponent(p.rawValue)
                    try fm.moveItem(at: dst, to: old)
                    saved.append((old, dst))
                }
                try fm.moveItem(at: source.appendingPathComponent(p.rawValue), to: dst)
                installed.append(dst)
                try run("/usr/bin/codesign", ["--verify", "--deep", "--strict", dst.path])
            }
        } catch {
            let cause = error
            do {
                for dest in installed.reversed() { try fm.moveItem(at: dest, to: work.appendingPathComponent(dest.lastPathComponent)) }
                for (old, dst) in saved.reversed() { try fm.moveItem(at: old, to: dst) }
            } catch {
                throw Problem(tr("Bitte Sicherung prüfen. ", "Check your backup at ") + backup.path)
            }
            throw cause
        }
        return saved.isEmpty ? nil : backup
    }
}
