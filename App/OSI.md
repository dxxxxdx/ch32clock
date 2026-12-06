# GameOS OSI 应用开发手册

GameOS 同一时刻运行一个 App。应用通过全局只读服务表 `OSI` 操作屏幕、蜂鸣器、存档和应用切换，通过描述符注册生命周期与 EC11 回调。应用代码和素材常驻 Flash，运行状态复用一块 3KiB RAM。

普通应用包含 `App/app.h` 即可取得应用描述类型和 OSI 声明，也可以显式包含 `App/OSInterface.h`。应用不需要引用 `g_APPManager`、设备实例或 BSP。

| 入口 | 用途 |
| --- | --- |
| [app.h](app.h) | `AppDescriptor`、`AppImage`、生命周期、七个输入回调、`App_GetMemory` |
| [OSInterface.h](OSInterface.h) | `AppServices`、全局 `OSI`、`OS_RESULT`、公共常量 |
| [Logo.h](Logo.h) | 32×32 单色应用图标 |
| [Config/UserData.h](Config/UserData.h) | 应用独占的 16B `AppData` |
| [Config/SystemSettings.h](Config/SystemSettings.h) | 系统默认音量、对比度及 Root 存档格式 |

## 应用运行约定

应用与系统使用同一个地址空间，通过普通函数调用访问 OSI。应用 `.a` 与系统一起静态链接；描述符引用负责将应用代码带入固件。这里没有独立进程地址空间，也没有运行期加载外部 `.a` 的机制。

所有 App 回调及 OSI 调用都在管理器主循环中串行执行。应用负责业务和绘图；APPManager 负责输入识别、OLED 传输、蜂鸣器到时停止及应用切换。应用不要自行调用设备的 `Service`，也不要在中断内调用 OSI。

### 返回结果

| 结果 | 含义 |
| --- | --- |
| `OS_ACCEPT` | 本次操作成功或请求被接纳。同步存档表示已完成保存；`flush` 和 `requestSwitch` 表示请求已提交。 |
| `OS_REJECT` | 本次请求未执行，例如参数越界、没有存档或切换条件不允许。具体含义见对应接口。 |
| `OS_ERROR` | 操作执行失败，例如 Flash 读取、擦写或验证失败。 |

返回 `OS_ACCEPT` 的异步接口不保证动作已经完成。应用应当及时归还时间片，由管理器继续推进。

### 生命周期和调度

```c
typedef struct {
    OS_RESULT (*init)(void);
    void (*service)(uint32_t elapsedTicks);
    OS_RESULT (*exit)(void);
} AppOps;
```

| 回调 | 调用时机和约定 |
| --- | --- |
| `init` | 每次进入应用调用。此前共享 RAM 已装载、`tp` 已绑定、当前存档槽位已确定。必须提供；返回 `OS_ACCEPT` 才开始正常调度。 |
| `service` | 每轮主循环调用。`elapsedTicks` 是距上次分发经过的 5ms 节拍数，允许为零，也可能大于一。必须提供。 |
| `exit` | 正常切出前调用，可为空。返回 `OS_ACCEPT` 才允许覆盖共享 RAM；其他结果取消这次切换，继续运行原应用。 |

一轮调度先推进系统设备，再在有新节拍时分发输入，随后调用 App 的 `service`。输入分发顺序为正转、反转、按键识别；正反转回调接收各自累计量，不代表原始边沿的交错顺序。应用提出的切换请求在本轮输入和 `service` 全部返回后处理。

`init` 失败时管理器进入空闲，不恢复已被覆盖的旧 App RAM。正常切换中新应用的 `init` 失败，也不恢复旧应用。

### 时间片和超时

`init`、`exit` 各有独立的 **5ms** 预算；一整轮输入回调与 `service` **共用一次 5ms 预算**。主循环持续调用 `service`，并不意味着每次调用都经过了 5ms。

超时后，系统丢弃 App 调用现场，跳过它的 `exit`，尝试重新启动 0 号 Root。Root 恢复启动仍失败时保持空闲，避免递归恢复。超时检查来自 5ms 中断及调用边界复查，接管可能等待下一个检查周期。

只有 `OSI.loadAppData`、`OSI.saveAppData_Block` 执行期间暂停 App 预算；其余 OSI 操作及应用自己的打包、校验、绘图时间均计入预算。存档函数返回后继续使用本轮剩余预算。

