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
            text: "Appels"
            font.pixelSize: 26
            font.bold: true
            color: Theme.ink
        }

        Label {
            text: "Historique de vos communications"
            font.pixelSize: 14
            color: Theme.secondary
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Column {
                anchors.centerIn: parent
                width: Math.min(parent.width - 40, 400)
                spacing: 14

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "📞"
                    font.pixelSize: 54
                }

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Aucun appel pour le moment"
                    font.pixelSize: 18
                    font.bold: true
                    color: Theme.ink
                    horizontalAlignment: Text.AlignHCenter
                }

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width
                    text: "L'historique des appels et les communications audio et vidéo seront intégrés dans cette section."
                    font.pixelSize: 14
                    color: Theme.secondary
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }
            }
        }
    }
}
