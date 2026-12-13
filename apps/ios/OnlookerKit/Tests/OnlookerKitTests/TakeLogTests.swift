import Foundation
import Testing
@testable import OnlookerKit

struct TakeLogTests {
    @Test func writesOneJSONObjectALine() throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: "takelog-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: folder) }
        let log = try #require(TakeLog(folder: folder))
        log.write("start", at: 12.5, ["core": "0.1.0", "model": "iPhone16,1"])
        log.write("picture", at: 13.25, ["for": 13.2, "recording": true])
        log.write("counts", ["frames": 60, "dropped": UInt64(2), "note": "a \"quoted\" word"])

        let lines = try String(contentsOf: log.url, encoding: .utf8).split(separator: "\n")
        #expect(lines.count == 3)
        let objects = try lines.map { try #require(JSONSerialization.jsonObject(with: Data($0.utf8)) as? [String: Any]) }
        #expect(objects[0]["t"] as? String == "start")
        #expect(objects[0]["pt"] as? Double == 12.5)
        #expect(objects[1]["for"] as? Double == 13.2)
        #expect(objects[1]["recording"] as? Bool == true)
        #expect(objects[2]["frames"] as? Int == 60)
        #expect(objects[2]["note"] as? String == "a \"quoted\" word")
    }
}
