// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import SwiftUI
import VesselCore

/// Per-host stream and encoder settings. Opened from the host list to edit,
/// or in front of a connection, where the primary action connects with
/// whatever is on screen.
struct StreamSettingsSheet: View {
    @EnvironmentObject var model: AppModel
    let request: SettingsRequest
    @State private var s: StreamSettings
    @State private var ask: Bool
    private let auto: StreamConfig
    private let key: String

    init(request: SettingsRequest) {
        self.request = request
        let key: String
        if let id = request.host.info?.uniqueId, !id.isEmpty { key = id } else { key = request.host.endpoint.address }
        self.key = key
        let store = StreamSettingsStore()
        _s = State(initialValue: store.settings(for: key))
        _ask = State(initialValue: store.askBeforeConnect(key))
        auto = DisplayProfile.automaticConfig()
    }

    private var info: ServerInfo? { request.host.info }
    private var encoderOptions: Bool { info?.vesselEncoderOptions ?? false }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            VStack(alignment: .leading, spacing: 6) {
                SP.eyebrow(request.host.endpoint.name)
                Text("Stream settings").font(.system(size: 22, weight: .bold)).foregroundStyle(SP.white)
                Text(request.app.map { "Applied when \($0.title) connects. Saved for this host." }
                     ?? "Saved for this host and applied at the next connection.")
                    .font(.system(size: 11)).foregroundStyle(SP.gray400)
            }
            .padding([.horizontal, .top], 28)
            .padding(.bottom, 16)

            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    presets
                    streamSection
                    encoderSection
                }
                .padding(.horizontal, 28)
                .padding(.bottom, 20)
            }

            Rectangle().fill(SP.border).frame(height: 1)
            footer.padding(.horizontal, 28).padding(.vertical, 16)
        }
        .frame(width: 600, height: 680)
        .background(SP.black)
    }

    // MARK: Presets

    private var presets: some View {
        let current = StreamPreset.matching(s)
        return VStack(alignment: .leading, spacing: 8) {
            HStack {
                SP.eyebrow("Preset")
                Spacer()
                Text(current?.title ?? "Custom")
                    .font(.system(size: 11, design: .monospaced)).foregroundStyle(SP.gray200)
            }
            HStack(spacing: 1) {
                ForEach(StreamPreset.allCases, id: \.self) { p in
                    Button { s = p.settings } label: {
                        VStack(alignment: .leading, spacing: 4) {
                            Text(p.title).font(.system(size: 13, weight: .semibold))
                                .foregroundStyle(current == p ? SP.white : SP.gray200)
                            Text(p.summary).font(.system(size: 10)).foregroundStyle(SP.gray400)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                        .frame(maxWidth: .infinity, minHeight: 64, alignment: .topLeading)
                        .padding(10)
                        .background(current == p ? SP.elevated : SP.surface)
                        .overlay(Rectangle().fill(current == p ? SP.red : .clear).frame(height: 2), alignment: .top)
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                }
            }
        }
    }

    // MARK: Stream

    private static let resolutions: [(Int, Int)] = [(1280, 720), (1920, 1080), (2560, 1440), (3840, 2160)]

    private enum ResolutionChoice: Hashable { case auto, fixed(Int, Int), custom }

    private var resolutionChoice: Binding<ResolutionChoice> {
        Binding(
            get: {
                guard let w = s.width, let h = s.height else { return .auto }
                return Self.resolutions.contains { $0 == (w, h) } ? .fixed(w, h) : .custom
            },
            set: { c in
                switch c {
                case .auto: s.width = nil; s.height = nil
                case let .fixed(w, h): s.width = w; s.height = h
                case .custom: if s.width == nil { s.width = auto.width; s.height = auto.height }
                }
            })
    }

    private var streamSection: some View {
        VStack(alignment: .leading, spacing: 1) {
            SP.eyebrow("Stream").padding(.bottom, 8)

            KnobRow(title: "Resolution",
                    help: "Fewer pixels is less work for the host GPU and the network. Auto fits the stream to this display.") {
                VStack(alignment: .trailing, spacing: 6) {
                    Picker("Resolution", selection: resolutionChoice) {
                        Text("Auto (\(auto.width) x \(auto.height))").tag(ResolutionChoice.auto)
                        ForEach(Self.resolutions, id: \.0) { r in
                            Text("\(r.0) x \(r.1)").tag(ResolutionChoice.fixed(r.0, r.1))
                        }
                        Text("Custom").tag(ResolutionChoice.custom)
                    }
                    if resolutionChoice.wrappedValue == .custom {
                        HStack(spacing: 6) {
                            NumberField(value: Binding(get: { s.width ?? auto.width }, set: { s.width = $0 }))
                            Text("x").font(.system(size: 11)).foregroundStyle(SP.gray400)
                            NumberField(value: Binding(get: { s.height ?? auto.height }, set: { s.height = $0 }))
                        }
                    }
                }
            }

            KnobRow(title: "Frame rate",
                    help: "Lower rates halve the encoding work at the cost of smoother motion. Display max follows this screen.") {
                Picker("Frame rate", selection: $s.fps) {
                    Text("Display max (\(auto.fps))").tag(Int?.none)
                    ForEach(StreamSettings.fpsChoices, id: \.self) { Text("\($0) fps").tag(Int?.some($0)) }
                }
            }

            KnobRow(title: "Bitrate",
                    help: "Higher looks sharper but needs a faster network. Lower it if the picture stutters or freezes.") {
                VStack(alignment: .trailing, spacing: 6) {
                    Picker("Bitrate", selection: Binding(
                        get: { s.bitrateKbps == nil },
                        set: { s.bitrateKbps = $0 ? nil : (s.bitrateKbps ?? auto.bitrateKbps) })) {
                        Text("Auto (\(auto.bitrateKbps / 1000) Mbps)").tag(true)
                        Text("Manual").tag(false)
                    }
                    if let kbps = s.bitrateKbps {
                        HStack(spacing: 8) {
                            Slider(value: Binding(
                                get: { Double(kbps) / 1000 },
                                set: { s.bitrateKbps = Int($0.rounded()) * 1000 }),
                                   in: Double(StreamSettings.bitrateRangeKbps.lowerBound / 1000)...Double(StreamSettings.bitrateRangeKbps.upperBound / 1000))
                                .tint(SP.red)
                            Text("\(kbps / 1000) Mbps")
                                .font(.system(size: 11, design: .monospaced)).foregroundStyle(SP.gray200)
                                .frame(width: 70, alignment: .trailing)
                        }
                    }
                }
            }

            KnobRow(title: "Codec",
                    help: codecHelp) {
                Picker("Codec", selection: $s.codec) {
                    ForEach(codecChoices, id: \.0) { c in Text(c.1).tag(c.0) }
                }
            }

            KnobRow(title: "Chroma",
                    help: "4:4:4 keeps small text and coloured edges crisp. 4:2:0 is cheaper to encode and decode, and fine for video. HEVC only.") {
                Picker("Chroma", selection: $s.fullChroma) {
                    Text("4:4:4").tag(true)
                    Text("4:2:0").tag(false)
                }
                .pickerStyle(.segmented)
            }

            KnobRow(title: "HDR",
                    help: auto.allowHDR
                        ? "Used when the host and the app support it. Off saves some bandwidth and encoder work."
                        : "This display does not report HDR, so the stream stays SDR either way.") {
                Picker("HDR", selection: $s.hdr) {
                    Text("On").tag(true)
                    Text("Off").tag(false)
                }
                .pickerStyle(.segmented)
            }

            KnobRow(title: "Color range",
                    help: "Limited is the video standard and the safe choice. Full gives slightly deeper blacks if both ends agree.") {
                Picker("Color range", selection: $s.fullRange) {
                    Text("Limited").tag(false)
                    Text("Full").tag(true)
                }
                .pickerStyle(.segmented)
            }

            KnobRow(title: "Color space",
                    help: "Auto picks Rec.709, or Rec.2020 for HDR. Change it only if colours look washed out or oversaturated.") {
                Picker("Color space", selection: $s.colorSpace) {
                    Text("Auto").tag(ColorSpaceChoice.auto)
                    Text("Rec.601").tag(ColorSpaceChoice.rec601)
                    Text("Rec.709").tag(ColorSpaceChoice.rec709)
                    Text("Rec.2020").tag(ColorSpaceChoice.rec2020)
                }
            }
        }
    }

    private var codecChoices: [(CodecPreference, String)] {
        var out: [(CodecPreference, String)] = [(.auto, "Auto"), (.h264, "H.264")]
        if info?.supportsHEVC ?? true { out.append((.hevc, "HEVC")) }
        if AV1.hardwareDecodeSupported && (info?.supportsAV1 ?? false) { out.append((.av1, "AV1")) }
        if !out.contains(where: { $0.0 == s.codec }) { out.append((s.codec, "\(s.codec.rawValue.uppercased()) (unavailable)")) }
        return out
    }

    private var codecHelp: String {
        var t = "H.264 is the cheapest to encode on older GPUs. HEVC and AV1 look better at the same bitrate."
        if !AV1.hardwareDecodeSupported { t += " This Mac cannot decode AV1 in hardware." }
        else if !(info?.supportsAV1 ?? false) { t += " This host does not offer AV1." }
        return t
    }

    // MARK: Encoder

    @ViewBuilder
    private var encoderSection: some View {
        VStack(alignment: .leading, spacing: 1) {
            SP.eyebrow("Encoder").padding(.bottom, 8)
            if !encoderOptions {
                Text("This host does not accept encoder overrides. It uses its own encoder settings.")
                    .font(.system(size: 11)).foregroundStyle(SP.gray400)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(12).background(SP.surface)
            } else {
                KnobRow(title: "Rate control",
                        help: "Constant bitrate holds the rate steady, which suits a busy network. Variable saves bandwidth on still screens.") {
                    Picker("Rate control", selection: $s.encoder.rateControl) {
                        Text("Host default").tag(EncoderOverrides.RateControl?.none)
                        Text("CBR").tag(EncoderOverrides.RateControl?.some(.cbr))
                        Text("VBR").tag(EncoderOverrides.RateControl?.some(.vbr))
                    }
                }
                KnobRow(title: "Encoder preset",
                        help: "Lower is faster and lighter on the GPU. Higher looks better at the same bitrate but costs more GPU time.") {
                    Picker("Encoder preset", selection: $s.encoder.preset) {
                        Text("Host default").tag(Int?.none)
                        ForEach(Array(EncoderOverrides.presetRange), id: \.self) { p in
                            Text(p == 1 ? "1 (fastest)" : p == 7 ? "7 (best)" : "\(p)").tag(Int?.some(p))
                        }
                    }
                }
                KnobRow(title: "Keyframe interval",
                        help: "Frames between full keyframes. Shorter recovers faster from packet loss but spends more bitrate. Infinite sends one only when needed.") {
                    Picker("Keyframe interval", selection: $s.encoder.gop) {
                        Text("Host default").tag(Int?.none)
                        Text("Infinite").tag(Int?.some(0))
                        ForEach(Self.options([30, 60, 120, 240, 600], current: s.encoder.gop), id: \.self) {
                            Text("\($0) frames").tag(Int?.some($0))
                        }
                    }
                }
                KnobRow(title: "Two-pass",
                        help: "An extra analysis pass spends bits more wisely. Quarter resolution is a cheaper version. Off is lightest on the GPU.") {
                    Picker("Two-pass", selection: $s.encoder.twoPass) {
                        Text("Host default").tag(EncoderOverrides.TwoPass?.none)
                        Text("Off").tag(EncoderOverrides.TwoPass?.some(.off))
                        Text("Quarter").tag(EncoderOverrides.TwoPass?.some(.quarter))
                        Text("Full").tag(EncoderOverrides.TwoPass?.some(.full))
                    }
                }
                KnobRow(title: "Adaptive quantization",
                        help: "Moves detail to where the eye notices it. Costs some GPU time; turn it off on a struggling GPU.") {
                    Picker("Adaptive quantization", selection: $s.encoder.adaptiveQuantization) {
                        Text("Host default").tag(Bool?.none)
                        Text("On").tag(Bool?.some(true))
                        Text("Off").tag(Bool?.some(false))
                    }
                }
                KnobRow(title: "VBV buffer",
                        help: "How far one frame may exceed the average size. Smaller keeps latency and spikes down; larger keeps keyframes sharper.") {
                    Picker("VBV buffer", selection: $s.encoder.vbvPercent) {
                        Text("Host default").tag(Int?.none)
                        ForEach(Self.options([50, 100, 150, 200, 300, 400], current: s.encoder.vbvPercent), id: \.self) {
                            Text("\($0)%").tag(Int?.some($0))
                        }
                    }
                }
                KnobRow(title: "Slices",
                        help: "Splits each frame so parts can be encoded and decoded in parallel. More slices cost a little quality.") {
                    Picker("Slices", selection: $s.encoder.slices) {
                        Text("Host default").tag(Int?.none)
                        ForEach(Array(EncoderOverrides.slicesRange), id: \.self) { Text("\($0)").tag(Int?.some($0)) }
                    }
                }
                KnobRow(title: "Minimum QP",
                        help: "Caps how much detail the encoder may spend on easy frames, which smooths bitrate spikes. Higher saves more bandwidth.") {
                    Picker("Minimum QP", selection: $s.encoder.minQP) {
                        Text("Host default").tag(Int?.none)
                        Text("Unset").tag(Int?.some(0))
                        ForEach(Self.options([10, 15, 18, 20, 24, 28, 32], current: s.encoder.minQP), id: \.self) {
                            Text("\($0)").tag(Int?.some($0))
                        }
                    }
                }
            }
        }
    }

    /// The fixed choices, plus a saved value that is not among them, so a
    /// picker never shows an empty selection.
    private static func options(_ base: [Int], current: Int?) -> [Int] {
        guard let current, current != 0, !base.contains(current) else { return base }
        return (base + [current]).sorted()
    }

    // MARK: Footer

    private var footer: some View {
        HStack(spacing: 10) {
            Toggle(isOn: $ask) {
                Text("Show before connecting").font(.system(size: 11)).foregroundStyle(SP.gray200)
            }
            #if os(macOS)
            .toggleStyle(.checkbox)
            #else
            .fixedSize()
            .tint(SP.red)
            #endif
            Spacer()
            Button("RESET TO DEFAULTS") { s = StreamSettings() }
                .buttonStyle(SPButtonStyle(primary: false))
            Button("CANCEL") { model.settingsRequest = nil }
                .buttonStyle(SPButtonStyle(primary: false))
                .keyboardShortcut(.cancelAction)
            Button(request.app == nil ? "SAVE" : "CONNECT") { commit() }
                .buttonStyle(SPButtonStyle())
                .keyboardShortcut(.defaultAction)
        }
    }

    private func commit() {
        model.settingsStore.save(s, for: key)
        model.settingsStore.setAskBeforeConnect(ask, for: key)
        model.settingsRequest = nil
        if let app = request.app { model.connect(app, on: request.host) }
    }
}

private struct KnobRow<Control: View>: View {
    let title: String
    let help: String
    @ViewBuilder let control: Control

    var body: some View {
        HStack(alignment: .top, spacing: 16) {
            VStack(alignment: .leading, spacing: 3) {
                Text(title).font(.system(size: 13, weight: .semibold)).foregroundStyle(SP.white)
                Text(help).font(.system(size: 11)).foregroundStyle(SP.gray400)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 8)
            control
                .labelsHidden()
                .frame(width: 220, alignment: .trailing)
        }
        .padding(12)
        .background(SP.surface)
    }
}

private struct NumberField: View {
    @Binding var value: Int

    var body: some View {
        TextField("", value: $value, format: .number.grouping(.never))
            .textFieldStyle(.plain)
            .font(.system(size: 12, design: .monospaced))
            .multilineTextAlignment(.trailing)
            .frame(width: 64)
            .padding(5)
            .background(SP.elevated)
            .overlay(RoundedRectangle(cornerRadius: SP.radius).stroke(SP.border))
    }
}
