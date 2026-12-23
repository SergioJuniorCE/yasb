import QtQuick
import Yasb.Bar

Text {
    required property BarBase bar
    text: bar.theme.colors.accent.toString()
}
