import QtQuick
import Carmenta 1.0
Item {
    id:pane
    default property alias childrenLayer:surface.data
    property bool open:false
    property bool fromLeft:false
    property real sheetWidth:410
    signal dismiss()
    anchors.fill:parent
    enabled:open
    visible:open||flight.value>.002
    property bool reduced:player.reduced||player.systemReduced
    Spring {id:flight;kind:1;target:pane.open?1:0;reduced:pane.reduced}
    Rectangle {
        anchors.fill:parent;color:"#000";opacity:.36*Math.min(1,Math.max(0,flight.value))
        MouseArea{anchors.fill:parent;onClicked:pane.dismiss()}
    }
    Rectangle {
        id:surface
        width:Math.min(pane.width-12,pane.sheetWidth);height:pane.height-24
        x:pane.fromLeft?12:pane.width-width-12;y:12;radius:19;color:"#191b20"
        border.width:1;border.color:"#32353d"
        opacity:pane.reduced?flight.value:Math.min(1,flight.value*3)
        transform:Translate {x:pane.reduced?0:(1-flight.value)*(surface.width+16)*(pane.fromLeft?-1:1)}
        MouseArea {anchors.fill:parent}
    }
}
