import QtQuick
import Carmenta 1.0
Row {
    id:sort
    property int key:0
    property bool desc:false
    property bool queue:false
    readonly property var names:["名称","修改时间","大小","时长"]
    function apply(){if(queue)library.sortQueue(key,desc);else library.sortFiles(key,desc)}
    spacing:2
    JBtn {icon:"sort";size:17;label:sort.names[sort.key];tip:"切换排序字段 · 名称 / 修改时间 / 大小 / 时长"
        onClicked:{sort.key=(sort.key+1)%4;sort.apply()}}
    JBtn {icon:"reverse";size:16;tip:sort.desc?"当前降序，点击升序":"当前升序，点击降序";rotation:sort.desc?0:180
        onClicked:{sort.desc=!sort.desc;sort.apply()}}
}
