    flags: Qt.Window | Qt.VSyncEnabled

    MouseArea {  // 点击空白区域隐藏键盘
        anchors.fill: parent
        onClicked: forceActiveFocus()
    }
