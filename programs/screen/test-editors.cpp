// The checks of editors.cpp's screens (test.hpp): each editor pushed as a screen pushes it, driven by the knob and the
// buttons as the stock's InputFocus takes them.
#include "test.hpp"

#include "editors.hpp"
#include "screens.hpp"

namespace coffee::bench {

namespace {

// The stock's HSG password pattern, SafetyChangePasswordMenu.qml's hsgPasswordPattern.
const std::string hsg_password = R"(^(|(?=.*[a-z])(?=.*[A-Z])(?=.*\d).{8,})$)";

void press(Ui& ui, Control c) { ui.control(c, Click::Pressed); }
void long_press(Ui& ui) { ui.control(Control::Knob, Click::Long); }

void regexes() {
    check(regex_match(hsg_password, "") == 2, "the HSG password pattern takes an empty password (no protection)");
    check(regex_match(hsg_password, "a") == 1, "\"a\" is only a beginning: a partial match");
    check(regex_match(hsg_password, "Abcdefg1") == 2, "8 characters, upper, lower and a digit: a match");
    check(regex_match(hsg_password, "Abcdefgh") == 1, "no digit yet: still partial, as more could come");
    check(regex_match("^[0-9]{3}$", "12a") == 0, "a letter where a digit must be: no match");
    check(regex_match("^[0-9]{3}$", "12") == 1 && regex_match("^[0-9]{3}$", "123") == 2 && regex_match("^[0-9]{3}$", "1234") == 0,
          "{3}: 12 partial, 123 a match, 1234 none");
    check(regex_match("b", "abc") == 2, "unanchored, as QRegularExpression::match: a match anywhere");
    check(regex_match("(?!x)y|z", "y") == 2 && regex_match("(?!y)y", "y") == 0, "negative lookahead");
    check(regex_match("^(", "x") == 0, "an invalid pattern matches nothing");
}

void strings(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    std::string got;
    int edits = 0, lefts = 0;
    {
        EditString e;
        e.title = "Welcome Name";
        e.text = "Grind";
        e.title_icon = icons::screenGrinder;
        e.edited = [&](const std::string& t, long) { got = t, ++edits; };
        e.left = [&](long) { ++lefts; };
        m.push(edit_string(m, e), clock_ms);
    }
    check(m.text() == "Welcome Name: Grind[ ] #ffffff > A",
          "EditStringScreen opens with the cursor after the text, on the upper case letters' first key: " + m.text());
    snapshot(out + "/editor-string.ppm");
    ui.turn(+1);
    knob(ui);
    check(m.text() == "Welcome Name: GrindB[ ] #ffffff > B", "a turn moves to B, the release types it: " + m.text());
    ui.turn(+13);
    check(has(m.text(), "> O"), "past the row's end the next row: " + m.text());
    ui.turn(+12);
    check(has(m.text(), "> confirm"), "past the last row the action row, round: " + m.text());
    ui.turn(+1);
    check(has(m.text(), "> delete"), "the show key is skipped without password mode: " + m.text());
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "GrindB[ ]") == false && has(m.text(), "Grind[B]"), "cursor left: " + m.text());
    ui.turn(-1);
    knob(ui);
    check(has(m.text(), "Grin[d]"), "delete takes the character at the cursor and moves it left: " + m.text());
    ui.turn(+3);
    knob(ui);
    check(has(m.text(), "Grind[ ]"), "line end: " + m.text());
    // The bottom button on a character with variants shows them.
    ui.turn(+1);
    check(has(m.text(), "> A"), "past the action row's end, round to A: " + m.text());
    press(ui, Control::Bottom);
    check(has(m.text(), "umlauts AÄÃÁÀÂ > A"), "the bottom button on A opens its variants: " + m.text());
    ui.turn(+1);
    snapshot(out + "/editor-string-umlauts.ppm");
    knob(ui);
    check(has(m.text(), "GrindÄ[ ]") && !has(m.text(), "umlauts"), "a variant typed, the variants closed: " + m.text());
    ui.turn(+1);
    press(ui, Control::Bottom);
    check(has(m.text(), "> a") && !has(m.text(), "umlauts"), "on B the bottom button takes the next set, its first key: " + m.text());
    snapshot(out + "/editor-string-lower.ppm");
    press(ui, Control::Bottom);
    check(has(m.text(), "umlauts"), "on a, which has variants, it opens them");
    ui.turn(-1);
    knob(ui);
    check(!has(m.text(), "umlauts") && has(m.text(), "GrindÄ[ ]"), "their back key closes them, nothing typed: " + m.text());
    press(ui, Control::Bottom);
    press(ui, Control::Bottom);
    press(ui, Control::Bottom);
    check(has(m.text(), "> #"), "special characters start on their first row, right of the action row: " + m.text());
    snapshot(out + "/editor-string-special.ppm");
    long_press(ui);
    check(edits == 1 && got == "GrindÄ" && !m.open(), "a long press confirms and the screen leaves: " + got);

