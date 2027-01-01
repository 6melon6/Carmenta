import QtQuick
import QtQuick.Window
import Carmenta 1.0
FocusScope {
    id: browser
    property bool grid: false
    property bool showPath: false
    property bool subMode: false
    onSubModeChanged:library.subtitleMode(subMode)
    property alias view: files
    property alias searchInput:search
    property alias pathField:pathInput
    signal dismiss()
    signal toast(string message)
    function go(folder) { showPath=false; library.browse(folder);files.forceActiveFocus() }
    function activate(row) {library.activate(row)}
    function togglePath() {
        showPath=!showPath
        if(showPath){pathInput.text=library.folder;pathInput.forceActiveFocus();pathInput.selectAll()}
        else files.forceActiveFocus()
    }
    function previews() {
        for (const child of files.contentItem.children)if(child.ask)child.ask()
    }
    onVisibleChanged: {
        if(visible) {files.forceActiveFocus();Qt.callLater(previews)}
        else {showPath=false;library.moving(false)}
    }
    Connections {
        target:library
        function onChanged() { if(search.text!==library.query)search.text=library.query }
        function onSubtitle(){if(player.visibleFrame)browser.dismiss()}
    }
    Text {x:20;y:17;text:browser.subMode?"载入外挂字幕":"浏览文件夹";color:"#f1f4f6";font.pixelSize:19;font.weight:Font.DemiBold}
    JBtn {x:parent.width-52;y:11;icon:"close";tip:"关闭  Esc";onClicked:browser.dismiss()}
    Row {
        id:nav;x:12;y:60;spacing:2
        JBtn {icon:"back";tip:"返回  Alt + ←";enabled:library.canBack;onClicked:library.back()}
        JBtn {icon:"up";tip:"上一级  Backspace";enabled:!!library.folder;onClicked:library.up()}
        JBtn {icon:"disk";tip:"本地磁盘";onClicked:browser.go("")}
    }
    Rectangle {
        x:nav.x+nav.width+6;y:60;width:parent.width-x-94;height:36;radius:9;color:"#101216"
        border.color:browser.showPath?"#81d9b6":"#2a2e34"
        Flickable {
            id:trail;anchors.fill:parent;anchors.leftMargin:6;anchors.rightMargin:6;visible:!browser.showPath;clip:true
            contentHeight:height;contentWidth:crumbs.width;boundsBehavior:Flickable.StopAtBounds
            function alignEnd(){trail.contentX=Math.max(0,trail.contentWidth-trail.width)}
            onContentWidthChanged:Qt.callLater(alignEnd)
            onWidthChanged:Qt.callLater(alignEnd)
            Row {
                id:crumbs
                property var parts:library.folder ? library.folder.split("/").filter(p=>p.length) : ["本地磁盘"]
                Repeater {
                    model:crumbs.parts
                    Row {
                        required property string modelData
                        required property int index
                        Glyph {width:12;height:12;anchors.verticalCenter:parent.verticalCenter;shape:"chevron";ink:"#828c96";visible:index>0}
                        JBtn {label:measure.elidedText;tip:modelData;width:Math.min(206,measure.advanceWidth+20)
                            TextMetrics {id:measure;text:modelData;font.pixelSize:13;elide:Text.ElideMiddle;elideWidth:178}
                            clip:true;onClicked:browser.go(library.folder ? crumbs.parts.slice(0,index+1).join("/")+(index===0?"/":"") : "")}
                    }
                }
            }
        }
        TextInput {id:pathInput;visible:browser.showPath;anchors.fill:parent;anchors.margins:8;clip:true;selectByMouse:true
            verticalAlignment:TextInput.AlignVCenter;color:"white";font.pixelSize:13;selectionColor:"#326454"
            onAccepted:browser.go(text.trim().replace(/^"|"$/g,""))
            Keys.onEscapePressed:event=>{browser.togglePath();event.accepted=true}}
    }
    JBtn {x:parent.width-92;y:60;label:"路径";width:42;tip:"输入文件夹路径  Ctrl + L";typeSize:12;selected:browser.showPath;onClicked:browser.togglePath()}
    JBtn {x:parent.width-50;y:60;icon:library.scanning?"stop":"refresh";tip:library.scanning?"取消扫描":"刷新  F5"
        onClicked:library.scanning ? library.cancel() : library.refresh()}
    Rectangle {
        x:16;y:106;width:parent.width-118;height:38;radius:10;color:"#101216";border.color:search.activeFocus?"#8de6c1":"#2a2e34"
        Glyph {x:12;anchors.verticalCenter:parent.verticalCenter;shape:"search";ink:"#a0a9b3";width:17;height:17}
        Text {x:37;anchors.verticalCenter:parent.verticalCenter;font.pixelSize:13;text:"搜索当前文件夹";color:"#979fa9";visible:!search.text&&!search.preeditText}
        TextInput {id:search;x:37;width:parent.width-74;height:parent.height;selectByMouse:true;clip:true;verticalAlignment:TextInput.AlignVCenter
            color:"white";selectionColor:"#326454";font.pixelSize:13;onTextEdited:library.query=text
            onAccepted:{files.currentIndex=0;files.forceActiveFocus()}
            Keys.onEscapePressed:event=>{library.query="";files.forceActiveFocus();event.accepted=true}}
        JBtn {anchors.right:parent.right;y:1;visible:!!search.text;icon:"close";tip:"清除搜索";size:15;onClicked:library.query=""}
    }
    Row {x:parent.width-92;y:107;spacing:4
        JBtn {icon:"list";tip:"列表";selected:!browser.grid;onClicked:browser.grid=false}
        JBtn {icon:"grid";tip:"网格";selected:browser.grid;onClicked:browser.grid=true}
    }
    Row {x:14;y:151;spacing:3
        JBtn {icon:library.recursive?"check":"plus";label:"包含子文件夹";selected:library.recursive;size:16;typeSize:12
            onClicked:library.recursive=!library.recursive}
        SortBar {}
    }
    JBtn {x:parent.width-width-16;y:152;label:"播放全部";visible:!browser.subMode;icon:"play";size:15;accent:true;enabled:library.count>0&&!!library.folder;onClicked:library.playAll()}
    Rectangle {
        id:scanLine;width:parent.width-32;x:16;y:196;height:1;color:"#292c32";clip:true
        Rectangle {
            visible:library.scanning;width:scanLine.width*.24;height:1;color:"#8de6c1"
            transform:Translate {
                NumberAnimation on x {
                    running:library.scanning&&browser.visible&&!player.systemReduced&&!player.reduced&&browser.Window.window.visibility!==Window.Minimized
                    from:-scanLine.width*.24;to:scanLine.width;duration:950;loops:Animation.Infinite
                }
            }
        }
    }
    GridView {
        id:files;objectName:"files";x:12;y:203;width:parent.width-30;height:Math.max(40,parent.height-244)
        property int columns:browser.grid?Math.max(2,Math.floor(width/172)):1
        cellWidth:Math.floor(width/columns);cellHeight:browser.grid?Math.round(cellWidth*.535)+57:66
        model:library.files;clip:true;cacheBuffer:180;reuseItems:true;focus:true
        boundsBehavior:Flickable.StopAtBounds
        onMovingChanged:{ library.moving(moving);if(!moving)Qt.callLater(browser.previews) }
        Keys.onReturnPressed:browser.activate(currentIndex)
        Keys.onEnterPressed:browser.activate(currentIndex)
        
        Keys.onPressed:e=>{if(e.key===Qt.Key_Backspace){library.up();e.accepted=true}else if(e.key===Qt.Key_Plus||e.key===Qt.Key_Insert){library.enqueue(currentIndex);e.accepted=true}}
        delegate:Item {
            id:cell
            required property int index
            required property string fileName
            required property string filePath
            required property bool isDir
            required property bool isSubtitle
            required property string thumb
            required property string sizeText
            required property string resolutionText
            required property string durationText
            required property string modifiedText
            property bool video:!isDir&&!isSubtitle
            property bool current:player.hasMedia&&filePath===library.currentPath
            property bool selected:GridView.isCurrentItem&&files.activeFocus
            width:files.cellWidth;height:files.cellHeight
            function ask(){if(index>=0&&browser.visible&&video&&!files.moving)library.request(index,false)}
            Component.onCompleted:ask()
            GridView.onReused:ask()
            Rectangle {
                anchors.fill:parent;anchors.margins:2;radius:11
                color:cell.current?"#213931":hit.containsMouse||add.hot?"#272b31":"transparent"
                border.color:cell.selected?"#7acfaf":"transparent"
                MouseArea {id:hit;anchors.fill:parent;hoverEnabled:true;cursorShape:Qt.PointingHandCursor
                    onClicked:{files.currentIndex=cell.index;files.forceActiveFocus();browser.activate(cell.index)}}
                Rectangle {
                    id:poster;x:6;y:6;height:browser.grid?Math.round(width*9/16):50
                    width:browser.grid?parent.width-12:88;radius:8;color:cell.isDir?"#24352f":"#101216"
                    Glyph {anchors.centerIn:parent;shape:cell.isDir?(library.folder?"folder":"disk"):cell.isSubtitle?"track":"film"
                        width:25;height:25;ink:cell.isDir?"#8de6c1":"#919ba6"}
                    Image {anchors.fill:parent;source:cell.thumb;cache:false;fillMode:Image.PreserveAspectFit;asynchronous:true
                        opacity:status===Image.Ready?1:0;Behavior on opacity{NumberAnimation{duration:110}}}
                    Rectangle {visible:cell.video;anchors.bottom:parent.bottom;anchors.right:parent.right;anchors.margins:3;height:17;width:duration.width+8;color:"#bf111215";radius:4
                        Text {id:duration;anchors.centerIn:parent;text:cell.durationText;font.pixelSize:10;color:"white"}}
                }
                Text {
                    id:name;x:browser.grid?7:106;y:browser.grid?poster.height+12:10
                    width:parent.width-x-(cell.video?42:16);text:cell.fileName;elide:Text.ElideMiddle;font.pixelSize:13
                    color:cell.current?"#8de6c1":"#f0f2f5";font.weight:Font.Medium;textFormat:Text.PlainText
                }
                Text {x:name.x;y:name.y+22;width:name.width;elide:Text.ElideRight;font.pixelSize:11;color:"#a3abb5"
                    text:cell.isDir?(library.folder?"文件夹":"本地磁盘"):cell.isSubtitle?"外挂字幕 · 点击载入":
                        cell.sizeText+"   "+(cell.resolutionText||"—")+(browser.grid?"":"    "+cell.modifiedText)}
                JBtn {id:add;visible:cell.video&&!browser.subMode;anchors.right:parent.right;anchors.rightMargin:3;y:browser.grid?poster.height+9:13
                    icon:"plus";size:17;tip:"仅加入队列  Insert";onClicked:library.enqueue(cell.index)}
            }
        }
    }
    Rectangle {
        id:scroll;x:parent.width-13;y:files.y;width:7;height:files.height;radius:3
        color:scrollHit.containsMouse?"#30343b":"transparent";visible:files.contentHeight>files.height
        Rectangle {width:parent.width;height:Math.max(28,files.visibleArea.heightRatio*parent.height);radius:3
            y:(parent.height-height)*Math.max(0,(files.contentY-files.originY)/Math.max(1,files.contentHeight-files.height));color:"#66717a"}
        MouseArea {id:scrollHit;anchors.fill:parent;anchors.margins:-3;hoverEnabled:true
            function jump(y){files.contentY=files.originY+Math.max(0,Math.min(1,(y-3)/scroll.height))*(files.contentHeight-files.height)}
            onPressed:m=>{library.moving(true);jump(m.y)}
            onPositionChanged:m=>{if(pressed)jump(m.y)}
            onReleased:{library.moving(false);browser.previews()}
            onCanceled:library.moving(false)}
    }
    Text {anchors.centerIn:files;visible:!files.count;horizontalAlignment:Text.AlignHCenter;color:"#a3abb5";font.pixelSize:14
        text:library.scanning?"正在读取文件夹…":library.query?"没有匹配项":browser.subMode?"这里没有可选的字幕文件":"此处没有可浏览的项目"}
    Text {x:20;y:parent.height-30;color:"#a3abb5";font.pixelSize:12
        text:(library.scanning?"正在扫描    ":"")+library.count.toLocaleString(Qt.locale("zh_CN"),"f",0)+" 项"}
    Text {anchors.right:parent.right;anchors.rightMargin:18;y:parent.height-30;color:"#a3abb5";font.pixelSize:12
        text:browser.subMode?"选择 SRT、ASS、SSA 或 VTT":"点击从此项播放    + 仅加入队列"}
    Keys.onPressed:event=>{
        if(event.key===Qt.Key_F5){library.refresh();event.accepted=true}
        else if(event.key===Qt.Key_Left&&(event.modifiers&Qt.AltModifier)){library.back();event.accepted=true}
        else if(event.key===Qt.Key_L&&(event.modifiers&Qt.ControlModifier)){browser.togglePath();event.accepted=true}
        else if(event.key===Qt.Key_F&&(event.modifiers&Qt.ControlModifier)){search.forceActiveFocus();search.selectAll();event.accepted=true}
    }
}
