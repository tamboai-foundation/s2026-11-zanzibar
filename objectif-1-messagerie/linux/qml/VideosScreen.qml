import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMultimedia
import models 1.0

// Fil de vidéos : défilement vertical page par page, publication,
// lecture vidéo, interactions et gestion des publications.
Rectangle {
    id: videos
    color: "black"

    property bool mineOnly: false
    property int commentsFor: 0
    property string errorMessage: ""

    function reloadFeed() {
        var items = PublicationsBridge.feed()
        if (mineOnly) {
            items = items.filter(function(post) {
                return post.authorId === PublicationsBridge.currentUserId
            })
        }
        feed.model = items
    }

    function timeAgo(value) {
        var date = Date.parse(value)
        if (isNaN(date)) return ""

        var seconds = Math.max(0, Math.floor((Date.now() - date) / 1000))
        if (seconds < 60) return "À l'instant"
        if (seconds < 3600) return Math.floor(seconds / 60) + " min"
        if (seconds < 86400) return Math.floor(seconds / 3600) + " h"
        return Math.floor(seconds / 86400) + " j"
    }

    function reportMutation() {
        errorMessage = PublicationsBridge.lastError
        if (errorMessage !== "") errorTimer.restart()
    }

    function togglePostLike(postId) {
        PublicationsBridge.toggleLike(postId)
        reportMutation()
    }

    function removePost(postId) {
        PublicationsBridge.removePost(postId)
        reportMutation()
        reloadFeed()
    }

    Component.onCompleted: reloadFeed()
    onMineOnlyChanged: reloadFeed()
    readonly property var gradients: [["#F43F5E", "#FB923C"], ["#4F46E5", "#38BDF8"], ["#059669", "#A3E635"], ["#C026D3", "#F472B6"], ["#1E293B", "#64748B"]]

    function isImage(path) {
        return /\.(jpe?g|png|gif|webp|bmp)$/i.test(path)
    }

    function fileName(path) {
        var i = Math.max(path.lastIndexOf("/"), path.lastIndexOf("\\"))
        return path.substring(i + 1)
    }

    ListView {
        id: feed
        anchors.fill: parent
        orientation: ListView.Vertical
        snapMode: ListView.SnapOneItem
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        model: []

        delegate: Rectangle {
            id: page
            required property var modelData
            property bool activePage: ListView.isCurrentItem
            width: feed.width
            height: feed.height
            gradient: Gradient {
                GradientStop { position: 0.0; color: videos.gradients[page.modelData.id % 5][0] }
                GradientStop { position: 1.0; color: videos.gradients[page.modelData.id % 5][1] }
            }

            onActivePageChanged: {
                if (videoContainer.visible) {
                    if (activePage)
                        videoPlayer.play()
                    else
                        videoPlayer.pause()
                }
            }

            Component.onCompleted: {
                if (activePage && videoContainer.visible)
                    videoPlayer.play()
            }

            Column {
                anchors.centerIn: parent
                width: parent.width - 200
                spacing: 8
                Image {
                    id: mediaPreview
                    property string failedSource: ""
                    width: parent.width
                    height: visible ? Math.min(implicitHeight, 420) : 0
                    visible: page.modelData.mediaPath !== "" &&
                             page.modelData.mediaExists !== false &&
                             videos.isImage(page.modelData.mediaPath) &&
                             failedSource !== page.modelData.mediaPath
                    source: visible ? page.modelData.mediaPath : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    onStatusChanged: {
                        if (status === Image.Error && source.length > 0)
                            failedSource = source
                    }
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    visible: page.modelData.mediaPath !== "" &&
                             (page.modelData.mediaExists === false ||
                              mediaPreview.failedSource === page.modelData.mediaPath)
                    color: "white"
                    text: "Média absent ou inaccessible"
                }
                Item {
                    id: videoContainer
                    width: parent.width
                    height: visible ? 420 : 0
                    visible: page.modelData.mediaPath !== "" &&
                             page.modelData.mediaExists !== false &&
                             (page.modelData.mediaType === "VIDEO" ||
                              String(page.modelData.mimeType).indexOf("video/") === 0)

                    MediaPlayer {
                        id: videoPlayer
                        source: videoContainer.visible
                                ? page.modelData.mediaPath : ""
                        videoOutput: videoOutput
                        audioOutput: AudioOutput {
                            muted: true
                        }

                        onErrorOccurred: function(error, errorString) {
                            console.warn("Erreur de lecture vidéo :",
                                         errorString)
                        }
                    }

                    VideoOutput {
                        id: videoOutput
                        anchors.fill: parent
                        fillMode: VideoOutput.PreserveAspectFit
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        width: 54
                        height: 54
                        radius: 27
                        color: "#88000000"
                        visible: videoPlayer.playbackState !== MediaPlayer.PlayingState

                        Label {
                            anchors.centerIn: parent
                            color: "white"
                            font.pixelSize: 25
                            text: "▶"
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            if (videoPlayer.playbackState === MediaPlayer.PlayingState)
                                videoPlayer.pause()
                            else
                                videoPlayer.play()
                        }
                    }
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: "white"
                    font.pixelSize: 28
                    font.bold: true
                    text: page.modelData.caption
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 90
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "transparent" }
                    GradientStop { position: 1.0; color: "#99000000" }
                }
                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 20
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 20
                    spacing: 8
                    Avatar {
                        name: page.modelData.author
                        size: 32
                        imageSource: {
                            var u = AppBridge.userById(page.modelData.authorId)
                            return u && u.avatar ? u.avatar : ""
                        }
                    }
                    Label { anchors.verticalCenter: parent.verticalCenter; color: "white"; font.bold: true; text: page.modelData.author }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        color: "white"
                        opacity: 0.7
                        font.pixelSize: 12
                        text: videos.timeAgo(page.modelData.time) + (page.modelData.edited ? " · modifié" : "")
                    }
                }
            }

            Column {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 18

                Column {
                    spacing: 2
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        font.pixelSize: 30
                        text: page.modelData.likedByMe ? "❤️" : "🤍"
                        MouseArea {
                            anchors.fill: parent
                            enabled: PublicationsBridge.currentUserId > 0
                            onClicked: videos.togglePostLike(page.modelData.id)
                        }
                    }
                    Label { anchors.horizontalCenter: parent.horizontalCenter; color: "white"; font.bold: true; font.pixelSize: 12; text: page.modelData.likeCount }
                }
                Column {
                    spacing: 2
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        font.pixelSize: 30
                        text: "💬"
                        MouseArea { anchors.fill: parent; onClicked: videos.commentsFor = page.modelData.id }
                    }
                    Label { anchors.horizontalCenter: parent.horizontalCenter; color: "white"; font.bold: true; font.pixelSize: 12; text: PublicationsBridge.commentCount(page.modelData.id) }
                }
                Label {
                    visible: PublicationsBridge.currentUserId > 0 &&
                             page.modelData.authorId === PublicationsBridge.currentUserId
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: "white"
                    font.pixelSize: 30
                    text: "⋮"
                    MouseArea { anchors.fill: parent; onClicked: postMenu.popup() }
                    Menu {
                        id: postMenu
                        MenuItem {
                            text: "Modifier la légende"
                            onTriggered: {
                                editDialog.postId = page.modelData.id
                                editField.text = page.modelData.caption
                                editDialog.mediaPath = page.modelData.mediaPath
                                editDialog.open()
                            }
                        }
                        MenuItem { text: "Supprimer la vidéo"; onTriggered: videos.removePost(page.modelData.id) }
                    }
                }
            }
        }
    }

    Label {
        anchors.centerIn: parent
        visible: feed.count === 0
        color: "white"
        opacity: 0.8
        text: videos.mineOnly ? "Vous n'avez rien publié pour l'instant." : "Aucune publication pour le moment."
    }

    // Barre du haut : Pour vous / Mes vidéos / + Publier
    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 52
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#80000000" }
            GradientStop { position: 1.0; color: "transparent" }
        }
        Row {
            anchors.centerIn: parent
            spacing: 24
            Label { color: "white"; font.bold: true; opacity: videos.mineOnly ? 0.6 : 1; text: "Pour vous"; MouseArea { anchors.fill: parent; onClicked: videos.mineOnly = false } }
            Label { color: "white"; font.bold: true; opacity: videos.mineOnly ? 1 : 0.6; text: "Mes vidéos"; MouseArea { anchors.fill: parent; onClicked: videos.mineOnly = true } }
        }
        Button {
            anchors.right: parent.right
            anchors.rightMargin: 54
            anchors.verticalCenter: parent.verticalCenter
            text: "+ Publier"
            palette.button: Theme.brand
            palette.buttonText: "white"
            onClicked: {
                publishCaption.text = ""
                publishDialog.mediaPath = ""
                publishDialog.open()
            }
        }


    }

    Connections {
        target: PublicationsBridge

        function onPostsChanged() {
            videos.reloadFeed()
        }

        function onCommentsChanged() {
            if (videos.commentsFor !== 0)
                panel.reloadComments()
        }

        function onCurrentUserChanged() {
            videos.reloadFeed()
        }
    }

    Connections {
        target: AppBridge

        function onUserChanged() {
            videos.reloadFeed()
        }
    }

    Connections {
        target: Accounts

        function onProfileUpdated(userId) {
            videos.reloadFeed()
            if (videos.commentsFor !== 0)
                panel.reloadComments()
        }
    }

    Timer {
        id: errorTimer
        interval: 4000
        onTriggered: videos.errorMessage = ""
    }

    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 65
        z: 100
        visible: videos.errorMessage !== ""
        text: videos.errorMessage
        color: "white"
        padding: 12
        background: Rectangle {
            color: Theme.negative
            radius: 8
        }
    }

    // Commentaires et réponses
    Rectangle {
        anchors.fill: parent
        visible: videos.commentsFor !== 0
        color: "#66000000"
        MouseArea { anchors.fill: parent; onClicked: videos.commentsFor = 0 }

        Rectangle {
            id: panel
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 420
            color: Theme.surface

            property int replyTo: 0
            property int editing: 0
            property var all: []

            function reloadComments() {
                all = videos.commentsFor !== 0
                      ? PublicationsBridge.commentsOf(videos.commentsFor)
                      : []
            }
            function reportMutation() {
              videos.reportMutation()
            }
            onVisibleChanged: {
                if (visible) reloadComments()
            }
            function visibleOnes() {
                return all.filter(function (c) {
                    return !c.deleted || all.some(function (r) { return r.parentId === c.id && !r.deleted })
                })
            }
            function roots() { return visibleOnes().filter(function (c) { return c.parentId === 0 }) }
            function repliesOf(id) { return visibleOnes().filter(function (c) { return c.parentId === id }) }
            function submit() {
                var value = commentField.text.trim()
                if (value === "") return
                var success = false

                if (PublicationsBridge.currentUserId <= 0) return

                if (editing) {
                    success = PublicationsBridge.editComment(editing, value)
                } else {
                    var parent = 0
                    all.forEach(function (c) {
                        if (c.id === replyTo)
                            parent = c.parentId ? c.parentId : c.id
                    })
                    success = PublicationsBridge.addComment(
                        videos.commentsFor, value, parent
                    )
                }

                videos.reportMutation()

                if (success) {
                    commentField.text = ""
                    replyTo = 0
                    editing = 0
                    reloadComments()
                }
            }

            MouseArea { anchors.fill: parent }   // les clics dans le panneau ne ferment pas

            ColumnLayout {
                anchors.fill: parent
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 12
                    Label { Layout.fillWidth: true; font.bold: true; text: "Commentaires (" + PublicationsBridge.commentCount(videos.commentsFor) + ")" }
                    Button { flat: true; text: "✕"; onClicked: videos.commentsFor = 0 }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.hairline }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.margins: 12
                    clip: true
                    spacing: 12
                    model: panel.roots()
                    delegate: Column {
                        id: thread
                        required property var modelData
                        width: ListView.view.width
                        spacing: 8
                        CommentLine { width: parent.width; comment: thread.modelData; panelRef: panel; input: commentField }
                        Repeater {
                            model: panel.repliesOf(thread.modelData.id)
                            delegate: CommentLine {
                                required property var modelData
                                x: 42
                                width: thread.width - 42
                                comment: modelData
                                panelRef: panel
                                input: commentField
                            }
                        }
                    }
                    Label { visible: parent.count === 0; text: "Aucun commentaire. Soyez le premier !"; color: Theme.secondary }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.hairline }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    visible: panel.replyTo !== 0 || panel.editing !== 0
                    color: Theme.brand50
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        Label {
                            Layout.fillWidth: true
                            font.pixelSize: 12
                            color: Theme.brandDark
                            text: panel.editing !== 0 ? "Modification du commentaire" : "Réponse en cours"
                        }
                        Button { flat: true; text: "Annuler"; onClicked: { panel.replyTo = 0; panel.editing = 0; commentField.text = "" } }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 12
                    TextField { id: commentField; Layout.fillWidth: true; placeholderText: "Ajouter un commentaire…"; onAccepted: panel.submit() }
                    Button { text: panel.editing !== 0 ? "✓" : "➤"; enabled: commentField.text.trim() !== ""; onClicked: panel.submit() }
                }
            }
        }
    }


    FileDialog {
        id: videoFile
        title: "Choisir une photo ou une vidéo"
        nameFilters: ["Photos et vidéos (*.jpg *.jpeg *.png *.gif *.webp *.bmp *.mp4 *.mov *.mkv *.webm *.avi)", "Tous les fichiers (*)"]
        onAccepted: publishDialog.mediaPath = selectedFile.toString()
    }

    Popup {
        id: publishDialog
        property string mediaPath: ""
        anchors.centerIn: parent
        width: 420
        modal: true
        padding: 20
        background: Rectangle { color: Theme.surface; radius: 20 }
        contentItem: ColumnLayout {
            spacing: 12
            Label { text: "Publier"; font.pixelSize: 20; font.bold: true }
            Button {
                Layout.fillWidth: true
                text: publishDialog.mediaPath !== "" ? "🎬 " + videos.fileName(publishDialog.mediaPath) : "Ajouter une photo ou une vidéo (facultatif)"
                onClicked: videoFile.open()
            }
            TextField { id: publishCaption; Layout.fillWidth: true; placeholderText: "Légende" }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { flat: true; text: "Annuler"; onClicked: publishDialog.close() }

                Button {
                    text: "Publier"
                    enabled: PublicationsBridge.currentUserId > 0 &&
                     (publishDialog.mediaPath !== "" ||
                      publishCaption.text.trim() !== "")
                    onClicked: {
                        if (PublicationsBridge.currentUserId <= 0)
                            return

                        var success = PublicationsBridge.publishPost(
                            publishCaption.text,
                            publishDialog.mediaPath
                        )

                        videos.reportMutation()

                        if (!success)
                            return

                        publishDialog.close()
                        publishCaption.text = ""
                        publishDialog.mediaPath = ""
                        videos.mineOnly = false
                        videos.reloadFeed()
                        feed.positionViewAtBeginning()
                    }
                }
            }
        }
    }
    Popup {
        id: editDialog
        property int postId: 0
        property string mediaPath: ""
        anchors.centerIn: parent
        width: 420
        modal: true
        padding: 20
        background: Rectangle { color: Theme.surface; radius: 20 }
        contentItem: ColumnLayout {
            spacing: 12
            Label { text: "Modifier la légende"; font.pixelSize: 20; font.bold: true }
            TextField { id: editField; Layout.fillWidth: true }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { flat: true; text: "Annuler"; onClicked: editDialog.close() }
                Button {
                    text: "Enregistrer"
                    enabled: PublicationsBridge.currentUserId > 0
                    onClicked: {
                        var success = PublicationsBridge.editPost(
                            editDialog.postId,
                            editField.text,
                            editDialog.mediaPath
                        )
                        videos.reportMutation()
                        if (success) editDialog.close()
                    }
                }
            }
        }
    }
}
