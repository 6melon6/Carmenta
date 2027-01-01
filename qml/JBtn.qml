import QtQuick
import QtQuick.Window
import Carmenta 1.0

Item {
    id: btn
    property string icon: ""
    property string label: ""
    property string tip: label
    property bool accent: false
    property bool selected: false
    property bool paint: false
    property color ink: accent ? "#132721" : selected ? "#8de6c1" : "#f1f3f6"
    property int size: 19
    property int typeSize: 13
    property real morph: 0
    property real rounding: 10
    readonly property bool hot: pointer.containsMouse
    readonly property bool pressed: pointer.pressed
    signal clicked()
    activeFocusOnTab: enabled && visible
    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.onPressAction: if(enabled)clicked()
    width: label ? Math.max(42,content.implicitWidth+24) : 36
    height: 36
    opacity: enabled ? 1 : 0.38
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    Spring { id: press; target: pointer.pressed ? 1 : 0; reduced: player.reduced||player.systemReduced }
    Spring { id: hover; target: pointer.containsMouse ? 1 : 0; reduced: player.reduced||player.systemReduced }
    scale: 1-((player.reduced||player.systemReduced) ? 0 : .038)*press.value
    Rectangle {anchors.fill: parent; radius:btn.rounding
        color:btn.accent?"#8de6c1":btn.selected?"#203e35":btn.paint?"#292d33":"transparent"
        border.color:btn.activeFocus?"#aeefd9":"transparent";border.width:1
    }
    Rectangle {anchors.fill:parent;radius:btn.rounding;color:btn.accent?"#102e27":"white"
        opacity:Math.max(0,.085*hover.value+.11*press.value+(pointer.pressed?.045:0))}
    Row {
        id: content; anchors.centerIn:parent;spacing:btn.icon && btn.label?8:0
        Glyph {visible:btn.icon!=="";anchors.verticalCenter:parent.verticalCenter;shape:btn.icon;ink:btn.ink
            width:btn.icon?btn.size:0;height:width;morph:btn.morph}
        Text {visible:btn.label!=="";anchors.verticalCenter:parent.verticalCenter;color:btn.ink
            textFormat:Text.PlainText;text:btn.label;font.pixelSize:btn.typeSize;font.weight:btn.accent?Font.DemiBold:Font.Medium}
    }
    MouseArea {
        id:pointer; anchors.fill:parent;hoverEnabled:true;cursorShape:Qt.PointingHandCursor
        onClicked: if(btn.enabled)btn.clicked()
        onEntered: if(btn.tip && btn.tip!==btn.label)delay.restart()
        onExited: {delay.stop();if(btn.Window.window)btn.Window.window.hideHint(btn)}
        onPressed: {delay.stop();if(btn.Window.window)btn.Window.window.hideHint(btn)}
        Timer {id:delay;interval:520;onTriggered: if(btn.Window.window&&btn.visible&&btn.hot)btn.Window.window.showHint(btn,btn.tip)}
    }
    onVisibleChanged: if(!visible&&btn.Window.window)btn.Window.window.hideHint(btn)
}

