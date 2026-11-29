import QtQuick
import QtQuick.Layouts

/**
 * 控制总览页（Fluent / Windows 11 风格）。
 *
 * 结构：欢迎卡片（含通道状态）+ 三张状态卡 + 快捷操作。
 * 去掉了重复的“载入文件”入口、底部日志链接和装饰性大图。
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
    readonly property int activeCount: {
        let count = 0
        for (let i = 0; i < console.channelCount; ++i) {
            if (((console.activeChannels >>> i) & 1) === 1)
                ++count
        }
        return count
    }

    implicitHeight: body.implicitHeight + 56

    component Metric: ColumnLayout {
        id: metric
        property string valueText: ""
        property string labelText: ""

        Layout.fillWidth: true
        spacing: 1

        Text {
            text: metric.valueText
            color: "#18334E"
            font.family: "Segoe UI"
            font.pixelSize: 25
            font.weight: Font.DemiBold
            Layout.fillWidth: true
        }
        Text {
            text: metric.labelText
            color: "#74879A"
            font.family: "Segoe UI"
            font.pixelSize: 10
            Layout.fillWidth: true
        }
    }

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
        Layout.preferredHeight: 112
        radius: 14
        color: area.containsMouse && interactive ? "#F8FBFE" : "#FFFFFF"
        border.width: 1
        border.color: area.containsMouse && interactive ? "#C9DDEB" : "#E2EAF2"

        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 18
            anchors.rightMargin: 14
            anchors.topMargin: 15
            anchors.bottomMargin: 15
            spacing: 12

            Rectangle {
                Layout.preferredWidth: 42
                Layout.preferredHeight: 42
                radius: 11
                color: card.tint
                Text {
                    anchors.centerIn: parent
                    text: card.glyph
                    color: card.accent
                    font.family: "Segoe UI"
                    font.pixelSize: card.glyph === "auto" ? 13 : 19
                    font.weight: Font.DemiBold
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    text: card.labelText
                    color: "#74879A"
                    font.family: "Segoe UI"
                    font.pixelSize: 10
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        text: card.valueText
                        color: "#18334E"
                        font.family: "Segoe UI"
                        font.pixelSize: 16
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
                    font.pixelSize: 10
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            Rectangle {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                radius: 14
                color: card.tint
                Text {
                    anchors.centerIn: parent
                    text: "›"
                    color: card.accent
                    font.family: "Segoe UI"
                    font.pixelSize: 16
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
        Layout.preferredHeight: 92
        radius: 12
        color: area.containsMouse ? "#F8FBFE" : "#FFFFFF"
        border.width: 1
        border.color: area.containsMouse ? "#C9DDEB" : "#E2EAF2"

        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }

        RowLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            Rectangle {
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                radius: 10
                color: quick.tint
                Text {
                    anchors.centerIn: parent
                    text: quick.glyph
                    color: quick.accent
                    font.family: "Segoe UI"
                    font.pixelSize: quick.glyph === "auto" ? 13 : 19
                    font.weight: Font.DemiBold
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: quick.titleText
                    color: "#18334E"
                    font.family: "Segoe UI"
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    text: quick.subtitleText
                    color: "#74879A"
                    font.family: "Segoe UI"
                    font.pixelSize: 10
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            Text {
                text: "›"
                color: area.containsMouse ? quick.accent : "#9FB2C3"
                font.family: "Segoe UI"
                font.pixelSize: 20
            }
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

        // ── 欢迎卡片 ────────────────────────────────────────────────────
        Rectangle {
            id: hero
            Layout.fillWidth: true
            Layout.preferredHeight: 288
            radius: 20
            color: "#FFFFFF"
            border.width: 1
            border.color: "#E2EAF2"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 28
                anchors.rightMargin: 24
                anchors.topMargin: 24
                anchors.bottomMargin: 24
                spacing: 28

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    RowLayout {
                        spacing: 12
                        Rectangle {
                            width: 44
                            height: 44
                            radius: 12
                            color: "#244B70"
                            Image {
                                anchors.centerIn: parent
                                width: 34
                                height: 34
                                source: "qrc:/qml/images/organ_icon_white.png"
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                mipmap: true
                            }
                        }
                        ColumnLayout {
                            spacing: 1
                            Text {
                                text: "管风琴控制台"
                                color: "#18334E"
                                font.family: "Segoe UI"
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: "YASON ORGAN"
                                color: "#74879A"
                                font.family: "Segoe UI"
                                font.pixelSize: 9
                                font.letterSpacing: 1.4
                            }
                        }
                    }

                    Item { Layout.preferredHeight: 20 }

                    Text {
                        text: "管颂风情，智键随心"
                        color: "#18334E"
                        font.family: "Segoe UI"
                        font.pixelSize: 34
                        font.weight: Font.DemiBold
                        wrapMode: Text.NoWrap
                        maximumLineCount: 1
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Item { Layout.preferredHeight: 8 }

                    Text {
                        text: "连接主板、载入曲目，开始演奏。"
                        color: "#74879A"
                        font.family: "Segoe UI"
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        Layout.fillWidth: true
                    }

                    Item { Layout.fillHeight: true }

                    ActionButton {
                        text: "载入 MIDI / OCF"
                        fill: "#244B70"
                        ink: "#FFFFFF"
                        implicitHeight: 44
                        cornerRadius: 10
                        Layout.preferredWidth: 176
                        onClicked: appRoot.openControlFile()
                    }
                }

                // 右侧通道状态
                Rectangle {
                    Layout.preferredWidth: 380
                    Layout.fillHeight: true
                    radius: 16
                    color: "#F6FAFD"
                    border.width: 1
                    border.color: "#E1EDF6"

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "通道状态"
                                color: "#18334E"
                                font.family: "Segoe UI"
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                            Item { Layout.fillWidth: true }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Metric {
                                valueText: console.channelCount
                                labelText: "已配置通道"
                            }

                            Rectangle {
                                Layout.preferredWidth: 1
                                Layout.preferredHeight: 34
                                color: "#E2EBF3"
                            }

                            Metric {
                                valueText: page.activeCount
                                labelText: "当前按下"
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: "#E2EBF3"
                        }

                        Row {
                            Layout.fillWidth: true
                            spacing: 2
                            Repeater {
                                model: 32
                                delegate: Item {
                                    required property int index
                                    readonly property bool configured: index < console.channelCount
                                    readonly property bool active: ((console.activeChannels >>> index) & 1) === 1
                                    width: 7
                                    height: 34
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: 7
                                        height: configured ? (active ? 34 : 24) : 8
                                        radius: 3
                                        color: active ? "#3E9B70"
                                             : configured ? "#9BC8E6"
                                             : "#E2EBF3"
                                        Behavior on height { NumberAnimation { duration: 120 } }
                                        Behavior on color { ColorAnimation { duration: 120 } }
                                    }
                                }
                            }
                        }

                        Text {
                            text: "绿色为当前按下，蓝色为已配置通道。"
                            color: "#8A9CAC"
                            font.family: "Segoe UI"
                            font.pixelSize: 10
                        }
                    }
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
            Layout.preferredHeight: 176
            radius: 16
            color: "#FFFFFF"
            border.width: 1
            border.color: "#E2EAF2"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 12

                Text {
                    text: "快捷操作"
                    color: "#18334E"
                    font.family: "Segoe UI"
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 12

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