    // Long press on the delete key empties the text.
    {
        EditString e;
        e.title = "Name";
        e.text = "abc";
        m.push(edit_string(m, e), clock_ms);
    }
    ui.turn(-2);  // from A, row 2: back past the empty first row to the action row's end, then delete is 3 more
    ui.turn(-2);
    check(has(m.text(), "> delete"), "on delete: " + m.text());
    long_press(ui);
    check(m.text() == "Name: [ ] #ffffff > delete" && m.open(), "a long press on delete empties the text: " + m.text());
    press(ui, Control::Top);
    check(!m.open() && lefts == 0, "the top button leaves (no LEFT given for this one)");

    // A size limit: a character that makes it too long is refused, the line flashes red.
    {
        EditString e;
        e.title = "Short";
        e.text = "abc";
        e.size_max = 3;
        e.left = [&](long) { ++lefts; };
        m.push(edit_string(m, e), clock_ms);
    }
    knob(ui);
    check(has(m.text(), "abc[ ] #ff465f"), "a fourth byte past stringSizeMax 3 is refused and flashes: " + m.text());
    m.refresh(clock_ms);
    m.refresh(clock_ms + 199);
    check(has(m.text(), "#ff465f"), "red for 200 ms");
    m.refresh(clock_ms + 200);
    check(has(m.text(), "abc[ ] #ffffff"), "then its colour again: " + m.text());
    press(ui, Control::Top);
    check(!m.open() && lefts == 1, "the top button leaves, LEFT given");

    // Password mode with the HSG pattern, as SafetyChangePasswordMenu opens it.
    edits = 0;
    {
        EditString e;
        e.title = "Set Owner Password";
        e.with_headline = true;
        e.password_mode = true;
        e.regex = hsg_password;
        e.allow_non_matching_write = true;
        e.allow_non_matching_confirm = false;
        e.edited = [&](const std::string& t, long) { got = t, ++edits; };
        m.push(edit_string(m, e), clock_ms);
    }
    check(has(m.text(), "[ ] #00ffb3"), "empty, the pattern matches: the selection colour: " + m.text());
    ui.turn(+1);
    knob(ui);
    check(has(m.text(), "*[ ] #ffffff"), "a typed B, hidden as a dot, a partial match in white: " + m.text());
    long_press(ui);
    check(edits == 0 && m.open() && has(m.text(), "#ff465f"), "a partial match is not confirmed (allowNonMatchingConfirm false): it flashes red");
    m.refresh(clock_ms + 1000);
    snapshot(out + "/editor-password.ppm");
    ui.turn(-6);
    check(has(m.text(), "> show"), "in password mode the show key is there: " + m.text());
    knob(ui);
    check(has(m.text(), "B[ ]"), "and shows the characters: " + m.text());
    snapshot(out + "/editor-password-shown.ppm");
    press(ui, Control::Top);
    {
        EditString e;
        e.title = "Confirm Owner Password";
        e.with_headline = true;
        e.password_mode = true;
        e.text = "Abcdefg1";
        e.regex = hsg_password;
        e.allow_non_matching_write = true;
        e.allow_non_matching_confirm = false;
        e.edited = [&](const std::string& t, long) { got = t, ++edits; };
        m.push(edit_string(m, e), clock_ms);
    }
    check(has(m.text(), "#00ffb3"), "a full match: the selection colour");
    long_press(ui);
    check(edits == 1 && got == "Abcdefg1" && !m.open(), "and a long press confirms it");

