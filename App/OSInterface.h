//
// Created by dxxdx on 2026/12/5.
//

#ifndef CH32CLOCK_OSINTERFACE_H
#define CH32CLOCK_OSINTERFACE_H

#include <stdint.h>
#include "Config/UserData.h"
#include "Config/SystemSettings.h"
#include "Logo.h"
#include "Component/buzzer/BuzzerTone.h"

/* 接口用法、应用模板及接入步骤见同目录 OSI.md。 */

/*
 * App 直接引用的全局只读硬件 op 表，包装函数负责绑定板载实例及读取当前时基。
 * 本表和包装函数必须常驻；以下操作仅在主循环中的当前 App 回调内调用。
 * APPManager 负责 OLED、蜂鸣器的周期服务及全部 EC11 输入识别。
 * 仅 loadAppData/saveAppData_Block 执行期间暂停 App 超时计时，其余接口耗时计入预算。
 */
typedef enum OS_RESULT {
    OS_ACCEPT, // 请求已接受；异步操作的完成仍由系统周期服务推进。
    OS_REJECT, // 请求未执行，当前资源或运行条件不允许接纳。
    OS_ERROR // 请求执行失败。
}OS_RESULT;

enum { OS_USE_DEFAULT = -1 }; // 音量及对比度接口使用 APPManager 当前默认值。
enum { OS_DISPLAY_WIDTH = 128U, OS_DISPLAY_PAGES = 8U }; // 公共显存的页布局。

typedef struct AppServices {
    uint8_t *(*getFrameBuffer)(void); // 借用当前后台显存，按页排列，每字节表示同列连续 8 个像素。
    OS_RESULT (*clearBuffer)(void); // 清空后台显存，包装 oled_clearBuffer。
    OS_RESULT (*setString)(uint8_t page, const char *text, uint8_t length); // 从指定页首绘制文本，包装 oled_setString。
    OS_RESULT (*setPages)(uint8_t firstPage, const uint8_t *data, uint8_t pageCount); // 复制连续整页像素，包装 oled_setPages。
    OS_RESULT (*flush)(void); // 提交后台画面，包装 oled_Flush；OS_ACCEPT 仅表示已提交。
    OS_RESULT (*setContrast)(int16_t value); // 对比度为 0～255，-1 使用系统默认值；其他值拒绝。
    OS_RESULT (*buzzerPlay)(BuzzerTone tone, int16_t volume, uint32_t durationTicks); // 音量为 0～5，-1 使用系统默认值；时长单位为 5ms，OFF、零音量或零时长静音。
    OS_RESULT (*buzzerStop)(void); // 立即停止声音，包装 Buzzer_Stop。
    uint32_t (*getSysTick5ms)(void); // 读取系统 5 ms 节拍，经过时间必须使用 uint32_t 无符号差值计算。
    OS_RESULT (*loadAppData)(AppData *appData); // 由 APPManager 读取当前应用的 16B 槽位填入传来的参数中，失败保留调用方原值。
    OS_RESULT (*saveAppData_Block)(const AppData *appData); // 由 APPManager 仅替换当前应用的 16B 槽位，再整块提交 UserData。
    OS_RESULT (*requestSwitch)(uint8_t appIndex); // 按注册表序号提交切换请求，0 为桌面槽位；仅记录 pending，返回后继续当前回调。
    uint8_t (*getAppCount)(void); // 读取注册表应用总数，包含 0 号 Root。
    const char *(*getAppName)(uint8_t appIndex); // 引用 Flash 中常驻的应用名称，序号越界时返回空指针。
    OS_RESULT (*getSystemSettings)(SystemSettings *settings); // 向有效对象复制管理器当前默认值，仅访问常驻 RAM。
    const Logo *(*getAppLogo)(uint8_t appIndex); // 引用 Flash 中常驻的 32×32 应用图标，序号越界时返回空指针。
    uint32_t (*getRandom)(void); // 读取 HSE 起振计时生成的启动随机种子。

} AppServices;

/* 应用仅传入自己的 AppData，不提供应用序号；槽位由管理器根据当前应用决定。
 * loadAppData/saveAppData_Block 的包装函数必须分发给 APPManager 的对应槽位接口。 */

/* Root 的 0 号槽位使用 RootAppData 格式；保存成功后由管理器更新系统默认值。
 * setContrast/buzzerPlay 的显式参数仅作用于本次调用，不修改系统默认值。
 * 系统设置编辑期间可显式传值预览，取消时调用 setContrast(OS_USE_DEFAULT) 恢复。
 * 默认值在每次接口调用时解析；切换应用时，管理器也会先恢复默认对比度。 */

/* requestSwitch 在本轮输入及 service 回调全部归还后，由 APPManager 主循环处理。
 * OS_ACCEPT 仅表示请求已接纳，正常切换仍须旧应用 exit 同意；请求当前应用时直接接受但不重新初始化。
 * 序号越界、已有待处理请求或处于初始化/退出阶段时返回 OS_REJECT，不覆盖已有请求。
 * appIndex 为注册表数组序号，桌面进入其他应用或应用返回桌面均通过同一接口提交。 */

/* 显存仅在本次 App 回调内借用，flush 或回调返回后必须停止访问原指针。
 * 显存共 OS_DISPLAY_PAGES 页，每页 OS_DISPLAY_WIDTH 字节，低位表示同列靠上的像素。
 * 绘图只操作后台显存；页范围和源数据长度必须遵守 OLED 组件约定。
 * 包装函数仅在调用期间读取绘图源数据，DMA 借用的显存和传输状态由系统常驻持有。 */

/* OSInterface.c 绑定板载组件和管理器槽位接口，所有 App 直接引用此全局只读表。 */
extern const AppServices OSI;

#endif //CH32CLOCK_OSINTERFACE_H