应用必须保持中断使能，保留 `tp`、`gp` 和系统使用的 `mscratch`。不要使用忙等延时、无限循环或等待硬件完成的循环。动画按经过节拍推进；需要补算时给补算次数设上限；有耗时计算时分多轮完成。

## 运行内存和只读素材

当前 RAM 布局由 [链接脚本](../Ld/Link.ld) 固定：

| 区域 | 地址范围 | 容量 |
| --- | --- | --- |
| 系统常驻数据 | `0x20000000～0x200013FF` | 5KiB |
| 当前应用共享 RAM | `0x20001400～0x20001FFF` | 3KiB |
| 系统与应用共用栈 | `0x20002000～0x200027FF` | 2KiB，向低地址增长 |

### 使用 App_GetMemory

把应用的长期可变状态聚合成结构体，在回调中通过 `App_GetMemory()` 访问：

```c
typedef struct {
    uint32_t score; // 本局分数，由业务回调更新。
    uint32_t lastTick5ms; // 上一次处理时的系统节拍。
} MyState;

_Static_assert(sizeof(MyState) % 4U == 0U, "App RAM must be word aligned");
static const AppImage Image = {.ramSize = sizeof(MyState)};

/* 在当前 App 回调内取得状态。 */
MyState *self = App_GetMemory();
```

`App_GetMemory` 是 [app.h](app.h) 中的 `static inline` 函数，读取管理器绑定的 `tp`。状态指针只在本应用本次运行期间有效；切出后同一地址会被其他应用复用。重新进入应用会重新装载和初始化。

不要用可变的文件级全局变量、函数内 `static` 变量保存 App 状态。普通 `.a` 中的这些变量会进入系统常驻 `.data/.bss`，不会自动改成 `tp` 寻址，也不会由应用装载器回收或重置。临时标量和小数组可以放栈上，完整显存及大型工作区应当避免放入仅有 2KiB 的共用栈。

### AppImage 装载描述

| 成员 | 约定 |
| --- | --- |
| `dataLoad` | 引用 Flash 初值镜像；`dataSize` 非零时必须有效且四字节对齐，不能与共享 RAM 重叠。 |
| `dataSize` | 进入应用时复制到共享区起点的字节数，必须是四的倍数。 |
| `ramSize` | 本应用全部长期运行状态的字节数，必须是四的倍数，且不超过 3072。 |

必须满足 `dataSize <= ramSize`。装载器先复制 `dataSize`，再将剩余部分清零。常用写法只设置 `.ramSize = sizeof(MyState)`，其余成员为零，在 `init` 内设置非零默认值。

应用描述符、`AppImage`、名称、图标和字模必须是常驻 Flash 的只读对象。当前链接脚本会将 `.srodata` 放进常驻 RAM；需要保证小常量位于 Flash 时，显式指定只读段：

```c
static const uint32_t DefaultValue
    __attribute__((section(".rodata.MyAppDefaults"))) = 25U;
```

## EC11 输入回调

输入由 AppDescriptor 的 `.input` 注册。未用回调可以省略，管理器会跳过空指针。

| 回调签名 | 判定方式 |
| --- | --- |
| `void onForward(uint16_t steps)` | 接收本轮累计正转量，`steps > 0`。 |
| `void onReverse(uint16_t steps)` | 接收本轮累计反转量，`steps > 0`。应用自行决定正反转对应的业务方向。 |
| `void onPressed(void)` | 按下电平持续稳定 20ms 后调用一次。 |
| `void onReleased(void)` | 释放电平持续稳定 20ms 后调用一次，长按后的释放也会上报。 |
| `void onClick(void)` | 短按释放后等待 300ms；窗口内没有第二次确认按下时调用。 |
| `void onDoubleClick(void)` | 第一次释放后 300ms 内再次确认按下，在第二次短按释放时调用，取消单击。 |
| `void onLongPress(void)` | 从消抖确认按下起持续 700ms 后调用一次，取消待确认单击，本次释放不再产生单击。 |

边沿和手势分别上报：一次单击依次产生 `onPressed`、`onReleased`，等待后才产生 `onClick`。双击的两次按下/释放都会产生边沿回调；第二次按住达到长按阈值时产生长按，不产生双击。

需要快速响应的动作，例如恐龙跳跃，使用 `onPressed`。把 `onDoubleClick` 置空不会消除单击的 300ms 等待。不要把同一个动作同时绑在 `onPressed` 和 `onClick`，除非业务本来就需要执行两次。

