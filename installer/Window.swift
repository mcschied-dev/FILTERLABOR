import SwiftUI
import AppKit

final class Delegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    var busy = false
    var window: NSWindow!
    func applicationDidFinishLaunching(_ notification: Notification) {
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 580, height: 604),
                          styleMask: [.titled, .closable, .miniaturizable, .fullSizeContentView], backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.title = "Filterlabor"
        window.titleVisibility = .hidden
        window.titlebarAppearsTransparent = true
        window.contentView = NSHostingView(rootView: Setup(delegate: self).ignoresSafeArea())
        window.delegate = self
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }
    func windowShouldClose(_ sender: NSWindow) -> Bool { !busy }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply { busy ? .terminateCancel : .terminateNow }
}

@main
struct Installer {
    static func main() {
        let app = NSApplication.shared
        let delegate = Delegate()
        app.delegate = delegate
        app.setActivationPolicy(.regular)
        let menu = NSMenu()
        let main = menu.addItem(withTitle: "Filterlabor", action: nil, keyEquivalent: "")
        let sub = NSMenu()
        sub.addItem(withTitle: tr("Installer beenden","Quit Installer"), action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        main.submenu = sub
        app.mainMenu = menu
        withExtendedLifetime(delegate) { app.run() }
    }
}

struct Setup: View {
    let delegate: Delegate
    @State private var choices = Set(Part.allCases)
    @State private var allow = false
    @State private var running = false
    @State private var done = false
    @State private var step = 0.0
    @State private var status = ""
    @State private var issue: String?
    @State private var backup: URL?
    let home = FileManager.default.homeDirectoryForCurrentUser
    private static let cover = NSImage(contentsOf: Bundle.main.resourceURL!.appendingPathComponent("cover.png")) ?? NSImage()
    let orange = Color(red: 1, green: 0.44, blue: 0.18)
    var body: some View {
        VStack(spacing: 0) {
            ZStack(alignment: .bottomLeading) {
                Image(nsImage: Self.cover).resizable().scaledToFill().frame(width: 580, height: 160).clipped()
                LinearGradient(gradient: Gradient(colors: [.black.opacity(0.82), .black.opacity(0.06)]), startPoint: .leading, endPoint: .trailing)
                VStack(alignment: .leading, spacing: 5) {
                    Text("VERSION 1.2.0   /   APPLE SILICON").font(.system(size: 11, weight: .bold, design: .monospaced)).tracking(1.7).foregroundColor(orange)
                    Text("Filterlabor").font(.system(size: 39, weight: .bold, design: .rounded)).foregroundColor(.white)
                }.padding(26)
            }.frame(width: 580, height: 160)
            VStack(alignment: .leading, spacing: 12) {
                if done {
                    Image(systemName: "checkmark.circle.fill").font(.system(size: 43)).foregroundColor(.green)
                    Text(tr("Installation abgeschlossen", "Installation complete")).font(.title2.bold())
                    ForEach(Part.allCases.filter { choices.contains($0) }, id: \.self) { part in
                        Button(action: {
                            NSWorkspace.shared.activateFileViewerSelecting([home.appendingPathComponent(part.folder).appendingPathComponent(part.rawValue)])
                        }) { Text(part.rawValue + "  ↗") }.buttonStyle(LinkButtonStyle())
                    }
                    if choices.contains(.instrument) || choices.contains(.fx) {
                        Text(tr("Starte deine DAW neu und lasse sie die VST3s erneut suchen.", "Restart your DAW and rescan VST3 plug-ins."))
                    }
                    if let b = backup {
                        Button(tr("Sicherung im Finder öffnen", "Show backup in Finder")) { NSWorkspace.shared.open(b) }
                    }
                    Spacer()
                    HStack {
                        Spacer()
                        Button(tr("Fertig", "Done")) { NSApp.terminate(nil) }.keyboardShortcut(.defaultAction)
                    }
                } else {
                    Text(tr("Komponenten auswählen", "Choose components")).font(.title2.bold())
                    Text(tr("Schließe Filterlabor und deine DAW. Vorhandene Versionen werden gesichert.", "Quit Filterlabor and your DAW. Existing versions will be backed up.")).foregroundColor(.secondary)
                    VStack(spacing: 0) {
                        ForEach(Part.allCases, id: \.self) { part in
                            HStack(spacing: 12) {
                                Image(systemName: part.symbol).foregroundColor(.secondary).frame(width: 22)
                                VStack(alignment: .leading, spacing: 3) {
                                    Text(part.rawValue).font(.headline)
                                    Text("~/" + part.folder).font(.system(size: 11, design: .monospaced)).foregroundColor(.secondary)
                                }
                                Spacer()
                                Toggle(part.rawValue, isOn: Binding(get: { choices.contains(part) }, set: { v in
                                    if v { choices.insert(part) } else { choices.remove(part) }
                                })).labelsHidden().toggleStyle(SwitchToggleStyle(tint: orange))
                            }.padding(.horizontal, 14).frame(height: 54)
                            if part != .fx { Divider().padding(.leading, 48) }
                        }
                    }.background(Color.primary.opacity(0.045)).cornerRadius(12).disabled(running)
                    Toggle(tr("Download-Quarantäne für die ausgewählten Kopien entfernen", "Remove download quarantine from selected copies"), isOn: $allow)
                        .toggleStyle(CheckboxToggleStyle()).font(.headline).disabled(running)
                    Text(tr("Diese Version ist nicht von Apple notarisiert. Die Freigabe überspringt die Quarantäneprüfung beim ersten Öffnen. Wähle sie nur, wenn du der Quelle vertraust.", "This release is not notarized by Apple. Removing quarantine skips the first-open quarantine check. Only select this if you trust the source."))
                        .font(.callout).foregroundColor(.secondary).fixedSize(horizontal: false, vertical: true)
                    Spacer(minLength: 0)
                    if running {
                        Text(status).font(.callout)
                        ProgressView(value: step)
                    } else {
                        HStack {
                            Text(tr("Nur für deinen Benutzeraccount", "Only for your user account")).font(.callout).foregroundColor(.secondary)
                            Spacer()
                            Button(action: start) {
                                Text(tr("Installieren", "Install")).bold().foregroundColor(.black).frame(width: 148, height: 36)
                                    .background(orange).clipShape(Capsule())
                            }.buttonStyle(PlainButtonStyle()).disabled(choices.isEmpty).opacity(choices.isEmpty ? 0.4 : 1)
                        }
                    }
                }
            }.padding(26).frame(width: 580, height: 444, alignment: .topLeading)
        }.frame(width: 580, height: 604)
        .alert(isPresented: Binding(get: { issue != nil }, set: { if !$0 { issue = nil } })) {
            Alert(title: Text("Filterlabor"), message: Text(issue ?? ""), dismissButton: .default(Text("OK")))
        }
    }

    private func start() {
        guard !running, !choices.isEmpty else { return }
        if choices.contains(.standalone) && !NSRunningApplication.runningApplications(withBundleIdentifier: Part.standalone.id).isEmpty {
            issue = tr("Bitte beende zuerst Filterlabor und klicke erneut auf Installieren.", "Quit the standalone Filterlabor app and click Install again.")
            return
        }
        let package = Installation(home: home, archive: Bundle.main.resourceURL!.appendingPathComponent("payload.zip"),
                                   parts: Part.allCases.filter { choices.contains($0) }, allow: allow)
        delegate.busy = true
        running = true
        DispatchQueue.global(qos: .userInitiated).async {
            let result = Result { try package.install { progress, text in
                DispatchQueue.main.async { step = progress; status = text }
            } }
            DispatchQueue.main.async {
                delegate.busy = false
                running = false
                switch result {
                case .success(let folder): backup = folder; done = true
                case .failure(let error): issue = error.localizedDescription
                }
            }
        }
    }
}
