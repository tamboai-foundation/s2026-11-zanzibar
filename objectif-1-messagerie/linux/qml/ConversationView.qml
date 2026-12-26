import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs

Rectangle {
    id: view
    color: Theme.bg

    property int conversationId: 0
    property int focusMessageId: 0
    property var editing: null
    property var replyTo: null
    readonly property var conv: {
        var list = AppBridge.conversations
        for (var i = 0; i < list.length; i++) if (list[i].id === conversationId) return list[i]
        return null
    }
    readonly property var messages: AppBridge.messages.filter(function (m) { return m.conversationId === conversationId })
    readonly property bool isGroup: view.conv && view.conv.type !== "direct"
    readonly property bool canManage: view.isGroup &&
                                      (view.conv.role === "owner" || view.conv.role === "admin")
    readonly property bool isOwner: view.isGroup && view.conv.role === "owner"

    property int pendingActionConversationId: 0
    property string pendingAction: ""
    property int pendingTargetId: 0

    function askConfirmation(action, message, targetId) {
        pendingActionConversationId = view.conversationId
        pendingAction = action
        pendingTargetId = targetId || 0
        confirmDialog.message = message
        confirmDialog.open()
    }

    function hour(t) { return Qt.formatTime(new Date(t), "HH:mm") }
    function formatSize(bytes) {
        var n = Number(bytes) || 0
        if (n < 1024) return n + " o"
        if (n < 1024 * 1024) return (n / 1024).toFixed(1) + " Ko"
        return (n / (1024 * 1024)).toFixed(1) + " Mo"
    }
    function openAttachment(path) {
        if (path && path.length > 0)
            Qt.openUrlExternally(path)
    }
    function byId(id) {
        for (var i = 0; i < messages.length; i++) if (messages[i].id === id) return messages[i]
        return null
    }
    function focusMessage() {
        if (view.focusMessageId <= 0) return
        for (var i = 0; i < view.messages.length; i++) {
            if (view.messages[i].id === view.focusMessageId) {
                list.positionViewAtIndex(i, ListView.Center)
                return
            }
        }
    }
    onFocusMessageIdChanged: Qt.callLater(focusMessage)
    function submit() {
        var text = input.text.trim()
        if (!text.length) return

        var ok = false
        if (editing)
            ok = AppBridge.edit(editing.id, text)
        else
            ok = AppBridge.send(conversationId, text, replyTo ? replyTo.id : 0)

        if (ok) {
            input.text = ""
            editing = null
            replyTo = null
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            height: 60
            color: Theme.surface
            RowLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 12
                Avatar { name: view.conv ? view.conv.title : ""; size: 40 }
                Label { text: view.conv ? view.conv.title : ""; font.pixelSize: 17; font.bold: true; Layout.fillWidth: true }
                Button { flat: true; text: "⋮"; font.pixelSize: 20; onClicked: headerMenu.open()
                    Menu {
                        id: headerMenu
                        MenuItem { text: view.conv && view.conv.pinned ? "Désépingler" : "Épingler"; onTriggered: AppBridge.setPinned(view.conversationId, !view.conv.pinned) }
                        MenuItem { text: view.conv && view.conv.muted ? "Réactiver les notifications" : "Mettre en sourdine"; onTriggered: AppBridge.setMuted(view.conversationId, !view.conv.muted) }
                        MenuItem { text: view.conv && view.conv.archived ? "Désarchiver" : "Archiver"; onTriggered: AppBridge.setArchived(view.conversationId, !view.conv.archived) }
                        MenuSeparator {}
                        MenuItem {
                            text: "Marquer comme lue"
                            enabled: view.conv && view.conv.unread > 0
                            onTriggered: AppBridge.markRead(view.conversationId)
                        }
                        MenuItem {
                            text: "Marquer comme non lue"
                            onTriggered: AppBridge.markUnread(view.conversationId)
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: "Actualiser"
                            onTriggered: AppBridge.refreshConversation(view.conversationId)
                        }

                        MenuSeparator {}
                        MenuItem {
                            visible: view.isGroup
                            height: visible ? implicitHeight : 0
                            text: "Informations du groupe"
                            onTriggered: groupInfoDialog.open()
                        }
                        MenuItem {
                            visible: view.isGroup
                            height: visible ? implicitHeight : 0
                            text: "Membres"
                            onTriggered: membersDialog.open()
                        }

                        MenuSeparator {}
                        MenuItem {
                            visible: view.isGroup
                            height: visible ? implicitHeight : 0
                            enabled: !view.isOwner
                            text: view.isOwner
                                  ? "Quitter (transférer d'abord la propriété)"
                                  : "Quitter le groupe"
                            onTriggered: view.askConfirmation(
                                "leave",
                                "Voulez-vous quitter « " +
                                (view.conv ? view.conv.title : "") + " » ?", 0)
                        }
                        MenuItem {
                            visible: !view.isGroup
                            height: visible ? implicitHeight : 0
                            text: "Retirer de ma liste"
                            onTriggered: view.askConfirmation(
                                "remove",
                                "Retirer « " + (view.conv ? view.conv.title : "") +
                                " » de votre liste ?", 0)
                        }
                        MenuItem {
                            visible: view.isOwner
                            height: visible ? implicitHeight : 0
                            text: "Supprimer définitivement"
                            onTriggered: view.askConfirmation(
                                "delete",
                                "Supprimer définitivement « " +
                                (view.conv ? view.conv.title : "") +
                                " » pour tous les membres ?", 0)
                        }
                    }
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.hairline }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 12
            clip: true
            spacing: 6
            model: view.messages
            onCountChanged: {
                if (view.focusMessageId > 0) view.focusMessage()
                else positionViewAtEnd()
            }
            Component.onCompleted: {
                if (view.focusMessageId > 0) Qt.callLater(view.focusMessage)
                else positionViewAtEnd()
            }

            delegate: Item {
                id: msg
                required property var modelData
                readonly property bool mine: modelData.authorId === AppBridge.me
                readonly property var quoted: modelData.replyToId ? view.byId(modelData.replyToId) : null
                readonly property var attachment: msg.modelData.attachment || ({})
                readonly property bool hasAttachment: Object.keys(msg.attachment).length > 0
                width: ListView.view.width
                height: bubble.height + (reactions.visible ? reactions.height + 2 : 0)

                Rectangle {
                    id: bubble
                    anchors.right: msg.mine ? parent.right : undefined
                    anchors.left: msg.mine ? undefined : parent.left
                    width: Math.min(460, Math.max(content.implicitWidth, 80) + 24)
                    height: content.implicitHeight + 16
                    radius: 16
                    color: msg.mine ? Theme.brand : Theme.surface
                    border.color: msg.modelData.id === view.focusMessageId
                                  ? Theme.brand : "transparent"
                    border.width: msg.modelData.id === view.focusMessageId ? 2 : 0

                    Column {
                        id: content
                        x: 12; y: 8
                        width: bubble.width - 24
                        spacing: 2
                        Label {
                            visible: msg.quoted !== null
                            width: parent.width
                            text: msg.quoted ? (msg.quoted.text || "Message supprimé") : ""
                            font.pixelSize: 12
                            color: msg.mine ? "#FFFFFFBF" : Theme.secondary
                            elide: Text.ElideRight
                        }

                        Column {
                            id: attachmentBlock
                            visible: msg.hasAttachment && !msg.modelData.deleted
                            width: 300
                            spacing: 4

                            Image {
                                id: imagePreview
                                property string failedSource: ""
                                width: parent.width
                                height: visible ? 200 : 0
                                visible: msg.hasAttachment && msg.attachment.exists === true &&
                                         msg.attachment.mediaType === "IMAGE" &&
                                         failedSource !== msg.attachment.storagePath
                                source: msg.hasAttachment &&
                                        msg.attachment.exists === true &&
                                        msg.attachment.mediaType === "IMAGE"
                                        ? msg.attachment.storagePath : ""
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                onStatusChanged: {
                                    if (status === Image.Error && source.length > 0)
                                        failedSource = source
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: view.openAttachment(msg.attachment.storagePath)
                                }
                            }

                            Rectangle {
                                width: parent.width
                                height: visible ? 52 : 0
                                visible: msg.hasAttachment && msg.attachment.exists === true &&
                                         msg.attachment.mediaType !== "IMAGE"
                                radius: 8
                                color: msg.mine ? "#FFFFFF24" : Theme.bg
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    Label {
                                        Layout.fillWidth: true
                                        text: msg.attachment.mediaType === "VIDEO"
                                              ? "🎬 Vidéo" : "📄 Pièce jointe"
                                        color: msg.mine ? "white" : Theme.ink
                                        elide: Text.ElideRight
                                    }
                                    Button {
                                        flat: true
                                        text: "Ouvrir"
                                        palette.buttonText: msg.mine ? "white" : Theme.brand
                                        onClicked: view.openAttachment(msg.attachment.storagePath)
                                    }
                                }
                            }

                            Label {
                                width: parent.width
                                text: msg.hasAttachment
                                      ? ((msg.attachment.fileName || "Pièce jointe")
                                         + " · " + (msg.attachment.mimeType || "")
                                         + " · " + view.formatSize(msg.attachment.sizeBytes || 0))
                                      : ""
                                font.pixelSize: 11
                                color: msg.mine ? "#FFFFFFBF" : Theme.secondary
                                elide: Text.ElideRight
                            }

                            Label {
                                visible: msg.hasAttachment &&
                                         (msg.attachment.exists !== true ||
                                          imagePreview.failedSource === msg.attachment.storagePath)
                                width: parent.width
                                text: "Fichier absent ou inaccessible"
                                font.pixelSize: 11
                                color: msg.mine ? "white" : Theme.negative
                            }
                        }

                        Label {
                            visible: msg.modelData.deleted || msg.modelData.text.length > 0
                            width: parent.width
                            text: msg.modelData.deleted ? "Message supprimé" : msg.modelData.text
                            font.italic: msg.modelData.deleted === true
                            wrapMode: Text.Wrap
                            color: msg.mine ? "white" : Theme.ink
                        }
                        Label {
                            anchors.right: parent.right
                            text: view.hour(msg.modelData.time)
                                  + (msg.modelData.edited ? " · modifié" : "")
                                  + (msg.modelData.readState === "unread" ? " · Non lu"
                                     : (msg.modelData.readState === "read" ? " · Lu" : ""))
                            font.pixelSize: 11
                            color: msg.mine ? "#FFFFFFA6"
                                   : (msg.modelData.readState === "unread"
                                      ? Theme.brand : Theme.grey)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: !msg.modelData.deleted
                        onClicked: msgMenu.popup()
                    }
                    Menu {
                        id: msgMenu
                        Row {
                            padding: 4
                            Repeater {
                                model: ["👍", "❤️", "😂", "😮"]
                                delegate: ToolButton {
                                    required property string modelData
                                    text: modelData
                                    onClicked: { AppBridge.react(msg.modelData.id, modelData); msgMenu.close() }
                                }
                            }
                        }
                        MenuItem { text: "Répondre"; onTriggered: { view.editing = null; view.replyTo = msg.modelData } }
                        MenuItem { visible: msg.mine; height: visible ? implicitHeight : 0; text: "Modifier"; onTriggered: { view.replyTo = null; view.editing = msg.modelData; input.text = msg.modelData.text } }
                        MenuItem { visible: msg.mine; height: visible ? implicitHeight : 0; text: "Supprimer"; onTriggered: AppBridge.remove(msg.modelData.id) }
                    }
                }

                Label {
                    id: reactions
                    anchors.top: bubble.bottom
                    anchors.topMargin: 2
                    anchors.right: msg.mine ? parent.right : undefined
                    anchors.left: msg.mine ? undefined : parent.left
                    visible: Object.keys(msg.modelData.reactions).length > 0
                    font.pixelSize: 12
                    text: Object.keys(msg.modelData.reactions).map(function (e) { return e + " " + msg.modelData.reactions[e] }).join("  ")
                }
            }
        }

        Rectangle {
            visible: view.editing !== null || view.replyTo !== null
            Layout.fillWidth: true
            height: visible ? 30 : 0
            color: Theme.brand50
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 8
                Label {
                    Layout.fillWidth: true
                    color: Theme.brandDark
                    font.pixelSize: 13
                    elide: Text.ElideRight
                    text: view.editing ? "Modification du message" : (view.replyTo ? "Réponse à : " + view.replyTo.text : "")
                }
                ToolButton { text: "✕"; onClicked: { view.editing = null; view.replyTo = null; input.text = "" } }
            }
        }

        Rectangle {
            visible: AppBridge.lastError.length > 0
            Layout.fillWidth: true
            height: visible ? 30 : 0
            color: Theme.brand50
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 8
                Label {
                    Layout.fillWidth: true
                    color: Theme.negative
                    font.pixelSize: 13
                    elide: Text.ElideRight
                    text: AppBridge.lastError
                }
                ToolButton { text: "✕"; onClicked: AppBridge.lastError = "" }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 64
            color: Theme.surface
            RowLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                Button {
                    flat: true
                    text: "📎"
                    font.pixelSize: 18
                    ToolTip.text: "Joindre un fichier"
                    ToolTip.visible: hovered
                    onClicked: attachmentDialog.open()
                }
                TextField {
                    id: input
                    Layout.fillWidth: true
                    placeholderText: "Message"
                    onAccepted: view.submit()
                }
                Button {
                    id: sendBtn
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 44
                    contentItem: Label { text: view.editing ? "✓" : "➤"; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    background: Rectangle { radius: 22; color: sendBtn.down ? Theme.brandDark : Theme.brand }
                    onClicked: view.submit()
                }
            }
        }
    }

    Dialog {
        id: groupInfoDialog
        objectName: "groupInfoDialog"
        title: "Informations du groupe"
        modal: true
        anchors.centerIn: parent
        width: 460
        standardButtons: Dialog.Close

        function load() {
            infoName.text = view.conv ? (view.conv.title || "") : ""
            infoDescription.text = view.conv ? (view.conv.description || "") : ""
            infoAdminsOnly.checked = view.conv && view.conv.onlyAdminsCanPost === true
        }

        onOpened: load()

        contentItem: ColumnLayout {
            spacing: 12

            Label {
                text: "Nom du groupe"
                color: Theme.secondary
            }

            TextField {
                id: infoName
                Layout.fillWidth: true
                maximumLength: 80
                enabled: view.canManage
            }

            Label {
                text: "Description"
                color: Theme.secondary
            }

            TextField {
                id: infoDescription
                Layout.fillWidth: true
                enabled: view.canManage
            }

            CheckBox {
                id: infoAdminsOnly
                text: "Seuls les administrateurs peuvent publier"
                enabled: view.canManage
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.hairline }

            Label {
                text: "Code d'invitation"
                color: Theme.secondary
            }

            TextField {
                Layout.fillWidth: true
                readOnly: true
                selectByMouse: true
                text: view.conv && view.conv.inviteCode
                      ? view.conv.inviteCode
                      : "Réservé aux administrateurs"
            }

            Label {
                Layout.fillWidth: true
                visible: AppBridge.lastError.length > 0
                text: AppBridge.lastError
                color: Theme.negative
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true

                Button { text: "Annuler"; onClicked: groupInfoDialog.close() }
                Item { Layout.fillWidth: true }
                Button {
                    text: "Enregistrer"
                    highlighted: true
                    enabled: view.canManage && infoName.text.trim().length > 0
                    onClicked: {
                        if (AppBridge.updateConversationInfo(
                                view.conversationId,
                                infoName.text.trim(),
                                infoDescription.text.trim(),
                                infoAdminsOnly.checked))
                            groupInfoDialog.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: membersDialog
        objectName: "membersDialog"
        title: "Membres"
        modal: true
        anchors.centerIn: parent
        width: 540
        height: 560
        standardButtons: Dialog.Close

        property string query: ""
        property var memberList: []

        function refresh() {
            memberList = AppBridge.groupMembers(view.conversationId)
        }

        onOpened: {
            memberInput.text = ""
            query = ""
            refresh()
        }

        Connections {
            target: AppBridge
            function onConversationsChanged() { membersDialog.refresh() }
        }

        contentItem: ColumnLayout {
            spacing: 10

            Label {
                text: "Membres de « " + (view.conv ? view.conv.title : "") + " »"
                font.bold: true
                color: Theme.ink
                Layout.fillWidth: true
            }

            TextField {
                id: memberInput
                Layout.fillWidth: true
                placeholderText: "Rechercher un contact à ajouter..."
                visible: view.canManage
                height: visible ? implicitHeight : 0
                onTextChanged: membersDialog.query = text
            }

            Label {
                visible: view.canManage
                height: visible ? implicitHeight : 0
                text: "Ajouter un membre"
                color: Theme.secondary
            }

            ListView {
                id: candidateList
                Layout.fillWidth: true
                Layout.preferredHeight: view.canManage ? 150 : 0
                clip: true
                spacing: 2
                visible: view.canManage

                model: AppBridge.users(membersDialog.query).filter(function (u) {
                    if (u.id === AppBridge.me) return false
                    for (var i = 0; i < membersDialog.memberList.length; i++)
                        if (membersDialog.memberList[i].id === u.id) return false
                    return true
                })

                delegate: Rectangle {
                    required property var modelData
                    width: candidateList.width
                    height: 50
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 4
                        Avatar { name: modelData.name || "?"; size: 34; imageSource: modelData.avatar || "" }
                        Label { Layout.fillWidth: true; text: modelData.name || "Utilisateur"; color: Theme.ink }
                        Button {
                            text: "Ajouter"
                            onClicked: AppBridge.addConversationMember(view.conversationId, modelData.id)
                        }
                    }
                }

                Label {
                    anchors.centerIn: parent
                    visible: candidateList.count === 0
                    text: "Aucun contact disponible."
                    color: Theme.secondary
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.hairline }

            ListView {
                id: membersList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: membersDialog.memberList

                delegate: Rectangle {
                    required property var modelData
                    width: membersList.width
                    height: 58
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 4
                        spacing: 8

                        Avatar {
                            name: modelData.name || "?"
                            size: 38
                            imageSource: modelData.avatar || ""
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Label {
                                text: modelData.name || "Utilisateur"
                                font.bold: true
                                color: Theme.ink
                                elide: Text.ElideRight
                            }
                            Label {
                                text: modelData.role === "owner" ? "Propriétaire"
                                      : (modelData.role === "admin" ? "Administrateur" : "Membre")
                                color: Theme.secondary
                                font.pixelSize: 12
                            }
                        }

                        Button {
                            visible: view.isOwner && modelData.role !== "owner"
                            height: visible ? implicitHeight : 0
                            text: "Transférer"
                            onClicked: view.askConfirmation(
                                "transfer",
                                "Transférer la propriété à « " + modelData.name + " » ?",
                                modelData.id)
                        }

                        Button {
                            visible: view.isOwner && modelData.role !== "owner"
                            height: visible ? implicitHeight : 0
                            text: modelData.role === "admin" ? "Rétrograder" : "Promouvoir"
                            onClicked: AppBridge.setMemberRole(
                                view.conversationId, modelData.id,
                                modelData.role === "admin" ? "member" : "admin")
                        }

                        Button {
                            visible: view.canManage && modelData.role !== "owner"
                            height: visible ? implicitHeight : 0
                            enabled: view.isOwner || modelData.role !== "admin"
                            text: "Retirer"
                            onClicked: view.askConfirmation(
                                "removeMember",
                                "Retirer « " + modelData.name + " » du groupe ?",
                                modelData.id)
                        }
                    }

                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.hairline
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: AppBridge.lastError.length > 0
                text: AppBridge.lastError
                color: Theme.negative
                wrapMode: Text.WordWrap
            }
        }
    }

    Dialog {
        id: confirmDialog
        objectName: "viewConfirmDialog"
        title: "Confirmer"
        modal: true
        anchors.centerIn: parent
        width: 420
        standardButtons: Dialog.Yes | Dialog.No

        property string message: ""

        contentItem: Label {
            text: confirmDialog.message
            wrapMode: Text.WordWrap
            color: Theme.ink
        }

        onAccepted: {
            var id = view.pendingActionConversationId
            var action = view.pendingAction
            var targetId = view.pendingTargetId
            view.pendingAction = ""
            var ok = false
            if (action === "leave")
                ok = AppBridge.leaveConversation(id)
            else if (action === "remove")
                ok = AppBridge.removeConversationFromMyList(id)
            else if (action === "delete")
                ok = AppBridge.deleteConversation(id)
            else if (action === "removeMember")
                ok = AppBridge.removeConversationMember(id, targetId)
            else if (action === "transfer")
                ok = AppBridge.transferOwnership(id, targetId)
            if (ok)
                AppBridge.lastError = ""
        }
    }

    FileDialog {
        id: attachmentDialog
        objectName: "attachmentFileDialog"
        title: "Choisir une pièce jointe"
        nameFilters: ["Tous les fichiers (*)"]
        onAccepted: {
            var messageId = AppBridge.sendAttachment(
                view.conversationId, selectedFile.toString(), input.text.trim())
            if (messageId > 0)
                input.text = ""
        }
    }
}
