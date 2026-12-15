import AVKit
import OnlookerKit
import SwiftUI

/// One photo or video: look at it, share it, save it to Photos, delete it.
struct MediaViewer: View {
    let item: MediaItem
    let library: MediaLibrary
    let permissions: Permissions
    @State private var player: AVPlayer?
    @State private var message: LocalizedStringKey?
    @State private var confirmsDelete = false
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ZStack {
                Color.black.ignoresSafeArea()
                switch item.kind {
                case .photo:
                    if let image = UIImage(contentsOfFile: item.url.path) {
                        Image(uiImage: image).resizable().scaledToFit()
                            .accessibilityLabel("Photo")
                    }
                case .video:
                    VideoPlayer(player: player)
                        // Heard with the silent switch on: OnlookerKit's SoundSession.
                        .onAppear { player = AVPlayer(url: item.url); player?.play() }
                        .onDisappear { player?.pause() }
                }
            }
            .navigationTitle(item.date.formatted(date: .abbreviated, time: .shortened))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button { dismiss() } label: { Text("Close").font(.label) }
                }
                ToolbarItemGroup(placement: .bottomBar) {
                    ShareLink(item: item.url) { Label("Share", systemImage: "square.and.arrow.up") }
                    Spacer()
                    Button { Task { await saveToPhotos() } } label: {
                        Label("Save to Photos", systemImage: "photo.badge.plus")
                    }
                    Spacer()
                    Button(role: .destructive) { confirmsDelete = true } label: {
                        Label("Delete", systemImage: "trash")
                    }
                }
            }
            .overlay(alignment: .top) {
                if let message {
                    Text(message).font(.label).padding(.horizontal, 16).frame(height: 40).glassChip().padding(.top, 8)
                        .transition(.move(edge: .top).combined(with: .opacity))
                }
            }
            .animation(.smooth, value: message != nil)
            .confirmationDialog("Delete this from Onlooker?", isPresented: $confirmsDelete, titleVisibility: .visible) {
                Button("Delete", role: .destructive) {
                    try? library.delete(item)
                    dismiss()
                }
            } message: {
                Text("Copies already saved to Photos stay there.")
            }
        }
    }

    private func saveToPhotos() async {
        do {
            try await PhotosExport.save(item, permissions: permissions)
            await show("Saved to Photos")
        } catch PhotosExport.Failure.notAllowed {
            await show("Photos access is off. Turn it on in Settings.")
        } catch {
            await show("Couldn't save to Photos")
        }
    }

    private func show(_ text: LocalizedStringKey) async {
        message = text
        try? await Task.sleep(for: .seconds(2))
        message = nil
    }
}
