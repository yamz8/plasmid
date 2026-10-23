import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A button in the theme's accent and the window's corners. The primary one
// is filled with the accent; the rest are flat. The fill is the button's
// background rather than `highlighted`, because a DialogButtonBox turns
// `highlighted` off, and a highlighted button always draws white text, which
// can't be read on a light accent like Omarchy's default yellow.
Button {
    property bool primary: false

    flat: !primary
    Material.background: primary ? theme.accent : undefined
    Material.foreground: primary ? theme.accentForeground : undefined
    Material.roundedScale: theme.radius
}
