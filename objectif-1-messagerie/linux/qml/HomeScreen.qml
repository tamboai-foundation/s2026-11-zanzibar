import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: home
    color: Theme.bg
    signal logout()

    property int selectedId: 0
    // « Écrire un message » depuis l'écran Personnes : ouvre la conversation de cette personne (la crée si besoin).
    property string openChatWith: ""
    signal chatOpened()
    onOpenChatWithChanged: {
        if (openChatWith === "") return
        var found = null
        for (var i = 0; i < MockBridge.conversations.length; i++)
            if (MockBridge.conversations[i].title === openChatWith) found = MockBridge.conversations[i]
        selectedId = found ? found.id : MockBridge.createConversation(openChatWith)
        chatOpened()
    }
    property string filter: "Toutes"
    property string query: ""

    // Sélection des membres du nouveau groupe
    property string groupSearch: ""
    property var groupSelectedIds: []

    function groupCandidates() {
        return MockBridge.users(home.groupSearch).filter(function(u) {
            return u.id !== MockBridge.me
        })
    }
    readonly property var filters: ["Toutes", "Non lues", "Épinglées", "Archivées"]

    function shown() {
        var list = MockBridge.conversations.filter(function (c) {
            if (home.filter === "Archivées") return c.archived
            if (c.archived) return false
            if (home.filter === "Non lues") return c.unread > 0
            if (home.filter === "Épinglées") return c.pinned
            return true
        }).filter(function (c) {
            return c.title.toLowerCase().indexOf(home.query.toLowerCase()) >= 0
        })
        list.sort(function (a, b) { return (b.pinned ? 1 : 0) - (a.pinned ? 1 : 0) })
        return list
    }

    function conversation(id) {
        for (var i = 0; i < MockBridge.conversations.length; i++)
            if (MockBridge.conversations[i].id === id) return MockBridge.conversations[i]
        return null
    }

    function hour(t) { return Qt.formatTime(new Date(t), "HH:mm") }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.preferredWidth: 360
            Layout.fillHeight: true
            color: Theme.surface

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 16
                    spacing: 10
                    Avatar { name: MockBridge.user ? MockBridge.user.name : "?"; size: 36 }
                    Label { text: "Messages"; font.pixelSize: 20; font.bold: true; Layout.fillWidth: true }
                    Button { flat: true; text: "+ Nouveau"; palette.buttonText: Theme.brand; onClicked: creationMenu.open() }
                    Button { flat: true; text: "Quitter"; onClicked: home.logout() }
                }

                TextField {
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    placeholderText: "Rechercher"
                    onTextChanged: home.query = text
                }



                Row {
                    Layout.margins: 12
                    spacing: 8
                    Repeater {
                        model: home.filters
                        delegate: Rectangle {
                            required property string modelData
                            readonly property bool on: modelData === home.filter
                            height: 28
                            width: chipLabel.implicitWidth + 24
                            radius: 14
                            color: on ? Theme.brand : Theme.muted
                            Label { id: chipLabel; anchors.centerIn: parent; text: parent.modelData; font.pixelSize: 13; color: parent.on ? "white" : Theme.secondary }
                            MouseArea { anchors.fill: parent; onClicked: home.filter = parent.modelData }
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.hairline }

                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: home.shown()
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        width: ListView.view.width
                        height: 70
                        color: modelData.id === home.selectedId ? Theme.brand50 : "transparent"

                        readonly property var last: MockBridge.lastMessage(modelData.id)

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12
                            Avatar { name: row.modelData.title; size: 46 }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                RowLayout {
                                    Label {
                                        Layout.fillWidth: true
                                        text: (row.modelData.pinned ? "📌 " : "") + row.modelData.title
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }
                                    Label { visible: row.last !== null; text: row.last ? home.hour(row.last.time) : ""; color: Theme.grey; font.pixelSize: 12 }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: row.last ? row.last.text : "Aucun message"
                                    color: Theme.secondary
                                    font.pixelSize: 13
                                    elide: Text.ElideRight
                                }
                            }
                            Label { visible: row.modelData.muted; text: "🔕" }
                            Rectangle {
                                visible: row.modelData.unread > 0
                                width: 24; height: 22; radius: 11
                                color: Theme.brand
                                Label { anchors.centerIn: parent; text: row.modelData.unread; color: "white"; font.pixelSize: 12 }
                            }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.hairline }
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton

                            onClicked: function(mouse) {
                                home.selectedId = row.modelData.id

                                if (mouse.button === Qt.RightButton) {
                                    rowMenu.popup()
                                } else {
                                    MockBridge.markRead(row.modelData.id)
                                    MockBridge.reload()
                                }
                            }
                        }

                        Menu {
                            id: rowMenu

                            MenuItem {
                                text: row.modelData.unread > 0
                                      ? "Marquer comme lue"
                                      : "Marquer comme non lue"
                                onTriggered: {
                                    if (row.modelData.unread > 0)
                                        MockBridge.markRead(row.modelData.id)
                                    else
                                        MockBridge.markUnread(row.modelData.id)

                                    MockBridge.reload()
                                }
                            }

                            MenuSeparator {}

                            MenuItem {
                                text: row.modelData.pinned ? "Désépingler" : "Épingler"
                                onTriggered: {
                                    MockBridge.setPinned(row.modelData.id, !row.modelData.pinned)
                                    MockBridge.reload()
                                }
                            }

                            MenuItem {
                                text: row.modelData.archived ? "Désarchiver" : "Archiver"
                                onTriggered: {
                                    MockBridge.setArchived(row.modelData.id, !row.modelData.archived)
                                    MockBridge.reload()
                                }
                            }

                            MenuItem {
                                text: row.modelData.muted
                                      ? "Réactiver les notifications"
                                      : "Mettre en sourdine"
                                onTriggered: {
                                    MockBridge.setMuted(row.modelData.id, !row.modelData.muted)
                                    MockBridge.reload()
                                }
                            }

                            MenuSeparator {}

                            MenuItem {
                                text: "Actualiser"
                                onTriggered: MockBridge.refreshConversation(row.modelData.id)
                            }
                        }
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Column {
                anchors.centerIn: parent
                visible: home.conversation(home.selectedId) === null
                Label { anchors.horizontalCenter: parent.horizontalCenter; text: "NGoma"; color: Theme.brand; font.pixelSize: 28; font.bold: true }
                Label { text: "Sélectionnez une conversation"; color: Theme.secondary }
            }

            Loader {
                anchors.fill: parent
                active: home.conversation(home.selectedId) !== null
                sourceComponent: ConversationView {
                    conversationId: home.selectedId
                }
            }
        }
    }

    // Menu de création accessible depuis + Nouveau
    Menu {
        id: creationMenu

        MenuItem {
            text: "Nouvelle conversation"
            onTriggered: newDialog.open()
        }

        MenuItem {
            text: "Nouveau groupe"
            onTriggered: {
                groupDialog.groupStep = 0
                groupSearch.text = ""
                home.groupSearch = ""
                groupSelectedIds = []
                groupName.text = ""
                groupDescription.text = ""
                groupDialog.open()
            }
        }

    }

    // Création de groupe en deux étapes
    Dialog {
        id: groupDialog
        title: groupDialog.groupStep === 0 ? "Ajouter des membres" : "Informations du groupe"
        modal: true
        anchors.centerIn: parent
        width: 520
        height: 570
        standardButtons: Dialog.NoButton

        property int groupStep: 0

        contentItem: ColumnLayout {
            spacing: 12

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: groupDialog.groupStep

                // ETAPE 1 : sélection des contacts
                ColumnLayout {
                    spacing: 10

                    Label {
                        text: "Sélectionnez les personnes à ajouter au groupe."
                        color: Theme.secondary
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }

                    TextField {
                        id: groupSearch
                        Layout.fillWidth: true
                        placeholderText: "Rechercher un contact..."
                        onTextChanged: home.groupSearch = text
                    }

                    Label {
                        text: groupSelectedIds.length + " membre(s) sélectionné(s)"
                        color: Theme.brand
                        font.bold: true
                    }

                    ListView {
                        id: groupContactsList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: home.groupCandidates()

                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            width: groupContactsList.width
                            height: 62
                            color: "transparent"

                            RowLayout {
                                anchors.fill: parent
                                spacing: 12

                                Avatar {
                                    name: modelData.name || "?"
                                    size: 42
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Label {
                                        text: modelData.name || "Utilisateur"
                                        font.bold: true
                                        color: Theme.ink
                                    }

                                    Label {
                                        text: modelData.bio || ""
                                        color: Theme.secondary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }

                                CheckBox {
                                    checked: home.groupSelectedIds.indexOf(modelData.id) >= 0

                                    onToggled: {
                                        var ids = home.groupSelectedIds.slice()
                                        if (checked) {
                                            if (ids.indexOf(modelData.id) < 0)
                                                ids.push(modelData.id)
                                        } else {
                                            ids = ids.filter(function(id) {
                                                return id !== modelData.id
                                            })
                                        }
                                        home.groupSelectedIds = ids
                                    }
                                }
                            }

                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 1
                                color: Theme.hairline
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: groupContactsList.count === 0
                            text: "Aucun contact trouvé."
                            color: Theme.secondary
                        }
                    }
                }

                // ETAPE 2 : informations du groupe
                ColumnLayout {
                    spacing: 14

                    Label {
                        text: "Donnez une identité à votre groupe."
                        color: Theme.secondary
                        wrapMode: Text.WordWrap
                    }

                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        width: 86
                        height: 86
                        radius: 43
                        color: Theme.brand50

                        Label {
                            anchors.centerIn: parent
                            text: "👥"
                            font.pixelSize: 38
                        }
                    }

                    TextField {
                        id: groupName
                        Layout.fillWidth: true
                        placeholderText: "Nom du groupe"
                        maximumLength: 80
                    }

                    TextField {
                        id: groupDescription
                        Layout.fillWidth: true
                        placeholderText: "Description du groupe"
                    }

                    Label {
                        Layout.fillWidth: true
                        text: home.groupSelectedIds.length + " membre(s) sélectionné(s)"
                        color: Theme.brand
                        font.bold: true
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: MockBridge.lastError.length > 0
                        text: MockBridge.lastError
                        color: "red"
                        wrapMode: Text.WordWrap
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Button {
                    text: "Annuler"
                    onClicked: groupDialog.close()
                }

                Item { Layout.fillWidth: true }

                Button {
                    visible: groupDialog.groupStep === 1
                    text: "Retour"
                    onClicked: groupDialog.groupStep = 0
                }

                Button {
                    visible: groupDialog.groupStep === 0
                    text: "Suivant"
                    highlighted: true
                    enabled: home.groupSelectedIds.length > 0
                    onClicked: groupDialog.groupStep = 1
                }

                Button {
                    visible: groupDialog.groupStep === 1
                    text: "Créer le groupe"
                    highlighted: true
                    enabled: groupName.text.trim().length > 0
                    onClicked: {
                        var id = MockBridge.createGroup(
                            groupName.text.trim(),
                            groupDescription.text.trim(),
                            home.groupSelectedIds
                        )

                        if (id > 0) {
                            home.selectedId = id
                            groupDialog.close()
                            MockBridge.lastError = ""
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: newDialog
        title: "Nouvelle conversation"
        modal: true
        anchors.centerIn: parent
        width: 460
        height: 520
        standardButtons: Dialog.NoButton

        property int selectedContactId: 0
        property string selectedContactName: ""

        onOpened: {
            searchContact.text = ""
            selectedContactId = 0
            selectedContactName = ""
        }

        contentItem: ColumnLayout {
            spacing: 12

            Label {
                text: "Choisissez un contact pour commencer une conversation."
                color: Theme.secondary
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            TextField {
                id: searchContact
                Layout.fillWidth: true
                placeholderText: "Rechercher un contact..."
            }

            Label {
                text: newDialog.selectedContactId > 0
                      ? "Contact sélectionné : " + newDialog.selectedContactName
                      : "Sélectionnez une personne"
                color: Theme.brand
                font.bold: true
            }

            ListView {
                id: contactList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2

                model: MockBridge.users(searchContact.text).filter(
                    function(user) {
                        return user.id !== MockBridge.me
                    }
                )

                delegate: Rectangle {
                    required property var modelData
                    width: contactList.width
                    height: 62
                    radius: 8
                    color: newDialog.selectedContactId === modelData.id
                           ? Theme.brand50 : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 12

                        Avatar {
                            name: modelData.name || "?"
                            size: 42
                        }

                        ColumnLayout {
                            Layout.fillWidth: true

                            Label {
                                text: modelData.name || "Utilisateur"
                                color: Theme.ink
                                font.bold: true
                            }

                            Label {
                                text: modelData.bio || ""
                                color: Theme.secondary
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }

                        Label {
                            text: newDialog.selectedContactId === modelData.id
                                  ? "✓" : ""
                            color: Theme.brand
                            font.bold: true
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            newDialog.selectedContactId = modelData.id
                            newDialog.selectedContactName = modelData.name
                        }
                    }

                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.hairline
                    }
                }

                Label {
                    anchors.centerIn: parent
                    visible: contactList.count === 0
                    text: "Aucun contact trouvé."
                    color: Theme.secondary
                }
            }

            Label {
                Layout.fillWidth: true
                visible: MockBridge.lastError.length > 0
                text: MockBridge.lastError
                color: Theme.negative
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true

                Button {
                    text: "Annuler"
                    onClicked: newDialog.close()
                }

                Item {
                    Layout.fillWidth: true
                }

                Button {
                    text: "Démarrer la conversation"
                    highlighted: true
                    enabled: newDialog.selectedContactId > 0

                    onClicked: {
                        var id = MockBridge.createConversation(
                            newDialog.selectedContactName
                        )

                        if (id > 0) {
                            home.selectedId = id
                            MockBridge.lastError = ""
                            newDialog.close()
                        }
                    }
                }
            }
        }
    }}
