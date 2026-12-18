# QmlFormatSelection

一个 Qt Creator 插件，对 QML 编辑器中的选区（或光标所在区域）进行格式化。它是自研的 token 流格式化引擎，不依赖 Qt Creator 私有格式化模块。

## 格式化规则

### 选区语义

- 无选区（光标停留）时只对当前行做行内清理，不重排属性。
- 有选区但不含声明行时不重排。
- 选区包含 `property` / `signal` / `readonly` / `id` 等声明行时才在选区内重排。
- 格式化后选中所有受影响的编辑区域，撤销后光标回到原位置。

### 属性声明顺序

块内属性按以下类别稳定排序（同类保持原顺序，多行块作为整体不参与移动）：

1. `id`
2. `property` / `readonly property`
3. `signal`
4. 普通属性绑定（Qt 内建属性等）
5. 子组件（大写标识符开头的 Item）
6. `Component.onCompleted`
7. `onXxx` 信号处理器
8. `function`

### import 分块

文件开头的连续 import 按三类分块，块间空一行、正文前空两行：

1. Qt 库模块
2. C++ 自定义模块（非 Qt 前缀的标识符）
3. 项目 QML 文件夹（字符串路径）

### 空格

- 行末 `//` 注释：注释前 2 空格，`//` 后 1 空格接正文。
- 赋值与算术等二元运算符两侧各 1 空格；一元 `+` / `-` 与操作数之间不留空格。
- 属性冒号贴键、冒号后 1 空格。
- 括号 `( ) [ ]` 内侧贴附不留空格；逗号、分号贴前一个 token。
- 分号贴前，后置 `++` / `--` 贴前；`case` 标签冒号贴前。
- 花括号内侧：`{` 后、`}` 前若紧邻代码，各留 1 空格；空对象写作 `{}`。

### 换行

- 每行最大宽度 130 列，超长时在逗号、运算符、点号等合适断点换行，续行对齐到断行头。
- 三目表达式：内部不含子三目时按 130 列最大宽度判定是否换行；`:` 后含子三目时子三目无条件换行，换行的 `:` 作行首并与上一级 `?` 对齐。
- 多行函数调用中以 `function` 开头的 lambda 参数保持独立成行，与调用首参对齐，函数体相对 +1 缩进，结束 `}` 与调用闭合 `)` 合并为 `})`，不被并入调用首行。
- 跨行数组字面量合并为一行；跨行的对象字面量数组保持多行（每个对象一行），选中行参考上下连续对象行的列宽对齐（字段名序列前缀兼容即可，如多出尾部字段），仅改写选区内的行，无法对齐的部分回退单行规则。
- 模板字符串、行尾注释、内联对象不拆分。

### 空行

- `id` 行与下方代码之间固定 1 空行（下方是独占 `}` 时不加）。
- Item、函数、信号处理器之间固定 1 空行。
- 行首注释与上方代码间隔 1 空行（块首除外）。
- 连续同构的单行 Item 组内部不插入空行。

### 注释

- 三种格式：`// 正文`、`//// 正文`（多行代码注释）、`/** 块注释 */`。
- 符号与正文固定 1 空格；注释中的中文标点统一替换为英文标点。
- 正文 ≤ 2 行用 `//` 行注释，≥ 3 行用 `/** */` 块注释并移到代码行上方。

### 连续同构单行 Item

- 连续的同类型、同属性名序列的单行 Item（如成组的 `TableViewColumn`、`ListElement`）保持单行，属性值按列补空格对齐。
- `{}` 内最后一个属性不加分号，列宽仍按含分号计算以保持对齐。
- 选中单行 Item 时只改写选区内的 Item，不向上/下扩展选区；对齐列宽参考上下相邻的同构 Item 计算，上下均无同构 Item 时该孤立 Item 按普通块展开为多行。

### 控制语句

- `if` / `for` / `while` 等单行无花括号的语句自动补 `{}` 并换行。
- 只有单行简单语句且无注释的 signal handler 折叠为 `onXxx: stmt`，否则保留花括号。

## How to Build

Create a build directory and run

    cmake -DCMAKE_PREFIX_PATH=<path_to_qtcreator> -DCMAKE_BUILD_TYPE=RelWithDebInfo <path_to_plugin_source>
    cmake --build .

where `<path_to_qtcreator>` is the relative or absolute path to a Qt Creator build directory, or to a
combined binary and development package (Windows / Linux), or to the `Qt Creator.app/Contents/Resources/`
directory of a combined binary and development package (macOS), and `<path_to_plugin_source>` is the
relative or absolute path to this plugin directory.

## How to Run

From the command line run

    cmake --build . --target RunQtCreator

`RunQtCreator` is a custom CMake target that will use the <path to qtcreator> referenced above to
start the Qt Creator executable with the following parameters

    -pluginpath <path_to_plugin>

where `<path_to_plugin>` is the path to the resulting plugin library in the build directory
(`<plugin_build>/lib/qtcreator/plugins` on Windows and Linux,
`<plugin_build>/Qt Creator.app/Contents/PlugIns` on macOS).

You might want to add `-temporarycleansettings` (or `-tcs`) to ensure that the opened Qt Creator
instance cannot mess with your user-global Qt Creator settings.