切换应用会丢弃旧旋转量和手势。切换时已经按住的按钮必须释放后才重新接纳。长按返回 Root 是应用约定，必须由应用注册回调并调用 `OSI.requestSwitch(0U)`；管理器不会替未注册的应用执行长按退出。

## 屏幕接口

屏幕为 **128×64 单色**，显存共有 8 页，每页 128B，合计 1024B。坐标从左上角开始，页号为 `0～7`。

### 接口参数

| 签名 | 行为和调用要求 |
| --- | --- |
| `uint8_t *OSI.getFrameBuffer(void)` | 借用当前后台像素区。指针仅在本次回调内使用，`flush` 后必须停止访问。 |
| `OS_RESULT OSI.clearBuffer(void)` | 清空后台显存，不等待屏幕传输。 |
| `OS_RESULT OSI.setString(uint8_t page, const char *text, uint8_t length)` | 从该页第 0 列复制文本。当前使用 6×8 单字节字库，一页最多 21 个字符；遇到字符串结束符提前停止。 |
| `OS_RESULT OSI.setPages(uint8_t firstPage, const uint8_t *data, uint8_t pageCount)` | 同步复制连续整页。要求 `firstPage < 8`、`pageCount <= 8 - firstPage`，源数据至少为 `128 * pageCount` 字节。 |
| `OS_RESULT OSI.flush(void)` | 提交后台画面；`OS_ACCEPT` 表示已提交，实际缓冲交换和 DMA 由管理器推进。 |
| `OS_RESULT OSI.setContrast(int16_t value)` | `0～255` 为显式对比度，`OS_USE_DEFAULT` 即 `-1` 使用系统默认值；其他值返回 `OS_REJECT`。 |

绘图接口依赖调用方保证有效指针、页范围和源长度，不能依靠底层替错误调用裁剪。`setString` 的 `length` 表示允许读取的最大字符数，源数据必须足够长或在可读范围内包含结束符。当前字库不直接支持 UTF-8 中文，不支持的字节会被替换为问号。

`setString` 只覆盖实际绘制的字符宽度，文本变短时不会清除旧尾部。可以先清空再绘制整帧，或用足够空格覆盖旧内容。

`setContrast` 更新下一次发送使用的参数。需要立即预览时再提交一帧；显式值不会修改系统默认设置。

### 显存像素布局

每字节表示同一列连续八个像素，最低位在最上面：

```text
offset = (y / 8) * OS_DISPLAY_WIDTH + x
mask   = 1U << (y % 8)
```

点亮 `(64, 32)` 并提交的完整调用过程：

```c
static OS_RESULT drawDot(void)
{
    OS_RESULT result = OSI.clearBuffer();
    if (result != OS_ACCEPT) return result;
    uint8_t *pixels = OSI.getFrameBuffer();
    pixels[(32U / 8U) * OS_DISPLAY_WIDTH + 64U] |= (uint8_t)(1U << (32U % 8U));
    return OSI.flush(); // 此后不再访问 pixels。
}
```

只操作后台显存。不要缓存指针到下一次回调，不要访问 DMA 正在发送的前台画面。`setString`、`setPages` 的源数据在函数返回后即可归还；DMA 使用的是系统常驻缓冲。

`flush` 是提交标志，连续提交可能合并成较新的画面，不构成逐帧传输队列。动画控制自己的帧率，避免在 `elapsedTicks == 0` 的每轮主循环都重绘。

## 蜂鸣器和系统默认参数

| 签名 | 行为 |
| --- | --- |
| `OS_RESULT OSI.buzzerPlay(BuzzerTone tone, int16_t volume, uint32_t durationTicks)` | 立即设置音调和音量并启动限时播放；返回后继续运行，到时由管理器停止。 |
| `OS_RESULT OSI.buzzerStop(void)` | 立即停止当前声音。 |
| `OS_RESULT OSI.getSystemSettings(SystemSettings *settings)` | 将管理器当前默认音量、对比度复制到有效对象，仅访问常驻 RAM。 |

`BuzzerTone` 是 `uint16_t`，数值单位为 Hz。优先使用公共音符常量，例如 `BUZZER_TONE_A4` 为 440Hz。音量允许 `0～5` 或 `OS_USE_DEFAULT`；其他音量返回 `OS_REJECT`。`BUZZER_TONE_OFF`、零音量或零时长都表示停止声音。再次播放会替换当前声音，不会排队。

时长单位为 **5ms**，例如 20 个节拍为 100ms：

```c
(void)OSI.buzzerPlay(BUZZER_TONE_A4, OS_USE_DEFAULT, 20U);
```

