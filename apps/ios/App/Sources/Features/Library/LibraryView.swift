import OnlookerKit
import SwiftUI

/// The photos and videos taken, newest first.
struct LibraryView: View {
    enum Filter: Hashable, CaseIterable {
        case all, photos, videos
        var title: LocalizedStringKey {
            switch self {
            case .all: "All"
            case .photos: "Photos"
            case .videos: "Videos"
            }
        }
    }

    let library: MediaLibrary
    let permissions: Permissions
    @State private var items: [MediaItem] = []
    @State private var filter = Filter.all
    @State private var opened: MediaItem?
    @Environment(\.dismiss) private var dismiss

    private let columns = [GridItem(.adaptive(minimum: 110), spacing: 4)]

    var body: some View {
        NavigationStack {
            ScrollView {
                if shown.isEmpty {
                    VStack(spacing: 12) {
                        Tile(glyph: .photos, tone: .glass, size: 64)
                        Text("Nothing yet").font(.sectionTitle)
                        Text("Photos and videos you take show up here.")
                            .font(.bodyText).foregroundStyle(Palette.ink2).multilineTextAlignment(.center)
                    }
                    .padding(.horizontal, Metrics.screenPadding)
                    .padding(.top, 120)
                } else {
                    LazyVGrid(columns: columns, spacing: 4) {
                        ForEach(shown) { item in
                            Button { opened = item } label: { Thumbnail(item: item, library: library) }
                                .buttonStyle(.plain)
                        }
                    }
                    .padding(.horizontal, 4)
                }
            }
            .safeAreaInset(edge: .top) {
                Picker("Show", selection: $filter) {
                    ForEach(Filter.allCases, id: \.self) { Text($0.title) }
                }
                .pickerStyle(.segmented)
                .padding(.horizontal, 16)
                .padding(.vertical, 8)
            }
            .navigationTitle("Library")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) { DoneButton { dismiss() } }
            }
            .background(Palette.background)
        }
        .onAppear(perform: reload)
        .sheet(item: $opened, onDismiss: reload) { item in
            MediaViewer(item: item, library: library, permissions: permissions)
        }
    }

    private var shown: [MediaItem] {
        switch filter {
        case .all: items
        case .photos: items.filter { $0.kind == .photo }
        case .videos: items.filter { $0.kind == .video }
        }
    }

    private func reload() { items = library.items() }
}

private struct Thumbnail: View {
    let item: MediaItem
    let library: MediaLibrary
    @State private var image: CGImage?

    var body: some View {
        Color.white.opacity(0.08)
            .aspectRatio(3 / 4, contentMode: .fill)
            .overlay {
                if let image { Image(decorative: image, scale: 1).resizable().scaledToFill() }
            }
            .overlay(alignment: .bottomLeading) {
                if item.kind == .video {
                    Glyph.video.view(size: 16).foregroundStyle(.white).shadow(radius: 2).padding(6)
                }
            }
            .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
            .accessibilityElement()
            .accessibilityLabel(item.kind == .photo ? "Photo" : "Video")
            .accessibilityValue(item.date.formatted(date: .abbreviated, time: .shortened))
            .task { image = await library.thumbnail(of: item, size: 360) }
    }
}
