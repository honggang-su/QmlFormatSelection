Item {
    property bool screenFlip: false
    property int shortOne: flag ? "123456789012345678"
                                : "b"
    property int twenty: flag ? "1234567890123456789"
                              : "b"
    property int nineteen: flag ? "123456789012345678"
                                : "b"

    width: flag ? ((a + b) * 2) : c

    onScreenFlipChanged: text = flag ? "a" : "b"

    Text {
        text: flag ? a === 0 ? "x" : "y" : "z"
    }
}
