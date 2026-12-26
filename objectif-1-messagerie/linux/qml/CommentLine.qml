import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: line

    property var comment
    property var panelRef
    property var input

    implicitHeight: content.implicitHeight

    function timeAgo(value) {
        var timestamp = Date.parse(value)
        if (isNaN(timestamp)) return ""

        var seconds = Math.max(0, Math.floor((Date.now() - timestamp) / 1000))

        if (seconds < 60) return "à l'instant"
        if (seconds < 3600) return "il y a " + Math.floor(seconds / 60) + " min"
        if (seconds < 86400) return "il y a " + Math.floor(seconds / 3600) + " h"

        return "il y a " + Math.floor(seconds / 86400) + " j"
    }

    RowLayout {
        id: content
        width: parent.width
        spacing: 10

        Avatar {
            Layout.alignment: Qt.AlignTop
            name: line.comment ? line.comment.author : "Utilisateur"
            size: 32
            imageSource: {
                var u = line.comment ? AppBridge.userById(line.comment.authorId) : null
                return u && u.avatar ? u.avatar : ""
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Label {
                Layout.fillWidth: true
                font.pixelSize: 13
                elide: Text.ElideRight

                text: line.comment
                      ? line.comment.author + " · " +
                        line.timeAgo(line.comment.time) +
                        (line.comment.edited ? " · modifié" : "")
                      : ""
            }

            Label {
                Layout.fillWidth: true
                visible: line.comment && line.comment.deleted
                color: Theme.secondary
                font.italic: true
                text: "Commentaire supprimé"
            }

            Label {
                Layout.fillWidth: true
                visible: line.comment && !line.comment.deleted
                wrapMode: Text.WordWrap
                text: line.comment ? line.comment.text : ""
            }

            Row {
                visible: line.comment && !line.comment.deleted
                spacing: 14

                Label {
                    color: Theme.secondary
                    font.pixelSize: 12

                    text: (line.comment.liked ? "❤️ " : "🤍 ") +
                          (line.comment.likeCount || 0)

                    MouseArea {
                        anchors.fill: parent
                        enabled: PublicationsBridge.currentUserId > 0
                     onClicked: {
                         PublicationsBridge.toggleCommentLike(line.comment.id)
                         line.panelRef.reportMutation()
                      }
                    }
                }

                Label {
                    color: Theme.secondary
                    font.pixelSize: 12
                    text: "Répondre"

                    MouseArea {
                        anchors.fill: parent
                        enabled: PublicationsBridge.currentUserId > 0

                        onClicked: {
                            line.panelRef.editing = 0

                            line.panelRef.replyTo =
                                line.comment.parentId > 0
                                ? line.comment.parentId
                                : line.comment.id

                            line.input.forceActiveFocus()
                        }
                    }
                }

                Label {
                    visible: PublicationsBridge.currentUserId > 0 &&
                             line.comment.authorId === PublicationsBridge.currentUserId

                    color: Theme.secondary
                    font.pixelSize: 12
                    text: "Modifier"

                    MouseArea {
                        anchors.fill: parent

                        onClicked: {
                            line.panelRef.editing = line.comment.id
                            line.panelRef.replyTo = 0
                            line.input.text = line.comment.text
                            line.input.forceActiveFocus()
                        }
                    }
                }

                Label {
                    visible: PublicationsBridge.currentUserId > 0 &&
                             line.comment.authorId === PublicationsBridge.currentUserId

                    color: Theme.negative
                    font.pixelSize: 12
                    text: "Supprimer"

                    MouseArea {
                        anchors.fill: parent
                     onClicked: {
                      var success = PublicationsBridge.removeComment(line.comment.id)

                      line.panelRef.reportMutation()

                         if (success)
                            line.panelRef.reloadComments()
                      }
                    }
                }
            }
        }
    }
}
