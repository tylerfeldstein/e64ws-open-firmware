// The stock's Style.qml and Icons.qml, as ours (the decompiled stock's application/resources/Qml/NgxUi/Components/)
// [firmware]: its colours, its opacities, its durations, its fonts by the same names, each in the style and at the
// pixel size the stock gives it, and its icons by the same names. The icons' files are the stock's own; the face is
// Datto's open D-DIN Condensed, the design the stock's own cut of it is made from (art/README.md).
//
// Where LVGL cannot do what Qt does: a letter spacing is whole pixels (Qt's 0.48 is 0, 0.71 is 1, -3.63 is -4).
#pragma once

#include <string>
#include <vector>

#include <lvgl.h>

namespace coffee {

namespace style {

// Style.qml's colours.
constexpr uint32_t backgroundColor = 0x000000;
constexpr uint32_t activeColor = 0xFFFFFF;
constexpr uint32_t inactiveColor = activeColor;
constexpr uint32_t mainValueColor = activeColor;
constexpr uint32_t inactivePlainColor = 0x7F7F7F;
constexpr uint32_t developmentExtraColor = 0xFFD000;
constexpr uint32_t hint1Color = 0xFF8B00;
constexpr uint32_t warningColor = hint1Color;
constexpr uint32_t hint2Color = 0xFF465F;
constexpr uint32_t errorColor = hint2Color;
constexpr uint32_t unavailableColor = hint2Color;
constexpr uint32_t hint3Color = 0x00FFB3;
constexpr uint32_t successColor = hint3Color;
constexpr uint32_t agsaCurrentDdColor = activeColor;
constexpr uint32_t agsaTargetDdColor = inactivePlainColor;
constexpr uint32_t pfDetectResultColor = hint3Color;
constexpr uint32_t selectionColor = successColor;
constexpr uint32_t inactiveSelectionColor = selectionColor;
constexpr uint32_t activeElementColor = successColor;
constexpr uint32_t inactiveElementColor = activeElementColor;
constexpr uint32_t inactiveElement2Color = activeElementColor;
constexpr uint32_t grindingProcessColor = 0xA48E75;
constexpr uint32_t grindingSucceededColor = 0x5DAE71;
constexpr uint32_t grindingFailedColor = errorColor;
constexpr uint32_t healthBarGoodColor = successColor;
constexpr uint32_t healthBarCriticalColor = errorColor;
constexpr uint32_t discBarForeground = 0x808080;
constexpr uint32_t discBarBackground = 0x4D4D4D;

// Its opacities, as LVGL's 0–255.
constexpr lv_opa_t opacity(double o) { return static_cast<lv_opa_t>(o * 255 + 0.5); }
constexpr lv_opa_t inactiveOpacity = opacity(0.5);
constexpr lv_opa_t mainValueUnitOpacity = opacity(0.6);
constexpr lv_opa_t inactiveSelectionOpacity = opacity(0.5);
constexpr lv_opa_t inactiveElementOpacity = opacity(0.5);
constexpr lv_opa_t inactiveElement2Opacity = opacity(0.25);
constexpr lv_opa_t footerIconOpacity = opacity(0.5 * 0.6);
constexpr lv_opa_t full = LV_OPA_COVER;

// Its durations and the like.
constexpr int defaultSpinnerDirection = +1;
constexpr int menuMoveDuration = 300;
constexpr int menuConfirmationTimeout = 500;
constexpr int successPopUpTimeout = 2000;
constexpr int extendedPopUpTimeout = 3000;

}  // namespace style

// A font of Style.qml's: the face at its size, and its letter spacing in whole pixels.
struct Font {
    const lv_font_t* face = nullptr;
    int spacing = 0;
};

// Style.qml's fonts, by its names.
struct Style {
    Font mainHeaderFooterValueFont, mainHeaderFooterUnitFont, mainValueBigSize1Font, mainValueSmallSize1Font,
        mainValueUnitSize1Font, mainValueBigSize2Font, mainValueSmallSize2Font, mainValueUnitSize2Font,
        mainBigPortafilterFont, mainMenuBigFont, mainMenuSmallFont, recipeSettingFont, recipeSettingUnitFont,
        recipeSettingBigValueFont, recipeSettingBigUnitFont, subMenuFont, settingsHeadlineFont, settingsEntryFont,
        settingsEntrySmallFont, settingsNumberFont, portafilterIconFont, settingsDiscCalibrationFont;
    std::string art;  // the folder of art/, for the icons
};

// The fonts from art/fonts under DIR; empty when one of the files is not there. The files' bytes are kept for as
// long as the program runs, as LVGL draws from them.
bool load_style(const std::string& art, Style& out, std::string& error);

// Icons.qml's icons that our screens draw, by its names: each the file's name under art/icons, without ".png".
namespace icons {
constexpr const char* buttonAddPortafilter = "Add-PF-40px_white";
constexpr const char* buttonBack = "Back-40px_white";
constexpr const char* buttonCheck = "Check-40px_white";
constexpr const char* buttonEdit = "Edit-40px_white";
constexpr const char* buttonGrindManually = "Manually-40px_white";
constexpr const char* buttonStepIteration = "Step-Iteration-40px_white";
constexpr const char* buttonMenu = "Menu-40px_white";
constexpr const char* buttonMenuWarnWhite = "Menu-Warning_40px_white-white";
constexpr const char* buttonMenuWarnOrange = "Menu-Warning_40px_white-orange";
constexpr const char* buttonMenuWarnRed = "Menu-Warning_40px_white-red";
constexpr const char* buttonHome = "Home-40px_white";
constexpr const char* buttonStart = "Start-40px_white";
constexpr const char* buttonPause = "Pause-40px_white";
constexpr const char* mainMenuConnectivityBig = "Connectivity-96px_white";
constexpr const char* mainMenuConnectivitySmall = "Connectivity-72px_white";
constexpr const char* mainMenuDddBarBackground = "DDD_Bar_Background";
constexpr const char* mainMenuDddBarForeground = "DDD_Bar_Foreground";
constexpr const char* mainMenuDddBarLeftOvershoot = "DDD_bar_left_overshoot";
constexpr const char* mainMenuDddBarRightOvershoot = "DDD_bar_right_overshoot";
constexpr const char* mainMenuGrinderSettingsBig = "Grinder-Settings-96px_white";
constexpr const char* mainMenuGrinderSettingsSmall = "Grinder-Settings-72px_white";
constexpr const char* mainMenuInfoBig = "Info-96px_white";
constexpr const char* mainMenuInfoSmall = "Info-72px_white";
constexpr const char* mainMenuNotificationBigPlain = "Notification-96px_white";
constexpr const char* mainMenuNotificationSmallPlain = "Notification-72px_white";
constexpr const char* mainMenuNotificationBigInfo = "Notification_Info-96px_white";
constexpr const char* mainMenuNotificationSmallInfo = "Notification_Info-72px_white";
constexpr const char* mainMenuNotificationBigWarning = "Notification_Alert-96px_white";
constexpr const char* mainMenuNotificationSmallWarning = "Notification_Alert-72px_white";
constexpr const char* mainMenuNotificationBigAlert = "Notification_Error-96px_white";
constexpr const char* mainMenuNotificationSmallAlert = "Notification_Error-72px_white";
constexpr const char* mainMenuRecipeBig = "Recipe-96px_white";
constexpr const char* mainMenuRecipeSmall = "Recipe-72px_white";
constexpr const char* mainMenuServiceBig = "Service-96px_white";
constexpr const char* mainMenuServiceSmall = "Service-72px_white";
constexpr const char* mainMenuSettingsBig = "Settings-96px_white";
constexpr const char* mainMenuSettingsSmall = "Settings-72px_white";
constexpr const char* mainMenuWizardsBig = "Wizard-96px_white";
constexpr const char* mainMenuWizardsSmall = "Wizard-72px_white";
constexpr const char* menuCalendar = "Calendar-32px_white";
constexpr const char* menuDiscDistance = "DiscDistance-32px_white";
constexpr const char* menuGrinder = "Grinder_small-32px_white";
constexpr const char* menuInfo = "Info-32px_white";
constexpr const char* menuPortafilterAdd = "Add-32px_white";
constexpr const char* menuPortafilterDelete = "Trashcan-32px_white";
constexpr const char* menuTime = "Time-32px_white";
constexpr const char* menuTimezone = "Timezone-32px_white";
constexpr const char* menuWarning = "Warning-32px_white";
constexpr const char* discCalibration = "AGSA_Calibration_02";
constexpr const char* loadCellDisabled = "NoScale-32px_white";
constexpr const char* screenCalendar = "Calendar-32px_white";
constexpr const char* screenDiscDistance = "DiscDistance-32px_white";
constexpr const char* screenGrinder = "Grinder_small-32px_white";
constexpr const char* screenPortafilterDelete = "Trashcan-32px_white";
constexpr const char* screenTime = "Time-32px_white";
constexpr const char* warning = "Warning-80px_white";
constexpr const char* recipePlainBottomlessCup = "Recipes/Bottomless-80px_Portafilter_white";
constexpr const char* recipePlainDoubleCup = "Recipes/Double-80px_Cup_white";
constexpr const char* recipePlainDoubleLongCup = "Recipes/Double-Long-80px_Cup_white";
constexpr const char* recipePlainDoublePortafilter = "Recipes/Double-80px_Portafilter_white";
constexpr const char* recipePlainSingleCup = "Recipes/Single-80px_Cup_white";
constexpr const char* recipePlainSingleLongCup = "Recipes/Single-Long-80px_Cup_white";
constexpr const char* recipePlainSinglePortafilter = "Recipes/Single-80px_Portafilter_white";
constexpr const char* recipeOverlayGbsBlue = "Recipes/icons-subcategories/link-blue";
constexpr const char* recipeOverlayGbsWhite = "Recipes/icons-subcategories/link-blue";  // so in the stock
constexpr const char* recipeOverlayGbtWhite = "Recipes/icons-subcategories/time-white";
constexpr const char* recipeOverlayGbwWhite = "Recipes/icons-subcategories/weight-white";
constexpr const char* recipeOverlayManualBlue = "Recipes/icons-subcategories/Manual-32px_blue";
constexpr const char* recipeOverlayManualWhite = "Recipes/icons-subcategories/manual-white";
constexpr const char* recipePortafilterDetection = "PFDetection-80px_white";
constexpr const char* portafilterMultiLine = "PFBaseML-80px_white";
constexpr const char* portafilterSingleLine = "PFBaseSL-80px_white";
constexpr const char* portafilterDetection = "PFDetection-320px_white";
constexpr const char* portafilterDetectionBlurred = "PFDetection-320px_white-blurred";
constexpr const char* discDistanceSymbol = "DiscDistance-32px_white";
constexpr const char* menuSubMenuArrow = "Forward-32px_white";
constexpr const char* moveDiscsCloseSymbol = "MoveDiscsClose-32px_white";
constexpr const char* moveDiscsOpenSymbol = "MoveDiscsOpen-32px_white";
constexpr const char* recipeConnectedWhite = "Connected-32px_white";
constexpr const char* recipeDisabled = "Indicator-24px_deactive";
constexpr const char* recipeEnabled = "Indicator-24px_active";
constexpr const char* settingToggleActive = "Toggle-32px_active";
constexpr const char* settingToggleInactive = "Toggle-32px_deactive";
constexpr const char* beverageTimeRange = "Beverage-Time-Range";
}  // namespace icons

// An Image of the stock's: the icon NAME (icons::), at x, y; empty NAME draws nothing, as an empty source. TINT is the
// colour its image provider paints the white icon in ("image://icons/<name>/<colour>"), as tinted() does it; white
// leaves it as it is.
lv_obj_t* image(lv_obj_t* parent, const Style& s, const char* name, int x, int y, lv_opa_t opa = style::full,
                uint32_t tint = style::activeColor);
void set_image(lv_obj_t* img, const Style& s, const char* name);
// The stock's ColorizedImageProvider (by-namespace/ColorizedImageProvider.c, its loop at 0x2d77xx) [firmware]: the icon
// NAME decoded, each pixel's red, green and blue multiplied by TINT's, (c × k) >> 8, its alpha kept: white becomes the
// colour and black stays black. Made once for each icon and colour and kept; null when the icon does not decode to
// 32-bit pixels.
const lv_draw_buf_t* tinted(const Style& s, const char* name, uint32_t tint);

// A Text of the stock's in FONT and COLOUR: positioned by its baseline, as the stock's anchors.baseline does, with a
// fixed LINE height when given (Text.FixedHeight), WIDTH wrapping it (Text.Wrap) when above 0. T is drawn, and measured
// below, as it is: the screens are in English alone.
lv_obj_t* text(lv_obj_t* parent, const Font& font, const std::string& t, uint32_t colour = style::activeColor);
void place_by_baseline(lv_obj_t* label, const Font& font, int x, int baseline, int line = 0);
// What Qt's FontMetrics.advanceWidth gives: the text's width on one line, its spacing included.
int advance_width(const Font& font, const std::string& t);
// The lines TEXT takes wrapped within WIDTH.
int line_count(const Font& font, const std::string& t, int width);
// Text.ElideLeft on one line: the start dropped for "…" until it fits WIDTH.
std::string elide_left(const Font& font, const std::string& t, int width);

}  // namespace coffee
