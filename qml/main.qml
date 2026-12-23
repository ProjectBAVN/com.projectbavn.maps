import QtQuick 2.4
import QtQuick.Window 2.0

Window {
    id: root
    width: 800
    height: 480
    visible: true
    flags: Qt.FramelessWindowHint
    color: "transparent"

    property color ink: "#edf4f3"
    property color mutedInk: "#8a9ba8"
    property color mint: "#b5e3d4"
    property color amber: "#f0c475"
    property string face: "Tahoma"

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 48
        color: "#0b1017"

        // Left CarPlay-style vertical dock (68px)
        Rectangle {
            id: dock
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 68
            color: "#0e151f"
            z: 5

            Rectangle {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 1
                color: "#1e2a38"
            }

            Column {
                anchors.top: parent.top
                anchors.topMargin: 12
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10

                // Home / Launcher button
                Rectangle {
                    width: 48
                    height: 48
                    radius: 13
                    color: homeHit.pressed ? "#182430" : "transparent"

                    Canvas {
                        width: 22
                        height: 22
                        anchors.centerIn: parent
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            ctx.fillStyle = "#8a9ba8"
                            ctx.fillRect(2, 2, 7, 7)
                            ctx.fillRect(13, 2, 7, 7)
                            ctx.fillRect(2, 13, 7, 7)
                            ctx.fillRect(13, 13, 7, 7)
                        }
                    }

                    MouseArea {
                        id: homeHit
                        anchors.fill: parent
                        onClicked: AppBridge.returnToLauncher()
                    }
                }

                // Recenter GPS button
                Rectangle {
                    width: 48
                    height: 48
                    radius: 13
                    color: Maps.followGps ? "#1c2c3b" : (centerHit.pressed ? "#182430" : "transparent")
                    border.width: Maps.followGps ? 1 : 0
                    border.color: "#2b4258"

                    Canvas {
                        width: 22
                        height: 22
                        anchors.centerIn: parent
                        property bool active: Maps.followGps
                        onActiveChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            ctx.strokeStyle = Maps.followGps ? "#b5e3d4" : "#8a9ba8"
                            ctx.lineWidth = 2
                            ctx.beginPath()
                            ctx.arc(11, 11, 6, 0, Math.PI * 2)
                            ctx.moveTo(11, 1); ctx.lineTo(11, 5)
                            ctx.moveTo(11, 17); ctx.lineTo(11, 21)
                            ctx.moveTo(1, 11); ctx.lineTo(5, 11)
                            ctx.moveTo(17, 11); ctx.lineTo(21, 11)
                            ctx.stroke()
                        }
                    }

                    MouseArea {
                        id: centerHit
                        anchors.fill: parent
                        onClicked: Maps.recenter()
                    }
                }

                // Zoom In
                Rectangle {
                    width: 48
                    height: 48
                    radius: 13
                    color: zoomInHit.pressed ? "#1c2c3b" : "#121b26"
                    border.width: 1
                    border.color: "#1e2a38"

                    Text {
                        anchors.centerIn: parent
                        text: "+"
                        color: root.ink
                        font.family: root.face
                        font.pixelSize: 22
                        font.bold: true
                    }

                    MouseArea {
                        id: zoomInHit
                        anchors.fill: parent
                        onClicked: Maps.zoomIn()
                    }
                }

                // Zoom Out
                Rectangle {
                    width: 48
                    height: 48
                    radius: 13
                    color: zoomOutHit.pressed ? "#1c2c3b" : "#121b26"
                    border.width: 1
                    border.color: "#1e2a38"

                    Text {
                        anchors.centerIn: parent
                        text: "−"
                        color: root.ink
                        font.family: root.face
                        font.pixelSize: 22
                        font.bold: true
                    }

                    MouseArea {
                        id: zoomOutHit
                        anchors.fill: parent
                        onClicked: Maps.zoomOut()
                    }
                }
            }

            // Day / Night toggle
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 12
                anchors.horizontalCenter: parent.horizontalCenter
                width: 48
                height: 44
                radius: 12
                color: styleHit.pressed ? "#1c2c3b" : "#121b26"
                border.width: 1
                border.color: "#1e2a38"

                Text {
                    anchors.centerIn: parent
                    text: Maps.darkStyle ? "NOC" : "DIA"
                    color: Maps.darkStyle ? root.mint : root.amber
                    font.family: root.face
                    font.pixelSize: 12
                    font.bold: true
                }

                MouseArea {
                    id: styleHit
                    anchors.fill: parent
                    onClicked: Maps.toggleStyle()
                }
            }
        }

        // Map viewport (732x432)
        Item {
            id: mapViewport
            anchors.left: dock.right
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            clip: true

            Image {
                anchors.fill: parent
                source: Maps.mapImageUrl
                cache: false
                asynchronous: false
            }

            MouseArea {
                anchors.fill: parent
                property real lastX: 0
                property real lastY: 0

                onPressed: {
                    lastX = mouse.x
                    lastY = mouse.y
                }
                onPositionChanged: {
                    if (pressed) {
                        var dx = mouse.x - lastX
                        var dy = mouse.y - lastY
                        lastX = mouse.x
                        lastY = mouse.y
                        Maps.panBy(dx, dy)
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.margins: 6
                width: attribution.width + 12
                height: attribution.height + 6
                radius: 4
                color: "#de0e151f"

                Text {
                    id: attribution
                    anchors.centerIn: parent
                    text: "© colaboradores de OpenStreetMap"
                    color: root.ink
                    font.family: root.face
                    font.pixelSize: 11
                }
            }

            // Top-left status & coords pill
            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.topMargin: 12
                anchors.leftMargin: 12
                height: 34
                width: statusRow.width + 24
                radius: 17
                color: "#d80e151f"
                border.width: 1
                border.color: "#233344"

                Row {
                    id: statusRow
                    anchors.centerIn: parent
                    spacing: 8

                    Rectangle {
                        width: 9
                        height: 9
                        radius: 5
                        anchors.verticalCenter: parent.verticalCenter
                        color: Maps.hasFix ? root.mint : root.amber
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Maps.gpsSource + "  ·  " + Maps.coordsText + "  ·  Z" + Maps.zoom
                        color: root.ink
                        font.family: root.face
                        font.pixelSize: 12
                        font.bold: true
                    }
                }
            }

            // Bottom-right speedometer & heading pill
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.bottomMargin: 12
                anchors.rightMargin: 12
                height: 44
                width: speedRow.width + 26
                radius: 14
                color: "#d80e151f"
                border.width: 1
                border.color: "#233344"

                Row {
                    id: speedRow
                    anchors.centerIn: parent
                    spacing: 10

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Math.round(Maps.speedKmh) + " km/h"
                        color: root.mint
                        font.family: root.face
                        font.pixelSize: 17
                        font.bold: true
                    }

                    Rectangle {
                        width: 1
                        height: 20
                        anchors.verticalCenter: parent.verticalCenter
                        color: "#28394a"
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Maps.headingText
                        color: root.ink
                        font.family: root.face
                        font.pixelSize: 14
                        font.bold: true
                    }
                }
            }
        }
    }
}
