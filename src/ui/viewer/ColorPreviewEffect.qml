import QtQuick
import ImageViewer

// A colour adjustment drawn by the shader over what an item shows, with the view's settings.
// Before sharp resampling when that is on, so that the kernel sharpens adjusted colours rather
// than the adjustment stretching its halos; at full precision either way.
ShaderEffect {
    id: effect

    required property ImageView view
    required property Item sourceItem
    property size textureSize: Qt.size(width, height)
    property bool adjusting: true  // otherwise the colours only pass through, to be dithered

    fragmentShader: "qrc:/shaders/color_preview.frag.qsb"
    // Shown again by hand when the effect goes, with sharp resampling, as the garbage collector
    // may take its time with this source and the item would stay hidden until then.
    Component.onDestruction: source.hideSource = false
    property var source: ShaderEffectSource {
        sourceItem: effect.sourceItem
        hideSource: effect.visible
        live: effect.visible
        smooth: false
        format: ShaderEffectSource.RGBA16F
        textureSize: effect.textureSize
    }
    property var lut: lutTexture
    property real cubeSize: view.colorPreviewCubeSize
    property real cubeStrength: view.colorPreviewCubeStrength
    property real chroma: view.colorPreviewChroma
    property real vibrance: view.colorPreviewVibrance
    property real protectSkin: view.colorPreviewProtectSkin ? 1 : 0
    property real useTone: view.colorPreviewTone ? 1 : 0
    property real useLightness: view.colorPreviewLightness ? 1 : 0
    property vector4d domainMin: view.colorPreviewDomainMin
    property vector4d domainMax: view.colorPreviewDomainMax
    property matrix4x4 whiteMatrix: view.colorPreviewWhiteMatrix
    property vector4d luminance: view.colorPreviewLuminance
    property real ownColors: view.colorPreviewOwnColors ? 1 : 0
    property matrix4x4 toPicture: view.colorPreviewToPicture
    property matrix4x4 toScreen: view.colorPreviewToScreen
    property real useWhite: view.colorPreviewWhite ? 1 : 0
    property real useZones: view.colorPreviewZones ? 1 : 0
    property real brightestNorm: view.colorPreviewBrightestNorm ? 1 : 0
    property real adjust: adjusting ? 1 : 0
    property real ditherStep: ViewSettings.ditherStep
    // Linear tiles come in unclipped; linear light goes out when the kernel encodes after this.
    property real linearInput: view.linearTiles ? 1 : 0
    property bool linearOut: false
    property real linearOutput: linearOut && view.linearTiles ? 1 : 0

    // Colours to gray first, and the mix the base was made with, which detail is measured by.
    property real useMix: view.colorPreviewMixes ? 1 : 0
    property vector4d mixLow: view.colorPreviewMixLow
    property vector4d mixHigh: view.colorPreviewMixHigh
    property real useBaseMix: view.colorPreviewBaseMixed ? 1 : 0
    property vector4d baseMixLow: view.colorPreviewBaseMixLow
    property vector4d baseMixHigh: view.colorPreviewBaseMixHigh
    property matrix4x4 mixToSrgb: view.colorPreviewMixToSrgb

    // Clarity and Local tone, reading the base of the picture's tone.
    property real useBase: view.colorPreviewUsesBase ? 1 : 0
    property real clarity: view.colorPreviewClarity
    property real areaContrast: view.colorPreviewAreaContrast
    property real darkAreas: view.colorPreviewDarkAreas
    property real lightAreas: view.colorPreviewLightAreas
    property real localAmount: view.colorPreviewLocal
    property vector4d baseMap: view.colorPreviewBaseMap
    property var toneBase: baseTexture
    property real useHaze: view.colorPreviewUsesHaze ? 1 : 0
    property vector4d haze: view.colorPreviewHaze
    property vector4d airlight: view.colorPreviewAirlight
    property real shoulderWhite: view.colorPreviewShoulder

    ColorLutTexture {
        id: lutTexture
        image: effect.view.colorPreviewLut
    }

    ColorLutTexture {
        id: baseTexture
        image: effect.view.colorPreviewToneBase
    }
}
