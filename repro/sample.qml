import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Controls 2.15

import "qml/qml/cuspluguis/cuskeyboard"
import "qml/qml"


import com.sunking 1.0

ApplicationWindow {
    id: windowId

    property int screenStyle: serviceManage.screenFlip // 屏幕翻转, 0:正常 1:翻转
    property string keyboardPos: "center"  // 全局变量用于控制数字键盘显示的位置

    minimumWidth: 1280
    maximumWidth: 1280
    minimumHeight: 800
    maximumHeight: 800

    visible: true
    title: qsTr("fdmaster")
    color: "transparent"
    flags: Qt.Window | Qt.VSyncEnabled

    MouseArea {  // 点击空白区域隐藏键盘
        anchors.fill: parent
        onClicked: forceActiveFocus()
    }
}
