#include "buzzer.h"
#include "BSP/TIM.h"

Buzzer g_Buzzer = {
    .setVolume = BSP_TIM_SetVolume,
    .stop = BSP_TIM_DisableOutput,
};
