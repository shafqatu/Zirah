#pragma once
// Puts a QML Window on the compositor's layer shell instead of making it an
// ordinary app window: the mini player, which stays above the other windows.
// A copy of Zirah Video's (src/video/layer.h, itself Screenshot's).
// LayerShellQt::Window::get() switches just that one window.
#include <QObject>
#include <QQmlEngine>

class QWindow;

class Layer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    enum LayerKind { Background = 0, Bottom = 1, Top = 2, Overlay = 3 };
    Q_ENUM(LayerKind)
    enum Anchor { AnchorNone = 0, AnchorTop = 1, AnchorBottom = 2, AnchorLeft = 4, AnchorRight = 8 };
    Q_ENUM(Anchor)
    enum Keyboard { KeyboardNone = 0, KeyboardExclusive = 1, KeyboardOnDemand = 2 };
    Q_ENUM(Keyboard)

    Q_INVOKABLE void setup(QObject *window, int layer, int anchors, int exclusiveZone,
                           int keyboard, const QString &scope,
                           int marginTop = 0, int marginRight = 0, int marginBottom = 0, int marginLeft = 0);
    Q_INVOKABLE void setMargins(QObject *window, int top, int right, int bottom, int left);
    Q_INVOKABLE void setExclusiveZone(QObject *window, int zone);
    Q_INVOKABLE void setKeyboard(QObject *window, int keyboard);
    // Only this rectangle of the window takes pointer input; the rest lets clicks through.
    Q_INVOKABLE void setInputRect(QObject *window, int x, int y, int w, int h);
    // The same with several rectangles ({x, y, width, height} each); an empty list takes no input.
    Q_INVOKABLE void setInputRects(QObject *window, const QVariantList &rects);
};
