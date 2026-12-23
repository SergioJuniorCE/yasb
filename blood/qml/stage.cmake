# Copy only the upstream QML needed by this renderer. Leave the Python checkout intact.
if(NOT DEFINED DEST)
    message(FATAL_ERROR "Set DEST to the ui directory beside the executable")
endif()
set(source "${CMAKE_CURRENT_LIST_DIR}/../../src/core/qml/Yasb")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/ui/" DESTINATION "${DEST}")
file(WRITE "${DEST}/Yasb/Widgets/qmldir" "module Yasb.Widgets\n")
foreach(folder Themes Widgets/Cpu Widgets/Memory Widgets/PowerPlan Widgets/Volume Widgets/Microphone Widgets/Disk Widgets/Battery
               Widgets/NetworkTraffic Widgets/Language Widgets/Clock Widgets/ActiveWindow Widgets/Bin
               Widgets/Gpu Widgets/Media Widgets/Weather Widgets/Github Widgets/ServerMonitor Widgets/GlazewmWorkspaces
               Widgets/PowerMenu Widgets/WindowSwitcher Widgets/Taskbar Widgets/Systray Widgets/WindowsDesktops Widgets/Brightness
               Widgets/Dnd Widgets/Launchpad Widgets/KomorebiWorkspaces Widgets/Obs
               Widgets/Network Widgets/Bluetooth Widgets/Notifications Widgets/Updates Widgets/AudioVisualizer Widgets/Logitech Widgets/Wallpapers Widgets/QuickLaunch)
    file(COPY "${source}/${folder}/" DESTINATION "${DEST}/Yasb/${folder}")
    if(folder MATCHES "^Widgets/(.+)")
        file(APPEND "${DEST}/Yasb/Widgets/qmldir" "${CMAKE_MATCH_1} 1.0 ${CMAKE_MATCH_1}/${CMAKE_MATCH_1}.qml\n")
    endif()
endforeach()
file(WRITE "${DEST}/Yasb/Common/qmldir" "module Yasb.Common\n")
foreach(name BackdropPopup PopupWindow LoadingLine)
    file(COPY "${source}/Common/${name}.qml" DESTINATION "${DEST}/Yasb/Common")
    file(APPEND "${DEST}/Yasb/Common/qmldir" "${name} 1.0 ${name}.qml\n")
endforeach()
foreach(name Bar WidgetSlot)
    file(COPY "${source}/Bar/${name}.qml" DESTINATION "${DEST}/Yasb/Bar")
endforeach()
# Qt 6.10 rejects the mutual BarBase / WidgetSlot type reference accepted by upstream's Qt.
file(READ "${source}/Bar/BarBase.qml" base)
string(REPLACE "list<WidgetSlot>" "list<Item>" base "${base}")
string(REPLACE "slot: WidgetSlot" "slot: Item" base "${base}")
file(WRITE "${DEST}/Yasb/Bar/BarBase.qml" "${base}")
# The preview can read energy saver status. Leave mode changes to Windows Settings.
file(READ "${source}/Widgets/Battery/Battery.qml" battery)
string(FIND "${battery}" "                            ComboBox {" start)
string(FIND "${battery}" "                        PopupText {\n                            objectName: \"powerDetail\"" end)
if(start LESS 0 OR end LESS start)
    message(FATAL_ERROR "The upstream Battery controls have changed")
endif()
string(SUBSTRING "${battery}" 0 ${start} before)
string(SUBSTRING "${battery}" ${end} -1 after)
set(battery "${before}                        }\n\n${after}")
string(REPLACE "PowerModes.refresh()" "" battery "${battery}")
string(REPLACE "PowerModes.error" "\"\"" battery "${battery}")
string(REPLACE "EnergySaver.active" "Blood.state.saver" battery "${battery}")
string(REPLACE "Switch {\n                        objectName: \"energySaver\"" "Button {\n                        text: qsTr(\"Settings\")" battery "${battery}")
string(REPLACE "EnergySaver.setActive(!Blood.state.saver)" "Blood.send(\"power-settings\")" battery "${battery}")
# Qt 6.10 has no ShapePath.strokeGradient. Animate a short solid highlight instead.
string(FIND "${battery}" "strokeGradient: ConicalGradient" start)
string(FIND "${battery}" "PathAngleArc {\n                                    centerX: chargeArc.centerX" end)
if(start LESS 0 OR end LESS start)
    message(FATAL_ERROR "The upstream charging animation has changed")
