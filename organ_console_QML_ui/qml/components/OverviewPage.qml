import QtQuick
import QtQuick.Layouts

/**
 * 控制总览页（Fluent / Windows 11 风格）。
 *
 * 结构：载入卡片 + 三张状态卡 + 快捷操作。
 * 通道状态已移到顶部状态栏；去掉重复的“载入文件”入口、底部日志链接和装饰性大图。
 */
Item {
    id: page
    required property var appRoot

    readonly property bool hasFile: console.currentFile.length > 0
    readonly property string fileName: hasFile
        ? console.currentFile.split(/[\\/]/).pop()
        : "尚未载入"
    readonly property bool fileIsOcf: hasFile
        && console.currentFile.toLowerCase().endsWith(".ocf")
    readonly property color fileAccent: fileIsOcf ? "#B48635" : "#4F9ED3"

    implicitHeight: body.implicitHeight + 56

    component StatusCard: Rectangle {
        id: card
        property string labelText: ""
        property string valueText: ""
        property string detailText: ""
        property string glyph: "•"
        property color accent: "#4F9ED3"
        property color tint: "#EAF5FC"
        property bool online: false
        property bool interactive: true
        signal activated()

        Layout.fillWidth: true
        Layout.preferredHeight: 132
        radius: 14
        color: area.containsMouse && interactive ? "#F8FBFE" : "#FFFFFF"
        border.width: 1
        border.color: area.containsMouse && interactive ? "#C9DDEB" : "#E2EAF2"

        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 18
            anchors.rightMargin: 16
            anchors.topMargin: 16
            anchors.bottomMargin: 16
            spacing: 14

            Rectangle {
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                radius: 12
                color: card.tint
                Text {
                    anchors.centerIn: parent
                    text: card.glyph
                    color: card.accent
                    font.family: "Segoe UI"
                    font.pixelSize: card.glyph === "auto" ? 14 : 20
                    font.weight: Font.DemiBold
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                Text {
                    text: card.labelText
                    color: "#74879A"
                    font.family: "Segoe UI"
                    font.pixelSize: 11
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        text: card.valueText
                        color: "#18334E"
                        font.family: "Segoe UI"
                        font.pixelSize: 17
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Rectangle {
                        width: 6
                        height: 6
                        radius: 3
                        color: card.online ? "#3E9B70" : "#C2CFDA"
                    }
                }

                Text {
                    text: card.detailText
                    color: "#74879A"
                    font.family: "Segoe UI"
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            Rectangle {
                Layout.preferredWidth: 30
                Layout.preferredHeight: 30
                radius: 15
                color: card.tint
                Text {
                    anchors.centerIn: parent
                    text: "›"
                    color: card.accent
                    font.family: "Segoe UI"
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                }
            }
        }

        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: card.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: if (card.interactive) card.activated()
        }
    }

    component QuickCard: Rectangle {
        id: quick
        property string glyph: "•"
        property string titleText: ""
        property string subtitleText: ""
        property color accent: "#4F9ED3"
        property color tint: "#EAF5FC"
        signal activated()

        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: 150
        radius: 12
        color: area.containsMouse ? "#F2F8FD" : "#FBFDFF"
        border.width: 1
        border.color: area.containsMouse ? "#C9DDEB" : "#E2EAF2"

        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }

        RowLayout {
            anchors.centerIn: parent
            spacing: 16

            Rectangle {
                Layout.preferredWidth: 72
                Layout.preferredHeight: 72
                radius: 16
                color: quick.tint
                Text {
                    anchors.centerIn: parent
                    text: quick.glyph
                    color: quick.accent
                    font.family: "Segoe UI"
                    font.pixelSize: quick.glyph === "auto" ? 20 : 28
                    font.weight: Font.DemiBold
                }
            }

            ColumnLayout {
                spacing: 3
                Text {
                    text: quick.titleText
                    color: "#18334E"
                    font.family: "Segoe UI"
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                }
                Text {
                    text: quick.subtitleText
                    color: "#74879A"
                    font.family: "Segoe UI"
                    font.pixelSize: 13
                }
            }
        }

        Text {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 14
            anchors.rightMargin: 16
            text: "›"
            color: area.containsMouse ? quick.accent : "#9FB2C3"
            font.family: "Segoe UI"
            font.pixelSize: 20
        }

        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: quick.activated()
        }
    }

    ColumnLayout {
        id: body
        width: parent.width
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 28
        spacing: 18

        // ── 品牌与载入 ──────────────────────────────────────────────────
        Item {
            id: hero
            Layout.fillWidth: true
            Layout.preferredHeight: 168

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 28
                anchors.rightMargin: 24
                anchors.topMargin: 16
                anchors.bottomMargin: 16
                spacing: 18

                ColumnLayout {
                    Layout.leftMargin: 14
                    Layout.topMargin: 10
                    Layout.alignment: Qt.AlignTop
                    spacing: 2

                    Image {
                        Layout.preferredWidth: 330
                        Layout.preferredHeight: 92
                        source: "qrc:/qml/images/yasong_title.png"
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        mipmap: true
                        Accessible.name: "雅颂风琴"
                    }

                    Text {
                        Layout.preferredWidth: 330
                        text: "管风琴自动演奏与控制系统"
                        color: "#6E8296"
                        font.family: "Segoe UI"
                        font.pixelSize: 14
                        font.letterSpacing: 0.3
                        horizontalAlignment: Text.AlignHCenter
                    }
                }

                Item { Layout.fillWidth: true }

                ActionButton {
                    text: "载入 MIDI / OCF"
                    fill: "#244B70"
                    ink: "#FFFFFF"
                    font.pixelSize: 18
                    implicitHeight: 58
                    cornerRadius: 10
                    Layout.preferredWidth: 264
                    Layout.rightMargin: 36
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: appRoot.openControlFile()
                }
            }
        }

        // ── 状态卡 ──────────────────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            StatusCard {
                labelText: "主板连接"
                valueText: console.serialConnected ? "已连接" : "等待连接"
                detailText: console.serialConnected
                    ? console.linkedPort + " · " + console.baudRate + " baud"
                    : "插入主板后自动扫描"
                glyph: "◉"
                accent: console.serialConnected ? "#3E9B70" : "#B48635"
                tint: console.serialConnected ? "#E8F6EF" : "#FFF6E2"
                online: console.serialConnected
                onActivated: appRoot.selectPage(6)
            }

            StatusCard {
                labelText: "MIDI 输入"
                valueText: console.midiInputOpen ? "正在监听" : "未启动"
                detailText: console.midiInputDevices.length > 0
                    ? console.midiInputDevices.length + " 个输入设备"
                    : "连接 USB MIDI 键盘后刷新"
                glyph: "♫"
                accent: console.midiInputOpen ? "#3E9B70" : "#4F9ED3"
                tint: console.midiInputOpen ? "#E8F6EF" : "#EAF5FC"
                online: console.midiInputOpen
                onActivated: appRoot.selectPage(1)
            }

            StatusCard {
                labelText: "当前曲目"
                valueText: page.fileName
                detailText: page.hasFile
                    ? appRoot.formatMs(console.durationMs) + " · "
                        + (page.fileIsOcf ? "OCF 位图流" : "MIDI 文件")
                    : "载入 MIDI 或 OCF 开始演奏"
                glyph: "▤"
                accent: page.fileAccent
                tint: page.fileIsOcf ? "#FFF6E2" : "#EAF5FC"
                online: page.hasFile
                onActivated: if (page.hasFile) appRoot.selectPage(2)
                             else appRoot.openControlFile()
            }
        }

        // ── 快捷操作 ────────────────────────────────────────────────────
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 392
            radius: 16
            color: "#FFFFFF"
            border.width: 1
            border.color: "#E2EAF2"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 14

                Text {
                    text: "快捷操作"
                    color: "#18334E"
                    font.family: "Segoe UI"
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                GridLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 12

                    QuickCard {
                        glyph: "auto"
                        titleText: "自动演奏"
                        subtitleText: "播放与瀑布流"
                        accent: "#3F8FC4"
                        tint: "#EAF5FC"
                        onActivated: appRoot.selectPage(2)
                    }

                    QuickCard {
                        glyph: "♫"
                        titleText: "实时 MIDI"
                        subtitleText: "外接键盘输入"
                        accent: "#28724E"
                        tint: "#E8F6EF"
                        onActivated: appRoot.selectPage(1)
                    }

                    QuickCard {
                        glyph: "⌘"
                        titleText: "键位映射"
                        subtitleText: "编辑音高与通道"
                        accent: "#4F7C9E"
                        tint: "#EDF5FB"
                        onActivated: appRoot.selectPage(4)
                    }

                    QuickCard {
                        glyph: "■"
                        titleText: "全部清零"
                        subtitleText: "停止并全部关闭"
                        accent: "#B48635"
                        tint: "#FFF6E2"
                        onActivated: console.clearAll()
                    }
                }
            }
        }
    }
}
