import Foundation
@main struct Test {
    static func main() throws {
        let fm = FileManager.default
        let home = URL(fileURLWithPath: fm.currentDirectoryPath).appendingPathComponent("build/installer/test-" + UUID().uuidString)
        try fm.createDirectory(at: home, withIntermediateDirectories: false)
        defer { try? fm.removeItem(at: home) }
        let source = URL(fileURLWithPath: CommandLine.arguments[1])
        func install(_ parts: [Part], _ allow: Bool, _ zip: URL) throws -> URL? {
            try Installation(home: home, archive: zip, parts: parts, allow: allow).install { _,_ in }
        }
        let dummy = home.appendingPathComponent("bad.zip")
        try Data([0]).write(to: dummy)
        do { _ = try install([.fx], false, dummy); fatalError() } catch is Problem { print("Checksum rejection OK") }
        let first = try install([.instrument], false, source)
        precondition(first == nil)
        let vst = home.appendingPathComponent(Part.instrument.folder).appendingPathComponent(Part.instrument.rawValue)
        precondition(fm.fileExists(atPath: vst.path) && !fm.fileExists(atPath: home.appendingPathComponent("Applications/Filterlabor.app").path))
        print("Single component OK")
        let old = try install(Part.allCases, true, source)
        precondition(fm.fileExists(atPath: old!.appendingPathComponent(Part.instrument.rawValue).path))
        for p in Part.allCases {
            let item = home.appendingPathComponent(p.folder).appendingPathComponent(p.rawValue)
            precondition(fm.fileExists(atPath: item.path))
            precondition(getxattr(item.path, "com.apple.quarantine", nil, 0, 0, XATTR_NOFOLLOW) == -1 && errno == ENOATTR)
        }
        print("All components, backup and opt-in OK")
    }
}
