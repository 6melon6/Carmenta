import QtQuick
import QtQuick.Window
Item {
    id:driver
    property var w
    property string mode:probe.mode
    property double startTime:0
    property real elapsed:Date.now()-startTime
    property int step:0
    property int played:0
    property int scrollIndex:0
    property bool waiting:false
    property var actions:[]
    property bool scanning:false
    property bool seen:false
    function run(win){
        w=win;startTime=Date.now()
        if(mode==="idle"){delay(9000,finish);return}
        if(mode==="demo")delay(3000,begin)
        else delay(650,begin)
    }
    function delay(ms,fn){timer.interval=ms;timer.next=fn;timer.restart()}
    Timer {id:timer;property var next;onTriggered:next()}
    function finish(){probe.sample(false);probe.mark("done",played);Qt.quit()}
    function begin() {
        if(mode==="keys"){
            // Volume changes unmute the player. Test them before loading any media.
            const initial=player.volume
            probe.press(Qt.Key_W);probe.mark("volumeUp",player.volume-initial)
            probe.press(Qt.Key_S);probe.mark("volumeBack",player.volume-initial)
            probe.press(Qt.Key_W,Qt.ControlModifier);probe.mark("volumeGuard",player.volume-initial)
            player.muted=true
        }
        if(mode==="keys"||mode==="privacy"){probe.press(Qt.Key_B);probe.mark("openKey",w.gridOpen?1:0)}
        else w.open("browser")
        if(mode==="drives"){delay(3600,finish);return}
        if(mode==="nested")library.recursive=true
        delay(530,()=>{
            scanning=true
            probe.mark("scan")
            if(mode==="keys"||mode==="privacy"){
                probe.press(Qt.Key_L,Qt.ControlModifier)
                probe.mark("pathKey",w.browser.showPath?1:0)
                if(mode==="keys"){
                    const initial=player.volume
                    probe.press(Qt.Key_W)
                    probe.mark("pathGuard",w.browser.pathField.activeFocus&&initial===player.volume?1:0)
                    player.muted=true
                }
                w.browser.pathField.text=probe.folder
                probe.press(Qt.Key_Return)
            }else w.browser.go(probe.folder)
        })
    }
    Connections {
        target:library
        function onChanged(){
            if(!scanning)return
            if(library.count&&!seen){
                seen=true;probe.mark("batch",library.count);probe.afterFrame(1)
                if(mode==="early")w.browser.activate(0)
            }
            if(!library.scanning&&seen) {
                scanning=false;probe.mark("scanned",library.count)
                delay(mode==="demo"?1700:650,ready)
            }
        }
    }
    Connections {
        target:player
        function onFirstFrame(){driver.played++;probe.mark("tracks",player.tracks.length)}
    }
    function ready(){
        if(mode==="fullscreen"){fullTest();return}
        if(mode==="screen"){screenTest();return}
        if(mode==="quality"){qualityTest();return}
        if(mode==="ai"||mode==="aiMotion"||mode==="aiArt"){aiTest();return}
        if(mode==="models"){modelsTest();return}
        if(mode==="rename"){renameTest();return}
        if(mode==="early"){delay(1700,finish);return}
        if(mode==="grid"||mode==="gridSmall"){gridTest();return}
        if(mode==="scrub"||mode==="large"){scrubTest();return}
        if(mode==="marathon"){marathon();return}
        if(mode==="showcase"){showcase();return}
        if(mode==="privacy"||mode==="keys"){keys();return}
        if(mode==="longpath"){
            w.browser.activate(probe.item("CarmentaProbe 00500"))
            delay(2100,finish);return
        }
        if(mode==="locked"){
            w.browser.activate(probe.item("CarmentaProbe 09993"))
            nextAction([[1100,()=>{probe.mark("locked1",player.phase);library.step(1)}],[1100,()=>{probe.mark("locked2",player.phase);library.playRow(0)}],[1350,finish]])
            return
        }
        if(mode==="seektest"){
            w.browser.activate(0)
            nextAction([[1100,()=>player.seek(15)],[500,()=>{probe.mark("pos",player.position);player.speed=.25}],
             [1050,()=>{probe.mark("slow",player.position);player.speed=4}],
             [1100,()=>{probe.mark("fast",player.position);player.speed=1;player.seek(6)}],
             [700,()=>{probe.mark("reset",player.position);player.toggle()}],[600,()=>{probe.mark("pausedAt",player.position);player.toggle()}],[550,finish]])
            return
        }
        if(mode==="hdr"){
            w.browser.activate(probe.item("CarmentaMatrix 13"))
            nextAction([[2550,()=>w.browser.activate(probe.item("CarmentaBroken"))],
                 [850,()=>library.step(1)],[1450,finish]])
            return
        }
        if(mode==="matrix"){matrix();return}
        if(mode==="small"){small();return}
        if(mode==="eof"){eof();return}
        if(mode==="profile"){profile();return}
        if(mode==="burst"){burst();return}
        if(mode==="demo"){demo();return}
        if(mode==="browser"){delay(8500,finish);return}
        w.browser.activate(mode==="nested"?10:0)
        if(mode==="background")return
        if(mode==="visible"||mode==="software"||mode==="noaudio"){
            nextAction([[1750,()=>library.step(1)],[1700,()=>library.step(1)],[1650,()=>library.step(-1)],[1550,()=>library.step(-1)],[1700,finish]])
        }else if(mode==="stress"){
            delay(1100,stress)
        }else {
            nextAction([[1600,()=>library.step(1)],[750,()=>library.step(1)],[750,()=>library.step(-1)],
                        [700,()=>w.open("queue")],[620,()=>w.queuePanel.demoMove(1,4)],[1250,()=>w.closePane()],
                        [700,()=>w.open("browser")],[650,()=>{w.browser.grid=true}],
                        [1150,()=>w.closePane()],[600,finish]])
        }
    }
    function nextAction(list){actions=list;advance()}
    function screenTest(){
        // Sample actual presented pixels externally at each numbered marker.
        function mark(id){
            probe.mark("screen",id)
            probe.mark("full",w.full?1:0)
            probe.mark("crop",player.fill?1:0)
            probe.mark("phase",player.phase)
            probe.mark("time",player.position)
        }
        w.browser.activate(0)
        nextAction([
            [1700,()=>{mark(1);player.toggle()}],
            [650,()=>{mark(2);probe.press(Qt.Key_F)}],
            [1000,()=>mark(3)],
            [650,()=>{mark(4);probe.press(Qt.Key_Z)}],
            [980,()=>{mark(5);probe.press(Qt.Key_Z)}],
            [800,()=>{mark(6);probe.press(Qt.Key_Escape)}],
            [780,()=>{mark(7);player.toggle();probe.press(Qt.Key_F11)}],
            [1200,()=>mark(8)],
            [1750,()=>mark(9)],
            [850,()=>{mark(10);probe.press(Qt.Key_E)}],
            [1100,()=>{mark(11);player.seek(14)}],
            [1200,()=>{mark(12);probe.press(Qt.Key_Escape)}],
            [920,()=>{mark(13);probe.press(Qt.Key_F)}],
            [1100,()=>{mark(14);probe.press(Qt.Key_F)}],
            [920,()=>mark(15)],
            [260,finish]
        ])
    }
    function fullTest(){
        const initial=Qt.rect(w.x,w.y,w.width,w.height)
        function normal(){
            return w.visibility===Window.Windowed && Math.abs(w.width-initial.width)<=1 &&
                Math.abs(w.height-initial.height)<=1 && Math.abs(w.x-initial.x)<=1 && Math.abs(w.y-initial.y)<=1
        }
        function click(kind) {probe.pointer(kind,w.width*.37,w.height*.41)}
        w.browser.activate(0)
        nextAction([
            [1250,()=>{probe.mark("beforeFull",player.position);click(0);click(2)}],
            [Math.min(320,Math.floor(Application.styleHints.mouseDoubleClickInterval*.75)),()=>{click(0);click(3);click(2)}],
            [900,()=>{probe.mark("doubleFull",w.full?1:0);probe.mark("playingFull",player.phase)
                probe.mark("screenSize",Math.abs(w.width-w.screen.width)<2&&Math.abs(w.height-w.screen.height)<2?1:0)
                probe.press(Qt.Key_F,0,true)}],
            [300,()=>{probe.mark("noRepeat",w.full?1:0);probe.press(Qt.Key_Escape)}],
            [580,()=>{probe.mark("normalBounds",normal()?1:0);w.showMaximized()}],
            [670,()=>{probe.mark("max",w.visibility===Window.Maximized?1:0);probe.press(Qt.Key_F11)}],
            [560,()=>{probe.mark("maxFull",w.full?1:0);probe.minimizeAndRestore()}],
            [1320,()=>{probe.mark("minRestored",w.full?1:0);probe.press(Qt.Key_Escape)}],
            [600,()=>{probe.mark("maxBack",w.visibility===Window.Maximized?1:0);w.showNormal()}],
            [650,()=>{probe.mark("afterMax",normal()?1:0);player.toggle();probe.press(Qt.Key_Return,Qt.AltModifier)}],
            [650,()=>{probe.mark("altFull",w.full?1:0);probe.mark("pausedFull",player.phase);probe.press(Qt.Key_F)}],
            [630,()=>{probe.mark("lastBounds",normal()?1:0);probe.mark("pausedBack",player.phase);player.toggle()}],
            [600,()=>{probe.mark("afterFull",player.position);finish()}]
        ])
    }
    function aiTest(){
        if(mode==="aiArt")w.animationModel=true
        w.browser.activate(0)
        if(mode==="aiMotion"){
            nextAction([[1300,()=>probe.press(Qt.Key_I)],[1350,()=>{probe.mark("aiStart",w.aiStatus);player.seek(9)}],
                [4500,()=>{probe.mark("aiWindow",w.aiStatus);probe.press(Qt.Key_F)}],
                [6500,()=>{probe.mark("aiFull",w.aiStatus);probe.mark("position",player.position);probe.press(Qt.Key_Escape)}],
                [900,()=>{probe.press(Qt.Key_I);probe.mark("aiOff",w.aiOn?0:1)}],[800,finish]])
            return
        }
        nextAction([[1450,()=>player.toggle()],[900,()=>probe.press(Qt.Key_E)],
            [1050,()=>probe.press(Qt.Key_I)],[1700,()=>{probe.mark("aiPaused",w.aiStatus);w.open("quality")}],
            [1300,()=>probe.press(Qt.Key_C)],[1200,()=>{probe.mark("compare",w.comparing?1:0);probe.press(Qt.Key_C);w.setClarity(100)}],
            [1100,()=>{probe.mark("aiMax",w.aiStatus);probe.press(Qt.Key_E)}],
            [750,()=>{probe.mark("bypassed",!w.enhanced?1:0);probe.press(Qt.Key_E)}],
            [900,()=>{probe.mark("resumed",w.aiStatus);player.toggle()}],[2200,finish]])
    }
    function tapOn(item,x,y){
        const pt=item.mapToItem(null,x,y)
        probe.pointer(0,pt.x,pt.y)
        probe.pointer(2,pt.x,pt.y)
    }
    function renameTest(){
        // The C++ probe supplies an isolated temporary directory for this mode.
        const original=probe.folder+"/Example.MOV"
        if(library.count!==2 || probe.item("Example.MOV")<0){finish();return}
        w.browser.activate(probe.item("Example.MOV"))
        const label=w.nameLabel
        function point(kind){const p=label.mapToItem(null,10,16);probe.pointer(kind,p.x,p.y)}
        function enter(stem){
            if(!w.editingName || library.currentPath!==original)return
            w.nameEditor.text=stem
            probe.press(Qt.Key_Return)
        }
        let pos=0
        nextAction([
            [1350,()=>{point(0);point(2)}],
            [100,()=>{point(0);point(3);point(2)}],
            [400,()=>{
                probe.mark("doubleEdit",w.editingName&&w.nameEditor.activeFocus&&w.nameEditor.selectedText==="Example"&&!w.full?1:0)
                const v=player.volume
                probe.press(Qt.Key_W);probe.press(Qt.Key_D)
                probe.mark("typingSafe",v===player.volume&&library.currentPath===original?1:0)
                w.nameEditor.text="山湖纪行 01"
            }],
            [800,()=>{probe.press(Qt.Key_Escape);probe.mark("cancelled",!w.editingName&&library.currentPath===original?1:0)}],
            [250,()=>{probe.press(Qt.Key_F2);enter("Taken")}],
            [700,()=>{probe.mark("conflict",w.editingName&&w.nameError!==""&&library.currentPath===original?1:0)
                enter("bad/name")}],
            [500,()=>{probe.mark("invalid",w.editingName&&w.nameError!==""&&library.currentPath===original?1:0)
                pos=player.position;enter("实拍 01.片段")}],
            [850,()=>{probe.mark("renamePlaying",!w.editingName&&player.phase===2&&player.position>pos+.3&&
                         player.name==="实拍 01.片段.MOV"&&library.currentPath===probe.folder+"/"+player.name&&
                         probe.item(player.name)>=0&&library.current===0&&library.queueCount===2?1:0)
                player.toggle();probe.press(Qt.Key_F)}],
            [750,()=>{pos=player.position;probe.press(Qt.Key_F2)
                if(w.editingName&&library.currentPath===probe.folder+"/实拍 01.片段.MOV"){w.nameEditor.text="最终名称";probe.press(Qt.Key_Return)}}],
            [750,()=>{probe.mark("renamePaused",w.full&&!w.editingName&&player.phase===3&&
                       Math.abs(player.position-pos)<.1&&player.name==="最终名称.MOV"&&driver.played===1?1:0)
                probe.press(Qt.Key_Escape);probe.press(Qt.Key_D)}],
            [950,()=>{probe.mark("nextAfterRename",player.name==="Taken.MOV"?1:0);probe.press(Qt.Key_A)}],
            [1100,()=>{probe.mark("reopen",player.name==="最终名称.MOV"&&player.phase===2?1:0);finish()}]
        ])
    }
    function modelsTest(){
        w.browser.activate(0)
        const menu=w.qualityPanel
        let position=0
        nextAction([
            [1450,()=>{probe.mark("modelDefault",!w.animationModel?1:0);player.toggle()}],
            [450,()=>{
                position=player.position
                tapOn(w.qualityButton,w.qualityButton.width/2,w.qualityButton.height/2)
            }],
            [500,()=>{probe.mark("modelMenu",menu.visible?1:0);tapOn(menu,235,231)}],
            [1700,()=>{
                probe.mark("artSelected",w.animationModel&&w.aiOn?1:0)
                probe.mark("artStatus",w.aiStatus)
                tapOn(menu,98,231)
            }],
            [1700,()=>{
                probe.mark("liveSelected",!w.animationModel&&w.aiOn?1:0)
                probe.mark("liveStatus",w.aiStatus)
                probe.mark("modelPaused",player.phase)
            }],
            [150,()=>{probe.mark("reuseBegin");w.setClarity(55)}],
            [110,()=>w.setClarity(85)],[110,()=>w.setClarity(70)],[110,()=>w.setClarity(65)],
            [150,()=>{probe.mark("reuseEnd");probe.press(Qt.Key_I);w.width=640;w.height=400}],
            [450,()=>{
                probe.mark("modelOff",!w.aiOn&&w.enhanced?1:0)
                probe.mark("compactMenu",menu.visible&&menu.x>=0&&menu.y>=0&&
                           menu.x+menu.width<=w.width&&menu.y+menu.height<=w.height?1:0)
                tapOn(menu,235,231)
            }],
            [1500,()=>{
                probe.mark("compactSelected",w.animationModel&&w.aiOn?1:0)
                probe.mark("compactStatus",w.aiStatus)
                probe.mark("modelStill",player.phase===3&&Math.abs(position-player.position)<.1?1:0)
            }],
            [350,finish]
        ])
    }
    function qualityTest(){
        w.browser.activate(0)
        nextAction([
            [1450,()=>{player.toggle();probe.mark("original",w.enhanced?1:0)}],
            [1100,()=>probe.press(Qt.Key_E)],
            [1100,()=>{probe.mark("enhanced",w.enhanced?w.clarity:0);probe.mark("phaseOn",player.phase);w.open("quality")}],
            [650,()=>tapOn(w.qualityPanel,280,71)],
            [950,()=>{probe.mark("strong",w.clarity);tapOn(w.qualityPanel,167,341)}],
            [1100,()=>{probe.mark("split",w.comparing?1:0)
                probe.pointer(0,w.width*.5,w.height*.5)
                probe.pointer(1,w.width*.32,w.height*.5)
                probe.pointer(2,w.width*.32,w.height*.5)}],
            [700,()=>{probe.mark("divider",w.splitAt);probe.press(Qt.Key_C)}],
            [1200,()=>{probe.mark("whole",w.enhanced&&!w.comparing?1:0);player.toggle();probe.press(Qt.Key_F)}],
            [4200,()=>{probe.mark("qualityFull",w.full&&w.enhanced&&player.phase===2?1:0)
                probe.mark("controlsHidden",!w.controls?1:0);probe.press(Qt.Key_C)}],
            [1500,()=>{probe.press(Qt.Key_C);probe.press(Qt.Key_E);probe.press(Qt.Key_Escape)}],
            [850,()=>{probe.mark("qualityOff",!w.full&&!w.enhanced&&!w.comparing?1:0);finish()}]
        ])
    }
    function advance(){
        if(!actions.length)return
        let action=actions.shift()
        delay(action[0],()=>{action[1]();advance()})
    }
    function pointer(kind,f) {
        const p=w.bar.mapToItem(null,w.bar.width*f,w.bar.height/2)
        probe.pointer(kind,p.x,p.y)
    }
    function sweep(tasks,to,count) {
        tasks.push([300,()=>{w.awake();probe.mark("grab");pointer(0,.12)}])
        for(let j=1;j<=count;j++){
            let x=j/count
            let f=.12+(to-.12)*x+.18*Math.sin(4*Math.PI*x)*(1-x)
            tasks.push([16,()=>pointer(1,f)])
        }
        tasks.push([35,()=>{
            probe.mark("held",player.scrubbing?1:0);probe.mark("preview",w.bar.fraction)
            probe.mark("release",to);pointer(2,to)
        }])
    }
    function scrubTest(){
        w.browser.activate(0)
        const big=mode==="large"
        let tasks=[[1800,()=>{probe.mark("length",player.duration);w.awake()}]]
        sweep(tasks,big?1190/1200:.75,56)
        tasks.push([1150,()=>{probe.mark("afterDrag",player.position);probe.mark("playingAfter",player.phase)}])
        tasks.push([700,()=>{probe.mark("advanced",player.position);player.toggle()}])
        sweep(tasks,big?10/1200:.25,35)
        tasks.push([950,()=>{probe.mark("afterPaused",player.position);probe.mark("pauseAfter",player.phase)}])
        tasks.push([550,()=>{probe.mark("stillPaused",player.position);pointer(0,.42);pointer(1,.67)}])
        tasks.push([230,()=>{probe.press(Qt.Key_Escape);pointer(2,.67);probe.mark("cancelled",player.scrubbing?0:1)}])
        tasks.push([350,()=>{probe.mark("afterCancel",player.position);player.toggle()}])
        tasks.push([600,()=>{probe.mark("click");pointer(0,.5);pointer(2,.5)}])
        tasks.push([1050,()=>{probe.mark("clickedAt",player.position);probe.mark("lastPhase",player.phase)}])
        if(big) {
            tasks.push([600,()=>{w.queueView(true);w.open("queue")}])
            tasks.push([2550,()=>{probe.mark("largeThumbs",w.queuePanel.previewCount());w.closePane()}])
            tasks.push([1800,()=>w.awake()])
            sweep(tasks,1198/1200,32)
            tasks.push([1150,()=>probe.mark("nearEnd",player.position)])
            tasks.push([1800,()=>probe.mark("ended",player.phase)])
        }
        tasks.push([350,finish]);nextAction(tasks)
    }
    function marathon(){
        w.browser.activate(0)
        let turns=0
        function sample() {
            probe.mark("progress",player.position)
            if(player.phase===4 || player.phase===5 || Date.now()-startTime>=1000*probe.seconds){probe.mark("lastPhase",player.phase);finish();return}
            if(turns++%10===0){w.queueView(true);w.open("queue")}
            else if(w.panel)w.closePane()
            delay(3000,sample)
        }
        delay(1500,()=>{player.speed=4;sample()})
    }
    function gridTest(){
        if(mode==="gridSmall"){w.width=640;w.height=400}
        w.browser.activate(0)
        const q=w.queuePanel
        let tasks=[[1450,()=>w.open("queue")],[650,()=>w.queueView(true)],
           [1950,()=>{probe.mark("gridColumns",q.columns);probe.mark("previews",q.previewCount());probe.mark("move",q.demoMove(0,4)?1:0)}],
           [1150,()=>{probe.mark("shifted",library.current);probe.mark("moveBack",q.demoMove(4,2)?1:0)}],
           [1050,()=>{probe.mark("destination",library.current);probe.mark("playingAt",player.position);w.queueView(false)}],
           [650,()=>{probe.mark("sameRow",library.current);w.queueView(true)}],
           [800,()=>{probe.mark("gridAgain",library.current);probe.mark("stillPlaying",player.phase)}]]
        if(mode==="grid"){
            function drag(kind,f){
                const p=q.mapToItem(null,(2.5-f*2)*q.stride,q.pitch*.44)
                probe.pointer(kind,p.x,p.y)
            }
            tasks.push([200,()=>drag(0,0)])
            for(let k=1;k<=24;k++){let f=k/24;tasks.push([18,()=>drag(1,f)])}
            tasks.push([50,()=>drag(2,1)],[500,()=>{probe.mark("pointerDest",library.current);q.locate()}],
               [240,()=>probe.press(Qt.Key_Right,Qt.AltModifier)],
               [360,()=>{probe.mark("keyRight",library.current);probe.press(Qt.Key_Down,Qt.AltModifier)}],
               [400,()=>probe.mark("keyDown",library.current)])
        }
        tasks.push([450,finish])
        nextAction(tasks)
    }
    function showcase(){
        w.browser.activate(0)
        let tasks=[[2000,()=>w.open("queue")],[1200,()=>w.queueView(true)],
            [2300,()=>w.queuePanel.demoMove(0,5)],[1400,()=>w.queuePanel.demoMove(5,2)],
            [1300,()=>w.closePane()],[1200,()=>w.awake()]]
        sweep(tasks,.64,74)
        tasks.push([1900,()=>w.open("queue")],[1600,()=>library.step(1)],[1600,()=>w.closePane()],[1600,finish])
        nextAction(tasks)
    }
    function stress(){
        if(Date.now()-startTime>probe.seconds*1000){finish();return}
        const s=step++%12
        if(s===0){w.open("browser");probe.sample(true)}
        if(s===1)scroll(1200)
        if(s===2)library.query="000"
        if(s===3){library.query="";library.sortFiles(step%5%4,step%8===3);w.browser.grid=!w.browser.grid}
        if(s===4)w.closePane()
        if(s===5)w.open("queue")
        if(s===6)w.queuePanel.demoMove(0,3)
        if(s===7){library.move(3,0);w.closePane()}
        if(s===8){probe.sample(false);library.step(1)}
        if(s===9)library.step(1)
        if(s===10)library.step(-1)
        if(s===11){player.seek(3+(step%19));probe.mark("cycle",step/12)}
        delay(s===1?1300:s===6?1020:680,stress)
    }
    function scroll(ms){
        let v=w.browser.view
        glide.target=v;glide.from=v.originY
        glide.to=Math.min(v.contentHeight-v.height, v.originY+ms*3)
        glide.duration=ms;glide.start()
    }
    NumberAnimation {id:glide;property:"contentY"
        onStarted:library.moving(true)
        onStopped:{library.moving(false);w.browser.previews()}}
    function demo(){
        let tasks=[[300,()=>scroll(3100)],[3600,()=>{w.browser.grid=true}],[800,()=>scroll(2400)],
            [3000,()=>w.browser.view.positionViewAtBeginning()],[1300,()=>w.browser.activate(0)],
            [2900,()=>{w.awake();library.step(1)}],[2200,()=>{w.awake();library.step(1)}],[1900,()=>w.open("queue")],
            [510,()=>w.queueView(true)],[720,()=>w.queuePanel.demoMove(2,5)],[1400,()=>w.queuePanel.demoMove(1,3)],
            [1500,()=>w.closePane()],[1300,()=>{w.awake();library.step(-1)}],[1800,()=>w.open("speed")],
            [1250,()=>{player.speed=1.5;w.closePane()}]]
        sweep(tasks,.6,58)
        tasks.push([1750,()=>w.open("queue")],[1850,()=>w.closePane()],[4400,finish])
        nextAction(tasks)
    }
    function keys() {
        w.browser.view.currentIndex=0
        w.browser.view.forceActiveFocus()
        probe.press(Qt.Key_Return)
        let actionsList=[
            [1400,()=>{probe.mark("firstPhase",player.phase);probe.press(Qt.Key_PageDown)}],
            [850,()=>{probe.mark("afterNext",library.current);probe.press(Qt.Key_Right,Qt.ControlModifier)}],
            [870,()=>{probe.mark("afterCtrl",library.current);probe.press(Qt.Key_PageUp)}],
            [880,()=>{probe.mark("afterPrev",library.current);probe.press(Qt.Key_Q)}],
            [600,()=>{probe.mark("opened",w.panel==="queue"?1:0);probe.mark("drag",w.queuePanel.demoMove(1,4)?1:0)}],
            [1100,()=>{probe.mark("dropped",library.current);probe.press(Qt.Key_Up,Qt.AltModifier)}],
            [480,()=>{probe.mark("moved",library.current);probe.press(Qt.Key_Escape)}],
            [680,()=>{probe.press(Qt.Key_B);w.browser.grid=true}],
            [1100,()=>{let count=0;for(const child of w.browser.view.contentItem.children)if(child.thumb)count++;probe.mark("thumbs",count);probe.press(Qt.Key_Escape)}]]
        if(mode==="keys"){
            actionsList.unshift(
                [1200,()=>{probe.press(Qt.Key_D);probe.mark("keyD",library.current)
                    probe.press(Qt.Key_D,0,true);probe.mark("heldD",library.current)
                    probe.press(Qt.Key_A,Qt.AltModifier);probe.mark("altGuard",library.current)}],
                [950,()=>{probe.mark("playingD",player.phase);probe.press(Qt.Key_A);probe.mark("keyA",library.current)}])
            actionsList.splice(-1,0,[320,()=>{
                probe.press(Qt.Key_F,Qt.ControlModifier)
                const initial=library.current
                probe.press(Qt.Key_D)
                probe.mark("searchGuard",w.browser.searchInput.activeFocus&&initial===library.current?1:0)
                probe.press(Qt.Key_Escape)
            }])
            actionsList.push([720,()=>{probe.press(Qt.Key_Space)}],
                [380,()=>{probe.mark("paused",player.phase);probe.press(Qt.Key_Right)}],
                [550,()=>{probe.mark("seek",player.position);probe.press(Qt.Key_Left,Qt.ShiftModifier)}],
                [450,()=>{probe.mark("back",player.position);probe.press(Qt.Key_Space);probe.press(Qt.Key_F)}],
                [800,()=>{probe.mark("full",w.full?1:0);probe.press(Qt.Key_Escape)}],
                [850,()=>{probe.mark("normal",!w.full?1:0);probe.press(Qt.Key_F1)}],
                [620,()=>{probe.mark("help",w.panel==="keys"?1:0);probe.press(Qt.Key_Escape)}])
        }
        actionsList.push([650,finish]);nextAction(actionsList)
    }
    function matrix() {
        let todo=[]
        let prefixes=["CarmentaCaption gb18030","CarmentaCaption utf-16","CarmentaCaption UTF-8.ass","CarmentaCaption UTF-8.srt","CarmentaCaption UTF-8.ssa","CarmentaCaption UTF-8.vtt"]
        w.browser.activate(probe.item("CarmentaMatrix 01"))
        todo.push([1200,()=>{player.toggle();player.selectTrack(false,2);player.selectTrack(true,2);player.seek(1.4)}])
        todo.push([700,()=>{
            probe.mark("audio2",player.tracks.some(t=>!t.sub&&t.id===2&&t.selected)?1:0)
            probe.mark("sub2",player.tracks.some(t=>t.sub&&t.id===2&&t.selected)?1:0)
            w.open("tracks")
        }])
        for(let i=0;i<prefixes.length;i++){
            let p=prefixes[i]
            todo.push([550,()=>{probe.mark("subtitleFile",i);library.activate(probe.item(p))}])
            todo.push([440,()=>{probe.mark("subId",player.tracks.filter(t=>t.sub&&t.selected).map(t=>t.id)[0]||0)}])
        }
        todo.push([600,()=>w.closePane()])
        for(let i=2;i<=13;i++){
            let number=i
            todo.push([1350,()=>{probe.mark("sample",number);w.browser.activate(probe.item("CarmentaMatrix "+(number<10?"0":"")+number))}])
            todo.push([130,()=>w.awake()])
        }
        todo.push([2200,()=>{probe.mark("broken");w.browser.activate(probe.item("CarmentaBroken"))}])
        todo.push([1400,()=>{probe.mark("faultPhase",player.phase);library.step(1)}])
        todo.push([1200,finish])
        nextAction(todo)
    }
    function small() {
        w.width=640;w.height=400
        nextAction([[1400,()=>w.browser.activate(0)],[2000,()=>w.open("queue")],
                    [1800,()=>w.open("keys")],[1600,()=>w.open("settings")],[1300,()=>w.open("speed")],[1200,finish]])
    }
    function eof(){
        w.browser.activate(0)
        nextAction([[1300,()=>{player.seek(29.7)}],[1300,()=>{probe.mark("advance",library.current);library.remove(library.current)}],
          [500,()=>{probe.mark("removed",player.phase);library.clear()}],[500,()=>{probe.mark("clear",player.phase);player.seek(29.6)}],
          [1200,()=>{probe.mark("end",player.phase);player.retry()}],[900,()=>{probe.mark("replay",player.phase);player.stop();probe.mark("unselected",library.current)}],[300,finish]])
    }
    function profile(){
        w.browser.activate(0)
        nextAction([[1600,()=>{probe.sample(true);probe.mark("uiStart");w.open("browser")}],[490,()=>{probe.mark("scrollStart");scroll(3500)}],
          [3500,()=>{probe.mark("closeBrowser");w.closePane()}],[440,()=>{probe.mark("openQueue");w.open("queue")}],[450,()=>w.queuePanel.demoMove(0,4)],
          [780,()=>w.queuePanel.demoMove(4,2)],[720,()=>w.closePane()],[480,()=>{probe.sample(false);probe.mark("landed",library.current)}],[200,finish]])
    }
    function burst(){
        w.browser.activate(0)
        let todo=[[1300,()=>{probe.mark("burst-start")}]]
        for(let i=0;i<20;i++){
            let delta=i<11?1:-1
            todo.push([30,()=>library.step(delta)])
        }
        todo.push([1,()=>probe.mark("burst-end",library.current)])
        todo.push([1400,()=>{probe.mark("final",library.current);probe.mark("phase",player.phase);probe.mark("matches",player.name.includes("00003")?1:0)}])
        todo.push([400,finish]);nextAction(todo)
    }
}
