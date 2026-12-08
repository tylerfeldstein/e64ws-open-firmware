// The stock's building blocks of every menu, each ported from its QML file
// (the decompiled stock's application/resources/Qml/NgxUi/Components/) [firmware]: ButtonConfiguration with its
// HierarchyIndicator, ScrollIndicator, MenuList and MenuListItem, and the settings' rows SettingControl,
// SettingToggle, SettingsHeadline, SettingsSeparator, SettingsGroup, SettingSubSettings and SettingScrollText with its
// SettingScrollTextHelper. Positions, sizes, fonts,
// colours and opacities are the QML's; the list scrolls as its Behavior on y does, 300 ms with Easing.OutBack.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <lvgl.h>

#include "style.hpp"

namespace coffee {

// An empty object with no style of its own and no scrolling: what a QML Item is.
inline lv_obj_t* box(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}

// ButtonConfiguration.qml: the top button's icon at (8, 60), the HierarchyIndicator at (8, 159), the bottom button's
// at (8, 220), the knob's centred on (460, 160); each 40 × 40, none drawn when its source is empty.
struct ButtonConfiguration {
    lv_obj_t* top = nullptr;
    lv_obj_t* bottom = nullptr;
    lv_obj_t* rotary = nullptr;
    void build(lv_obj_t* parent, const Style& s, const char* top_icon, const char* bottom_icon,
               const char* rotary_icon = nullptr);
    void set_bottom(const Style& s, const char* icon);
};

// ScrollIndicator.qml, its lines: one 2 px line an entry, 6 px apart, the current one 40 wide at x 0 and white, the
// others 20 wide at x 20 at half opacity, the one left last in the selection colour; the column at y 159 − 6 ×
// current, moving there as the list does. At x 432 of the screen (anchors.right of a 48 wide item).
struct ScrollIndicator {
    lv_obj_t* column = nullptr;
    void build(lv_obj_t* parent);
    void set(int current, int count, int old, bool animate);
};

// MenuListItem.qml and what derives from it: passive (the cursor skips it), selected, offset (the point of it that the
// list centres, its height / 2 unless set), clicked; SettingControl's bottom button, when it gives one.
struct ListItem {
    virtual ~ListItem() = default;
    lv_obj_t* obj = nullptr;
    bool passive = false;
    bool visible = true;
    bool selected = false;
    std::function<void(long)> clicked;
    const char* bottom_icon = nullptr;
    std::function<void(long)> bottom_pressed;
    int h = 0;  // its height, as its QML gives it
    virtual int height() const { return h; }
    virtual int offset() const { return height() / 2; }
    // Draws what depends on being selected.
    virtual void set_selected(bool s) { selected = s; }
    // For the checks: the row as text.
    virtual std::string text() const = 0;
};

// MenuList.qml: a clipped column of items, the selected one's offset kept at the list's height / 2. selectRelative
// clamps, with no wrap-around, and animates; selectAbsolute does not.
class MenuList {
public:
    void build(lv_obj_t* parent, int x, int width, int height = 320);
    // The items, in order; the list owns them. Their objects are made children of column().
    lv_obj_t* column() const { return column_; }
    void add(std::unique_ptr<ListItem> item);
    // After the items are added (Column.onPositioningComplete): the selectable ones looked up, the old selection kept
    // when it is still there, else the first.
    void positioned();
    void select_relative(int offset);
    bool select_absolute(int index, bool animate);
    int current_index() const { return current_; }
    int count() const { return static_cast<int>(lookup_.size()); }
    ListItem* current_item() const;
    const std::vector<std::unique_ptr<ListItem>>& items() const { return items_; }
    // Lays the column out again: for items whose height follows their selection (MainMenuScreen's).
    void layout(bool animate);
    std::string text() const;

private:
    lv_obj_t* box_ = nullptr;
    lv_obj_t* column_ = nullptr;
    int height_ = 320;
    std::vector<std::unique_ptr<ListItem>> items_;
    std::vector<ListItem*> lookup_;
    int current_ = 0;
    ListItem* current_item_ = nullptr;
};

// SettingControl.qml: an optional left icon, the title (wrapping, 32 px a line, its first baseline at 34), an optional
// subtitle under it, and on the right an icon, a text (one line, elided on the left) or a colour dot; the right text
// stays on the title's row when it fits, else goes under the title (row 1) or the subtitle (row 2), as the QML
// decides. 320 wide; everything at half opacity unless selected.
struct SettingControl : ListItem {
    SettingControl(lv_obj_t* parent, const Style& s, std::string title, std::string right_text = "",
                   const char* right_icon = nullptr, const char* left_icon = nullptr, std::string sub_title = "",
                   bool sub_title_active = false, bool development_extra = false);
    void set_selected(bool s) override;
    std::string text() const override;

