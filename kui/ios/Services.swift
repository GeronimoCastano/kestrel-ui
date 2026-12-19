import UIKit
import MediaPlayer
import AVFoundation
import ActivityKit
import UserNotifications

@_silgen_name("kui_app_post")
private func post(_ app: Int64, _ message: Int32, _ data: UnsafeMutableRawPointer?)

// All state and UIKit work stays on the SDL main thread.
final class Services: NSObject, AVAudioPlayerDelegate, UNUserNotificationCenterDelegate {
    static let shared = Services()
    var app: Int64 = 0
    var pending = false
    var player: AVAudioPlayer?
    var index = 0
    var gain: Float = 0.6
    var deadline: Date?
    var activity: Activity<TimerAttributes>?
    var remaining = 0
    var notice = 0
    let defaults = UserDefaults.standard
    let titles = ["Night Drive","After Hours","Deep Focus"]
    let covers = ["night-drive","after-hours","deep-focus"]
    var mode: Int { Bundle.main.bundleIdentifier?.hasSuffix("lowline") == true ? 0 :
        Bundle.main.bundleIdentifier?.hasSuffix("still") == true ? 1 : 2 }
    var host: UIViewController? {
        UIApplication.shared.connectedScenes.compactMap { ($0 as? UIWindowScene)?.keyWindow }.first?.rootViewController
    }
    func send(_ code: Int32) {
        if app != 0 { post(app,code,nil) }
    }
    func quickStart() {
        if app == 0 { pending = true } else { send(98) }
    }
    func start(_ handle: Double) -> Double {
        app = Int64(handle)
        UNUserNotificationCenter.current().delegate = self
        if mode == 0 {
            configureMedia()
            #if targetEnvironment(simulator)
            if ProcessInfo.processInfo.environment["KUI_AUDIO_PROBE"] == "1" {
                probeAudio()
            }
            #endif
        } else if mode == 1 {
            activity = Activity<TimerAttributes>.activities.first
            deadline = defaults.object(forKey:"deadline") as? Date
            remaining = defaults.integer(forKey:"remaining")
        }
        if pending { pending = false; send(98) }
        return Double(mode)
    }
    #if targetEnvironment(simulator)
    // Exercise the same NotificationCenter path without claiming a real route change.
    private func probeAudio() {
        let session = AVAudioSession.sharedInstance()
        var observations: [String:Bool] = [:]
        let previousGain = gain
        gain = 0
        player?.volume = 0
        transport(1)
        DispatchQueue.main.asyncAfter(deadline:.now()+0.8) {
            observations["playing"] = self.player?.isPlaying == true && (self.player?.currentTime ?? 0) > 0
            NotificationCenter.default.post(name:AVAudioSession.routeChangeNotification,object:session,
                userInfo:[AVAudioSessionRouteChangeReasonKey:AVAudioSession.RouteChangeReason.oldDeviceUnavailable.rawValue])
            DispatchQueue.main.asyncAfter(deadline:.now()+0.4) {
                observations["routePaused"] = self.player?.isPlaying == false
                self.transport(1)
                observations["resumed"] = self.player?.isPlaying == true
                NotificationCenter.default.post(name:AVAudioSession.interruptionNotification,object:session,
                    userInfo:[AVAudioSessionInterruptionTypeKey:AVAudioSession.InterruptionType.began.rawValue])
                DispatchQueue.main.asyncAfter(deadline:.now()+0.4) {
                    observations["interruptionPaused"] = self.player?.isPlaying == false
                    self.gain = previousGain
                    self.player?.volume = previousGain
                    let url = URL.documentsDirectory.appendingPathComponent("audio-probe.json")
                    try? JSONEncoder().encode(observations).write(to:url,options:.atomic)
                }
            }
        }
    }
    #endif
    func configureMedia() {
        let session = AVAudioSession.sharedInstance()
        do { try session.setCategory(.playback,mode:.default) } catch { print(error) }
        let center = MPRemoteCommandCenter.shared()
        let controls: [(MPRemoteCommand,Int)] = [(center.playCommand,1),(center.pauseCommand,2),
            (center.togglePlayPauseCommand,3),(center.nextTrackCommand,4),(center.previousTrackCommand,5)]
        for (command, code) in controls {
            command.isEnabled = true
            command.addTarget { [weak self] _ in
                DispatchQueue.main.async { self?.transport(code) }
                return .success
            }
        }
        center.changePlaybackPositionCommand.isEnabled = true
        center.changePlaybackPositionCommand.addTarget { [weak self] event in
            guard let seek = event as? MPChangePlaybackPositionCommandEvent else { return .commandFailed }
            DispatchQueue.main.async { self?.player?.currentTime = seek.positionTime; self?.publish() }
            return .success
        }
        NotificationCenter.default.addObserver(self,selector:#selector(route(_:)),name:AVAudioSession.routeChangeNotification,object:session)
        NotificationCenter.default.addObserver(self,selector:#selector(interrupt(_:)),name:AVAudioSession.interruptionNotification,object:session)
        index = max(0,min(2,defaults.integer(forKey:"track")))
        loadTrack()
    }
    @objc func route(_ note: Notification) {
        guard let raw = note.userInfo?[AVAudioSessionRouteChangeReasonKey] as? UInt,
              AVAudioSession.RouteChangeReason(rawValue:raw) == .oldDeviceUnavailable else { return }
        DispatchQueue.main.async { self.transport(2) }
    }
    @objc func interrupt(_ note: Notification) {
        guard let raw = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
              AVAudioSession.InterruptionType(rawValue:raw) == .began else { return }
        DispatchQueue.main.async { self.transport(2) }
    }
    func loadTrack() {
        player?.stop()
        player = nil
        guard let url = Bundle.main.url(forResource:String(index),withExtension:"wav",subdirectory:"tracks") else { return }
        do {
            player = try AVAudioPlayer(contentsOf:url)
            player?.delegate = self
            player?.volume = gain
            defaults.set(index,forKey:"track")
        } catch { print(error) }
    }
    func transport(_ code: Int) {
        guard defaults.integer(forKey:"profile") != 0 || code == 2 else { return }
        if code == 3 { transport(player?.isPlaying == true ? 2 : 1); return }
        if code == 4 || code == 5 {
            index = (index + (code == 4 ? 1 : 2)) % 3
            loadTrack()
        }
        if code == 2 { player?.pause() }
        else {
            do {
                try AVAudioSession.sharedInstance().setActive(true)
                if player?.play() != true { send(96); return }
            } catch { send(96); return }
        }
        publish()
    }
    func audioPlayerDidFinishPlaying(_ player: AVAudioPlayer, successfully flag: Bool) {
        if flag { transport(4) } else { send(96) }
    }
    func publish() {
        guard let player else { return }
        var info: [String:Any] = [MPMediaItemPropertyTitle:titles[index], MPMediaItemPropertyArtist:"Lowline",
            MPMediaItemPropertyPlaybackDuration:player.duration,MPNowPlayingInfoPropertyElapsedPlaybackTime:player.currentTime,
            MPNowPlayingInfoPropertyPlaybackRate:player.isPlaying ? 1.0 : 0.0]
        if let cover = UIImage(contentsOfFile:Bundle.main.bundlePath+"/assets/music/"+covers[index]+".png") {
            info[MPMediaItemPropertyArtwork] = MPMediaItemArtwork(boundsSize:cover.size) { _ in cover }
        }
        MPNowPlayingInfoCenter.default().nowPlayingInfo = info
        send(95)
    }
    var query = ""
    var entry: String {
        get { mode == 0 ? query : defaults.string(forKey:"entry-\(read(12))") ?? "" }
        set {
            if mode == 0 { query = newValue }
            else { defaults.set(newValue,forKey:"entry-\(read(12))") }
        }
    }
    func editEntry() {
        guard let host, host.presentedViewController == nil else { return }
        let title = ["Find a track","Session intention","Your first habit"][mode]
        let alert = UIAlertController(title:title,message:nil,preferredStyle:.alert)
        alert.addTextField { field in
            field.text = self.entry
            field.placeholder = ["Track title","e.g. Read","e.g. Stretch"][self.mode]
            field.clearButtonMode = .whileEditing
            field.autocorrectionType = .no
        }
        let save = UIAlertAction(title:mode == 0 ? "Search" : "Save",style:.default) { _ in
            let raw = alert.textFields?.first?.text ?? ""
            self.entry = String(raw.trimmingCharacters(in:.whitespacesAndNewlines).prefix(16))
            self.send(97)
        }
        alert.addAction(UIAlertAction(title:"Cancel",style:.cancel))
        alert.addAction(save)
        alert.preferredAction = save
        host.present(alert,animated:true)
    }
    func volumeSheet() {
        guard let host else { return }
        let sheet = UIViewController()
        sheet.view.backgroundColor = .secondarySystemBackground
        #if targetEnvironment(simulator)
        let volume = UISlider()
        volume.value = gain
        volume.addAction(UIAction { [weak self,weak volume] _ in
            guard let self, let volume else { return }
            self.gain = volume.value
            self.player?.volume = self.gain
            self.send(95)
        },for:.valueChanged)
        #else
        let volume = MPVolumeView()
        #endif
        let title = UILabel()
        #if targetEnvironment(simulator)
        title.text = "Player volume · simulator"
        #else
        title.text = "Output volume"
        #endif
        title.font = .preferredFont(forTextStyle:.headline)
        let stack = UIStackView(arrangedSubviews:[title,volume])
        stack.axis = .vertical
        stack.spacing = 20
        stack.translatesAutoresizingMaskIntoConstraints = false
        sheet.view.addSubview(stack)
        NSLayoutConstraint.activate([stack.leadingAnchor.constraint(equalTo:sheet.view.leadingAnchor,constant:28),
            stack.trailingAnchor.constraint(equalTo:sheet.view.trailingAnchor,constant:-28),
            stack.centerYAnchor.constraint(equalTo:sheet.view.centerYAnchor),volume.heightAnchor.constraint(equalToConstant:44)])
        sheet.sheetPresentationController?.detents = [.custom { _ in 180 }]
        sheet.sheetPresentationController?.prefersGrabberVisible = true
        host.present(sheet,animated:true)
    }
    func schedule(_ delay: Int) {
        let center = UNUserNotificationCenter.current()
        notice = 1
        center.requestAuthorization(options:[.alert,.sound]) { granted,error in
            guard granted && error == nil else {
                DispatchQueue.main.async { self.notice = -1; self.send(95) }
                return
            }
            let content = UNMutableNotificationContent()
            content.title = Bundle.main.object(forInfoDictionaryKey:"CFBundleName") as? String ?? "Reminder"
            content.body = self.mode == 0 ? "Your listening break is ready." :
                self.mode == 1 ? "Take a breath and check your focus session." : "Time for a small step. Check in with your garden."
            let request = UNNotificationRequest(identifier:"checkin", content:content,
                trigger:UNTimeIntervalNotificationTrigger(timeInterval:Double(delay),repeats:false))
            center.add(request) { error in
                DispatchQueue.main.async { self.notice = error == nil ? 2 : -1; self.send(95) }
            }
        }
    }
    func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification,
                                withCompletionHandler completion: @escaping (UNNotificationPresentationOptions)->Void) {
        DispatchQueue.main.async { self.notice = 3; self.send(95) }
        completion([.banner,.list])
    }
    func userNotificationCenter(_ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse,
                                withCompletionHandler completion: @escaping ()->Void) {
        DispatchQueue.main.async { self.quickStart(); completion() }
    }
    func endActivity() {
        if let old = activity { Task { await old.end(nil,dismissalPolicy:.immediate) } }
        activity = nil
    }
    func timer(_ seconds: Int) {
        remaining = seconds < 0 ? left : 0
        defaults.set(remaining,forKey:"remaining")
        deadline = seconds > 0 ? Date.now.addingTimeInterval(Double(seconds)) : nil
        defaults.set(deadline,forKey:"deadline")
        guard let end = deadline else { endActivity(); return }
        let content = ActivityContent(state:TimerAttributes.ContentState(end:end),staleDate:end)
        if let old = activity { Task { await old.update(content) }; return }
        guard ActivityAuthorizationInfo().areActivitiesEnabled else { return }
        do {
            activity = try Activity.request(attributes:TimerAttributes(title:entry.isEmpty ? "Still · Focus" : entry),content:content)
        } catch { print("Live Activity:",error) }
    }
    var left: Int { deadline.map { max(0,Int(ceil($0.timeIntervalSinceNow))) } ?? remaining }
    func act(_ code: Int, _ value: Int) -> Int {
        switch code {
        case 1...5: transport(code)
        case 6: index = max(0,min(2,value)); loadTrack(); transport(1)
        case 7: gain = min(1,max(0,gain + Float(value)/100)); player?.volume = gain
        case 8: volumeSheet()
        case 9: player?.currentTime = max(0,min(47,(player?.currentTime ?? 0)+Double(value))); publish()
        case 10: schedule(value)
        case 11: timer(value)
        case 12:
            query = ""
            defaults.set(value,forKey:"profile")
            notice = 0
            UNUserNotificationCenter.current().removePendingNotificationRequests(withIdentifiers:["checkin"])
            if mode == 0 {
                index = read(14)
                loadTrack()
                MPNowPlayingInfoCenter.default().nowPlayingInfo = nil
            }
        case 13...20: defaults.set(value,forKey:key(code))
        case 22: editEntry()
        case 21: index = max(0,min(2,value)); loadTrack()
        default: return 0
        }
        return 1
    }
    func key(_ field: Int) -> String {
        let user = defaults.integer(forKey:"profile")
        let name = field == 16 ? "daily-\(Calendar.current.startOfDay(for:Date()).timeIntervalSince1970)" :
            [13:"plan",14:"preference",15:"saved",17:"total",18:"setup",19:"receipts",20:"theme"][field]!
        return "\(user)-\(name)"
    }
    func read(_ field: Int) -> Int {
        switch field {
        case 1: return index
        case 2: return player?.isPlaying == true ? 1 : 0
        case 3: return Int(player?.currentTime ?? 0)
        case 4: return Int((gain*100).rounded())
        case 5: return left
        case 6: return deadline == nil ? 0 : 1
        case 7: return activity?.activityState == .active ? 1 : 0
        case 8: return notice
        case 9: return Int(UIFont.preferredFont(forTextStyle:.body).pointSize)
        case 12: return defaults.integer(forKey:"profile")
        case 13...20: return defaults.integer(forKey:key(field))
        default: return 0
        }
    }
}
@_cdecl("ios_start") public func start(_ handle: Double) -> Double { Services.shared.start(handle) }
@_cdecl("ios_profile") public func profile() -> Double { Double(Services.shared.read(12)) }
@_cdecl("ios_action") public func action(_ code: Double,_ value: Double) -> Double { Double(Services.shared.act(Int(code),Int(value))) }
@_cdecl("ios_read") public func read(_ field: Double) -> Double { Double(Services.shared.read(Int(field))) }

@_cdecl("ios_text_byte") public func textByte(_ offset: Double) -> Double {
    let bytes = Services.shared.entry.utf8
    let i = Int(offset)
    if i < 0 { return Double(bytes.count) }
    guard i < bytes.count else { return 0 }
    return Double(bytes[bytes.index(bytes.startIndex,offsetBy:i)])
}
