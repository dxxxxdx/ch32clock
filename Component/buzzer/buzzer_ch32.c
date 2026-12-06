#include "buzzer.h"
#include "BSP/TIM.h"

Buzzer g_Buzzer = {
    .setOutput = BSP_TIM_SetOutput,
    .stop = BSP_TIM_DisableOutput,
};
