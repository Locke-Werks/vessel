// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import SwiftUI

/// Vessel design tokens (docs/design/tokens/colors_and_type.css). Corners are
/// square or 2px; elevation is a red glow, never a neutral shadow.
enum SP {
    static let black = Color(red: 0, green: 0, blue: 0)
    static let red = Color(red: 1, green: 0, blue: 0)
    static let redDark = Color(red: 0.8, green: 0, blue: 0)
    static let white = Color.white
    static let surface = Color(red: 10 / 255, green: 10 / 255, blue: 10 / 255)
    static let elevated = Color(red: 20 / 255, green: 20 / 255, blue: 20 / 255)
    static let border = Color(red: 31 / 255, green: 31 / 255, blue: 31 / 255)
    static let gray600 = Color(red: 74 / 255, green: 74 / 255, blue: 74 / 255)
    static let gray400 = Color(red: 138 / 255, green: 138 / 255, blue: 138 / 255)
    static let gray200 = Color(red: 213 / 255, green: 213 / 255, blue: 213 / 255)
    static let success = Color(red: 0, green: 0.8, blue: 0.4)
    static let warning = Color(red: 1, green: 184 / 255, blue: 0)
    static let radius: CGFloat = 2

    static func eyebrow(_ s: String) -> some View {
        Text(s.uppercased())
            .font(.system(size: 11, weight: .semibold, design: .monospaced))
            .tracking(2)
            .foregroundStyle(red)
    }
}

struct SPButtonStyle: ButtonStyle {
    var primary = true
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 12, weight: .semibold, design: .monospaced))
            .tracking(1)
            .padding(.horizontal, 14)
            .padding(.vertical, 7)
            .foregroundStyle(primary ? SP.black : SP.white)
            .background(primary ? (configuration.isPressed ? SP.redDark : SP.red) : SP.elevated)
            .overlay(RoundedRectangle(cornerRadius: SP.radius).stroke(primary ? Color.clear : SP.border))
            .clipShape(RoundedRectangle(cornerRadius: SP.radius))
    }
}
