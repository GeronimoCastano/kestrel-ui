import Foundation
import FoundationModels

// Read-only SDK probe: no inference request, model download or settings change.
@main
struct NativeModelProbe {
    static func main() throws {
        var result: [String: Any] = [
            "platform": "macos", "api": "FoundationModels.SystemLanguageModel",
            "scope": "availability_probe_only_no_framework_binding",
            "inference_requested": false,
        ]
        if #available(macOS 26.0, *) {
            switch SystemLanguageModel.default.availability {
            case .available:
                result["available_now"] = true
                result["reason"] = "available"
            case .unavailable(let reason):
                result["available_now"] = false
                result["reason"] = String(describing: reason)
            }
        } else {
            result["available_now"] = false
            result["reason"] = "unsupported_os_version"
        }
        let data = try JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys])
        FileHandle.standardOutput.write(data)
        FileHandle.standardOutput.write(Data([10]))
    }
}