    // The other layouts.
    {
        EditString e;
        e.title = "PIN";
        e.layout = EditString::DigitsOnly;
        e.edited = [&](const std::string& t, long) { got = t; };
        m.push(edit_string(m, e), clock_ms);
    }
    check(has(m.text(), "> 1"), "DigitsOnly opens on 1: " + m.text());
    snapshot(out + "/editor-digits.ppm");
    knob(ui);
    press(ui, Control::Bottom);
    check(has(m.text(), "> 1"), "with one set, the bottom button stays on it");
    press(ui, Control::Top);
    {
        EditString e;
        e.title = "IP Address";
        e.layout = EditString::Ip4Address;
        m.push(edit_string(m, e), clock_ms);
    }
    check(has(m.text(), "> ."), "Ip4Address opens on the dot: " + m.text());
    snapshot(out + "/editor-ip.ppm");
    press(ui, Control::Top);
    {
        EditString e;
        e.title = "Hostname";
        e.layout = EditString::Hostname;
        m.push(edit_string(m, e), clock_ms);
    }
    check(has(m.text(), "> a"), "Hostname opens on a: " + m.text());
    press(ui, Control::Bottom);
    check(has(m.text(), "> 1") && !has(m.text(), "umlauts"), "no variants outside the full layout; its numbers next: " + m.text());
    snapshot(out + "/editor-hostname.ppm");
    press(ui, Control::Top);
    {
        EditString e;
        e.title = "Serial";
        e.layout = EditString::DigitsAndUpperCase;
        m.push(edit_string(m, e), clock_ms);
    }
    check(has(m.text(), "> A"), "DigitsAndUpperCase opens on A: " + m.text());
    press(ui, Control::Bottom);
    check(has(m.text(), "> 1"), "then its numbers: " + m.text());
    press(ui, Control::Top);
    check(!m.open(), "closed");
}

void colours(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    uint32_t accepted = 0, preview = 0;
    int accepts = 0, cancels = 0, entered = 0;
    auto dialog = [&](uint32_t c) {
        ColorDialog d;
        d.title = "Standby LED\nColor";
        d.config_color = c;
        d.preview = [&](uint32_t p) { preview = p; };
        d.entered = [&] { ++entered; };
        d.accepted = [&](uint32_t a, long) { accepted = a, ++accepts; };
        d.canceled = [&](long) { ++cancels; };
        return color_dialog_special(m, d);
    };
    m.push(dialog(0x800000), clock_ms);
    check(entered == 1 && m.text() == "Standby LED\nColor: #800000 | > Color 0 | Brightness 50",
          "ColorDialogSpecial on the grinder's standby colour #800000 [live]: hue 0, brightness 50: " + m.text());
    snapshot(out + "/editor-color.ppm");
    ui.turn(+24);
    check(has(m.text(), "> Color 120") && preview == 0x008000 && has(m.text(), "#008000"),
          "a detent is 5 degrees: 120 is green, previewed: " + m.text());
    ui.turn(-30);
    check(has(m.text(), "> Color white") && has(m.text(), "#808080"), "below 0 the slider's white: " + m.text());
    snapshot(out + "/editor-color-white.ppm");
    ui.turn(-3);
    check(has(m.text(), "> Color white"), "and stays there");
    ui.turn(+1);
    check(has(m.text(), "> Color 0"), "one up is red again");
    press(ui, Control::Bottom);
    check(has(m.text(), "> Brightness 50"), "the bottom button takes brightness: " + m.text());
    ui.turn(+30);
    check(has(m.text(), "> Brightness 100") && has(m.text(), "#ff0000"), "at most 100: " + m.text());
    ui.turn(-30);
    check(has(m.text(), "> Brightness 20") && has(m.text(), "#330000"), "at least 20: " + m.text());
    snapshot(out + "/editor-color-brightness.ppm");
    knob(ui);
    check(accepts == 1 && accepted == 0x330000 && !m.open(), "the release accepts it and leaves");
    m.push(dialog(0xd9d9d9), clock_ms);
    check(has(m.text(), "#d9d9d9") && has(m.text(), "Color white") && has(m.text(), "Brightness 85"),
          "the permanent colour #d9d9d9 [live] opens as white at 85: " + m.text());
    ui.turn(+5);
    press(ui, Control::Top);
    check(cancels == 1 && accepts == 1 && !m.open(), "the top button cancels, nothing accepted");
}

