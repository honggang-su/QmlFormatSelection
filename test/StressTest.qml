import QtQuick 2.15
import QtQuick.Controls 2.15

import "qml/qml/plugin/keyboard"


Item {
    id: root

    property bool screenFlip: false
    property int count: 0
    readonly property string t2: qsTr("压力  测试")

    // 相等/不等判定: == -> ===, != -> !== (属性绑定路径)
    property bool looseEq: count == 0
    property bool looseNe: count != 0
    property bool strictEq: count === 0
    property bool strictNe: count !== 0

    width: 1280
    height: 800
    visible: true

    anchors {
        fill: parent
        margins: 8
    }

    Rectangle {
        id: box
        width: 100
        height: 100
        color: "red"
    }

    Text {
        text: screenFlip ? "翻转" : "正常"
        // 这是一行注释
        /* 这是
            块注释 */
    }

    Component.onCompleted: {
        console.log("start")
        init()
    }

    onScreenFlipChanged: {
        if (screenFlip)
            rotation = 180
        else
            rotation = 0
    }

    function init() {
        var a = 1; b = 2; c = a + b
        var hex = 0xFF; var bin = 0b1010; var oct = 0o77; var f = 1.5e-3; var big = 10;
        const ssdfsd = 1; let sfasd = 1;
        var arr = [1, 2, 3,
            4, 5]
        var obj = { x: 1, y: 2, z: 3 }
        var re = /ab+c/gi
        var tpl = `hello ${name} world`

        if (a > b) {
            console.log("gt")
        } else if (a == b) {
            console.log("eq")
        } else {
            console.log("lt")
        }

        for (var i = 0; i < 10; i++) {
            count += i
        }

        while (count > 100) {
            count--
        }

        switch (count) {
        case 0:
            console.log("zero"); break
        default:
            break
        }

        var fn = (x) => { return x * 2 }
    }

    // 相等/不等判定: == -> ===, != -> !==;
    // =, >=, <=, =>, ===, !== 保持不变 (语句 / 三目路径)
    function checkEquality() {
        var isEq = a == b
        var isNe = a != b
        var isStrictEq = a === b
        var isStrictNe = a !== b
        var isGe = a >= b
        var isLe = a <= b
        var assigned = a
        var arrow = (x) => x * 2
        var ternary = a == b ? 1 : 2

        if (a != b) {
            console.log("neq")
        } else if (a === b) {
            console.log("strict-eq")
        }

        var dec = --count
        var inc = ++count
        count--
        count++
    }

    // 列宽换行测试: 每行最大 130 列, 超宽在合适断点换行, 续行对齐到断行头.
    function checkColumnWidth() {
        var propertyLike = firstOperand + secondOperand * thirdOperand - fourthOperand / fifthOperand + sixthOperand * seventhOperand
        var longFunctionCall = console.log("This is a very long log message describing the current operation", firstArgument, secondArgument, thirdArgument, fourthArgument)
        var longArray = [11111111111, 22222222222, 33333333333, 44444444444, 55555555555, 66666666666, 77777777777, 88888888888, 99999999999]
        var longTernary = someVeryLongConditionName && anotherCondition ? veryLongTrueBranchExpressionValue : veryLongFalseBranchExpressionValue
        var longChain = someVeryLongObjectName.firstMethod().secondMethod().thirdMethod().fourthMethod().fifthMethod().sixthMethod()
        var longReturn = firstResultValue + secondResultValue + thirdResultValue + fourthResultValue + fifthResultValue + sixthResultValue + seventhResultValue
    }
}
