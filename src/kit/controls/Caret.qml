import QtQuick
import QtQuick.Shapes
import ImageViewerKit

// A small triangle, pointing the way it leads. The shape is inside an item because a Shape takes
// its implicit size from its path, and would turn about the triangle's middle, not the square's.
// Not a Canvas: Qt 6.12.1 leaks a little with each one.
Item {
    id: caret

    property int rotationAngle: 0  // 0 points right
    property color fill: Theme.caret

    implicitWidth: 10
    implicitHeight: 10
    rotation: rotationAngle

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: caret.fill
            strokeColor: "transparent"
            startX: 3; startY: 1.5
            PathLine { x: 7.5; y: 5 }
            PathLine { x: 3; y: 8.5 }
            PathLine { x: 3; y: 1.5 }
        }
    }
}
