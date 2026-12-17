Item {
    nested: a ? b + 1 ? x : y + 2 : z * 3
    nested2: a ? "x" : b ? c + 1 : d - 1
    concat: flag ? "a" + name + "b" : "c"
    funcArg: flag ? Math.max(a + 1, b * 2) : 0
}
