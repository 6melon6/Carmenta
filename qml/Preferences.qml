import QtQuick
import Carmenta 1.0
Item {
    id:prefs
    property string page:"settings"
    signal dismiss()
    signal pickSub()
    signal navigate(string page)
    readonly property var titles:({"speed":"播放速度","tracks":"音轨和字幕","keys":"快捷键","settings":"设置"})
    Text {x:22;y:18;font.pixelSize:19;font.weight:Font.DemiBold;color:"#f3f6fa";text:prefs.titles[prefs.page]||""}
    JBtn {x:parent.width-52;y:11;icon:"close";tip:"关闭  Esc";onClicked:prefs.dismiss()}
    Flickable {
        id:scroller;x:18;y:61;width:parent.width-36;height:parent.height-76;clip:true
        contentHeight:body.height+18;boundsBehavior:Flickable.StopAtBounds
        Column {
            id:body;width:parent.width;spacing:10
            component Title: Text {font.pixelSize:13;color:"#a3abb5";height:30;verticalAlignment:Text.AlignVCenter}
            component Choice: JBtn {width:body.width;height:43;paint:true}
            component Toggle: Rectangle {
                property bool on:false
                property string text:""
                signal toggle()
                width:body.width;height:52;radius:12;color:"#24272d";activeFocusOnTab:true
                border.color:activeFocus?"#8de6c1":"transparent";Keys.onReturnPressed:toggle()
                Accessible.name:text;Accessible.role:Accessible.CheckBox;Accessible.checked:on
                Text {x:16;text:parent.text;anchors.verticalCenter:parent.verticalCenter;color:"#f1f4f7";font.pixelSize:14}
                Rectangle {anchors.verticalCenter:parent.verticalCenter;x:parent.width-60;width:42;height:24;radius:12;color:parent.on?"#8de6c1":"#4c525a"
                    Spring {id:knob;target:parent.parent.on?1:0;reduced:player.systemReduced||player.reduced}
                    Rectangle {x:4;y:4;width:16;height:16;radius:8;color:parent.parent.on?"#152b23":"#edf0f3"
                        transform:Translate { x:18*knob.value }}}
                MouseArea {anchors.fill:parent;cursorShape:Qt.PointingHandCursor;onClicked:parent.toggle()}
            }
            Column {
                visible:prefs.page==="settings";spacing:9
                Title {text:"播放"}
                Choice {icon:"clarity";label:"画质增强与 AI 超分";onClicked:prefs.navigate("quality")}
                Toggle {text:"等比铺满（裁切边缘）";on:player.fill;onToggle:player.fill=!player.fill}
                Toggle {text:"优先使用硬件解码";on:player.hardware;onToggle:player.hardware=!player.hardware}
                Title {text:player.hasMedia?"当前解码   "+(player.decoder&&player.decoder!=="no"?player.decoder:"软件解码"):"解码偏好在打开视频时生效"}
                Title {text:"外观与操作"}
                Toggle {text:player.systemReduced?"减少动态效果（跟随系统）":"减少动态效果";on:player.reduced||player.systemReduced
                    onToggle:if(!player.systemReduced)player.reduced=!player.reduced}
                Choice {icon:"keys";label:"查看快捷键";onClicked:prefs.navigate("keys")}
                Choice {icon:"stop";label:"停止播放";enabled:player.hasMedia;onClicked:{player.stop();prefs.dismiss()}}
                Title {text:"Carmenta   1.4.0    ·    不保存历史、队列和进度"}
            }
            Column {
                visible:prefs.page==="speed";spacing:10
                Title {text:"倍速播放，保持音调"}
                Grid {
                    columns:3;spacing:8
                    Repeater {model:[.25,.5,.75,1,1.25,1.5,1.75,2,2.5,3,3.5,4]
                        JBtn {required property real modelData;width:116;height:44;paint:true;selected:player.speed===modelData
                            label:modelData+"×";onClicked:{player.speed=modelData;prefs.dismiss()}}}
                }
            }
            Column {
                visible:prefs.page==="tracks";spacing:8
                Title {text:"音轨"}
                Repeater {model:player.tracks.filter(t=>!t.sub)
                    Choice {required property var modelData;selected:modelData.selected;label:modelData.label.slice(0,32);clip:true;onClicked:player.selectTrack(false,modelData.id)}}
                Title {text:"字幕"}
                Choice {label:"关闭字幕";selected:!player.tracks.some(t=>t.sub&&t.selected);onClicked:player.selectTrack(true,0)}
                Repeater {model:player.tracks.filter(t=>t.sub)
                    Choice {required property var modelData;selected:modelData.selected;label:modelData.label.slice(0,32);clip:true;onClicked:player.selectTrack(true,modelData.id)}}
                Choice {icon:"plus";label:"载入外挂字幕";enabled:player.visibleFrame;onClicked:prefs.pickSub()}
            }
            Column {
                visible:prefs.page==="keys";spacing:2
                Repeater {model:[["播放 / 暂停","Space"],["后退 / 前进 5 秒","←   →"],["后退 / 前进 1 秒","Shift + ← / →"],
                    ["提高音量 5%","W / ↑"],["降低音量 5%","S / ↓"],["静音","M"],
                    ["上一项","A / PageUp / Ctrl + ←"],["下一项","D / PageDown / Ctrl + →"],
                    ["切换全屏","双击 / F / F11 / Alt + Enter"],["返回 / 退出全屏","Esc"],
                    ["完整画面 / 等比铺满","Z"],
                    ["重命名当前视频","F2 / 双击左上角文件名"],["切换画质增强","E"],["AI 超分辨率","I"],["模型聚焦时 · 实拍 / 动画","← / →"],
                    ["原画与增强对比","C"],["浏览文件夹","B / O"],["播放队列","Q"],["快捷键","F1"],
                    ["浏览 · 路径 / 搜索","Ctrl + L / Ctrl + F"],["浏览 · 返回 / 上级","Alt + ← / Backspace"],["刷新 / 仅加入","F5 / Insert"],
                    ["队列 · 选择 / 播放","↑ ↓ / Enter"],["队列 · 上下移动","Alt + ↑ / ↓"],["方格 · 左右移动","Alt + ← / →"],["队列 · 移至首尾","Ctrl + Home / End"],
                    ["队列 · 设为下一项 / 移除","N / Delete"]]
                    Item {required property var modelData;width:body.width;height:39
                        Text {x:3;anchors.verticalCenter:parent.verticalCenter;text:modelData[0];color:"#edf0f3";font.pixelSize:13}
                        Text {anchors.right:parent.right;anchors.rightMargin:5;anchors.verticalCenter:parent.verticalCenter;color:"#8de6c1";text:modelData[1];font.pixelSize:13}
                    }}
            }
        }
    }
    Rectangle {
        visible:scroller.contentHeight>scroller.height
        width:4;radius:2;color:"#596169";x:prefs.width-10
        height:scroller.visibleArea.heightRatio*scroller.height
        y:scroller.y+scroller.visibleArea.yPosition*scroller.height
    }
    onPageChanged:scroller.contentY=0
}
