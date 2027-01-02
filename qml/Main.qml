import QtQuick
import QtQuick.Window
import Carmenta 1.0

Window {
    id: win
    title:"Carmenta";color:"#101216"
    minimumWidth:640;minimumHeight:400
    property string panel:""
    property bool gridOpen:panel==="browser"
    property bool reduced:player.reduced||player.systemReduced
    property bool playing:player.phase===2
    readonly property bool full:visibility===Window.FullScreen
    property bool wasMax:false
    property bool resumeFullscreen:false
    property bool isInFullscreen:false
    property rect restoreBounds
    property string restoreScreen:""
    property bool wide:width>=790
    property bool controls:true
    property bool loading:false
    onPanelChanged:{
        click.stop()
        if(panel==="browser")player.prepare()
        if(panel==="quality")Qt.callLater(()=>{if(win.panel==="quality")qualityCard.forceActiveFocus()})
    }
    function placeCaptions(){
        if(player.hasMedia)player.subtitleOffset(controls?Math.ceil(9000/Math.max(400,height)):0)
    }
    onControlsChanged:placeCaptions()
    onHeightChanged:if(player.hasMedia)captionTimer.restart()
    Timer {id:captionTimer;interval:90;onTriggered:win.placeCaptions()}
    property var hintOwner:null
    property alias browser:browser
    property alias queuePanel:qpanel
    property bool queueGrid:false
    property bool editingName:false
    property string nameError:""
    property string fileSuffix:""
    readonly property alias nameEditor:renameInput
    readonly property alias nameLabel:movieTitle
    function beginRename(){
        if(!player.visibleFrame || player.renaming || panel || bar.dragging || editingName)return
        click.stop()
        hint.visible=false;toastTimer.stop()
        const dot=player.name.lastIndexOf(".")
        if(dot<0)return
        fileSuffix=player.name.slice(dot)
        renameInput.text=player.name.slice(0,dot)
        nameError=""
        editingName=true;awake()
        renameInput.forceActiveFocus();renameInput.selectAll()
    }
    function endRename(){
        if(!editingName)return
        editingName=false
        renameInput.text="";nameError="";fileSuffix=""
        base.forceActiveFocus();awake()
    }
    function saveName(){
        if(!editingName || player.renaming || renameInput.inputMethodComposing)return
        if(renameInput.text+fileSuffix===player.name){endRename();return}
        nameError=""
        player.renameVideo(renameInput.text)
    }
    property bool enhanced:false
    property bool aiRequested:false
    property bool animationModel:false
    readonly property string aiModelName:animationModel?"动画":"实拍"
    readonly property bool aiOn:aiRequested&&enhanced
    readonly property int aiStatus:aiOn&&player.visibleFrame?video.aiStatus:0
    readonly property string aiLabel:!aiOn?"关闭":!player.visibleFrame?"待播放":
        ["准备中",aiModelName+" 2×","无需放大","流畅优先","设备不支持","准备中"][aiStatus]
    function selectModel(art){
        if(!qualityAvailable)return
        animationModel=art
        aiRequested=true
        enhanced=true
    }
    function toggleAi(){
        if(!qualityAvailable){toast("当前显卡无法启用增强");return}
        if(aiOn)aiRequested=false
        else {aiRequested=true;enhanced=true}
    }
    onAiStatusChanged:{
        if(aiStatus===3)toast("显卡负载较高，已切回普通增强")
        else if(aiStatus===4)toast("当前设备无法运行超分，已使用普通增强")
    }
    property int clarity:65
    property bool comparing:false
    property real splitAt:.5
    readonly property bool qualityAvailable:video.supported
    function setClarity(n) {
        if(!qualityAvailable)return
        clarity=Math.max(1,Math.min(100,Math.round(n)))
        enhanced=true
    }
    function toggleClarity() {
        if(!qualityAvailable){toast("当前显卡无法启用增强");return}
        enhanced=!enhanced
        if(!enhanced)comparing=false
    }
    function compare(){
        if(!player.visibleFrame||!qualityAvailable)return
        if(!comparing){enhanced=true;splitAt=.5}
        comparing=!comparing
        closePane()
    }
    function queueView(useGrid){
        if(qpanel.dragging || queueGrid===useGrid)return
        queueGrid=useGrid; qpanel.forceActiveFocus();Qt.callLater(qpanel.locate)
    }
    property alias bar:bar
    readonly property alias qualityButton:qualityTool
    readonly property alias qualityPanel:qualityCard
    function open(which){
        panel=panel===which?"":which
        hint.visible=false
        if(panel==="browser") {browser.subMode=false;browser.forceActiveFocus()}
        else if(panel==="queue") {qpanel.forceActiveFocus();Qt.callLater(qpanel.locate)}
        else base.forceActiveFocus()
        awake()
    }
    function closePane(){panel="";base.forceActiveFocus();awake()}
    function awake(){controls=true;fadeTimer.restart()}
    function showHint(w,t){
        if(!w.visible)return
        let p=w.mapToItem(base,w.width/2,0)
        hintOwner=w;hintText.text=t
        hint.x=Math.max(8,Math.min(width-hint.width-8,p.x-hint.width/2))
        hint.y=p.y>=46?p.y-hint.height-7:p.y+w.height+7
        hint.visible=true
    }
    function hideHint(w){if(hintOwner===w){hint.visible=false;hintOwner=null}}
    function toast(text){toastText.text=text;toastTimer.restart()}
    function fullscreen(){
        if(visibility===Window.Minimized||qpanel.dragging)return
        click.stop()
        hint.visible=false
        if(bar.dragging)bar.cancelDrag()
        if(full){
            if(wasMax)showMaximized()
            else {
                showNormal()
                // Let Windows restore snapped windows and per-monitor DPI first.
                // Repair lost bounds only on the same, unchanged display.
                const r=restoreBounds
                if(visibility===Window.Windowed && restoreScreen===displayKey() &&
                   r.width>0 && (Math.abs(x-r.x)>1 || Math.abs(y-r.y)>1 ||
                   Math.abs(width-r.width)>1 || Math.abs(height-r.height)>1))
                    setGeometry(r.x,r.y,r.width,r.height)
            }
        } else {
            wasMax=visibility===Window.Maximized
            restoreBounds=Qt.rect(x,y,width,height)
            restoreScreen=displayKey()
            showFullScreen()
        }
        if(!panel)base.forceActiveFocus()
        awake()
    }
    function displayKey(){
        return [base.Screen.name,base.Screen.virtualX,base.Screen.virtualY,
                base.Screen.width,base.Screen.height,base.Screen.devicePixelRatio].join("|")
    }
    function stamp(v) {
        let s=Math.max(0,Math.floor(v)),h=Math.floor(s/3600)
        function pad(k){return (k<10?"0":"")+k}
        return (h?h+":":"")+pad(Math.floor(s/60)%60)+":"+pad(s%60)
    }
    function toggle(){if(player.hasMedia)player.toggle();else if(library.queueCount)library.playRow(0);else open("browser")}
    function handle(e) {
        click.stop()
        awake()
        if(editingName){
            if(e.key===Qt.Key_Escape&&!player.renaming&&!renameInput.inputMethodComposing)endRename()
            e.accepted=true;return
        }
        let ctrl=(e.modifiers & Qt.ControlModifier)!==0
        const plain=e.modifiers===Qt.NoModifier&&!browser.pathField.activeFocus&&!browser.searchInput.activeFocus
        let step=(e.modifiers & Qt.ShiftModifier)?1:5
        if(e.key===Qt.Key_Escape) {
            if(e.isAutoRepeat){e.accepted=true;return}
            if(bar.dragging)bar.cancelDrag()
            else if(panel)closePane()
            else if(comparing)compare()
            else if(full)fullscreen()
            else return
        } else if(e.key===Qt.Key_F2&&plain&&!panel){
            if(!e.isAutoRepeat)beginRename()
        } else if(e.key===Qt.Key_PageUp||(ctrl&&e.key===Qt.Key_Left))library.step(-1)
        else if(e.key===Qt.Key_PageDown||(ctrl&&e.key===Qt.Key_Right))library.step(1)
        else if(plain&&(e.key===Qt.Key_A||e.key===Qt.Key_D)){
            if(!e.isAutoRepeat)library.step(e.key===Qt.Key_A?-1:1)
        }
        else if(e.key===Qt.Key_Space){if(!e.isAutoRepeat)toggle()}
        else if(e.key===Qt.Key_Left)player.seek(player.position-step)
        else if(e.key===Qt.Key_Right)player.seek(player.position+step)
        else if(e.key===Qt.Key_Up||e.key===Qt.Key_Down||(plain&&(e.key===Qt.Key_W||e.key===Qt.Key_S))){
            player.volume+=(e.key===Qt.Key_Up||e.key===Qt.Key_W)?5:-5
            toast("音量  "+player.volume+"%")
        }
        else if(e.key===Qt.Key_M){player.muted=!player.muted;toast(player.muted?"已静音":"已恢复声音")}
        else if(e.key===Qt.Key_F11 || (e.key===Qt.Key_F&&!ctrl&&!(e.modifiers&Qt.AltModifier)) ||
                ((e.key===Qt.Key_Return || e.key===Qt.Key_Enter) && e.modifiers===Qt.AltModifier)){
            if(!e.isAutoRepeat)fullscreen()
        }
        else if(e.key===Qt.Key_I&&plain&&!gridOpen){
            if(!e.isAutoRepeat){toggleAi();if(qualityAvailable&&panel!=="quality")toast(aiOn?"AI 超分 · "+aiModelName:"普通增强")}
        }
        else if(e.key===Qt.Key_E&&!ctrl&&!gridOpen){
            if(!e.isAutoRepeat){toggleClarity();if(qualityAvailable)toast(enhanced?"画质增强  "+clarity+"%":"原画")}
        }
        else if(e.key===Qt.Key_C&&!ctrl&&!gridOpen){if(!e.isAutoRepeat)compare()}
        else if(e.key===Qt.Key_Z&&!ctrl&&!gridOpen){
            if(!e.isAutoRepeat){player.fill=!player.fill;toast(player.fill?"等比铺满 · 裁切边缘":"完整画面 · 保持比例")}
        }
        else if(e.key===Qt.Key_Q)open("queue")
        else if(e.key===Qt.Key_O||e.key===Qt.Key_B)open("browser")
        else if(e.key===Qt.Key_F1)open("keys")
        else return
        e.accepted=true
    }
    onPlayingChanged:{click.stop();awake()}
    onActiveChanged:{if(active)player.systemMotion();else click.stop()}
    onVisibilityChanged:{
        if(probe.mode==="fullscreen")probe.mark("visibility",win.visibility)
        if(win.visibility===Window.Minimized||win.visibility===Window.Hidden){
            resumeFullscreen=win.visibility===Window.Minimized&&isInFullscreen
            click.stop();fadeTimer.stop();toastTimer.stop();hint.visible=false
        } else {
            if(resumeFullscreen && win.visibility!==Window.FullScreen)Qt.callLater(()=>{
                if(win.visible && win.visibility!==Window.Minimized&&!win.full)win.showFullScreen()
            })
            resumeFullscreen=false
            isInFullscreen=win.visibility===Window.FullScreen
            awake()
        }
    }
    Timer {id:fadeTimer;interval:2050;onTriggered:if(win.playing&&!win.panel&&!win.editingName&&!bar.dragging&&!volumeBar.dragging){
        hint.visible=false
        win.controls=false
    }}
    Timer {id:loadingTimer;interval:105;onTriggered:win.loading=player.phase===1}
    Timer {id:toastTimer;interval:1850}
    Connections {
        target:player
        function onStatus(){
            if(player.phase!==1){win.loading=false;loadingTimer.stop()}
            if(!player.visibleFrame){win.comparing=false;if(win.editingName)win.endRename()}
        }
        function onRenameResult(problem){
            if(problem){
                if(win.editingName){win.nameError=problem;renameInput.forceActiveFocus()}
                else win.toast(problem)
            }else{win.endRename();win.toast("文件已重命名")}
        }
        function onActivating(){click.stop();if(bar.dragging)bar.cancelDrag();win.loading=false;loadingTimer.restart();win.awake();win.placeCaptions()}
        function onNotice(message){win.toast(message)}
    }
    Connections {
        target:library
        function onPlay(){if(win.panel==="browser")win.closePane()}
        function onNotice(text){win.toast(text)}
    }
    Item {
        id:base;anchors.fill:parent;focus:true
        Keys.onPressed:e=>win.handle(e)
        VideoSurface {
            id:video;objectName:"video";visible:player.prepared
            width:player.hasMedia?base.width:2;height:player.hasMedia?base.height:2
            strength:win.enhanced&&supported&&player.hasMedia?win.clarity:0
            ai:win.aiOn&&supported&&player.visibleFrame
            animationModel:win.animationModel
            divider:win.comparing?win.splitAt:0
            onSupportedChanged:if(!supported && win.enhanced){
                win.enhanced=false;win.comparing=false;win.toast("显卡暂不支持增强，已恢复原画")
            }
        }
        Rectangle {anchors.fill:parent;visible:!player.visibleFrame;color:player.hasMedia?"#08090b":"#101216"}
        MouseArea {
            anchors.fill:parent;acceptedButtons:Qt.LeftButton;cursorShape:win.controls?Qt.ArrowCursor:Qt.BlankCursor
            onPressed:win.awake()
            onDoubleClicked:mouse=>{
                mouse.accepted=true
                if(player.visibleFrame && click.running)win.fullscreen()
            }
            onClicked:if(player.visibleFrame)click.restart()
            // A slow double-click must not toggle pause before the second press.
            Timer{id:click;interval:Application.styleHints.mouseDoubleClickInterval;onTriggered:if(player.visibleFrame)player.toggle()}
        }
        HoverHandler {
            id:track;blocking:false
            property point lastMotion:Qt.point(-1,-1)
            // Qt also recomputes hover when content under a stationary cursor
            // is redrawn, including every frame of a fullscreen video.
            onPointChanged:{
                const p=point.position
                if(p.x===lastMotion.x && p.y===lastMotion.y)return
                lastMotion=Qt.point(p.x,p.y)
                win.awake()
            }
        }
        Item {
            id:splitView;anchors.fill:parent;visible:win.comparing&&player.visibleFrame
            Rectangle {
                x:Math.round(parent.width*win.splitAt);width:1;height:parent.height;color:"#d9ffffff"
                Rectangle {anchors.centerIn:parent;width:38;height:38;radius:19;color:"#eb121a1e";border.color:"#bcffffff"
                    Glyph {width:16;height:16;x:5;y:11;shape:"chevron";rotation:180;ink:"white"}
                    Glyph {width:16;height:16;x:17;y:11;shape:"chevron";ink:"white"}
                }
                Repeater {model:2
                    Rectangle {
                        required property int index
                        x:index?13:-73;y:win.controls?71:20;width:60;height:28;radius:8;color:index?"#e68de6c1":"#dc13181e"
                        Text {anchors.centerIn:parent;font.pixelSize:13;font.weight:Font.DemiBold
                            text:parent.index?(win.aiStatus===1?win.aiModelName+" 2×":"增强"):"原画";color:parent.index?"#10271e":"white"}
                    }
                }
                MouseArea {
                    width:48;anchors.horizontalCenter:parent.horizontalCenter;height:parent.height
                    preventStealing:true;cursorShape:Qt.SplitHCursor
                    onPositionChanged:mouse=>{
                        if(pressed)win.splitAt=Math.max(.14,Math.min(.86,mapToItem(splitView,mouse.x,mouse.y).x/splitView.width))
                    }
                }
            }
        }
        Item {
            anchors.centerIn:parent;visible:!player.hasMedia&&!player.fault
            width:300;height:210
            Spring {id:brandHover;target:openBtn.pressed ? -1 : openBtn.hot ? 1 : 0;reduced:win.reduced}
            Glyph {id:brand;shape:"carmenta";anchors.horizontalCenter:parent.horizontalCenter;width:86;height:86;y:0
                transform:Scale { origin.x:43;origin.y:82;xScale:win.reduced?1:1-.018*brandHover.value;yScale:win.reduced?1:1+.042*brandHover.value}}
            Text {anchors.horizontalCenter:parent.horizontalCenter;y:93;text:"Carmenta";font.family:"Segoe UI";font.weight:Font.DemiBold
                font.pixelSize:31;font.letterSpacing:-.9;color:"#f2f5f7"}
            JBtn {id:openBtn;anchors.horizontalCenter:parent.horizontalCenter;y:162;icon:"folder";label:"浏览文件夹";size:21;typeSize:15
                width:174;height:46;rounding:15;accent:true;tip:"浏览文件夹与本地磁盘  B";onClicked:win.open("browser")}
        }
        Column {
            anchors.centerIn:parent;spacing:18;visible:player.phase===4||player.phase===5
            Text {anchors.horizontalCenter:parent.horizontalCenter;font.pixelSize:17;color:"#e1e6eb";text:player.fault||"播放结束"}
            Row {anchors.horizontalCenter:parent.horizontalCenter;spacing:10
                JBtn {accent:true;icon:"refresh";label:player.fault?"重试":"重播";onClicked:player.retry()}
                JBtn {paint:true;icon:"next";label:"下一项";tip:"下一项  D / PageDown";enabled:library.canNext;onClicked:library.step(1)}
            }
        }
        Text {anchors.centerIn:parent;visible:win.loading;text:"正在打开…";color:"#a3abb5";font.pixelSize:14}
        Spring {id:presence;target:win.controls||!win.playing?1:0;kind:3;reduced:win.reduced}
        Item {
            anchors.fill:parent;opacity:presence.value;visible:opacity>.001;enabled:win.controls||!win.playing
            Rectangle {anchors.top:parent.top;width:parent.width;height:105;visible:player.visibleFrame
                gradient: Gradient{ GradientStop{position:0;color:"#ac000000"} GradientStop{position:1;color:"transparent"}}}
            MouseArea {width:parent.width;height:60;visible:player.visibleFrame}
            Row {x:18;y:14;spacing:8
                JBtn {icon:"folder";size:20;tip:"浏览文件夹  B";visible:player.hasMedia;onClicked:win.open("browser")}
                Text {
                    id:movieTitle
                    height:36;width:Math.min(implicitWidth+6,win.width-332);verticalAlignment:Text.AlignVCenter
                    visible:player.hasMedia&&!win.editingName
                    text:player.name;color:titleHit.containsMouse?"#a0ebce":"#f7f9f9"
                    font.pixelSize:14;font.weight:Font.Medium;elide:Text.ElideMiddle;textFormat:Text.PlainText
                    Accessible.role:Accessible.Button;Accessible.name:"重命名视频";Accessible.onPressAction:win.beginRename()
                    MouseArea {
                        id:titleHit;anchors.fill:parent;hoverEnabled:true;enabled:player.visibleFrame
                        cursorShape:Qt.PointingHandCursor
                        onEntered:win.showHint(movieTitle,"双击重命名文件    F2")
                        onExited:win.hideHint(movieTitle)
                        onPressed:{click.stop();win.awake()}
                        onDoubleClicked:win.beginRename()
                    }
                }
            }
            Row {anchors.right:parent.right;anchors.rightMargin:20;y:14;spacing:5
                JBtn {icon:"fit";selected:player.fill;visible:player.hasMedia
                    tip:player.fill?"恢复完整画面  Z":"等比铺满，裁切边缘  Z";onClicked:{
                        player.fill=!player.fill;win.toast(player.fill?"等比铺满 · 裁切边缘":"完整画面 · 保持比例")
                    }}
                JBtn {id:qualityTool;icon:"clarity";label:win.comparing?"结束对比":win.aiStatus===1?"AI 2×":"画质";size:19;selected:win.enhanced;visible:player.hasMedia
                    tip:win.comparing?"结束对比  C":win.aiStatus===1?win.aiModelName+"超分 2×    设置画质":"画质增强  E    AI 超分  I"
                    onClicked:win.comparing?win.compare():win.open("quality")}
                JBtn {icon:"keys";size:21;tip:"快捷键  F1";onClicked:win.open("keys")}
                JBtn {icon:"settings";size:20;tip:"设置";onClicked:win.open("settings")}
            }
            Rectangle {
                height:142;width:parent.width;anchors.bottom:parent.bottom;visible:player.hasMedia
                gradient:Gradient{ GradientStop{position:0;color:"transparent"} GradientStop{position:1;color:"#df050608"}}
            }
            Item {
                id:deck;width:parent.width;height:96;anchors.bottom:parent.bottom
                transform:Translate {y:win.reduced?0:12*(1-presence.value)}
                MouseArea {anchors.fill:parent}
                SliderBar {
                    id:bar;x:26;y:0;width:parent.width-52;timeline:true;enabled:player.visibleFrame&&player.duration>0
                    visible:player.hasMedia
                    value:player.duration?player.position/player.duration:0
                    onScrubStarted:{win.awake();player.beginScrub()}
                    onScrubCancelled:player.cancelScrub()
                    onChange:(f,done)=>{win.awake();if(done)player.endScrub(f*player.duration)}
                    Rectangle {visible:bar.hot&&bar.enabled;y:-20;width:67;height:26;radius:8;color:"#ee202328"
                        x:Math.max(0,Math.min(parent.width-width,bar.hoverValue*bar.width-width/2))
                        Text {anchors.centerIn:parent;color:"white";font.pixelSize:12;text:win.stamp(bar.hoverValue*player.duration)}}
                }
                Row {x:win.wide?19:11;y:38;spacing:win.wide?5:1
                    JBtn {icon:player.muted||!player.volume?"muted":"volume";tip:"静音  M    音量增减  W / S";size:21;onClicked:player.muted=!player.muted}
                    SliderBar {id:volumeBar;width:win.wide?85:52;value:player.muted?0:player.volume/100
                        onChange:(f,done)=>{player.volume=Math.round(f*100);win.awake()}}
                    Item {width:win.wide?11:3;height:1}
                    Text {visible:player.hasMedia;anchors.verticalCenter:parent.verticalCenter;font.family:"Consolas";font.pixelSize:win.wide?14:12
                        text:win.stamp(bar.fraction*player.duration)+(win.wide?"  /  ":"/")+win.stamp(player.duration);color:"#eef1f3"}
                }
                Row {
                    anchors.horizontalCenter:parent.horizontalCenter;y:31;spacing:win.wide?16:6
                    JBtn {anchors.verticalCenter:parent.verticalCenter;icon:"prev";size:23;tip:"上一项  A / PageUp";enabled:library.canPrevious;onClicked:library.step(-1)}
                    JBtn {id:playButton;width:48;height:48;rounding:24;accent:true;size:24;icon:"play";morph:playMorph.value
                        tip:win.playing?"暂停  Space":"播放  Space";onClicked:win.toggle()
                        Spring{id:playMorph;target:win.playing?1:0;reduced:win.reduced}}
                    JBtn {anchors.verticalCenter:parent.verticalCenter;icon:"next";size:23;tip:"下一项  D / PageDown";enabled:library.canNext;onClicked:library.step(1)}
                }
                Row {anchors.right:parent.right;anchors.rightMargin:win.wide?20:12;y:38;spacing:win.wide?8:1
                    JBtn {label:player.speed+"×";width:56;tip:"播放速度";onClicked:win.open("speed")}
                    JBtn {icon:"track";size:21;tip:"音轨和字幕";onClicked:win.open("tracks")}
                    JBtn {icon:"queue";size:22;tip:"播放队列  Q";onClicked:win.open("queue")}
                    JBtn {icon:win.full?"shrink":"expand";size:22;tip:win.full?"退出全屏  Esc":"全屏  F";onClicked:win.fullscreen()}
                }
            }
        }
        Item {
            anchors.fill:parent;visible:win.panel==="quality"
            MouseArea {anchors.fill:parent;onClicked:win.closePane()}
            Rectangle {
                id:qualityCard;objectName:"qualityCard"
                anchors.right:parent.right;anchors.rightMargin:18;y:Math.min(60,win.height-height-10)
                width:334;height:378;radius:18;color:"#fa191c21";border.color:"#42474d"
                MouseArea {anchors.fill:parent}
                Text {x:20;y:14;text:"画质增强";font.pixelSize:18;font.weight:Font.DemiBold;color:"#f4f7f8"}
                JBtn {id:qualityClose;x:parent.width-48;y:8;icon:"close";tip:"关闭  Esc";onClicked:win.closePane()
                    KeyNavigation.backtab:compareButton.enabled?compareButton:artChoice}
                Row {
                    x:18;y:52;spacing:6
                    Repeater {model:["原画","柔和","清晰","强力"]
                        JBtn {required property int index;required property string modelData
                            width:70;height:38;paint:true;label:modelData
                            selected:index===0?!win.enhanced:win.enhanced&&win.clarity===[0,35,65,100][index]
                            enabled:win.qualityAvailable
                            onClicked:if(index)win.setClarity([0,35,65,100][index]);else if(win.enhanced)win.toggleClarity()
                        }
                    }
                }
                Text {x:20;y:102;text:"清晰度";font.pixelSize:13;color:"#eef1f3"}
                Text {anchors.right:parent.right;anchors.rightMargin:20;y:102;text:win.enhanced?win.clarity+"%":"已关闭"
                    font.pixelSize:13;color:win.enhanced?"#8de6c1":"#a3abb5"}
                SliderBar {x:23;y:120;width:parent.width-46;value:win.enhanced?win.clarity/100:0
                    enabled:win.qualityAvailable;activeFocusOnTab:true;Accessible.name:"清晰度"
                    Rectangle {anchors.fill:parent;visible:parent.activeFocus;radius:9;color:"transparent";border.color:"#aeefd9"}
                    onChange:(f,done)=>{if(f<.005){if(win.enhanced)win.toggleClarity()}else win.setClarity(f*100)}
                    Keys.onLeftPressed:if(win.enhanced){if(win.clarity<=5)win.toggleClarity();else win.setClarity(win.clarity-5)}
                    Keys.onRightPressed:win.setClarity(win.enhanced?win.clarity+5:5)
                }
                Rectangle {
                    x:18;y:160;width:parent.width-36;height:102;radius:13
                    color:win.aiOn?"#1c302c":"#25292f"
                    border.color:win.aiOn?"#304d44":"#30343a"
                }
                Rectangle {
                    id:aiButton;x:18;y:160;width:parent.width-36;height:48;radius:12
                    color:"transparent"
                    border.color:activeFocus?"#8de6c1":"transparent"
                    enabled:win.qualityAvailable;activeFocusOnTab:true
                    Accessible.name:"AI 超分辨率";Accessible.role:Accessible.CheckBox;Accessible.checked:win.aiOn
                    Accessible.description:win.aiLabel
                    Accessible.onPressAction:win.toggleAi()
                    Keys.onReturnPressed:e=>{if(!e.isAutoRepeat)win.toggleAi()}
                    Keys.onEnterPressed:e=>{if(!e.isAutoRepeat)win.toggleAi()}
                    Keys.onSpacePressed:e=>{if(!e.isAutoRepeat)win.toggleAi()}
                    Glyph {x:12;y:13;width:21;height:21;shape:"clarity";ink:win.aiOn?"#8de6c1":"#c8cfd6"}
                    Text {x:41;anchors.verticalCenter:parent.verticalCenter;text:"AI 超分辨率";font.pixelSize:14;font.weight:Font.DemiBold;color:"#f3f7f5"}
                    Text {anchors.right:parent.right;anchors.rightMargin:68;anchors.verticalCenter:parent.verticalCenter
                        text:win.aiLabel;font.pixelSize:12;color:win.aiStatus===1?"#8de6c1":"#b0bcc1"}
                    Rectangle {x:parent.width-55;y:12;width:42;height:24;radius:12;color:win.aiOn?"#8de6c1":"#50565e"
                        Spring {id:aiKnob;target:win.aiOn?1:0;reduced:win.reduced}
                        Rectangle {x:4+18*aiKnob.value;y:4;width:16;height:16;radius:8;color:win.aiOn?"#152b23":"#edf0f3"}}
                    MouseArea {anchors.fill:parent;cursorShape:Qt.PointingHandCursor;onClicked:win.toggleAi()}
                }
                Rectangle {
                    x:27;y:209;width:parent.width-54;height:44;radius:11;color:"#101518"
                    enabled:win.qualityAvailable
                    component ModelChoice: JBtn {
                        required property bool art
                        readonly property bool chosen:win.animationModel===art
                        width:135;height:36;y:4;rounding:8
                        label:art?"动画":"实拍"
                        selected:chosen&&win.aiOn
                        paint:chosen
                        icon:chosen?"check":"";size:16
                        ink:selected?"#9cf3ce":chosen?"#f1f3f6":"#b4bfc5"
                        Accessible.role:Accessible.RadioButton
                        Accessible.name:label+"超分模型"
                        Accessible.checked:chosen
                        onClicked:win.selectModel(art)
                        Keys.onSpacePressed:e=>{if(!e.isAutoRepeat)clicked()}
                    }
                    ModelChoice {id:liveChoice;x:4;art:false}
                    ModelChoice {id:artChoice;x:141;art:true
                        KeyNavigation.tab:compareButton.enabled?compareButton:qualityClose}
                    Keys.onPressed:e=>{
                        if(e.modifiers!==Qt.NoModifier || (e.key!==Qt.Key_Left&&e.key!==Qt.Key_Right))return
                        const choice=e.key===Qt.Key_Right?artChoice:liveChoice
                        choice.forceActiveFocus(Qt.TabFocusReason)
                        choice.clicked()
                        e.accepted=true
                    }
                }
                Text {x:20;y:273;width:parent.width-40;color:"#b4bfc5";font.pixelSize:13;lineHeight:1.20;wrapMode:Text.Wrap
                    text:!win.qualityAvailable?"显卡不支持增强，已使用原画。":
                        !win.aiOn?"选择实拍或动画，即可开启 AI 超分。\n按 I 切换超分，按 E 切换原画。":
                        !player.visibleFrame?"已选择"+win.aiModelName+"模型。\n播放低清视频时将自动尝试 2× 超分。":
                        win.aiStatus===2?"片源分辨率较高或画面放大不足。\n当前使用普通增强。":
                        win.aiStatus===3?"为保持流畅，已切回普通增强。\n可降低倍速或重新开启 AI 超分。":
                        win.aiStatus===4?"当前设备无法运行 AI 超分。\n已切回普通增强。":
                        win.aiStatus!==1?"正在准备"+win.aiModelName+"模型…":
                        win.animationModel?"动画模型重点增强线条和色块边缘。\n若轮廓过重，可调低清晰度。":
                        "实拍模型重点增强人物与景物纹理。\n若噪点明显，可调低清晰度。"}
                JBtn {id:compareButton;x:18;y:320;width:parent.width-36;height:42;accent:true;label:"左右对比    C"
                    enabled:player.visibleFrame&&win.qualityAvailable;onClicked:win.compare()
                    KeyNavigation.tab:qualityClose}
            }
        }
        Pane {
            id:finder;open:win.gridOpen;fromLeft:true;sheetWidth:Math.min(720,Math.max(490,win.width*.62));onDismiss:win.closePane()
            Browser {id:browser;anchors.fill:parent;onDismiss:win.closePane();onToast:message=>win.toast(message)}
        }
        Pane {
            open:win.panel==="queue";onDismiss:win.closePane();sheetWidth:win.queueGrid?Math.min(940,Math.max(574,win.width*.71)):416
            Text {x:21;y:18;text:"播放队列";color:"#f5f6f8";font.weight:Font.DemiBold;font.pixelSize:19}
            Text {x:111;y:24;text:library.queueCount;color:"#a3abb5";font.pixelSize:13}
            Rectangle {
                x:parent.width-185;y:10;width:82;height:40;radius:12;color:"#101216"
                Row {x:2;y:2;spacing:6
                    JBtn {icon:"list";tip:"列表视图";selected:!win.queueGrid;enabled:!qpanel.dragging;onClicked:win.queueView(false)}
                    JBtn {icon:"grid";tip:"方格视图";selected:win.queueGrid;enabled:!qpanel.dragging;onClicked:win.queueView(true)}
                }
            }
            JBtn {x:parent.width-91;y:12;icon:"locate";tip:"定位当前项";enabled:library.current>=0;onClicked:qpanel.locate()}
            JBtn {x:parent.width-51;y:12;icon:"close";tip:"关闭  Esc";onClicked:win.closePane()}
            SortBar {x:13;y:57;queue:true}
            Row {anchors.right:parent.right;anchors.rightMargin:14;y:57;spacing:5
                JBtn {icon:"shuffle";tip:"打乱队列顺序";enabled:library.queueCount>1;onClicked:{library.shuffle();win.toast("已请求随机排序")}}
                JBtn {icon:library.loop===2?"single":"repeat";selected:library.loop!==0;tip:["不循环","列表循环","单曲循环"][library.loop]
                    onClicked:{library.loop=(library.loop+1)%3;win.toast(["不循环","列表循环","单曲循环"][library.loop])}}
                JBtn {icon:"clear";tip:"清空队列，当前视频继续播放";enabled:library.queueCount>0;onClicked:library.clear()}
            }
            QueuePanel {id:qpanel;grid:win.queueGrid;x:8;y:102;width:parent.width-16;height:parent.height-y-12}
        }
        Pane {
            open:["tracks","keys","settings","speed"].includes(win.panel);onDismiss:win.closePane()
            id:prefSheet;property string page:"settings"
            Connections {target:win;function onPanelChanged(){if(["keys","speed","tracks","settings"].includes(win.panel))prefSheet.page=win.panel}}
            Preferences {anchors.fill:parent;page:prefSheet.page;onDismiss:win.closePane()
                onPickSub:{win.open("browser");browser.subMode=true}
                onNavigate:page=>win.panel=page}
        }
        Item {
            anchors.fill:parent;visible:win.editingName
            MouseArea {anchors.fill:parent;onClicked:if(!player.renaming)win.endRename()}
            Rectangle {
                x:52;y:8;width:Math.min(496,win.width-78);height:84;radius:14
                color:"#fa191d22";border.color:"#42484e"
                MouseArea {anchors.fill:parent}
                Rectangle {
                    x:9;y:8;height:38;width:parent.width-117;radius:9;color:"#101418"
                    border.color:win.nameError?"#f39587":"#8de6c1"
                    TextInput {
                        id:renameInput
                        anchors.left:parent.left;anchors.leftMargin:11;anchors.right:suffix.left;anchors.rightMargin:7
                        height:parent.height;maximumLength:256
                        verticalAlignment:TextInput.AlignVCenter;font.pixelSize:14;color:"#f5f8fa"
                        clip:true;selectByMouse:true;readOnly:player.renaming
                        selectionColor:"#82dbb9";selectedTextColor:"#0e2319"
                        inputMethodHints:Qt.ImhNoPredictiveText|Qt.ImhSensitiveData
                        Accessible.name:"视频文件名，扩展名保持不变"
                        onTextEdited:win.nameError=""
                        onAccepted:win.saveName()
                        Keys.onEscapePressed:e=>{
                            if(inputMethodComposing){e.accepted=false;return}
                            if(!player.renaming)win.endRename()
                        }
                        Keys.onTabPressed:saveRename.forceActiveFocus()
                        Keys.onBacktabPressed:cancelRename.forceActiveFocus()
                    }
                    Text {id:suffix;anchors.right:parent.right;anchors.rightMargin:10;anchors.verticalCenter:parent.verticalCenter
                        font.pixelSize:13;color:"#98abae";text:win.fileSuffix;textFormat:Text.PlainText}
                }
                JBtn {id:saveRename;anchors.right:cancelRename.left;anchors.rightMargin:4;y:9;width:54
                    label:"保存";tip:"保存文件名  Enter";accent:true;enabled:!player.renaming
                    onClicked:win.saveName()
                    KeyNavigation.tab:cancelRename;KeyNavigation.backtab:renameInput}
                JBtn {id:cancelRename;anchors.right:parent.right;anchors.rightMargin:8;y:9
                    icon:"close";tip:"取消  Esc";enabled:!player.renaming;onClicked:win.endRename()
                    KeyNavigation.tab:renameInput;KeyNavigation.backtab:saveRename}
                Text {x:13;y:53;width:parent.width-26;elide:Text.ElideRight;font.pixelSize:12
                    color:win.nameError?"#ffaea1":"#bbc4c8";textFormat:Text.PlainText
                    text:win.nameError||(player.renaming?"正在重命名…":"修改本地文件名，保留扩展名。    Enter 保存    Esc 取消")}
            }
        }
        Spring {id:puff;target:toastTimer.running?1:0;kind:3;reduced:win.reduced}
        Rectangle {anchors.horizontalCenter:parent.horizontalCenter
            anchors.horizontalCenterOffset:win.panel==="quality"?-Math.min(176,win.width/2-width/2-5):0
            y:player.visibleFrame?66:win.height-145;width:toastText.width+32;height:40;radius:13;color:"#f0272b31"
            visible:opacity>.003;opacity:puff.value;transform:Translate{y:win.reduced?0:(1-puff.value)*12}
            Text {id:toastText;anchors.centerIn:parent;color:"#f5f7f8";font.pixelSize:13}}
        Rectangle {id:hint;visible:false;radius:7;color:"#f032363d";width:hintText.width+20;height:29
            Text {id:hintText;anchors.centerIn:parent;color:"white";font.pixelSize:12}}
    }
    Loader {active:!!probe.mode;source:active?"Scenario.qml":"";onLoaded:item.run(win)}
}
