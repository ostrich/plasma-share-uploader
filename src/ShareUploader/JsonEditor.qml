pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import org.kde.syntaxhighlighting as Syntax

Item {
    id: root

    property alias editor: input
    signal edited(string value)

    readonly property Flickable viewport: scroll.contentItem as Flickable
    property var lines: []

    function updateLines() {
        if (!visible || !viewport || viewport.height <= 0) return;
        const top = Math.max(input.topPadding, viewport.contentY);
        const first = input.positionAt(input.leftPadding, top);
        const last = input.positionAt(input.leftPadding, top + viewport.height);
        lines = JsonLines.visibleBlocks(input.textDocument, first, last);
    }

    onVisibleChanged: Qt.callLater(updateLines)
    Component.onCompleted: Qt.callLater(updateLines)
    Connections {
        target: root.viewport
        function onContentYChanged() { Qt.callLater(root.updateLines); }
        function onHeightChanged() { Qt.callLater(root.updateLines); }
    }

    FontMetrics {
        id: metrics
        font: input.font
    }
    Rectangle {
        id: gutter
        objectName: input.objectName + ".gutter"
        anchors.left: parent.left
        anchors.top: scroll.top
        anchors.bottom: scroll.bottom
        width: Math.ceil(metrics.advanceWidth("0") * Math.max(2, String(input.lineCount).length)) + 18
        clip: true
        color: input.palette.alternateBase

        Repeater {
            model: root.lines.length
            delegate: Text {
                required property int index
                readonly property var line: root.lines[index]
                readonly property rect bounds: input.positionToRectangle(line.position)
                readonly property bool current: input.activeFocus && bounds.y === input.cursorRectangle.y
                objectName: input.objectName + ".line." + line.number
                width: gutter.width - 8
                height: bounds.height
                y: bounds.y - root.viewport.contentY + root.viewport.y
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                text: line.number
                font: input.font
                color: input.palette.text
                opacity: current ? 1 : 0.6
                Accessible.ignored: true
            }
        }
    }
    ScrollView {
        id: scroll
        anchors.left: gutter.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        clip: true

        TextArea {
            id: input
            font.family: "monospace"
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.NoWrap
            onTextChanged: {
                Qt.callLater(root.updateLines);
                if (activeFocus) root.edited(text);
            }
            onContentHeightChanged: Qt.callLater(root.updateLines)
            Syntax.SyntaxHighlighter {
                textEdit: input
                definition: "JSON"
                theme: Syntax.Repository.theme(input.palette.base.hslLightness < 0.5 ? "Tokyo Night" : "Tokyo Night Light")
            }
            Rectangle {
                objectName: input.objectName + ".currentLine"
                visible: input.activeFocus
                z: -0.5
                y: input.cursorRectangle.y
                height: input.cursorRectangle.height
                width: input.width
                color: input.palette.highlight
                opacity: 0.12
            }
        }
    }
}
