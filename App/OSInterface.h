//
// Created by dxxdx on 2026/12/5.
//

#ifndef CH32CLOCK_OSINTERFACE_H
#define CH32CLOCK_OSINTERFACE_H

#include <stdint.h>
#include "Config/UserData.h"

/*
 * App 直接引用的全局只读硬件 op 表，包装函数负责绑定板载实例及读取当前时基。
 * 本表和包装函数必须常驻；以下操作仅在主循环中的当前 App 回调内调用。
 * APPManager 负责 OLED、蜂鸣器的周期服务及全部 EC11 输入识别。
 */
typedef enum OS_RESULT {
    OS_ACCEPT, // 请求已接受；异步操作的完成仍由系统周期服务推进。
    OS_REJECT, // 请求未执行，当前资源或运行条件不允许接纳。
    OS_ERROR // 请求执行失败。
}OS_RESULT;

typedef struct AppServices {
    uint8_t *(*getFrameBuffer)(void); // 借用当前后台显存，按页排列，每字节表示同列连续 8 个像素。
    OS_RESULT (*clearBuffer)(void); // 清空后台显存，包装 oled_clearBuffer。
    OS_RESULT (*setString)(uint8_t page, const char *text, uint8_t length); // 从指定页首绘制文本，包装 oled_setString。
    OS_RESULT (*setPages)(uint8_t firstPage, const uint8_t *data, uint8_t pageCount); // 复制连续整页像素，包装 oled_setPages。
    OS_RESULT (*flush)(void); // 提交后台画面，包装 oled_Flush；OS_ACCEPT 仅表示已提交。
    OS_RESULT (*setContrast)(uint8_t value); // 更新下一帧的对比度，范围 0～255，包装 oled_setContrast。
    OS_RESULT (*buzzerPlay)(uint8_t volume, uint32_t durationTicks); // 按 0～5 音量播放，时长单位为 5 ms，包装 Buzzer_Play。
    OS_RESULT (*buzzerStop)(void); // 立即停止声音，包装 Buzzer_Stop。
    uint32_t (*getSysTick5ms)(void); // 读取系统 5 ms 节拍，经过时间必须使用 uint32_t 无符号差值计算。
    OS_RESULT (*loadAppData)(AppData *appData); // 由 APPManager 读取当前应用的 16B 槽位填入传来的参数中，失败保留调用方原值。
    OS_RESULT (*saveAppData_Block)(const AppData *appData); // 由 APPManager 仅替换当前应用的 16B 槽位，再整块提交 UserData。

} AppServices;

/* 应用仅传入自己的 AppData，不提供应用序号；槽位由管理器根据当前应用决定。
 * loadAppData/saveAppData_Block 的包装函数必须分发给 APPManager 的对应槽位接口。 */

/* 显存仅在本次 App 回调内借用，flush 或回调返回后必须停止访问原指针。
 * 绘图只操作后台显存；页范围和源数据长度必须遵守 OLED 组件约定。
 * 包装函数仅在调用期间读取绘图源数据，DMA 借用的显存和传输状态由系统常驻持有。 */

/* OSInterface.c 绑定板载组件和管理器槽位接口，所有 App 直接引用此全局只读表。 */
extern const AppServices OSI;

#endif //CH32CLOCK_OSINTERFACE_H