    const Style& style;
    std::string title, right_text, sub_title;
    const char* right_icon;
    bool sub_title_active;
    std::vector<lv_obj_t*> dimmed;  // what goes to half opacity when not selected
    lv_obj_t* sub_label = nullptr;
    lv_obj_t* right_image = nullptr;
};

// SettingToggle.qml: a SettingControl whose right icon is the toggle, active or not.
struct SettingToggle : SettingControl {
    SettingToggle(lv_obj_t* parent, const Style& s, std::string title, bool active);
    void set_active(bool a);
    std::string text() const override;
    bool active;
};

// SettingControl.qml with rightColor and rightColorPresent: a 32 × 32 circle of the colour (Rectangle, radius 16) at 8, 8
// of a 40 wide box at the row's right edge, always whole.
struct SettingColour : SettingControl {
    SettingColour(lv_obj_t* parent, const Style& s, std::string title, uint32_t rgb);
    std::string text() const override;
    uint32_t rgb;
};

// SettingsHeadline.qml: passive, the title in capitals with its baseline at 48 and 32 px a line, a 2 px line at its
// bottom − 10; the whole at half opacity.
struct SettingsHeadline : ListItem {
    SettingsHeadline(lv_obj_t* parent, const Style& s, std::string title);
    std::string text() const override;
    std::string title;
};

// SettingsSeparator.qml: passive, 16 high, a 2 px line at y 7 at half opacity.
struct SettingsSeparator : ListItem {
    explicit SettingsSeparator(lv_obj_t* parent);
    std::string text() const override { return "---"; }
};

// SettingsGroup.qml: several settings one under the other as one stop of the cursor, all selected together.
struct SettingsGroup : ListItem {
    explicit SettingsGroup(lv_obj_t* parent);
    void add(std::unique_ptr<SettingControl> setting);
    void set_selected(bool s) override;
    std::string text() const override;
    std::vector<std::unique_ptr<SettingControl>> settings;
};

// SettingScrollText.qml: a text too long for one row, word-wrapped in settingsEntryFont within 320, its first
// baseline at 26; the row one line high (lineHeight: the text's height / its lineCount), the text running on below it
// over the rows that follow; whole when it or any of its helpers is selected (textLineIsSelected), else at half
// opacity. AlertDetailsScreen.qml's subtitle (idSubTitle with its idDummyLines) is the same, written out there.
struct SettingScrollText : ListItem {
    SettingScrollText(lv_obj_t* parent, const Style& s, std::string text);
    void set_selected(bool s) override;
    void show();  // the opacity, by textLineIsSelected
    std::string text() const override { return body; }
    std::string body;
    lv_obj_t* label = nullptr;
    int lines = 1;                   // idText.lineCount
    std::vector<ListItem*> helpers;  // its helperRepeater's items
};

// SettingScrollTextHelper.qml: an empty row a line high, not passive, so that the cursor stops on each line of the
// text and the list scrolls through it; its selection shows on the text.
struct SettingScrollTextHelper : ListItem {
    SettingScrollTextHelper(lv_obj_t* parent, SettingScrollText& owner);
    void set_selected(bool s) override;
    std::string text() const override { return "(line)"; }
    SettingScrollText& owner;
};

// A SettingScrollText added to LIST with its Repeater of helpers after it (model: lineCount − 1); returns the text.
SettingScrollText& add_scroll_text(MenuList& list, const Style& s, std::string text);

}  // namespace coffee