void times(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    int h = -1, mi = -1;
    m.push(edit_time(m, 14, 35, false, [&](int a, int b, long) { h = a, mi = b; }), clock_ms);
    check(m.text() == "Time: 14:35 focus 0", "EditTimeScreen: " + m.text());
    snapshot(out + "/editor-time.ppm");
    ui.turn(+20);
    check(has(m.text(), "23:35"), "hours stop at 23: " + m.text());
    press(ui, Control::Bottom);
    ui.turn(-9);
    press(ui, Control::Bottom);
    ui.turn(+1);
    check(m.text() == "Time: 23:06 focus 2", "tens of minutes at least 0, minutes 6: " + m.text());
    press(ui, Control::Bottom);
    check(has(m.text(), "focus 0"), "the bottom button goes round");
    knob(ui);
    check(h == 23 && mi == 6 && !m.open(), "the release confirms");
    m.push(edit_time(m, 0, 5, true, [&](int a, int b, long) { h = a, mi = b; }), clock_ms);
    check(m.text() == "Time: 00:05 AM focus 0", "with AM/PM: " + m.text());
    snapshot(out + "/editor-time-ampm.ppm");
    ui.turn(+13);
    check(has(m.text(), "13:05 PM"), "past 11 PM: " + m.text());
    long_press(ui);
    check(h == 13 && !m.open(), "a long press confirms too");

    int y = 0, mo = 0, d = 0;
    m.push(edit_date(m, 2023, 2, 30, [&](int a, int b, int c, long) { y = a, mo = b, d = c; }), clock_ms);
    check(m.text() == "Date: 29.02.2024 focus 0", "EditDateScreen: a year before 2024 opens as 2024; the 30th shown as the 29th: " + m.text());
    snapshot(out + "/editor-date.ppm");
    press(ui, Control::Bottom);
    press(ui, Control::Bottom);
    ui.turn(+200);
    check(has(m.text(), "2078"), "the year stops at 2078: " + m.text());
    ui.turn(-500);
    check(has(m.text(), "28.02.1970"), "and at 1970, its firstYear: " + m.text());
    snapshot(out + "/editor-date-year.ppm");
    knob(ui);
    check(y == 1970 && mo == 2 && d == 28 && !m.open(), "confirmed, the day clamped to February 1970's 28");
}

void popups(Ui& ui, const std::string& out) {
    Menus& m = ui.menus();
    int done = 0;
    m.push(success_popup(m, "Change Password successful", true, clock_ms, [&](long) { ++done; }), clock_ms);
    snapshot(out + "/editor-success.ppm");
    m.refresh(clock_ms);
    press(ui, Control::Top);
    knob(ui);
    m.refresh(clock_ms + 1999);
    check(m.open() && done == 0, "SuccessPopUp: no input, still there before 2 s");
    m.refresh(clock_ms + 2000);
    check(!m.open() && done == 1, "gone at 2 s (Style.successPopUpTimeout)");

    bool ready = false;
    done = 0;
    m.push(waiting_screen(m, "Connecting…", [&] { return ready; }, [&](long now) { ++done, m.leave_screen(now); }), clock_ms);
    snapshot(out + "/editor-waiting.ppm");
    m.refresh(clock_ms);
    check(m.open() && done == 0, "WaitingScreen waits");
    ready = true;
    m.refresh(clock_ms + 100);
    check(!m.open() && done == 1, "ready: confirmed, once");

    int confirmed = 0, left = 0;
    m.push(simple_info(m,
                       "Leave the password blank to make the grinder accessible to everyone. For effective protection, "
                       "use a password with at least 8 characters, including upper and lower case letters and numbers.",
                       true, [&](long) { ++confirmed; }),
           clock_ms);
    snapshot(out + "/editor-info.ppm");
    knob(ui);
    check(m.open() && confirmed == 0, "SimpleInfoScreen: a release does not confirm");
    ui.control(Control::Knob, Click::Single);
    check(!m.open() && confirmed == 1, "a single click does, and it leaves");
    SimpleInfo i;
    i.info = "Done";
    i.auto_close = true;
    i.auto_close_ms = 10000;
    i.left = [&](long) { ++left; };
    m.push(simple_info(m, i), clock_ms);
    m.refresh(clock_ms);
    m.refresh(clock_ms + 9999);
    check(m.open(), "auto close: not before 10 s");
    m.refresh(clock_ms + 10000);
    check(!m.open() && left == 1, "then it leaves");
}

}  // namespace

void editor_screens(Ui& ui, const std::string& out) {
    clock_ms += 10000;
    ui.update(state(2, idle_grind, no_routine), clock_ms);  // the time the menus are given
    regexes();
    strings(ui, out);
    colours(ui, out);
    times(ui, out);
    popups(ui, out);
    if (ui.menus().open()) ui.menus().leave_menu();
}

}  // namespace coffee::bench
