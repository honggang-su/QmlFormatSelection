Item {
    property int a: b === 0 ? 0 : 180;
    property int c: b ? 1 : 2  // trailing comment
    text: flag ? "a" : "b" // comment on ternary
    width: flag ? getWidth() : 100
}
