import QtQuick
import ImageViewer

// Draws an ImageView through Magic Kernel Sharp 2013. The view renders its tiles into a texture
// at the resolution of its level, which is what lets the kernel reach across tile edges. Two
// passes take that to the screen's pixels in linear light, and this one sharpens the reduced
// picture in display encoding.
ShaderEffect {
    id: sharpened

    required property ImageView view
    property bool colorPreview: false  // the view's colour adjustment, drawn before the kernel

    readonly property size composite: view.resampleTextureSize
    readonly property rect bounds: view.resampleBounds

    fragmentShader: "qrc:/shaders/mks_sharpen.frag.qsb"
    property var source: ShaderEffectSource {
        sourceItem: vertical
        hideSource: true
        smooth: false
        format: ShaderEffectSource.RGBA16F
        textureSize: sharpened.texSize
    }
    property size deviceSize: Qt.size(width * view.resampleDevicePixelRatio, height * view.resampleDevicePixelRatio)
    // A pixel more on each side, for the sharpening to read at the view's edges.
    property size texSize: Qt.size(Math.ceil(deviceSize.width) + 2, Math.ceil(deviceSize.height) + 2)
    property real sharpen: view.resampleRatio >= 1 ? 1 : 0
    property real ditherStep: ViewSettings.ditherStep
    property vector4d imageRect: Qt.vector4d(view.resampleImageRect.x, view.resampleImageRect.y,
                                             view.resampleImageRect.x + view.resampleImageRect.width,
                                             view.resampleImageRect.y + view.resampleImageRect.height)

    // The level's pixels adjusted one for one, at the size the kernel reads them.
    ColorPreviewEffect {
        id: colored
        anchors.fill: parent
        visible: sharpened.colorPreview
        view: sharpened.view
        sourceItem: sharpened.view
        textureSize: sharpened.composite
        ditherStep: 0  // the kernel follows
        linearOut: true  // and encodes
    }

    component FilterPass: ShaderEffect {
        anchors.fill: parent
        blending: false
        fragmentShader: "qrc:/shaders/mks_filter.frag.qsb"
        property real ratio: sharpened.view.resampleRatio
        property real spacing: sharpened.view.resampleSpacing
        property real sharpenOnly: sharpened.view.resampleSharpenOnly ? 1 : 0
    }

    FilterPass {
        id: horizontal
        // Shown again by hand when the effect goes, as the garbage collector may take its time
        // with this source and the view would stay hidden until then.
        Component.onDestruction: source.hideSource = false
        property var source: ShaderEffectSource {
            sourceItem: sharpened.colorPreview ? colored : sharpened.view
            hideSource: true
            smooth: false
            format: ShaderEffectSource.RGBA16F
            textureSize: sharpened.composite
        }
        property real down: 0
        property real destSize: sharpened.texSize.width
        property real texSize: sharpened.composite.width
        property real phase: sharpened.view.resamplePhase.x - ratio
        property real boundLow: sharpened.bounds.x
        property real boundHigh: sharpened.bounds.x + sharpened.bounds.width
        property real decodeInput: sharpened.view.linearTiles ? 0 : 1
        property real encodeOutput: 0
    }

    FilterPass {
        id: vertical
        property var source: ShaderEffectSource {
            sourceItem: horizontal
            hideSource: true
            smooth: false
            format: ShaderEffectSource.RGBA16F
            textureSize: Qt.size(sharpened.texSize.width, sharpened.composite.height)
        }
        property real down: 1
        property real destSize: sharpened.texSize.height
        property real texSize: sharpened.composite.height
        property real phase: sharpened.view.resamplePhase.y - ratio
        property real boundLow: sharpened.bounds.y
        property real boundHigh: sharpened.bounds.y + sharpened.bounds.height
        property real decodeInput: 0
        property real encodeOutput: 1
    }
}
