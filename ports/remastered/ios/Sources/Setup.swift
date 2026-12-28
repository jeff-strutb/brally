// Setup.swift: the first launch of an app that came without the games' data
// (release/build.sh): the screen that asks for the player's own copies and
// makes the data from them, as ports/setup's windows do on a computer. The
// work is ports/setup/core; what it asks of an app is in Setup.c.
//
// The data is in the app's Application Support, "data", left out of the
// phone's backups (it can be made again). A build with the data in the app
// itself (ios/build.sh) never comes here.

import SwiftUI
import UIKit
import UniformTypeIdentifiers

enum GameData {
    /// The build that converts the data: in a release alone (release/build.sh)
    static let stamp: String? = Bundle.main.url(forResource: "stamp", withExtension: "txt")
        .flatMap { try? String(contentsOf: $0, encoding: .utf8) }?
        .trimmingCharacters(in: .whitespacesAndNewlines)

    /// The folder with disc, music and the cartridges' data: the app itself, or the one made on this phone
    static let folder: String = {
        guard stamp != nil else { return Bundle.main.resourcePath ?? "." }
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first!
        return base.appendingPathComponent("data", isDirectory: true).path
    }()

    static var state: Int {
        guard let stamp else { return RB_DATA_READY }
        return Int(rb_data_state(Int32(RB_REMASTERED), folder, stamp, nil))
    }

    fileprivate static func excludeFromBackup() {
        var u = URL(fileURLWithPath: folder, isDirectory: true)
        var v = URLResourceValues()
        v.isExcludedFromBackup = true
        try? u.setResourceValues(v)
    }
}

/// One of the player's files: the row's title, what it is checked against, and what the check said
struct Dump: Identifiable {
    let id: Int
    let title: String
    let md5: String
    var url: URL?
    var checking = false
    var ok = false
    var said = ""
}

final class SetupModel: ObservableObject {
    enum Page { case files, working, ready, failed(String) }

    @Published var page = Page.files
    @Published var dumps = [
        Dump(id: 0, title: "Top Gear Rally (USA): cartridge ROM", md5: RB_TGR_ROM_MD5),
        Dump(id: 1, title: "Top Gear Rally (Japan): cartridge ROM", md5: RB_TGR_JPN_MD5),
        Dump(id: 2, title: "Boss Rally: disc image (.bin)", md5: RB_BR_BIN_MD5),
        Dump(id: 3, title: "Boss Rally: cue sheet (.cue)", md5: RB_BR_CUE_MD5),
    ]
    @Published var fraction = 0.0
    @Published var status = "Starting"
    @Published var stopping = false
    let updating: Bool
    let play: () -> Void
    private let cancel = UnsafeMutablePointer<Int32>.allocate(capacity: 1)

    init(updating: Bool, play: @escaping () -> Void) {
        self.updating = updating
        self.play = play
        cancel.pointee = 0
        if updating { work(update: true) }
    }

    /// The ROMs must be the right ones: the games' own code reads them here, in this app
    var canStart: Bool {
        dumps.allSatisfy { $0.url != nil && !$0.checking } && dumps[0].ok && dumps[1].ok
    }
    var mismatched: [String] { dumps.filter { $0.url != nil && !$0.ok }.map { $0.url!.lastPathComponent } }

    /// The file stays where it is: it is read there, never copied
    func choose(_ i: Int, _ url: URL) {
        if let old = dumps[i].url { old.stopAccessingSecurityScopedResource() }
        _ = url.startAccessingSecurityScopedResource()
        dumps[i].url = url
        dumps[i].checking = true
        dumps[i].said = "\(url.lastPathComponent): checking..."
        DispatchQueue.global(qos: .userInitiated).async {
            var c = rb_check()
            var problem: NSError?
            // (a file still in iCloud is fetched first)
            NSFileCoordinator().coordinate(readingItemAt: url, options: .withoutChanges, error: &problem) { u in
                switch i {
                case 2: rb_check_bin(u.path, &c, nil, nil, nil)
                case 3: rb_check_cue(u.path, &c)
                default:
                    rb_check_rom(u.path, &c, nil, nil, nil)
                    rb_check_want(&c, Int32(i == 0 ? RB_USA : RB_JAPAN))
                }
            }
            let md5 = withUnsafeBytes(of: c.md5) { String(cString: $0.bindMemory(to: CChar.self).baseAddress!) }
            let note = withUnsafeBytes(of: c.note) { String(cString: $0.bindMemory(to: CChar.self).baseAddress!) }
            DispatchQueue.main.async {
                guard self.dumps[i].url == url else { return }      // (another was chosen since)
                self.dumps[i].checking = false
                self.dumps[i].ok = c.ok != 0
                self.dumps[i].said = url.lastPathComponent + "\n"
                    + (problem?.localizedDescription ?? "Your file's MD5  \(md5)  " + (c.ok != 0 ? "✓ matches" : "✗ does not match"))
                    + (note.isEmpty ? "" : "\n" + note)
            }
        }
    }