endif()
string(SUBSTRING "${battery}" 0 ${start} before)
string(SUBSTRING "${battery}" ${end} -1 after)
string(REPLACE "startAngle: chargeArc.startAngle" "startAngle: chargeArc.startAngle + pulse.progress * (chargeArc.sweepAngle - sweepAngle)" after "${after}")
string(REPLACE "sweepAngle: chargeArc.sweepAngle" "sweepAngle: Math.min(18, chargeArc.sweepAngle)" after "${after}")
set(battery "${before}strokeColor: pulse.pulseColor\n                                ${after}")
file(WRITE "${DEST}/Yasb/Widgets/Battery/Battery.qml" "${battery}")
# Preserve the Blood bar's visible transfer rates when switching to the original widget.
file(READ "${source}/Widgets/NetworkTraffic/NetworkTraffic.qml" traffic)
string(REPLACE "property string label: \"\"" "property string label: \"↓ {download_speed}  ↑ {upload_speed}\"" traffic "${traffic}")
file(WRITE "${DEST}/Yasb/Widgets/NetworkTraffic/NetworkTraffic.qml" "${traffic}")
# Process icons are supplied by Python upstream. Show a speaker or mute glyph
# on each session's mute button until a Windows icon provider is available.
file(READ "${source}/Widgets/Volume/Volume.qml" volume)
string(FIND "${volume}" "                                    Image {" start)
string(FIND "${volume}" "                                    MouseArea {\n                                        id: iconArea" end)
if(start LESS 0 OR end LESS start)
    message(FATAL_ERROR "The upstream Volume session controls have changed")
endif()
string(SUBSTRING "${volume}" 0 ${start} before)
string(SUBSTRING "${volume}" ${end} -1 after)
set(icon [=[
                                    Text {
                                        anchors.centerIn: parent
                                        text: volume.icon(app.modelData.volume, app.modelData.muted)
                                        font.family: "Segoe Fluent Icons"
                                        font.pixelSize: 16
                                        color: volume.settings.popupTextColor
                                    }

]=])
string(REPLACE "import QtQuick.Effects\n" "" before "${before}")
file(WRITE "${DEST}/Yasb/Widgets/Volume/Volume.qml" "${before}${icon}${after}")
# The power menu covers a whole screen. A title lets tools and tests find its window.
file(READ "${source}/Widgets/PowerMenu/PowerMenu.qml" power)
string(REPLACE "            required property rect area\n" "            required property rect area\n            title: \"Power Menu\"\n" power "${power}")
string(FIND "${power}" "title: \"Power Menu\"" titled)
if(titled LESS 0)
    message(FATAL_ERROR "The upstream power menu has changed")
endif()
file(WRITE "${DEST}/Yasb/Widgets/PowerMenu/PowerMenu.qml" "${power}")
file(READ "${source}/Widgets/Taskbar/TaskbarPreview.qml" preview)
string(REPLACE "    objectName: \"previewWindow\"\n" "    objectName: \"previewWindow\"\n    title: \"Window previews\"\n" preview "${preview}")
string(FIND "${preview}" "title: \"Window previews\"" titled)
if(titled LESS 0)
    message(FATAL_ERROR "The upstream taskbar previews have changed")
endif()
file(WRITE "${DEST}/Yasb/Widgets/Taskbar/TaskbarPreview.qml" "${preview}")
# ListModel has a move of its own, and holds no lists of text: LaunchpadLayout has shift, and its rows appIds as JSON.
file(READ "${source}/Widgets/Launchpad/Launchpad.qml" launchpad)
foreach(change "layout.move(source|layout.shift(source" "function onModelReset()|function onReplaced()"
               "delegate: Tile {}|delegate: Tile {\n                    required property string appIds\n                    apps: JSON.parse(appIds)\n                }")
    string(REGEX MATCH "^([^|]+)[|](.+)$" both "${change}")
    set(from "${CMAKE_MATCH_1}")
    set(to "${CMAKE_MATCH_2}")
    string(FIND "${launchpad}" "${from}" place)
    if(place LESS 0)
        message(FATAL_ERROR "The upstream launchpad has changed: ${from}")
    endif()
    string(REPLACE "${from}" "${to}" launchpad "${launchpad}")
endforeach()
file(WRITE "${DEST}/Yasb/Widgets/Launchpad/Launchpad.qml" "${launchpad}")
# ListModel holds no lists of text, so what a device does comes as one text.
file(READ "${source}/Widgets/Bluetooth/Bluetooth.qml" bluetooth)
string(FIND "${bluetooth}" "profiles.join(\", \")" place)
if(place LESS 0)
    message(FATAL_ERROR "The upstream Bluetooth widget has changed")
endif()
string(REPLACE "profiles.join(\", \")" "profiles" bluetooth "${bluetooth}")
file(WRITE "${DEST}/Yasb/Widgets/Bluetooth/Bluetooth.qml" "${bluetooth}")
# ListModel's own modelReset can't be told from QML.
file(READ "${source}/Widgets/QuickLaunch/QuickLaunch.qml" quick)
string(FIND "${quick}" "function onModelReset()" place)
if(place LESS 0)
    message(FATAL_ERROR "The upstream quick launch has changed")
endif()
string(REPLACE "function onModelReset()" "function onReplaced()" quick "${quick}")
file(WRITE "${DEST}/Yasb/Widgets/QuickLaunch/QuickLaunch.qml" "${quick}")
# QML can't read a local file, but can import one.
set(resources "${CMAKE_CURRENT_LIST_DIR}/../../src/core/services/quick_launch/providers/resources")
file(READ "${resources}/emoji.json" emoji)
file(WRITE "${DEST}/Yasb/quick/emoji.js" ".pragma library\nconst ALL = ${emoji}")
file(COPY "${resources}/Everything64.dll" DESTINATION "${DEST}")
