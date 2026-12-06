#include "App/pomodoro.h"
#include <assert.h>
#include <stdio.h>

static void testPresetCount(void)
{
    Pomodoro app = {.userData = DefaultUserData};
    Pomodoro_Turn(&app, -1); /* settings card */
    Pomodoro_Press(&app, CLICK);
    Pomodoro_Turn(&app, -1);
    for (int count = 1; count <= 3; ++count) {
        assert(app.navigation.selectedSetting == PRESET_COUNT);
        Pomodoro_Press(&app, CLICK);
        Pomodoro_Turn(&app, count - app.navigation.editor.value);
        Pomodoro_Press(&app, CLICK);
        Pomodoro_Press(&app, BACK);
        assert(app.navigation.selectedPreset == count && app.userData.presets.count == count);
        Pomodoro_Turn(&app, 1);
        assert(app.navigation.selectedPreset == 0);
        Pomodoro_Turn(&app, count);
        Pomodoro_Press(&app, CLICK);
        Pomodoro_Turn(&app, -1);
    }
    assert(app.userData.presets.items[1].focusMinutes == 50 && app.userData.presets.items[2].focusMinutes == 15);
}

static void testTimer(void)
{
    Pomodoro app = {.userData = DefaultUserData};
    Pomodoro_Press(&app, BACK); /* edit first preset */
    Pomodoro_Turn(&app, 1);
    Pomodoro_Press(&app, CLICK);
    Pomodoro_Turn(&app, -1);
    Pomodoro_Press(&app, BACK);
    assert(app.userData.presets.items[0].focusMinutes == 26 && app.userData.presets.items[0].breakMinutes == 4);

    Pomodoro_Press(&app, CLICK);
    Pomodoro_Press(&app, CLICK);
    assert(app.countdown.remainingTicks == 312000);
    Pomodoro_AdvanceTimer(&app, 1);
    Pomodoro_Press(&app, CLICK);
    Pomodoro_AdvanceTimer(&app, 5000);
    assert(app.countdown.remainingTicks == 311999);
    Pomodoro_Press(&app, CLICK);
    assert(Pomodoro_AdvanceTimer(&app, 312001) && app.countdown.inBreak && app.countdown.remainingTicks == 47998);
    assert(Pomodoro_AdvanceTimer(&app, 47998) && app.navigation.page == PREVIEW);
    Pomodoro_Press(&app, CLICK);
    Pomodoro_Press(&app, BACK);
    assert(app.navigation.page == PREVIEW);
}

static void testSettings(void)
{
    Pomodoro app = {.userData = DefaultUserData};
    Pomodoro_Turn(&app, -1);
    Pomodoro_Press(&app, CLICK);
    for (int setting = BRIGHTNESS; setting <= MUTE; ++setting) {
        uint8_t original = Pomodoro_GetSetting(&app.userData, (Setting)setting);
        Pomodoro_Press(&app, CLICK);
        Pomodoro_Turn(&app, 1);
        Pomodoro_Press(&app, BACK);
        assert(Pomodoro_GetSetting(&app.userData, (Setting)setting) == original);

        Pomodoro_Press(&app, CLICK);
        Pomodoro_Turn(&app, 1);
        Pomodoro_Press(&app, CLICK);
        assert(Pomodoro_GetSetting(&app.userData, (Setting)setting) == original + 1);
        Pomodoro_Turn(&app, 1);
    }
}

static void startTap(Button *button, uint32_t tick)
{
    assert(Pomodoro_SampleButton(button, 1, tick) == NO_CLICK);
    assert(Pomodoro_SampleButton(button, 1, tick + 4) == NO_CLICK);
    assert(Pomodoro_SampleButton(button, 0, tick + 10) == NO_CLICK);
}

static void testGestures(void)
{
    Button button = {0};
    startTap(&button, 10);
    assert(Pomodoro_SampleButton(&button, 0, 24) == NO_CLICK);
    assert(Pomodoro_SampleButton(&button, 0, 84) == CLICK);

    startTap(&button, 100);
    assert(Pomodoro_SampleButton(&button, 0, 114) == NO_CLICK);
    startTap(&button, 130);
    assert(Pomodoro_SampleButton(&button, 0, 144) == BACK);
    assert(Pomodoro_SampleButton(&button, 0, 220) == NO_CLICK);

    Pomodoro_SampleButton(&button, 1, 0xfffffff0u);
    Pomodoro_SampleButton(&button, 1, 0xfffffff4u);
    assert(Pomodoro_SampleButton(&button, 1, 128) == BACK);
    Pomodoro_SampleButton(&button, 0, 132);
    Pomodoro_SampleButton(&button, 0, 136);
    assert(Pomodoro_SampleButton(&button, 0, 222) == NO_CLICK);
}

int main(void)
{
    testPresetCount();
    testTimer();
    testSettings();
    testGestures();
    puts("Passed preset navigation, timer transitions, settings and gesture tests.");
}