    func stop() {
        cancel.pointee = 1
        stopping = true
        status = "Stopping..."
    }

    func work(update: Bool) {
        let files = dumps.map { $0.url?.path ?? "" }
        let unchecked = !mismatched.isEmpty
        let me = Unmanaged.passUnretained(self).toOpaque()
        page = .working
        fraction = 0
        stopping = false
        cancel.pointee = 0
        UIApplication.shared.isIdleTimerDisabled = true
        let t = Thread {
            var err = [CChar](repeating: 0, count: 1024)
            let folder = GameData.folder, stamp = GameData.stamp ?? ""
            let progress: rb_progress = { ctx, f, s in
                let m = Unmanaged<SetupModel>.fromOpaque(ctx!).takeUnretainedValue()
                let said = s.map { String(cString: $0) }
                DispatchQueue.main.async {
                    m.fraction = f
                    if let said, !m.stopping { m.status = said }
                }
            }
            rm_setup_sites(Bundle.main.path(forResource: "usa", ofType: "sites") ?? "",
                           Bundle.main.path(forResource: "jpn", ofType: "sites") ?? "")
            var ok: Int32 = 0
            if update {
                ok = rb_update(Int32(RB_REMASTERED), folder, stamp, progress, me, self.cancel, &err, err.count)
            } else {
                let c = [files[2], files[3], files[0], files[1], folder, stamp].map { strdup($0) }
                var job = rb_job()
                job.game = Int32(RB_REMASTERED)
                job.bin = UnsafePointer(c[0])
                job.cue = UnsafePointer(c[1])
                job.rom = UnsafePointer(c[2])
                job.rom_jpn = UnsafePointer(c[3])
                job.data_dir = UnsafePointer(c[4])
                job.stamp = UnsafePointer(c[5])
                job.unchecked = unchecked ? 1 : 0
                ok = rb_setup(&job, progress, me, self.cancel, &err, err.count)
                c.forEach { free($0) }
            }
            if ok != 0 { GameData.excludeFromBackup() }
            let said = String(cString: err)
            DispatchQueue.main.async { self.finished(ok != 0, update, said) }
        }
        t.name = "setup"
        t.stackSize = 16 << 20                  // (the games' own loaders run on it: App.swift's size)
        t.qualityOfService = .userInitiated
        t.start()
    }

    private func finished(_ ok: Bool, _ update: Bool, _ err: String) {
        UIApplication.shared.isIdleTimerDisabled = false
        if ok {
            dumps.forEach { $0.url?.stopAccessingSecurityScopedResource() }
            if update { play() } else { page = .ready }
        } else {
            page = stopping ? .files : .failed(err.isEmpty ? "the setup failed." : err)
        }
    }
}

