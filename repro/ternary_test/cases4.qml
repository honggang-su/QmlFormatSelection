function test(a, b) {
    return a ? b : 0
}

function test2(a) {
    var x = a > 0 ? a + 1 : a - 1
    return x
}

function test3(v) {
    if (v ? true : false) {
        return 1
    }
    return 0
}
