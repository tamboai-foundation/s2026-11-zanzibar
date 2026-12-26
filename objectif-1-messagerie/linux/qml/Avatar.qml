import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: avatar

    property string name: ""
    property int size: 44
    property string imageSource: ""
    property string failedSource: ""

    onImageSourceChanged: failedSource = ""

    width: size
    height: size
    radius: size / 2
    color: Theme.brand100
    clip: true

    Image {
        anchors.fill: parent
        source: avatar.imageSource
        visible: avatar.imageSource.length > 0 && avatar.failedSource !== avatar.imageSource
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: true
        onStatusChanged: {
            if (status === Image.Error)
                avatar.failedSource = source
        }
    }

    Label {
        anchors.centerIn: parent
        visible: avatar.imageSource.length === 0 ||
                 avatar.failedSource === avatar.imageSource
        text: avatar.name.length
              ? avatar.name.charAt(0).toUpperCase()
              : "?"
        color: Theme.brandDark
        font.bold: true
        font.pixelSize: avatar.size / 2.4
    }
}
