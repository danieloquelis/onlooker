import SwiftUI

/// Something the person should know, in a banner under the top bar: never
/// a sheet, so filming, the library and settings go on beneath it.
struct NoticeBanner: View {
    let title: LocalizedStringKey
    let message: LocalizedStringKey
    /// Nil where showing the code again would not help.
    var pairAgain: (() -> Void)?
    /// Nil where keeping on as things are makes no sense.
    var dismiss: (() -> Void)?

    var body: some View {
        HStack(alignment: .center, spacing: 12) {
            Tile(glyph: .alert, tone: .warn, size: 36)
            VStack(alignment: .leading, spacing: 2) {
                Text(title).font(.outfit(15, .semibold)).lineLimit(1)
                Text(message)
                    .font(.detail)
                    .foregroundStyle(Palette.ink2)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 4)
            if let pairAgain {
                Button("Pair again", action: pairAgain)
                    .font(.outfit(15, .semibold))
                    .foregroundStyle(Palette.ink)
                    .buttonStyle(.plain)
                    .padding(.horizontal, 12)
                    .frame(height: 34)
                    .background(.white.opacity(0.16), in: Capsule())
            }
            if let dismiss {
                Button(action: dismiss) {
                    Glyph.close.view(size: 14).foregroundStyle(Palette.ink2).frame(width: 28, height: 34)
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Keep filming")
            }
        }
        .padding(.leading, 10)
        .padding(.trailing, 8)
        .padding(.vertical, 10)
        .foregroundStyle(Palette.ink)
        .glass(in: RoundedRectangle(cornerRadius: 22, style: .continuous))
        .accessibilityElement(children: .contain)
    }
}

extension NoticeBanner {
    /// A headset whose package is too old for this app is calling. It comes
    /// before any other notice: nothing works with that headset until its
    /// app is updated, and the code would not help.
    static var headsetNeedsUpdate: NoticeBanner {
        NoticeBanner(title: "Headset needs an update", message: "Update the Onlooker package in its app.")
    }
}
