import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: shell

    color: Theme.bg
    signal logout()

    property int tabIndex: 0
    property string chatWith: ""

    readonly property var tabs: [
        { label: "Messages", icon: "💬" },
        { label: "Publications", icon: "▶" },
        { label: "Communautés", icon: "👥" },
        { label: "Appels", icon: "📞" }
    ]

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // BARRE LATERALE DESKTOP
        Rectangle {
            Layout.preferredWidth: 82
            Layout.fillHeight: true
            color: Theme.surface

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: 14
                anchors.bottomMargin: 12
                spacing: 8

                // Logo
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 52
                    Layout.preferredHeight: 52
                    radius: 16
                    color: Theme.brand

                    Label {
                        anchors.centerIn: parent
                        text: "N"
                        color: "white"
                        font.pixelSize: 27
                        font.bold: true
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    Layout.topMargin: 8
                    Layout.bottomMargin: 8
                    color: Theme.hairline
                }

                // Navigation principale
                Repeater {
                    model: shell.tabs

                    delegate: Item {
                        required property int index
                        required property var modelData

                        Layout.fillWidth: true
                        Layout.preferredHeight: 70

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 62
                            height: 62
                            radius: 15
                            color: shell.tabIndex === index
                                   ? Theme.brand50
                                   : "transparent"

                            Column {
                                anchors.centerIn: parent
                                spacing: 5

                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.icon
                                    font.pixelSize: 23
                                }

                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.label === "Publications"
                                          ? "Actus"
                                          : modelData.label
                                    font.pixelSize: 9
                                    color: shell.tabIndex === index
                                           ? Theme.brand
                                           : Theme.secondary
                                }
                            }

                            Rectangle {
                                width: 3
                                height: 34
                                radius: 3
                                color: Theme.brand
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                visible: shell.tabIndex === index
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: shell.tabIndex = index
                            }
                        }
                    }
                }

                Item {
                    Layout.fillHeight: true
                }

                // Menu secondaire
                ToolButton {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 58
                    Layout.preferredHeight: 54
                    text: "⋮"
                    font.pixelSize: 27
                    onClicked: auxiliaryMenu.open()
                }
            }
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: Theme.hairline
        }

        // CONTENU DES SECTIONS
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: shell.tabIndex

            HomeScreen {
                openChatWith: shell.chatWith
                onChatOpened: shell.chatWith = ""
                onLogout: shell.logout()
            }

            VideosScreen {}

            CommunitiesScreen {}

            CallsScreen {}

            PeopleScreen {
                onWrite: function(name) {
                    shell.chatWith = name
                    shell.tabIndex = 0
                }
            }

            ProfileScreen {
                onLogout: shell.logout()
            }
        }
    }

    Menu {
        id: auxiliaryMenu
        x: 82
        y: shell.height - implicitHeight - 12

        MenuItem {
            text: "Personnes"
            onTriggered: shell.tabIndex = 4
        }

        MenuItem {
            text: "Mon profil"
            onTriggered: shell.tabIndex = 5
        }

        MenuSeparator {}

        MenuItem {
            text: "Déconnexion"
            onTriggered: shell.logout()
        }
    }
}
