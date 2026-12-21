import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    color: Theme.bg

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 28
        spacing: 20

        Label {
            text: "Communautés"
            font.pixelSize: 26
            font.bold: true
            color: Theme.ink
        }

        Label {
            text: "Retrouvez vos communautés au même endroit."
            font.pixelSize: 14
            color: Theme.secondary
        }

        Item {
            Layout.fillHeight: true
            Layout.fillWidth: true

            Column {
                anchors.centerIn: parent
                width: Math.min(parent.width - 40, 400)
                spacing: 14

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "👥"
                    font.pixelSize: 54
                }

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Vos communautés apparaîtront ici"
                    font.pixelSize: 18
                    font.bold: true
                    color: Theme.ink
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width
                    text: "Cette section accueillera les communautés, leurs groupes associés et la gestion de leurs membres."
                    font.pixelSize: 14
                    color: Theme.secondary
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }
            }
        }
    }
}