struct SetupView: View {
    @ObservedObject var m: SetupModel
    @State private var picking = false
    @State private var row = 0              // whose file it is: kept after the picker closes, which it does before it says what was chosen
    @State private var asking = false

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                switch m.page {
                case .files: files
                case .working: working
                case .ready: ready
                case .failed(let why): failed(why)
                }
            }
            .frame(maxWidth: 640, alignment: .leading)
            .padding(24)
            .frame(maxWidth: .infinity)
        }
        .background(Color(.systemBackground))
        .sheet(isPresented: $picking) {
            FilePicker { url in
                if let url { m.choose(row, url) }
                picking = false
            }
            .ignoresSafeArea()
        }
    }

    @ViewBuilder private var files: some View {
        Text("Your copies of the games").font(.title2.bold())
        Text("The games' data is copyrighted, so it is not included. The first time you play, it is made from your own copies: ROMs of "
             + "the Top Gear Rally (USA) and Top Gear Rally (Japan) cartridges (.z64, .v64 or .n64), and a BIN/CUE image of the retail "
             + "Boss Rally CD (choose the .bin and the .cue each).")
        ForEach(m.dumps) { d in
            VStack(alignment: .leading, spacing: 4) {
                HStack {
                    Text(d.title).bold()
                    Spacer()
                    Button("Choose...") { row = d.id; picking = true }.buttonStyle(.bordered)
                }
                Text("Expected MD5  \(d.md5)").font(.caption.monospaced()).foregroundColor(.secondary)
                Text(d.url == nil ? "No file chosen" : d.said).font(.caption.monospaced())
                    .foregroundColor(d.url == nil || d.checking ? .secondary : d.ok ? .green : .red)
            }
        }
        HStack {
            Spacer()
            Button("Set Up") { if m.mismatched.isEmpty { m.work(update: false) } else { asking = true } }
                .buttonStyle(.borderedProminent)
                .disabled(!m.canStart)
        }
        .alert(m.mismatched.count == 1 ? "This file does not match. Use it anyway?" : "These files do not match. Use them anyway?",
               isPresented: $asking) {
            Button("Cancel", role: .cancel) {}
            Button("Use Anyway") { m.work(update: false) }
        } message: {
            Text(m.mismatched.joined(separator: "\n") + "\n\nIt may be another version of the game, a modified copy or a bad dump: the "
                 + "setup may fail, or the game may not work properly.")
        }
    }

    @ViewBuilder private var working: some View {
        Text(m.updating ? "Updating Top Gear Rally Remastered" : "Setting up Top Gear Rally Remastered").font(.title2.bold())
        ProgressView(value: min(max(m.fraction, 0), 1))
        Text(m.status)
        Text("Keep the app open until this is done.").foregroundColor(.secondary)
        if !m.updating {
            Button("Cancel") { m.stop() }.buttonStyle(.bordered).disabled(m.stopping)
        }
    }

    @ViewBuilder private var ready: some View {
        Text("Top Gear Rally Remastered is ready").font(.title2.bold())
        Text("The files you chose are no longer needed to play. You can archive them or remove them from this device.").bold()
        Text("Keep a copy somewhere: the games' data is inside the app, so deleting the app deletes it, and you would need the files "
             + "again. Updates to the app do not need them.")
        HStack {
            Spacer()
            Button("Play") { m.play() }.buttonStyle(.borderedProminent)
        }
    }

    @ViewBuilder private func failed(_ why: String) -> some View {
        Text("Top Gear Rally Remastered could not be set up").font(.title2.bold())
        Text("Error: \(why)").foregroundColor(.red)
        if !m.updating && !m.mismatched.isEmpty {
            Text("Files that do not match were used (\(m.mismatched.joined(separator: ", "))), which is the likely cause. Choose the "
                 + "matching dumps and try again.")
        }
        HStack {
            Spacer()
            Button("Back") { m.page = .files }.buttonStyle(.borderedProminent)
        }
    }
}

/// The system's own file browser: the phone's files, iCloud Drive, a USB drive
struct FilePicker: UIViewControllerRepresentable {
    let done: (URL?) -> Void

    final class Coordinator: NSObject, UIDocumentPickerDelegate {
        let done: (URL?) -> Void
        init(_ done: @escaping (URL?) -> Void) { self.done = done }
        func documentPicker(_ c: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) { done(urls.first) }
        func documentPickerWasCancelled(_ c: UIDocumentPickerViewController) { done(nil) }
    }

    func makeCoordinator() -> Coordinator { Coordinator(done) }
    func makeUIViewController(context: Context) -> UIDocumentPickerViewController {
        let p = UIDocumentPickerViewController(forOpeningContentTypes: [.item], asCopy: false)
        p.delegate = context.coordinator
        return p
    }
    func updateUIViewController(_ c: UIDocumentPickerViewController, context: Context) {}
}
