import QtQuick
import QtQuick.Window
import ImageViewer

// An image as the user sees it, wherever it is shown: the view, its position handles and sharp
// resampling.
Item {
    id: surface

    property alias source: imageView.source
    property alias histogramEnabled: imageView.histogramEnabled
    property alias wheelNavigates: imageView.wheelNavigates
    // While Adjust is open: linear tiles for 8-bit pictures too, prepared in the background.
    property alias preparingAdjustments: imageView.preparingAdjustments
    property bool sharp: true
    readonly property alias view: imageView
    // The software renderer has no shaders, so it shows the picture unadjusted while adjusting.
    readonly property bool colorPreviewShown: imageView.colorPreviewActive && GraphicsInfo.api !== GraphicsInfo.Software
    // Comparing: the picture is drawn and takes the mouse only right of this line, in item
    // coordinates, while the view keeps its whole size so it zooms and scrolls as before.
    property real clipLeft: 0
    // Room left around the picture when it is fitted, and what is drawn around it: a line of so
    // many pixels, and a shadow.
    property alias fitMargin: imageView.fitMargin
    property real frameWidth: 0
    property color frameColor: Theme.pictureLine
    property bool shadow: false
    property bool scrollBarsVisible: true

    // Called with files that changed on disk.
    function reloadIfAmong(paths) {
        if (imageView.source !== "" && paths.indexOf(imageView.source) >= 0)
            imageView.reload()
    }

    Item {
        id: clipper
        x: surface.clipLeft
        width: Math.max(0, surface.width - x)
        height: surface.height
        // Always: the frame and shadow go around the whole picture, which zoomed in reaches past
        // the surface, over the other picture side by side.
        clip: true

        Item {
            x: -clipper.x
            width: surface.width
            height: surface.height

            // Under the picture, so that only what lies outside it shows.
            Item {
                id: frame
                readonly property rect picture: imageView.imageRect
                visible: imageView.status === ImageView.Ready

                // One layer a pixel wider than the next, each as dark as makes the layers over a
                // pixel at that distance darken it by Theme's profile.
                Repeater {
                    model: surface.shadow ? Theme.pictureShadowDarkness.length : 0
                    Rectangle {
                        required property int index
                        readonly property int spread: index + 1
                        readonly property var darkness: Theme.pictureShadowDarkness
                        readonly property real outer: index + 1 < darkness.length ? darkness[index + 1] : 0
                        x: frame.picture.x - spread
                        y: frame.picture.y - spread
                        width: frame.picture.width + 2 * spread
                        height: frame.picture.height + 2 * spread
                        radius: spread
                        color: Qt.alpha(Theme.pictureShadow, 1 - (1 - darkness[index]) / (1 - outer))
                    }
                }
                Rectangle {
                    visible: surface.frameWidth > 0
                    x: frame.picture.x - surface.frameWidth
                    y: frame.picture.y - surface.frameWidth
                    width: frame.picture.width + 2 * surface.frameWidth
                    height: frame.picture.height + 2 * surface.frameWidth
                    color: "transparent"
                    border.width: surface.frameWidth
                    border.color: surface.frameColor
                    antialiasing: false
                }
            }

            // The picture, which a colour preview draws through its shader.
            Item {
                id: content
                anchors.fill: parent

                ImageView {
                    id: imageView
                    anchors.fill: parent
                    clip: true
                    resampling: surface.sharp
                    keepAutoContrast: Preferences.keepAutoContrast
                    backdropFirst: ViewSettings.backdropFirst
                    backdropSecond: ViewSettings.backdropSecond
                }

                Loader {
                    anchors.fill: imageView
                    active: imageView.resampleActive
                    sourceComponent: ResampledView {
                        view: imageView
                        colorPreview: surface.colorPreviewShown
                    }
                }
            }

            // Always there rather than loaded, as its source would keep the picture hidden until the
            // garbage collector came for it. Sharp resampling draws its own, before the kernel,
            // and dithers at the end. Images with more than 8 bits pass through it to be dithered
            // when nothing is adjusted, and linear tiles to be encoded.
            ColorPreviewEffect {
                objectName: "colorPreview"
                anchors.fill: content
                visible: (surface.colorPreviewShown || imageView.linearTiles
                          || (imageView.highPrecision && GraphicsInfo.api !== GraphicsInfo.Software))
                         && !imageView.resampleActive
                adjusting: surface.colorPreviewShown
                view: imageView
                sourceItem: content
                textureSize: Qt.size(Math.ceil(content.width * Screen.devicePixelRatio),
                                     Math.ceil(content.height * Screen.devicePixelRatio))
            }
        }
    }

    // Not made at all where they are not wanted.
    Loader {
        anchors.fill: parent
        active: surface.scrollBarsVisible
        sourceComponent: ImageScrollBars {
            objectName: "imageScrollBars"
            view: imageView
        }
    }
}