音量和对比度参数类型都是 `int16_t`。使用 `OS_USE_DEFAULT`，不要先用 `uint8_t` 保存 `-1`，否则它会变成 255，失去默认值含义。

系统默认值由 APPManager 常驻持有，Root 的编辑页面只持有副本。出厂音量为 2，对比度为 `0xCF`；默认音量为零表示静音。`-1` 在每次接口调用时解析，不会持续跟随之后的设置变更。普通 App 的显式音量和对比度仅影响本次操作；进入其他 App 时管理器恢复默认对比度，切换时也会停止旧声音。

只有 Root 的 0 号槽位使用系统设置协议，普通 App 不应借用自己的存档接口修改全局设置。

## 时基接口

```c
uint32_t OSI.getSysTick5ms(void);
```

返回系统累计的 5ms 节拍。200 个节拍为一秒，12000 个节拍为一分钟。它会按 `uint32_t` 回绕，经过时间使用无符号差值：

```c
uint32_t now = OSI.getSysTick5ms();
uint32_t elapsed = now - self->lastTick5ms;
self->lastTick5ms = now;
```

常规更新可以直接累计 `service(elapsedTicks)`。如果开始、暂停、继续等动作发生在输入回调中，也可以让输入回调和 `service` 共用自己的时间戳，先结算旧状态再改变状态；不要再额外扣减一遍 `elapsedTicks`。[番茄钟](../games/pomodoro/Pomodoro.c) 使用了后一种方式。

## 每应用存档

| 签名 | 行为和结果 |
| --- | --- |
| `OS_RESULT OSI.loadAppData(AppData *appData)` | 同步读取当前 App 的 16B 副本。成功更新目标；无整块有效存档时返回 `OS_REJECT`，读取失败返回 `OS_ERROR`。非成功结果保留调用方原值。 |
| `OS_RESULT OSI.saveAppData_Block(const AppData *appData)` | 同步提交当前 App 的 16B；管理器合并其他槽位，整块保存并验证。成功返回 `OS_ACCEPT`。源对象仅在调用期间借用。 |

每个应用只能请求自己的槽位，接口不接收应用序号。槽位由 APPManager 根据当前描述符确定。`AppData` 的内容是 `uint8_t data[16]`，其格式由应用定义。

**整块 UserData 存在，不表示本应用槽位已经初始化。** 其他应用先保存后，本应用可能读到 `OS_ACCEPT` 和全零的 16B。应用仍须检查自己的格式标识、版本及业务参数范围，并为无效记录提供默认值。

### 16B 格式示例

下列函数可放入应用源码，加载失败时不覆盖调用方默认值：

```c
#include <string.h>

#define MY_RECORD_MAGIC UINT32_C(0x3141594D) // 小端存储为 MYA1。

typedef struct {
    uint32_t magic; // 本应用的存档格式标识。
    uint32_t value; // 本应用需要持久化的数值。
    uint8_t reserved[8]; // 保存时统一清零。
} MyRecord;

_Static_assert(sizeof(MyRecord) == sizeof(AppData), "Record must occupy 16 bytes");

static OS_RESULT loadValue(uint32_t *value)
{
    AppData data;
    OS_RESULT result = OSI.loadAppData(&data);
    if (result != OS_ACCEPT) return result;
    MyRecord record;
    memcpy(&record, data.data, sizeof(record));
    if (record.magic != MY_RECORD_MAGIC) return OS_REJECT;
    *value = record.value;
    return OS_ACCEPT;
}

static OS_RESULT saveValue(uint32_t value)
{
    MyRecord record = {.magic = MY_RECORD_MAGIC, .value = value};
    AppData data;
    memcpy(data.data, &record, sizeof(record));
    return OSI.saveAppData_Block(&data);
}
```

示例允许全部 `uint32_t` 数值；实际存储分钟数、数量或索引时，还必须在赋值前检查业务范围。结构体使用显式保留字节并校验 `sizeof`；不要把 `data` 直接强转成需要四字节对齐的结构体指针，使用 `memcpy` 复制这 16B。

### 保存时机和失败处理

保存是阻塞操作，可以超过 5ms；OSI 会暂停这段调用的 App 看门狗预算。函数返回前数据已借用完毕，之后应用仍须及时返回主循环，推进显示、输入和声音。

在完成设置编辑、游戏结束或正常退出等明确节点保存。旋转调数值只改 RAM，游戏局内只更新分数。管理器跳过与现有槽位相同的提交；应用仍应避免每轮 `service` 反复读写。

