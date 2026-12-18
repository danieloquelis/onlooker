import OnlookerKit
import SwiftUI

/// The code the headset reads to pair, and a line saying where things stand.
/// Shown until a headset has read it, and again when asked. `leading` and
/// `trailing` sit at the bottom corners, where the camera bar has its side
/// buttons: the library and settings stay in reach while pairing.
struct PairView<Leading: View, Trailing: View>: View {
    let status: LiveStatus
    let profile: PhoneProfile
    let localNetwork: Permissions.State
    /// The camera has not tracked normally for a while: covered, or seeing
    /// too little to keep track of the phone.
    var cameraCantSee = false
    /// A headset whose package is too old is calling: the notice takes the
    /// place of the words above the code.
    var headsetNeedsUpdate = false
    /// Closes the code when pairing again. Nil on first pairing: there is
    /// nothing to go back to.
    var done: (() -> Void)?
    /// Pairing again has locked on the headset; the code is about to close.
    var linedUp = false
    @ViewBuilder var leading: Leading
    @ViewBuilder var trailing: Trailing

    var body: some View {
        ZStack {
            // At the very centre of the screen, not of the space left between
            // the text: `lever` is measured to the screen's centre (DESIGN.md,
            // "iPhone app"). The whole screen's width in points sets its size.
            GeometryReader { screen in
                code(screenWidthPoints: screen.size.width)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
            }
            .ignoresSafeArea()

            VStack(spacing: 0) {
                HStack {
                    Spacer()
                    if let done {
                        GlassTextButton(title: "Done", action: done)
                    }
                }
                .frame(height: 44)

                if headsetNeedsUpdate {
                    NoticeBanner.headsetNeedsUpdate
                        .padding(.top, 4)
                        .transition(.opacity)
                } else {
                    Text("Look at this code with the headset")
                        .font(.sectionTitle)
                        .multilineTextAlignment(.center)
                        .padding(.top, 4)
                    Text("Hold the phone still, screen facing the headset.")
                        .font(.detail)
                        .foregroundStyle(Palette.ink2)
                        .padding(.top, 8)
                }

                Spacer()

                statusLine
                    .padding(.bottom, Metrics.barBottomInset + Metrics.shutterSize + Self.statusGap)
            }
            .padding([.top, .horizontal], Metrics.screenPadding)
            .animation(.smooth(duration: 0.3), value: headsetNeedsUpdate)

            // The hint takes the shutter's place, between the corners.
            HStack(spacing: 0) {
                leading.frame(width: Metrics.barButtonSize, height: Metrics.barButtonSize)
                // Broken by hand: two even lines fit between the corners.
                Text(cameraCantSee ? "Uncover the back camera,\nor add light" : "Phone and headset\non the same Wi-Fi")
                    .font(.detail)
                    .foregroundStyle(Palette.ink2)
                    .multilineTextAlignment(.center)
                    .padding(.horizontal, 12)
                    .frame(maxWidth: .infinity)
                trailing.frame(width: Metrics.barButtonSize, height: Metrics.barButtonSize)
            }
            .frame(height: Metrics.shutterSize)
            .padding(.horizontal, Metrics.barSideInset)
            .padding(.bottom, Metrics.barBottomInset)
            .frame(maxHeight: .infinity, alignment: .bottom)
        }
    }

    /// Between the status line and the bottom row, as in the mockup.
    private static var statusGap: CGFloat { 18 }

    /// The code at its stated size, on white with a quiet margin.
    @ViewBuilder private func code(screenWidthPoints: CGFloat) -> some View {
        let width = CGFloat(Double(Tuning.qrMillimetres)
            * profile.pointsPerMillimetre(screenWidthPoints: Double(screenWidthPoints)))
        let margin = width * 0.12
        ZStack {
            if let url = status.pairingURL {
                QRCodeView(text: url, width: width)
            } else {
                Glyph.qr.view(size: width * 0.4).foregroundStyle(.black.opacity(0.2))
            }
        }
        .frame(width: width + 2 * margin, height: width + 2 * margin)
        .background {
            // The shadow on the card alone: on the code, each module would
            // cast grey onto the white and lower its contrast.
            RoundedRectangle(cornerRadius: 44, style: .continuous)
                .fill(.white)
                .shadow(color: .black.opacity(0.45), radius: 30, y: 30)
        }
    }

