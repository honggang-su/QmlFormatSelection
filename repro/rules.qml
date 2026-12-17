import QtQuick 2.15

Item {
    id: root

    property int a: 0;
    property string b: "x";
    signal done();

    width: 100
    height: 100

    function calc(v) {
        return v * 2
    }

    function other() {
        var x = 1;
        var y = 2;
        return x + y
    }

    Text {
        id: label
        text: qsTr("hi")
    }

    MouseArea {
        anchors.fill: parent
        onClicked: forceActiveFocus()
    }

    Timer {
        onTriggered: {
            doSomething()
        }
    }

    Timer {
        onTriggered: {
            var n = 0;
            if (n > 0) {
                doSomething()
            }
        }
    }
}