保存失败时保留 RAM 中的修改和待保存标志，向用户显示结果，在明确操作节点重试。需要确保正常切出前保存时，在 `exit` 中提交，失败返回非 `OS_ACCEPT` 即可保留当前应用；超时强退不会执行 `exit`，因此不能只依赖退出保存所有重要数据。

最高分保存可参考共用辅助 [GameScore.h](../games/common/GameScore.h)，预设格式可参考 [PomodoroData.h](../games/pomodoro/PomodoroData.h)。

当前底层使用 32 个 256B 页，共 8KiB，范围为 `0x08008000～0x08009FFF`。每页保存完整 160B UserData 快照及序号、版本和 CRC；轮换覆盖最旧记录，保留原最新有效页。每个 App 的 16B 是逻辑槽位，并非独占一个物理擦写页。

系统还会核对整页的六字节构建版本。版本不一致的页会在启动检查中清理；当前 Debug 默认使用全零版本，显式启用构建时间戳后，重新构建可能改变版本。应用自己的格式标识不能绕过系统的整页版本检查。

## 应用枚举和切换

| 签名 | 行为 |
| --- | --- |
| `uint8_t OSI.getAppCount(void)` | 返回注册应用总数，包含 Root。 |
| `const char *OSI.getAppName(uint8_t appIndex)` | 返回 Flash 中的只读名称；序号越界返回 `NULL`。 |
| `const Logo *OSI.getAppLogo(uint8_t appIndex)` | 返回 Flash 中的只读图标；序号越界返回 `NULL`。 |
| `OS_RESULT OSI.requestSwitch(uint8_t appIndex)` | 记录待切换序号，回调返回后由管理器处理。`0` 为 Root。 |

`requestSwitch` 不会在调用点跳走。请求后应当尽快返回，当前 App 的本轮 `service` 仍可能继续执行。`OS_ACCEPT` 只表示接纳请求，旧应用的 `exit` 仍可以拒绝，目标应用的 `init` 也可能失败。

序号越界、已有待处理请求、正处于初始化或退出阶段时，切换请求返回 `OS_REJECT`，不覆盖已有请求。正常运行且没有待处理请求时，请求当前应用返回 `OS_ACCEPT`，但不会重新初始化。切换被 `exit` 拒绝后需要再次提出请求，不会自动重试。

当前注册表如下：

| 序号及存档槽位 | 应用 |
| --- | --- |
| 0 | Root |
| 1 | Pomodoro 番茄钟 |
| 2 | Dino Run 恐龙跑酷 |
| 3 | Air Battle 打飞机 |
| 4 | SysTick demo |

系统设置是 Root 的内部页面，不单独占应用序号。注册表最多 10 个应用，包含 Root；增加应用应当向末尾追加，避免改变已有存档槽位的归属。格式标识可拒绝错误格式，但不会替换序号变化后的存档迁移。

## 应用图标

`Logo` 包含 `const uint8_t logo[128]`，固定为 32×32 单色，按四页排列，每页 32B，像素位序与屏幕相同。描述符成员名是大写开头的 **`.Logo`**：

```c
.Logo = &MyLogo,
```

图标必须为有效、常驻 Flash 的只读对象，不能放入共享 App RAM，也不能省略或使用只有一个柔性数组的空对象。可参考 [SysTickLogo.h](../games/systick/SysTickLogo.h)。

## 最小应用示例

下面的 Hello 应用按下 EC11 后增加计数，长按返回 Root。计数只保存在本次运行的共享 RAM 中；持久化按前述存档接口另行加入。

`games/hello/Hello.h`：

```c
#ifndef CH32CLOCK_HELLO_APP_H
#define CH32CLOCK_HELLO_APP_H

#include "App/app.h"

extern const AppDescriptor g_HelloApp;

#endif
```

`games/hello/Hello.c`：