    private var statusLine: some View {
        HStack(spacing: 12) {
            PulsingDot(colour: statusColour,
                       pulses: (status.link == .waiting || status.headsetPairing?.stage == .liningUp)
                           && !cameraCantSee && !linedUp)
            Text(statusText).font(.outfit(15, .medium))
        }
        .padding(.leading, 14)
        .padding(.trailing, 18)
        .frame(height: Metrics.chipHeight)
        .glassChip()
        .accessibilityElement(children: .combine)
    }

    private var statusText: LocalizedStringKey {
        if localNetwork == .denied { return "Local network access is off" }
        if status.link == .noNetwork { return "Join a Wi-Fi network" }
        if linedUp { return "Lined up" }
        if cameraCantSee { return "The camera can't see enough" }
        if status.isPaired, let pairing = status.headsetPairing {
            switch pairing.stage {
            case .liningUp: return "Lining up · hold still"
            // Pairing again, before the headset has seen the code enough.
            case .locked where done != nil: return "Waiting for the headset to see the code"
            case .waiting, .locked: return "Headset found · hold still"
            }
        }
        return switch status.link {
        case .noNetwork: "Join a Wi-Fi network"
        case .waiting: "Looking for the headset"
        case .connected: "Headset found · hold still"
        case .receiving: "Headset found"
        }
    }

    private var statusColour: Color {
        if localNetwork == .denied || cameraCantSee { return Palette.warning }
        return switch status.link {
        case .noNetwork: Palette.warning
        case .waiting: Palette.brand
        case .connected, .receiving: Palette.live
        }
    }
}

extension PairView where Leading == EmptyView, Trailing == EmptyView {
    /// Without the corner buttons (previews).
    init(status: LiveStatus, profile: PhoneProfile, localNetwork: Permissions.State,
         cameraCantSee: Bool = false, headsetNeedsUpdate: Bool = false, done: (() -> Void)? = nil,
         linedUp: Bool = false) {
        self.init(status: status, profile: profile, localNetwork: localNetwork, cameraCantSee: cameraCantSee,
                  headsetNeedsUpdate: headsetNeedsUpdate, done: done, linedUp: linedUp,
                  leading: { EmptyView() }, trailing: { EmptyView() })
    }
}

/// A dot with a ring that spreads out from it while something is awaited.
struct PulsingDot: View {
    let colour: Color
    let pulses: Bool
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @State private var spread = false

    var body: some View {
        ZStack {
            if pulses && !reduceMotion {
                Circle().fill(colour)
                    .scaleEffect(spread ? 2.6 : 1)
                    .opacity(spread ? 0 : 0.6)
                    .animation(.easeOut(duration: 1.6).repeatForever(autoreverses: false), value: spread)
            }
            Circle().fill(colour)
        }
        .frame(width: 10, height: 10)
        .onAppear { spread = true }
    }
}

#Preview("First pairing") {
    PairView(status: .preview(.waiting), profile: PhoneProfile.known[0], localNetwork: .allowed)
        .foregroundStyle(Palette.ink)
        .background(DemoScene().blur(radius: 12))
}

#Preview("Camera can't see") {
    PairView(status: .preview(.waiting), profile: PhoneProfile.known[0], localNetwork: .allowed, cameraCantSee: true)
        .foregroundStyle(Palette.ink)
        .background(DemoScene().blur(radius: 12))
}

#Preview("Headset needs an update") {
    PairView(status: .preview(.waiting), profile: PhoneProfile.known[0], localNetwork: .allowed, headsetNeedsUpdate: true)
        .foregroundStyle(Palette.ink)
        .background(DemoScene().blur(radius: 12))
}

#Preview("Pair again") {
    PairView(status: .preview(), profile: PhoneProfile.known[0], localNetwork: .allowed, done: {})
        .foregroundStyle(Palette.ink)
        .background(Palette.background)
}
