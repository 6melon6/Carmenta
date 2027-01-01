import QtQuick
import Carmenta 1.0
Item {
    id:bar
    property real value:0
    property bool timeline:false
    property bool dragging:false
    property real preview:0
    readonly property real fraction:dragging ? preview : value
    readonly property bool hot:area.containsMouse||dragging
    readonly property real hoverValue:dragging ? preview : at(area.mouseX)
    signal scrubStarted()
    signal scrubCancelled()
    signal change(real f,bool done)
    function at(x){return Math.min(1,Math.max(0,x/Math.max(1,width)))}
    // The timeline updates only its local preview while held. Volume stays live.
    function beginAt(f) {
        if (!enabled || dragging) return
        preview=Math.max(0,Math.min(1,f))
        dragging=true
        if (timeline) scrubStarted()
        else change(preview,false)
    }
    function moveTo(f) {
        if (!dragging) return
        preview=Math.max(0,Math.min(1,f))
        if (!timeline) change(preview,false)
    }
    function endAt(f) {
        if (!dragging) return
        preview=Math.max(0,Math.min(1,f))
        change(preview,true)
        dragging=false
    }
    function cancelDrag() {
        if (!dragging) return
        dragging=false
        if (timeline) scrubCancelled()
    }
    onEnabledChanged:if(!enabled)cancelDrag()
    onVisibleChanged:if(!visible)cancelDrag()
    Keys.onEscapePressed:event=>{event.accepted=dragging;if(dragging)cancelDrag()}
    height:36
    Spring {id:over;target:bar.hot?1:0;reduced:player.reduced||player.systemReduced}
    Item {
        width:bar.width;height:4;anchors.verticalCenter:parent.verticalCenter
        transform:Scale { origin.y:2;yScale:1+over.value*.55 }
        Rectangle {anchors.fill:parent;radius:2;color:"#58ffffff"}
        Rectangle {width:parent.width*Math.min(1,Math.max(0,bar.fraction));height:4;radius:2;color:"#8de6c1"}
    }
    Rectangle { x:Math.min(1,Math.max(0,bar.fraction))*bar.width-width/2; anchors.verticalCenter:parent.verticalCenter
        width:12;height:12;radius:6;color:"#f5fffc";scale:.73+over.value*.38;opacity:bar.timeline?.78+over.value*.22:1}
    MouseArea {
        id:area;anchors.fill:parent;hoverEnabled:true;cursorShape:Qt.PointingHandCursor;preventStealing:true
        onPressed: mouse=>bar.beginAt(bar.at(mouse.x))
        onPositionChanged: mouse=>{if(pressed)bar.moveTo(bar.at(mouse.x))}
        onReleased: mouse=>bar.endAt(bar.at(mouse.x))
        onCanceled:bar.cancelDrag()
    }
}
