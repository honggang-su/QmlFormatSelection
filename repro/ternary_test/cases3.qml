Item {
    // 条件行折到下一行写 ? 和 :
    text: screenFlip
        ? "翻转"
        : "正常"

    // 嵌套三目
    nested: a ? b ? "x" : "y" : "z"

    // 条件里带计算
    condCalc: a + b ? "yes" : "no"

    // 只有真分支带计算
    calcTrue: flag ? count * 2 : 0

    // 已带括号不重复包
    alreadyParen: flag ? (a + b) : c

    // 函数调用
    call: flag ? getValue() : 0

    // 取反
    neg: flag ? !other : false

    // 字符串拼接
    concat: flag ? "a" + name : "b"
}
