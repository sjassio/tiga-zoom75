import Foundation

// MARK: - Logging

let logURL: URL = {
    let dir = FileManager.default.homeDirectoryForCurrentUser
        .appendingPathComponent("Library/Logs/TigaDisplay")
    try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
    let url = dir.appendingPathComponent("last.log")
    FileManager.default.createFile(atPath: url.path, contents: nil)
    return url
}()
let logHandle = try? FileHandle(forWritingTo: logURL)
let startTime = Date()

func log(_ message: String) {
    let line = String(format: "[%7.3f] %@\n", Date().timeIntervalSince(startTime), message)
    logHandle?.write(line.data(using: .utf8)!)
    FileHandle.standardOutput.write(line.data(using: .utf8)!)
}

func finish(_ code: Int32, _ message: String) -> Never {
    log(message)
    log("exit \(code)")
    try? logHandle?.synchronize()
    exit(code)
}