```c
#include "Hello.h"

typedef struct {
    uint32_t presses; // 本次进入应用后的按下次数。
    uint8_t dirty; // 需要重绘的标志位，提交成功后清零。
} HelloState;

_Static_assert(sizeof(HelloState) % 4U == 0U, "App RAM must be word aligned");

/* 最小示例图标使用左右括号，未列出的像素为零。 */
static const Logo HelloLogo = {.logo = {
    [1] = 0xFCU, [2] = 0x04U, [29] = 0x04U, [30] = 0xFCU,
    [33] = 0xFFU, [62] = 0xFFU, [65] = 0xFFU, [94] = 0xFFU,
    [97] = 0x3FU, [98] = 0x20U, [125] = 0x20U, [126] = 0x3FU,
}};

/* 绘制完整后台画面，调用方负责保留失败后的重绘请求。 */
static OS_RESULT draw(HelloState *self)
{
    OS_RESULT result = OSI.clearBuffer();
    if (result != OS_ACCEPT) return result;
    result = OSI.setString(0U, "Hello OSI", 9U);
    if (result != OS_ACCEPT) return result;
    char line[] = "Count: 0000000000";
    uint32_t value = self->presses;
    for (uint8_t position = 17U; position > 7U; --position) {
        line[position - 1U] = (char)('0' + value % 10U);
        value /= 10U;
    }
    result = OSI.setString(2U, line, (uint8_t)(sizeof(line) - 1U));
    if (result != OS_ACCEPT) return result;
    result = OSI.setString(7U, "Press count/Hold Root", 21U);
    if (result != OS_ACCEPT) return result;
    result = OSI.flush();
    if (result == OS_ACCEPT) self->dirty = 0U;
    return result;
}

static OS_RESULT init(void)
{
    HelloState *self = App_GetMemory(); // presses 已由加载器清零。
    self->dirty = 1U;
    return draw(self);
}

static void onPressed(void)
{
    HelloState *self = App_GetMemory();
    ++self->presses;
    self->dirty = 1U;
}

static void onLongPress(void)
{
    (void)OSI.requestSwitch(0U);
}

static void service(uint32_t elapsedTicks)
{
    (void)elapsedTicks;
    HelloState *self = App_GetMemory();
    if (self->dirty != 0U) (void)draw(self);
}

static const AppImage Image = {.ramSize = sizeof(HelloState)};

const AppDescriptor g_HelloApp = {
    .name = "Hello",
    .Logo = &HelloLogo,
    .image = &Image,
    .ops = {.init = init, .service = service},
    .input = {.onPressed = onPressed, .onLongPress = onLongPress},
};
```

## 编译为应用库并注册

在新应用目录创建 `CMakeLists.txt`：

```cmake
add_library(game_hello STATIC
        Hello.c
        Hello.h
)
target_link_libraries(game_hello PRIVATE ch32_app_sdk)
```

然后完成以下三处接入：

1. 在 `games/CMakeLists.txt` 增加 `add_subdirectory(hello)`。
2. 在顶层固件的链接依赖中增加 `game_hello`，可在现有链接声明后增加 `target_link_libraries(${TARGET_NAME} PRIVATE game_hello)`。
3. 在 `App/APPManager.c` 包含 `games/hello/Hello.h`，并在 `AppTable` 末尾追加 `&g_HelloApp`。按当前注册表，新应用序号为 5。

Root 会自动枚举注册表并显示新名称、图标，无需修改 Root。目录顺序、CMake 目标顺序或源文件名都不决定应用序号，**只有 AppTable 的数组位置决定序号**。没有注册引用的描述符，不会自动成为应用。

`ch32_app_sdk` 提供项目根目录头文件路径、C11 及统一的 RISC-V 编译约定。独立构建 `.a` 时须使用相同工具链、公共头文件和 ABI；当前架构参数为 `-march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8`。使用 OSI 公共结构后，应当在结构变化时重新构建所有应用库；当前接口没有二进制版本协商。

## 开发时核对

- 描述符、图标、镜像描述、`init` 和 `service` 均有效，成员 `.Logo` 的大小写正确。
- 长期可变状态全部位于 `App_GetMemory` 对应的状态结构，`ramSize` 按四字节对齐并不超过 3KiB。
- `service` 能处理零节拍和积压节拍；一轮输入与业务及时返回，不在 App 内等待 DMA、声音或按键释放。
- 需要立即响应按下的动作绑定 `onPressed`；需要长按返回桌面时自行注册 `onLongPress`。
- 显存指针不跨回调或 `flush` 使用；页号、像素坐标及源数据长度由应用约束。
- 存档恰为 16B，使用应用独有格式标识，加载后校验范围，保存失败保留待保存状态。
- 新应用追加到注册表末尾，系统设置仍由 Root 和 APPManager 的既定协议管理。

现有完整应用可参考 [SysTick demo](../games/systick/SysTick.c)、[番茄钟](../games/pomodoro/Pomodoro.c)、[恐龙跑酷](../games/dino/Dino.c) 和 [打飞机](../games/flight/Flight.c)。
