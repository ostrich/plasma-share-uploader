pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

PageScrollView {
    id: root

    default property alias fields: form.data

    // The software renderer can lose an empty intersection between nested clips.
    // Cull a nested viewport when it is wholly outside the scrolling form.
    function inView(top: real, extent: real): bool {
        const viewport = root.contentItem as Flickable;
        return !viewport || (top < viewport.contentY + viewport.height && top + extent > viewport.contentY);
    }

    GridLayout {
        id: form

        columnSpacing: 12
        columns: 2
        rowSpacing: 8
        width: root.availableWidth
    }
}
