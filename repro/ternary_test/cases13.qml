Item {
    // 三目带注释
    text: flag ? "a" : "b"  // 行末注释
    other: flag // 条件注释
        ? "a"
        : "b"
    width: flag
        ? getWidth() + 10
        : getWidth() - 10
}
