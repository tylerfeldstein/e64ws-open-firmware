#include "editors.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "screens.hpp"

namespace coffee {

namespace {

// ---- What the editors share. ----

// A Text whose content is data, not a sentence of the stock's: a key's character, the text typed, a figure. Drawn as
// coffee::text() draws.
lv_obj_t* raw_text(lv_obj_t* parent, const Font& font, const std::string& t, uint32_t colour = style::activeColor) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font.face, 0);
    lv_obj_set_style_text_letter_space(l, font.spacing, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(colour), 0);
    lv_label_set_text(l, t.c_str());
    return l;
}

lv_obj_t* rect(lv_obj_t* parent, int x, int y, int w, int h, uint32_t colour, lv_opa_t opa = style::full, int radius = 0) {
    lv_obj_t* r = box(parent);
    lv_obj_set_pos(r, x, y);
    lv_obj_set_size(r, w, h);
    lv_obj_set_style_bg_color(r, lv_color_hex(colour), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(r, opa, 0);
    lv_obj_set_style_radius(r, radius, 0);
    return r;
}

// A label's top for its text centred on CENTRE_Y, as Text.AlignVCenter in an item does.
void centre_y(lv_obj_t* l, const Font& f, int x, int centre_y) { lv_obj_set_pos(l, x, centre_y - f.face->line_height / 2); }

std::u32string decode(const std::string& s) {
    std::u32string out;
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        int n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        char32_t v = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
        ++i;
        for (; n > 0 && i < s.size(); --n, ++i) v = v << 6 | (static_cast<unsigned char>(s[i]) & 0x3F);
        out.push_back(v);
    }
    return out;
}

std::string encode(const std::u32string& s) {
    std::string out;
    for (const char32_t c : s) {
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else if (c < 0x800) {
            out.push_back(static_cast<char>(0xC0 | c >> 6));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | c >> 12));
            out.push_back(static_cast<char>(0x80 | (c >> 6 & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | c >> 18));
            out.push_back(static_cast<char>(0x80 | (c >> 12 & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c >> 6 & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

std::string one(char32_t c) { return encode(std::u32string(1, c)); }

// ---- The regular expressions of QRegularExpression, as far as the stock's patterns go. ----
//
// A backtracking matcher of the ECMAScript/PCRE subset the stock's patterns use: literals and escapes, ".", classes
// with ranges and \d \w \s, groups, (?:), (?=) and (?!), alternation, the quantifiers * + ? {n} {n,} {n,m} (lazy and
// possessive marks read and ignored: only whether there is a match counts), ^ and $. A match returns 2; a match that
// ran into the end of the text needing more returns 1, PCRE's partial match; else 0.
namespace rx {

struct Node {
    enum Kind { Seq, Alt, Atom, Start, End, Repeat, Look } kind;
    std::vector<std::unique_ptr<Node>> kids;
    bool any = false, negated = false;  // Atom: "." (any but a line feed), or a class
    std::vector<std::pair<char32_t, char32_t>> ranges;
    int min = 0, max = -1;  // Repeat
    bool negative = false;  // Look: (?!)
    explicit Node(Kind k) : kind(k) {}
    bool test(char32_t c) const {
        if (any) return c != U'\n';
        bool in = false;
        for (const auto& [a, b] : ranges) in = in || (c >= a && c <= b);
        return in != negated;
    }
};

class Parser {
public:
    explicit Parser(std::u32string p) : p_(std::move(p)) {}
    std::unique_ptr<Node> parse() {
        auto n = alt();
        if (i_ != p_.size()) ok = false;
        return n;
    }
    bool ok = true;

private:
    std::u32string p_;
    std::size_t i_ = 0;
    bool more() const { return i_ < p_.size(); }

    std::unique_ptr<Node> alt() {
        auto a = std::make_unique<Node>(Node::Alt);
        a->kids.push_back(seq());
        while (ok && more() && p_[i_] == U'|') {
            ++i_;
            a->kids.push_back(seq());
        }
        return a;
    }
    std::unique_ptr<Node> seq() {
        auto s = std::make_unique<Node>(Node::Seq);
        while (ok && more() && p_[i_] != U'|' && p_[i_] != U')') s->kids.push_back(quantified(atom()));
        return s;
    }
    static void escape_class(Node& n, char32_t e, bool& known) {
        known = true;
        switch (e) {
            case U'd': n.ranges.push_back({U'0', U'9'}); break;
            case U'w':
                n.ranges.push_back({U'a', U'z'});
                n.ranges.push_back({U'A', U'Z'});
                n.ranges.push_back({U'0', U'9'});
                n.ranges.push_back({U'_', U'_'});
                break;
            case U's':
                for (char32_t c : {U' ', U'\t', U'\n', U'\r', U'\f', U'\v'}) n.ranges.push_back({c, c});
                break;
            default: known = false;
        }
    }
    static char32_t escaped(char32_t e) {
        switch (e) {
            case U'n': return U'\n';
            case U't': return U'\t';
            case U'r': return U'\r';
            case U'f': return U'\f';
            case U'v': return U'\v';
            default: return e;
        }
    }
    std::unique_ptr<Node> atom() {
        const char32_t c = p_[i_++];
        if (c == U'(') {
            std::unique_ptr<Node> wrap;
            if (more() && p_[i_] == U'?') {
                ++i_;
                const char32_t k = more() ? p_[i_++] : 0;
                if (k == U'=' || k == U'!') {
                    wrap = std::make_unique<Node>(Node::Look);
                    wrap->negative = k == U'!';
                } else if (k != U':') {
                    ok = false;
                }
            }
            auto inner = alt();
            if (!more() || p_[i_] != U')') ok = false;
            else ++i_;
            if (!wrap) return inner;
            wrap->kids.push_back(std::move(inner));
            return wrap;
        }
        if (c == U'^') return std::make_unique<Node>(Node::Start);
        if (c == U'$') return std::make_unique<Node>(Node::End);
        auto a = std::make_unique<Node>(Node::Atom);
        if (c == U'.') {
            a->any = true;
        } else if (c == U'[') {
            if (more() && p_[i_] == U'^') a->negated = true, ++i_;
            bool first = true;
            while (more() && (p_[i_] != U']' || first)) {
                first = false;
                char32_t lo = p_[i_++];
                if (lo == U'\\' && more()) {
                    bool known;
                    escape_class(*a, p_[i_], known);
                    if (known) {
                        ++i_;
                        continue;
                    }
                    lo = escaped(p_[i_++]);
                }
                char32_t hi = lo;
                if (i_ + 1 < p_.size() && p_[i_] == U'-' && p_[i_ + 1] != U']') {
                    ++i_;
                    hi = p_[i_++];
                    if (hi == U'\\' && more()) hi = escaped(p_[i_++]);
                }
                a->ranges.push_back({lo, hi});
            }
            if (!more()) ok = false;
            else ++i_;
        } else if (c == U'\\') {
            if (!more()) {
                ok = false;
                return a;
            }
            const char32_t e = p_[i_++];
            bool known;
            escape_class(*a, e == U'D' ? U'd' : e == U'W' ? U'w' : e == U'S' ? U's' : e, known);
            if (known) a->negated = e == U'D' || e == U'W' || e == U'S';
            else a->ranges.push_back({escaped(e), escaped(e)});
        } else {
            a->ranges.push_back({c, c});
        }
        return a;
    }
    std::unique_ptr<Node> quantified(std::unique_ptr<Node> n) {
        if (!more()) return n;
        int lo = -1, hi = -1;
        const char32_t c = p_[i_];
        if (c == U'*') lo = 0, ++i_;
        else if (c == U'+') lo = 1, ++i_;
        else if (c == U'?') lo = 0, hi = 1, ++i_;
        else if (c == U'{') {
            std::size_t j = i_ + 1;
            auto number = [&](int& v) {
                const std::size_t from = j;
                v = 0;
                while (j < p_.size() && p_[j] >= U'0' && p_[j] <= U'9') v = v * 10 + static_cast<int>(p_[j++] - U'0');
                return j > from;
            };
            int a = 0, b = -1;
            if (!number(a)) return n;  // a literal "{"
            if (j < p_.size() && p_[j] == U',') {
                ++j;
                if (!number(b)) b = -1;
            } else {
                b = a;
            }
            if (j >= p_.size() || p_[j] != U'}') return n;
            i_ = j + 1;
            lo = a, hi = b;
        }
        if (lo < 0) return n;
        if (more() && (p_[i_] == U'?' || p_[i_] == U'+')) ++i_;
        auto r = std::make_unique<Node>(Node::Repeat);
        r->min = lo, r->max = hi;
        r->kids.push_back(std::move(n));
        return r;
    }
};

using K = std::function<int(std::size_t)>;

int match(const Node& n, const std::u32string& s, std::size_t pos, const K& k) {
    switch (n.kind) {
        case Node::Seq: {
            std::function<int(std::size_t, std::size_t)> step = [&](std::size_t i, std::size_t p) -> int {
                if (i == n.kids.size()) return k(p);
                return match(*n.kids[i], s, p, [&](std::size_t q) { return step(i + 1, q); });
            };
            return step(0, pos);
        }
        case Node::Alt: {
            int best = 0;
            for (const auto& kid : n.kids) {
                best = std::max(best, match(*kid, s, pos, k));
                if (best == 2) break;
            }
            return best;
        }
        case Node::Atom:
            if (pos >= s.size()) return 1;  // the text ends where a character is wanted: partial
            return n.test(s[pos]) ? k(pos + 1) : 0;
        case Node::Start: return pos == 0 ? k(pos) : 0;
        case Node::End: return pos == s.size() ? k(pos) : 0;
        case Node::Repeat: {
            std::function<int(int, std::size_t)> rep = [&](int count, std::size_t p) -> int {
                int best = 0;
                if (n.max < 0 || count < n.max) {
                    best = match(*n.kids[0], s, p, [&](std::size_t q) -> int {
                        if (q == p && count + 1 >= n.min) return k(q);  // no progress: no more rounds
                        return rep(count + 1, q);
                    });
                    if (best == 2) return 2;
                }
                if (count >= n.min) best = std::max(best, k(p));
                return best;
            };
            return rep(0, pos);
        }
        case Node::Look: {
            const int r = match(*n.kids[0], s, pos, [](std::size_t) { return 2; });
            if (n.negative) return r == 2 ? 0 : k(pos);
            if (r == 2) return k(pos);
            if (r == 1) return k(pos) > 0 ? 1 : 0;
            return 0;
        }
    }
    return 0;
}

}  // namespace rx

// ---- EditStringScreen.qml ----

constexpr const char* keyboardConfirm = "Confirm-26x40px_white";
constexpr const char* keyboardCursorLeft = "Step-Back-26x40px_white";
constexpr const char* keyboardDelete = "Delete-26x40px_white";
constexpr const char* keyboardLetters = "Characters-26x40px_white";
constexpr const char* keyboardLettersCaps = "Characters-CAPS-26x40px_white";
constexpr const char* keyboardLineEnd = "JumptoEnd-26x40px_white";
constexpr const char* keyboardNumbers = "Numbers-26x40px_white";
constexpr const char* keyboardShowCharacters = "View-26x40px_white";
constexpr const char* keyboardSpecialChars = "SpecialCharacters-26x40px_white";

// impl's character sets, each a list of rows, the first drawn right-aligned on the action row's line.
using CharSet = std::vector<std::u32string>;
const CharSet charSetNumbers{U"", U"1234567890"};
const CharSet charSetLowerCaseLetters{U"", U"abcdefghijklmn", U"opqrstuvwxyz"};
const CharSet charSetUpperCaseLetters{U"", U"ABCDEFGHIJKLMN", U"OPQRSTUVWXYZ"};
const CharSet charSetSpecialChars{U"#\"!$", U"%&'()*+,-./:;<", U"=>?@[\\]^_`{|}~"};
const CharSet charSetIp4address{U"", U".1234567890"};
const CharSet charSetHostnameNumbers{U"", U"1234567890", U".-"};

std::vector<const CharSet*> layout_of(EditString::Layout l) {
    switch (l) {
        case EditString::DigitsOnly: return {&charSetNumbers};
        case EditString::DigitsAndUpperCase: return {&charSetUpperCaseLetters, &charSetNumbers};
        case EditString::Ip4Address: return {&charSetIp4address};
        case EditString::Hostname: return {&charSetLowerCaseLetters, &charSetHostnameNumbers};
        default: return {&charSetUpperCaseLetters, &charSetLowerCaseLetters, &charSetNumbers, &charSetSpecialChars};
    }
}

// impl.umlauts(): "de, es, fr, it, pt".
std::u32string umlauts(char32_t c) {
    switch (c) {
        case U'a': return U"aäãáàâ";
        case U'A': return U"AÄÃÁÀÂ";
        case U'c': return U"cç";
        case U'C': return U"CÇ";
        case U'e': return U"eëéèê";
        case U'E': return U"EËÉÈÊ";
        case U'i': return U"iïíìî";
        case U'I': return U"IÏÍÌÎ";
        case U'n': return U"nñ";
        case U'N': return U"NÑ";
        case U'o': return U"oöóòôœ";
        case U'O': return U"OÖÓÒÔŒ";
        case U's': return U"sß";
        case U'u': return U"uüúùû";
        case U'U': return U"UÜÚÙÛ";
        case U'y': return U"yÿ";
        case U'Y': return U"YŸ";
        case U'?': return U"?¿";
        case U'!': return U"!¡";
        default: return U"";
    }
}

constexpr int c_NO_MATCH = 0, c_PARTIAL_MATCH = 1, c_FULL_MATCH = 2;
constexpr long flash_ms = 200;  // idFlashTimer.interval

struct EditStringPage : Menus::Page {
    EditStringPage(Menus& m, EditString e)
        : Page(m), e(std::move(e)), layout(layout_of(this->e.layout)), charset(layout[0]) {
        cur = decode(this->e.text);  // onTextChanged
        cursor = static_cast<int>(cur.size());
        show_characters = !this->e.password_mode;
        // Component.onCompleted
        column = 0;
        row = 2;
        update_colour();
    }

    // State, as impl's.
    EditString e;
    std::vector<const CharSet*> layout;
    const CharSet* charset;
    int charset_idx = 0;
    std::u32string cur;
    int cursor = 0;
    int row = -1, column = -1, hidden_row = 0, hidden_col = 0;
    bool show_characters = true;
    bool umlauts_visible = false;
    int umlaut_index = 0;
    uint32_t line_colour = style::activeColor;
    long flash_until = -1;  // the flash timer, running until then
    lv_obj_t* holder = nullptr;

    // actionRow's children: Confirm, ShowCharacters (visible: passwordMode), Delete, CursorLeft, CursorLeft mirrored
    // (right), LineEnd.
    static constexpr int action_count = 6, action_backspace = 2;
    bool action_visible(int i) const { return i != 1 || e.password_mode; }
    int row_length(int r) const { return r == 0 ? action_count : static_cast<int>((*charset)[static_cast<std::size_t>(r - 1)].size()); }
    int rows() const { return 1 + static_cast<int>(charset->size()); }
    static int mod(int n, int m) { return ((n % m) + m) % m; }

    char32_t current_char() const {
        if (row > 0 && column >= 0 && column < row_length(row)) return (*charset)[static_cast<std::size_t>(row - 1)][static_cast<std::size_t>(column)];
        return 0;
    }
    std::u32string current_umlauts() const { return umlauts(current_char()); }
    bool current_has_umlauts() const { return e.layout == EditString::Full && !current_umlauts().empty(); }

    int check_allowed(const std::u32string& t) const {
        if (e.size_max >= 0 && static_cast<int>(encode(t).size()) > e.size_max) return c_NO_MATCH;  // checkTextByteSize
        if (e.chars_max >= 0 && static_cast<int>(t.size()) > e.chars_max) return c_NO_MATCH;          // ours, the same way
        if (e.regex == ".*") return c_FULL_MATCH;
        return regex_match(e.regex, encode(t));
    }
    void update_colour() {  // textLine_updateColorFromRegexMatch
        if (e.regex == ".*") {
            line_colour = style::activeColor;
            return;
        }
        const int r = check_allowed(cur);
        line_colour = r == c_FULL_MATCH ? style::selectionColor : r == c_PARTIAL_MATCH ? style::activeColor : style::errorColor;
    }
    void flash_red(long now) {  // textLineFlashRed
        line_colour = style::errorColor;
        flash_until = now + flash_ms;
    }
    bool final_check(long now) {  // finalRegExCheck
        if (e.allow_non_matching_confirm || check_allowed(cur) == c_FULL_MATCH) return true;
        flash_red(now);
        return false;
    }

    void charset_next() {
        charset_idx = mod(charset_idx + 1, static_cast<int>(layout.size()));
        charset = layout[static_cast<std::size_t>(charset_idx)];
    }
    void next_charset_first_key() {  // editor_nextCharSet_andRepositionSelectorToFirstKey
        charset_next();
        row = !(*charset)[0].empty() ? 1 : 2;
        column = 0;
        hidden_row = row, hidden_col = column;
    }
    void putc(char32_t c, long now) {  // editor_putc: it writes over the character at the cursor
        std::u32string t = cur.substr(0, static_cast<std::size_t>(cursor)) + c;
        if (cursor + 1 < static_cast<int>(cur.size())) t += cur.substr(static_cast<std::size_t>(cursor + 1));
        if (check_allowed(t) == c_NO_MATCH && !e.allow_non_matching_write) return flash_red(now);
        cur = t;
        cursor += 1;
        update_colour();
    }
    void backspace() {  // editor_backspace: the character at the cursor, else the last
        int del = cursor;
        if (cursor >= static_cast<int>(cur.size())) del = static_cast<int>(cur.size()) - 1;
        if (del >= 0) cur.erase(static_cast<std::size_t>(del), 1);
        if (cursor > 0) cursor -= 1;
        update_colour();  // onCurrentTextChanged
    }
    void confirm(long now) {  // textEdited; the screen then leaves (see editors.hpp)
        const auto edited = e.edited;
        const std::string result = encode(cur);
        m.leave_screen(now);
        if (edited) edited(result, now);
    }
    // Returns false when the screen is gone.
    bool trigger(int action, long now) {
        switch (action) {
            case 0:
                if (final_check(now)) {
                    confirm(now);
                    return false;
                }
                break;
            case 1:
                if (e.password_mode) show_characters = !show_characters;
                break;
            case 2: backspace(); break;
            case 3:
                if (cursor > 0) cursor -= 1;
                break;
            case 4:
                if (cursor < static_cast<int>(cur.size()) - 1) cursor += 1;
                break;
            case 5: cursor = static_cast<int>(cur.size()); break;
        }
        return true;
    }
    void move_selector(int offset) {  // editor_moveSelector
        int r = row, c = column;
        auto unavailable = [&](int rr, int cc) { return rr == 0 && !action_visible(cc); };
        while (offset < 0) {
            c -= 1;
            if (c < 0) {
                do r = mod(r - 1, rows());
                while (row_length(r) == 0);
                c = row_length(r) - 1;
            }
            if (!unavailable(r, c)) offset += 1;
        }
        while (offset > 0) {
            c += 1;
            if (c >= row_length(r)) {
                do r = mod(r + 1, rows());
                while (row_length(r) == 0);
                c = 0;
            }
            if (!unavailable(r, c)) offset -= 1;
        }
        row = r, column = c, hidden_row = r, hidden_col = c;
    }

    void rotated(int offset, long) override {
        if (umlauts_visible) {  // umlautIndex_increment
            const int count = static_cast<int>(current_umlauts().size());
            int i = umlaut_index + offset;
            if (i < -1) i = count - 1;
            else if (i >= count) i = -1;
            umlaut_index = i;
        } else {
            move_selector(offset);
        }
        draw();
    }
    void released(bool, long now) override {
        if (umlauts_visible) {  // umlaut_click
            const auto u = current_umlauts();
            if (umlaut_index >= 0 && umlaut_index < static_cast<int>(u.size())) {
                putc(u[static_cast<std::size_t>(umlaut_index)], now);
                umlauts_visible = false;
            } else if (umlaut_index == -1) {
                umlauts_visible = false;  // its back key
            }
        } else if (row > 0) {  // editor_click
            putc(current_char(), now);
        } else if (column >= 0) {
            if (!trigger(column, now)) return;
            if (flash_until < 0) update_colour();
        }
        draw();
    }
    void long_pressed(long now) override {
        if (row == 0 && column == action_backspace) {
            cur.clear();
            cursor = 0;
            update_colour();
        } else if (final_check(now)) {
            return confirm(now);
        }
        draw();
    }
    void top(long now) override {
        const auto left = e.left;
        m.leave_screen(now);
        if (left) left(now);
    }
    void bottom(long) override {
        if (current_has_umlauts()) {
            if (umlauts_visible) {
                umlauts_visible = false;
                next_charset_first_key();
            } else {
                umlaut_index = 0;
                umlauts_visible = true;
            }
        } else {
            next_charset_first_key();
        }
        draw();
    }
    void refresh(long now) override {
        if (flash_until >= 0 && now >= flash_until) {
            flash_until = -1;
            update_colour();
            draw();
        }
    }

    void build() override {
        make_root();
        draw();
    }
    // Everything drawn again from the state: nothing on this screen moves by animation.
    void draw() {
        if (holder) lv_obj_delete(holder);
        holder = box(root);
        lv_obj_set_size(holder, 480, 320);
        const Font& f = s.settingsEntryFont;

        // ButtonConfiguration: Back on top, no bottom icon; in its place the column of the character sets' pages at
        // (16, 190), spacing −20, each 26 × 40, the page in use in the selection colour.
        ButtonConfiguration buttons;
        buttons.build(holder, s, icons::buttonBack, nullptr);
        {
            const bool full = e.layout == EditString::Full, host = e.layout == EditString::Hostname,
                       digits_upper = e.layout == EditString::DigitsAndUpperCase;
            const bool has_umlauts = current_has_umlauts();
            struct Page_ {
                bool visible;
                const char* icon;  // null: the "âñß" text
                bool selected;
            };
            const bool numbers = charset == &charSetNumbers || charset == &charSetHostnameNumbers;
            const Page_ pages[] = {
                {full || digits_upper, keyboardLettersCaps, charset == &charSetUpperCaseLetters && !umlauts_visible},
                {full && charset == &charSetUpperCaseLetters && has_umlauts, nullptr, umlauts_visible},
                {full || host, keyboardLetters, charset == &charSetLowerCaseLetters && !umlauts_visible},
                {full && charset == &charSetLowerCaseLetters && has_umlauts, nullptr, umlauts_visible},
                {full || host || digits_upper, keyboardNumbers, numbers},
                {full, keyboardSpecialChars, charset == &charSetSpecialChars && !umlauts_visible},
                {full && charset == &charSetSpecialChars && has_umlauts, nullptr, umlauts_visible},
            };
            if (full || host || digits_upper) {
                int y = 220 - 30;
                for (const auto& p : pages) {
                    if (!p.visible) continue;
                    const uint32_t colour = p.selected ? style::selectionColor : style::activeColor;
                    if (p.icon) {
                        image(holder, s, p.icon, 8 + 8, y, style::full, colour);
                    } else {
                        // Text, scale 0.65, its baseline 8 above the item's bottom, 5 left of it.
                        lv_obj_t* t = raw_text(holder, f, "âñß", colour);
                        place_by_baseline(t, f, 8 + 8 - 5, y + 40 - 8);
                        lv_obj_update_layout(t);
                        lv_obj_set_style_transform_pivot_x(t, lv_obj_get_width(t) / 2, 0);
                        lv_obj_set_style_transform_pivot_y(t, lv_obj_get_height(t) / 2, 0);
                        lv_obj_set_style_transform_scale(t, 166, 0);
                    }
                    y += 40 - 20;
                }
            }
        }

        // titleLine with a headline, at (80, 100), 320 × 28: the title in capitals, its baseline 8 above the bottom,
        // and a 2 px line at y 26, both at half opacity.
        if (e.with_headline) {
            std::string caps = e.title;
            for (auto& c : caps) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            lv_obj_t* t = coffee::text(holder, s.settingsHeadlineFont, caps);
            lv_obj_set_style_opa(t, style::inactiveOpacity, 0);
            place_by_baseline(t, s.settingsHeadlineFont, 80, 100 + 28 - 8);
            rect(holder, 80, 100 + 26, 320, 2, style::activeColor, style::inactiveOpacity);
        }
        // nameLine, at (80, 100), 32 high, spacing 8: the title icon, and the title when there is no headline.
        {
            int x = 80;
            if (e.title_icon && *e.title_icon) {
                image(holder, s, e.title_icon, x, 100, style::inactiveOpacity);
                x += 32 + 8;
            }
            if (!e.with_headline) {
                lv_obj_t* t = coffee::text(holder, f, e.title);
                lv_obj_set_style_opa(t, style::inactiveOpacity, 0);
                centre_y(t, f, x, 100 + 16);
            }
        }

        // idTextLine, a Flow at (80, 150), 320 wide: the characters before the cursor, the cursor's 26 × 30 with its
        // character centred and a 2 px line at y 28, the characters after; dots of 10 at y 7, 8 apart, in password mode.
        {
            const int spacing = show_characters ? 0 : 8;
            int x = 0, y = 0, line_h = 0;
            auto place = [&](int w, int h) {
                if (x > 0 && x + w > 320) {
                    x = 0;
                    y += line_h + spacing;
                    line_h = 0;
                }
                const int px = x;
                x += w + spacing;
                line_h = std::max(line_h, h);
                return std::pair<int, int>{80 + px, 150 + y};
            };
            const int text_h = f.face->line_height;
            auto dots = [&](int n) {
                if (n <= 0) return;  // an empty Row is 0 wide: not placed
                const auto [px, py] = place(n * 10 + (n - 1) * 8, 17);
                for (int i = 0; i < n; ++i) rect(holder, px + i * 18, py + 7, 10, 10, line_colour, style::full, 5);
            };
            auto chars = [&](std::size_t from, std::size_t to) {
                for (std::size_t i = from; i < to && i < cur.size(); ++i) {
                    const std::string c = one(cur[i]);
                    const auto [px, py] = place(advance_width(f, c), text_h);
                    lv_obj_set_pos(raw_text(holder, f, c, line_colour), px, py);
                }
            };
            const std::size_t at = static_cast<std::size_t>(cursor);
            if (show_characters) chars(0, at);
            else dots(cursor);
            {
                const auto [px, py] = place(26, 30);
                if (show_characters && at < cur.size()) {
                    lv_obj_t* c = raw_text(holder, f, one(cur[at]), line_colour);
                    lv_obj_set_width(c, 26);
                    lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_CENTER, 0);
                    lv_obj_set_pos(c, px, py);
                } else if (!show_characters && at < cur.size()) {
                    rect(holder, px + 8, py + 7, 10, 10, line_colour, style::full, 5);
                }
                rect(holder, px, py + 28, 26, 2, line_colour);
            }
            if (show_characters) chars(at + 1, cur.size());
            else dots(static_cast<int>(cur.size()) - cursor - 1);
        }

        // actionRow at (58, 200): its keys 26 × 40, the selected one whole, the others at half opacity; the key that
        // shows the characters in the selection colour while they show.
        {
            const char* action_icons[action_count] = {keyboardConfirm, keyboardShowCharacters, keyboardDelete,
                                                      keyboardCursorLeft, keyboardCursorLeft, keyboardLineEnd};
            int x = 58;
            for (int i = 0; i < action_count; ++i) {
                if (!action_visible(i)) continue;
                const bool selected = i == 1 && show_characters;
                const bool active = row == 0 && column == i;
                lv_obj_t* k = image(holder, s, action_icons[i], x, 200, active ? style::full : style::inactiveOpacity,
                                    selected ? style::selectionColor : style::activeColor);
                if (i == 4) {  // mirror: true, drawn as a half turn, the arrow being level
                    lv_obj_set_style_transform_pivot_x(k, 13, 0);
                    lv_obj_set_style_transform_pivot_y(k, 20, 0);
                    lv_image_set_rotation(k, 1800);
                }
                x += 26;
            }
        }
        // idKeyRows: a Column at (58, 200) of the set's rows, 40 high; the first right-aligned to 364 (after an item 1
        // wide), the others from 0; each key 26 × 40, its character centred, whole when it is the selected one.
        for (int r = 0; r < static_cast<int>(charset->size()); ++r) {
            const std::u32string& keys = (*charset)[static_cast<std::size_t>(r)];
            const int n = static_cast<int>(keys.size());
            const int x0 = 58 + (r == 0 ? 364 - (1 + 26 * n) + 1 : 0);
            for (int k = 0; k < n; ++k) {
                const bool active = row == r + 1 && column == k;
                lv_obj_t* l = raw_text(holder, f, one(keys[static_cast<std::size_t>(k)]));
                lv_obj_set_width(l, 26);
                lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
                centre_y(l, f, x0 + 26 * k, 200 + 40 * r + 20);
                lv_obj_set_style_opa(l, active ? style::full : style::inactiveOpacity, 0);
            }
        }
        // idUmlautsItem: at the selected key's centre, kept 10 from the screen's right and bottom edges; a black
        // rectangle, a white border of 4 and radius 6, round a Row of a 2 × 2 spacer, the back key (scaled 0.8) and
        // the character's variants, each 26 × 40.
        if (umlauts_visible && row > 0) {
            const auto u = current_umlauts();
            const int n = static_cast<int>(u.size());
            const int first_x = 58 + (row == 1 ? 364 - (1 + 26 * row_length(1)) + 1 : 0);
            const int key_x = first_x + 26 * column + 13, key_y = 200 + 40 * (row - 1) + 20;
            const int w = 2 + 26 + 26 * n, h = 40;
            const int x = std::min(key_x, 480 - w - 10), y = std::min(key_y, 320 - h - 10);
            lv_obj_t* back = rect(holder, x, y, w, h, 0x000000);
            lv_obj_set_style_border_width(back, 4, 0);
            lv_obj_set_style_border_color(back, lv_color_hex(style::activeColor), 0);
            lv_obj_set_style_radius(back, 6, 0);
            lv_obj_t* b = image(holder, s, icons::buttonBack, x + 2 + 13 - 20, y, umlaut_index == -1 ? style::full : style::inactiveOpacity);
            lv_obj_set_style_transform_pivot_x(b, 20, 0);
            lv_obj_set_style_transform_pivot_y(b, 20, 0);
            lv_image_set_scale(b, 205);
            for (int k = 0; k < n; ++k) {
                lv_obj_t* l = raw_text(holder, f, one(u[static_cast<std::size_t>(k)]));
                lv_obj_set_width(l, 26);
                lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
                centre_y(l, f, x + 2 + 26 + 26 * k, y + 20);
                lv_obj_set_style_opa(l, k == umlaut_index ? style::full : style::inactiveOpacity, 0);
            }
        }
    }

    // For the checks: the title, the text (dots in password mode while hidden) with the cursor in [ ], the line's
    // colour, the selected key.
    std::string text() const override {
        std::string shown;
        for (std::size_t i = 0; i <= cur.size(); ++i) {
            const std::string c = i < cur.size() ? (show_characters ? one(cur[i]) : "*") : " ";
            if (static_cast<int>(i) == cursor) shown += "[" + c + "]";
            else if (i < cur.size()) shown += c;
        }
        static const char* actions[action_count] = {"confirm", "show", "delete", "left", "right", "end"};
        std::string key = row == 0 ? actions[column] : one(current_char());
        char colour[16];
        std::snprintf(colour, sizeof colour, "#%06x", static_cast<unsigned>(line_colour));
        std::string t = e.title + ": " + shown + " " + colour + " > " + key;
        if (umlauts_visible) {
            const auto u = current_umlauts();
            t += " umlauts " + encode(u) + " > " + (umlaut_index < 0 ? std::string("back") : one(u[static_cast<std::size_t>(umlaut_index)]));
        }
        return t;
    }
};

// ---- ColorDialogSpecial.qml, with ColorEditorHsv (libNgxUi.so, a QColor and its HSV) ----

// QColor's HSV in the units ColorEditorHsv gives them: hue 0 to 360 (−1 × 360 for a grey, QColor's hue −1),
// saturation and value 0 to 100. Its getters multiply QColor's getHsvF by constants (ColorEditorHsv::hsvHue @0x2d895c)
// [firmware]; that they are 360, 100 and 100 is what the QML's sliders and Qt.hsva(hue / hsvHueMax, …) take
// [open: the constants not read].
struct Hsv {
    double h = -1, s = 0, v = 0;  // h in turns (−1 a grey), s and v 0 to 1
    static Hsv from_rgb(uint32_t rgb) {
        const double r = (rgb >> 16 & 0xFF) / 255.0, g = (rgb >> 8 & 0xFF) / 255.0, b = (rgb & 0xFF) / 255.0;
        const double mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
        Hsv c;
        c.v = mx;
        c.s = mx > 0 ? d / mx : 0;
        if (d <= 0) {
            c.h = -1;
        } else {
            double h = mx == r ? (g - b) / d : mx == g ? 2 + (b - r) / d : 4 + (r - g) / d;
            h /= 6;
            if (h < 0) h += 1;
            c.h = h;
        }
        return c;
    }
    uint32_t rgb() const {
        double r = v, g = v, b = v;
        if (h >= 0 && s > 0) {
            const double hh = std::fmod(h, 1.0) * 6;
            const int i = static_cast<int>(std::floor(hh));
            const double fr = hh - i, p = v * (1 - s), q = v * (1 - s * fr), t = v * (1 - s * (1 - fr));
            switch (i % 6) {
                case 0: r = v, g = t, b = p; break;
                case 1: r = q, g = v, b = p; break;
                case 2: r = p, g = v, b = t; break;
                case 3: r = p, g = q, b = v; break;
                case 4: r = t, g = p, b = v; break;
                default: r = v, g = p, b = q;
            }
        }
        auto byte = [](double x) { return static_cast<uint32_t>(std::lround(std::clamp(x, 0.0, 1.0) * 255)); };
        return byte(r) << 16 | byte(g) << 8 | byte(b);
    }
};

// JavaScript's %, whose result takes the sign of the dividend.
long js_mod(long a, long m) { return a % m; }

struct ColorDialogPage : Menus::Page {
    ColorDialogPage(Menus& m, ColorDialog d) : Page(m), d(std::move(d)) {}
    ~ColorDialogPage() override {
        if (!done && d.about_to_leave) d.about_to_leave();
    }

    static constexpr double whiteSliderPosThrPct = 0.1;
    static constexpr int slider0ValueForWhite = -static_cast<int>(whiteSliderPosThrPct * 360.0) / 2;  // −18
    static constexpr int slider2ValueMin = 20, slider2ValueMax = 100;
    static constexpr int cMODE_COLOR = 0, cMODE_BRIGHTNESS = 1, cMODE_COUNT = 2;

    ColorDialog d;
    Hsv editor;  // idColorEditorHsv
    uint32_t current = 0;
    double slider0 = 0, slider2 = 0;  // the sliders' values, within their from and to
    int mode = cMODE_COLOR;
    std::string hue_text = "A", value_text = "B";
    bool done = false;
    ScrollIndicator scroll;
    lv_obj_t* holder = nullptr;

    double hue() const { return editor.h * 360; }       // hsvHue
    double value() const { return editor.v * 100; }     // hsvValue
    static long quantize_hue(double h) {                // quantizeSliderHsvHue: −18, or 0 to 360 by 5
        if (std::lround(h) < 0) return slider0ValueForWhite;
        return js_mod(std::lround(h / 5.0) * 5, 361);
    }
    static long quantize_value(double v) {              // quantizeSliderHsvValue: 20 to 100 by 5
        if (std::lround(v) < slider2ValueMin) return slider2ValueMin;
        if (std::lround(v) > slider2ValueMax) return slider2ValueMax;
        return js_mod(std::lround(v / 5.0) * 5, 101);
    }
    // The colour changed: onCurrentColorChanged → processColorChange.
    void colour_changed() {
        const uint32_t c = editor.rgb();
        if (c == current) return;
        current = c;
        process_colour();
    }
    void process_colour() {
        if (d.preview) d.preview(current);
        const long q = quantize_hue(slider0);
        hue_text = q == slider0ValueForWhite ? "white" : std::to_string(q);
        value_text = std::to_string(quantize_value(slider2));
    }
    void slider0_changed(double v) {  // processSlider0ValueChange
        if (v < 0.0) {
            editor = Hsv{editor.h, 0.0, quantize_value(slider2) / 100.0};
        } else {
            editor.h = quantize_hue(v) / 360.0;
            editor.s = 1.0;
            editor.v = slider2 / 100.0;
        }
        colour_changed();
    }
    void slider2_changed(double v) {  // processSlider2ValueChange
        editor.v = v / 100.0;
        colour_changed();
    }
    void set_slider0(double v) {
        v = std::clamp(v, -whiteSliderPosThrPct * 360.0, 360.0);
        if (v == slider0) return;
        slider0 = v;
        slider0_changed(v);
    }
    void set_slider2(double v) {
        v = std::clamp(v, 0.0, 100.0);
        if (v == slider2) return;
        slider2 = v;
        slider2_changed(v);
    }

    void build() override {
        // Component.onCompleted
        editor = Hsv::from_rgb(d.config_color);
        current = editor.rgb();
        {
            const long h = js_mod(std::lround(hue() / 5.0) * 5, 361);
            editor.h = h / 360.0;  // −360 stays −1, a grey's
        }
        editor.v = js_mod(std::lround(value() / 5.0) * 5, 101) / 100.0;
        slider2 = static_cast<double>(quantize_value(value()));
        if (editor.s * 100 < 50.0) {
            editor.s = 0.0;
            slider0 = static_cast<double>(quantize_hue(slider0ValueForWhite));
        } else {
            editor.s = 1.0;
            slider0 = static_cast<double>(quantize_hue(hue()));
        }
        slider0_changed(slider0);
        slider2_changed(slider2);
        process_colour();
        mode = cMODE_COLOR;
        if (d.entered) d.entered();
        if (d.preview) d.preview(current);

        make_root();
        ButtonConfiguration buttons;
        buttons.build(root, s, icons::buttonBack, icons::buttonStepIteration);
        scroll.build(root);
        draw();
    }
    void rotated(int offset, long) override {
        if (mode == cMODE_COLOR) {
            const long old = quantize_hue(slider0);
            if (old >= 360) {
                if (offset < 0) set_slider0(static_cast<double>(quantize_hue(old + offset * 5)));
            } else if (old > 0 && old < 360) {
                set_slider0(static_cast<double>(quantize_hue(old + offset * 5)));
            } else if (old == 0) {
                if (offset > 0) set_slider0(static_cast<double>(quantize_hue(old + offset * 5)));
                else if (offset < 0) set_slider0(slider0ValueForWhite);
            } else if (old == slider0ValueForWhite) {
                if (offset > 0) set_slider0(0);
            } else {
                set_slider0(slider0ValueForWhite / 2.0);
            }
        } else {
            set_slider2(static_cast<double>(quantize_value(slider2 + offset * 5)));
        }
        draw();
    }
    void released(bool, long now) override {
        done = true;
        const auto accepted = d.accepted;
        const uint32_t c = current;
        m.leave_screen(now);
        if (accepted) accepted(c, now);
    }
    void top(long now) override {
        done = true;
        const auto canceled = d.canceled;
        m.leave_screen(now);
        if (canceled) canceled(now);
    }
    void bottom(long) override {
        if (mode == cMODE_COLOR) {
            mode = cMODE_BRIGHTNESS;
            slider2_changed(slider2);
        } else {
            mode = cMODE_COLOR;
            slider0_changed(slider0);
        }
        draw();
    }

    // A vertical QtQuick.Controls 2 Slider of the QML's, its custom background filling it: 40 wide, from y 10 to
    // 310, its value's place at visualPosition (1 − position, the top its "to") × (availableHeight + 4), the
    // Default style's padding of 6 taken from its height [open: the style's padding not read].
    void slider(int x, double v, double from, double to, bool selected, bool hue_gradient) {
        const int y = 10, w = 40, h = 300, padding = 6;
        const double position = (v - from) / (to - from), visual = 1.0 - position;
        const uint32_t edge = selected ? 0xFFFFFF : 0x808080;
        lv_obj_t* bg = rect(holder, x, y, w, h, 0x000000, style::full, 6);
        lv_obj_set_style_clip_corner(bg, true, 0);
        if (!selected) {
            const int fill = static_cast<int>(std::lround(position * h));
            lv_obj_t* f = rect(bg, 0, h - fill, w, fill, 0x808080, style::full, 6);
            lv_obj_set_style_border_width(f, 2, 0);
            lv_obj_set_style_border_color(f, lv_color_hex(edge), 0);
        } else if (hue_gradient) {
            // Red, magenta, blue, cyan, green, yellow, red over the top 90 %, white below.
            const uint32_t stops[] = {0xFF0000, 0xFF00FF, 0x0000FF, 0x00FFFF, 0x00FF00, 0xFFFF00, 0xFF0000};
            const double span = (1.0 - whiteSliderPosThrPct) * h;
            for (int i = 0; i < 6; ++i) {
                const int a = static_cast<int>(std::lround(span * i / 6)), b = static_cast<int>(std::lround(span * (i + 1) / 6));
                lv_obj_t* g = rect(bg, 0, a, w, b - a, stops[i]);
                lv_obj_set_style_bg_grad_color(g, lv_color_hex(stops[i + 1]), 0);
                lv_obj_set_style_bg_grad_dir(g, LV_GRAD_DIR_VER, 0);
            }
            const int white = static_cast<int>(std::lround(span));
            rect(bg, 0, white, w, h - white, 0xFFFFFF);
        } else {
            // The colour at full brightness at the top, black at the bottom.
            lv_obj_t* g = rect(bg, 0, 0, w, h, Hsv{editor.h, editor.s, 1.0}.rgb());
            lv_obj_set_style_bg_grad_color(g, lv_color_hex(0x000000), 0);
            lv_obj_set_style_bg_grad_dir(g, LV_GRAD_DIR_VER, 0);
        }
        lv_obj_t* border = box(holder);
        lv_obj_set_pos(border, x, y);
        lv_obj_set_size(border, w, h);
        lv_obj_set_style_radius(border, 6, 0);
        lv_obj_set_style_border_width(border, 2, 0);
        lv_obj_set_style_border_color(border, lv_color_hex(edge), 0);
        // handle: 50 × 8, radius 4, black with the edge's border, centred on the slider.
        const int hy = static_cast<int>(std::lround(visual * (h - 2 * padding + 8 / 2.0)));
        lv_obj_t* handle = rect(holder, x + padding + (w - 2 * padding) / 2 - 25, y + hy, w + 10, 8, 0x000000, style::full, 4);
        lv_obj_set_style_border_width(handle, 2, 0);
        lv_obj_set_style_border_color(handle, lv_color_hex(edge), 0);
    }

    void draw() {
        scroll.set(mode, cMODE_COUNT, -1, false);
        if (holder) lv_obj_delete(holder);
        holder = box(root);
        lv_obj_set_size(holder, 480, 320);
        lv_obj_move_to_index(holder, 0);
        const Font& f = s.settingsEntryFont;
        // idTitleRow at (80, 30): the title, its baseline 30 below, whole and white.
        place_by_baseline(coffee::text(holder, f, d.title), f, 80, 30 + 30);
        // idPreviewColor at (80, 115), 100 × 50, radius 6.
        rect(holder, 80, 140 - 25, 100, 50, current, style::full, 6);
        // idColValue at (80, 190), spacing 8: the names of the two; the selected one whole and white, the other at
        // half opacity; the values right-aligned 20 left of the first slider, on their names' lines.
        const int line = f.face->line_height;
        const int slider0_x = 480 - (80 + (40 + 20)) - 40, slider2_x = 480 - 80 - 40;
        const std::string names[2] = {"Color", "Brightness"};
        const std::string values[2] = {hue_text, value_text};
        for (int i = 0; i < 2; ++i) {
            const bool on = mode == i;
            const int y = 140 + 50 + i * (line + 8);
            lv_obj_t* n = coffee::text(holder, f, names[i]);
            lv_obj_set_pos(n, 80, y);
            lv_obj_set_style_opa(n, on ? style::full : style::inactiveOpacity, 0);
            lv_obj_t* v = raw_text(holder, f, values[i]);
            lv_obj_set_style_opa(v, on ? style::full : style::inactiveOpacity, 0);
            lv_obj_set_pos(v, slider0_x - 20 - advance_width(f, values[i]), y);
        }
        slider(slider0_x, slider0, -whiteSliderPosThrPct * 360.0, 360.0, mode == cMODE_COLOR, true);
        slider(slider2_x, slider2, 0.0, 100.0, mode == cMODE_BRIGHTNESS, false);
    }
    std::string text() const override {
        char c[16];
        std::snprintf(c, sizeof c, "#%06x", static_cast<unsigned>(current));
        return d.title + ": " + c + " | " + (mode == cMODE_COLOR ? "> " : "") + "Color " + hue_text + " | " +
               (mode == cMODE_BRIGHTNESS ? "> " : "") + "Brightness " + value_text;
    }
};

// ---- Spinner.qml with SpinnerItem.qml, as EditTimeScreen and EditDateScreen use them ----
//
// A column clipped to its WIDTH × 320 whose current item, 20 high, is at y 150, the others 40 apart (itemHeight 20,
// spacing 20), the smaller indices above; with the focus every item within the count is shown, the current whole and
// the others at half opacity; without it only the current, at half opacity. The texts are right-aligned and centred on
// the item's height in settingsNumberFont. The offset moves by Easing.OutBack over 300 ms when it has the focus.
struct SpinnerView {
    lv_obj_t* clip = nullptr;
    int width = 0;  // kept: LVGL lays an object out later, so its width reads 0 until then
    int count = 0;
    std::function<std::string(int)> label;
    void build(lv_obj_t* parent, int x, int width) {
        clip = box(parent);
        lv_obj_set_pos(clip, x, 0);
        lv_obj_set_size(clip, width, 320);
        this->width = width;
    }
    void draw(const Style& s, int offset, bool focus, int step) {
        lv_obj_clean(clip);
        lv_obj_t* column = box(clip);
        lv_obj_set_size(column, width, 320);
        const Font& f = s.settingsNumberFont;
        for (int i = offset - 5; i <= offset + 5; ++i) {
            if (i < 0 || i >= count) continue;
            const bool current = i == offset;
            if (!current && !focus) continue;
            const int y = 150 - (offset - i) * 40;
            // Right-aligned on the column's right edge; a text wider than the column runs out to the left, unwrapped.
            const std::string t = label(i);
            lv_obj_t* l = raw_text(column, f, t);
            centre_y(l, f, width - advance_width(f, t), y + 10);
            lv_obj_set_style_opa(l, current && focus ? style::full : style::inactiveOpacity, 0);
        }
        if (step != 0 && focus) {
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, column);
            lv_anim_set_exec_cb(&a, [](void* o, int32_t y) { lv_obj_set_y(static_cast<lv_obj_t*>(o), y); });
            lv_anim_set_values(&a, -step * 40, 0);
            lv_anim_set_duration(&a, style::menuMoveDuration);
            lv_anim_set_path_cb(&a, out_back);
            lv_anim_start(&a);
        }
    }
};

// What EditTimeScreen and EditDateScreen share: three spinners, the focus moved by the bottom button, the knob's
// release or long press confirming, the top button leaving; the icon at (80, 144) and the title at x 120, centred on
// the screen's height, both at half opacity.
struct ThreeSpinners : Menus::Page {
    ThreeSpinners(Menus& m, const char* icon, std::string title) : Page(m), icon(icon), title(std::move(title)) {}
    const char* icon;
    std::string title;
    int focus = 0;
    SpinnerView spinners[3];
    ScrollIndicator scroll;
    virtual int offset(int i) const = 0;
    virtual void layout() = 0;   // the spinners and the separators placed
    virtual void turn(int offset) = 0;
    virtual void confirm(long now) = 0;
    void base_build() {
        make_root();
        ButtonConfiguration buttons;
        buttons.build(root, s, icons::buttonBack, icons::buttonStepIteration);
        scroll.build(root);
        image(root, s, icon, 80, 144, style::inactiveOpacity);
        lv_obj_t* t = coffee::text(root, s.settingsEntryFont, title);
        lv_obj_set_style_opa(t, style::inactiveOpacity, 0);
        centre_y(t, s.settingsEntryFont, 120, 160);
        layout();
        draw(-1, 0);
    }
    void draw(int moved, int step) {
        for (int i = 0; i < 3; ++i) spinners[i].draw(s, offset(i), focus == i, i == moved ? step : 0);
        scroll.set(offset(focus), spinners[focus].count, -1, false);
    }
    void rotated(int off, long) override {
        const int before = offset(focus);
        turn(style::defaultSpinnerDirection * off);
        draw(focus, offset(focus) - before);
    }
    void released(bool, long now) override { confirm(now); }
    void long_pressed(long now) override { confirm(now); }
    void bottom(long) override {
        focus = (focus + 1) % 3;  // selectNext
        draw(-1, 0);
    }
};

struct EditTimePage : ThreeSpinners {
    EditTimePage(Menus& m, int h, int min, bool am_pm, std::function<void(int, int, long)> edited)
        : ThreeSpinners(m, icons::screenTime, "Time"), hours(std::clamp(h, 0, 23)), deca(std::clamp(min, 0, 59) / 10),
          minutes(std::clamp(min, 0, 59) % 10), use_am_pm(am_pm), edited(std::move(edited)) {}
    int hours, deca, minutes;
    bool use_am_pm;
    std::function<void(int, int, long)> edited;
    lv_obj_t* am_pm = nullptr;
    int offset(int i) const override { return i == 0 ? hours : i == 1 ? deca : minutes; }
    void turn(int o) override {
        if (focus == 0) hours = std::clamp(hours + o, 0, 23);
        else if (focus == 1) deca = std::clamp(deca + o, 0, 5);
        else minutes = std::clamp(minutes + o, 0, 9);
        if (am_pm) lv_label_set_text(am_pm, hours < 12 ? "AM" : "PM");
    }
    void build() override { base_build(); }
    void layout() override {
        const Font& f = s.settingsEntryFont;
        // amPmLabelBox, a LayoutBox right-anchored 80 from the edge: as wide as its text at x 4 when it shows, else 0.
        const std::string ap = hours < 12 ? "AM" : "PM";
        const int box_w = use_am_pm ? 4 + advance_width(f, ap) : 0;
        const int box_x = 480 - 80 - box_w;
        if (use_am_pm) {
            am_pm = coffee::text(root, f, ap);
            lv_obj_set_style_opa(am_pm, style::inactiveOpacity, 0);
            centre_y(am_pm, f, box_x + 4, 160);
        }
        const int minute_x = box_x - 16, deca_x = minute_x - 16, separator_x = deca_x - 8, hour_x = separator_x - 24;
        spinners[0].count = 24;
        spinners[0].label = [this](int i) { return std::to_string(use_am_pm ? (i + 11) % 12 + 1 : i); };
        spinners[0].build(root, hour_x, 24);
        lv_obj_t* sep = coffee::text(root, f, ":");
        lv_obj_set_width(sep, 8);
        lv_obj_set_style_text_align(sep, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_opa(sep, style::inactiveOpacity, 0);
        lv_obj_set_pos(sep, separator_x, 144);
        spinners[1].count = 6;
        spinners[1].label = [](int i) { return std::to_string(i); };
        spinners[1].build(root, deca_x, 16);
        spinners[2].count = 10;
        spinners[2].label = [](int i) { return std::to_string(i); };
        spinners[2].build(root, minute_x, 16);
    }
    void confirm(long now) override {
        const auto e = edited;
        const int h = hours, mi = deca * 10 + minutes;
        m.leave_screen(now);
        if (e) e(h, mi, now);
    }
    std::string text() const override {
        char t[48];
        std::snprintf(t, sizeof t, "Time: %02d:%d%d%s focus %d", hours, deca, minutes, use_am_pm ? (hours < 12 ? " AM" : " PM") : "", focus);
        return t;
    }
};

int days_in_month(int year, int month) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : days[std::clamp(month, 1, 12) - 1];
}

struct EditDatePage : ThreeSpinners {
    static constexpr int firstYear = 1970, lastYear = 2078;
    EditDatePage(Menus& m, int y, int mo, int d, std::function<void(int, int, int, long)> edited)
        : ThreeSpinners(m, icons::screenCalendar, "Date"), day(d), month(std::clamp(mo, 1, 12)),
          year(y < 2024 ? 2024 : std::min(y, lastYear)), edited(std::move(edited)) {
        day = std::clamp(day, 1, 31);
    }
    int day, month, year;
    std::function<void(int, int, int, long)> edited;
    int dim() const { return days_in_month(year, month); }
    int offset(int i) const override { return i == 0 ? std::min(day, dim()) - 1 : i == 1 ? month - 1 : year - firstYear; }
    void turn(int o) override {
        if (focus == 0) day = std::clamp(day + o, 1, dim());
        else if (focus == 1) month = std::clamp(month + o, 1, 12);
        else year = std::clamp(year + o, firstYear, lastYear);
        spinners[0].count = dim();
    }
    void build() override { base_build(); }
    void layout() override {
        const Font& f = s.settingsEntryFont;
        auto dot = [&](int right_margin) {
            lv_obj_t* t = coffee::text(root, f, ".");
            lv_obj_set_style_opa(t, style::inactiveOpacity, 0);
            lv_obj_set_pos(t, 480 - right_margin - advance_width(f, "."), 144);
        };
        spinners[0].count = dim();
        spinners[0].label = [](int i) { return std::to_string(1 + i); };
        spinners[0].build(root, 480 - 185 - 100, 100);
        dot(174);
        spinners[1].count = 12;
        spinners[1].label = [](int i) { return std::to_string(1 + i); };
        spinners[1].build(root, 480 - 148 - 26, 26);
        dot(137);
        spinners[2].count = lastYear - firstYear + 1;
        spinners[2].label = [](int i) { return std::to_string(firstYear + i); };
        spinners[2].build(root, 480 - 80 - 57, 57);
    }
    void confirm(long now) override {
        day = std::min(day, dim());  // "When saving, clamp it to daysInMonth"
        const auto e = edited;
        const int y = year, mo = month, d = day;
        m.leave_screen(now);
        if (e) e(y, mo, d, now);
    }
    std::string text() const override {
        char t[48];
        std::snprintf(t, sizeof t, "Date: %02d.%02d.%04d focus %d", std::min(day, dim()), month, year, focus);
        return t;
    }
};

// ---- SuccessPopUp.qml, WaitingScreen.qml, SimpleInfoScreen.qml ----

// The message filling the screen within 55 of each edge, wrapped at words, centred both ways.
lv_obj_t* message(lv_obj_t* parent, const Font& f, const std::string& t, uint32_t colour, int margin_x, int margin_y) {
    lv_obj_t* area = box(parent);
    lv_obj_set_pos(area, margin_x, margin_y);
    lv_obj_set_size(area, 480 - 2 * margin_x, 320 - 2 * margin_y);
    lv_obj_t* l = coffee::text(area, f, t, colour);
    lv_obj_set_width(l, 480 - 2 * margin_x);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
    return l;
}

// A timer of the page's: it starts at the first refresh after the page is built (the menus give no time to a build),
// within a tenth of a second of it on the grinder.
struct Timer {
    long started = -1;
    bool due(long now, long interval) {
        if (started < 0) started = now;
        return now - started >= interval;
    }
};

// SuccessPopUp.qml: the message in successColor, anchors.fill with margins of 55, centred both ways, wrapping at
// words, in subMenuFont; the buttons back and home only with showButtons; its InputFocus disabled, so no press does
// anything; Style.successPopUpTimeout after it is shown, screenConfirmed() then leaveScreen(), at the first state from
// then.
struct SuccessPopUp : Menus::Page {
    SuccessPopUp(Menus& m, std::string message, bool show_buttons, long now, std::function<void(long)> confirmed)
        : Page(m), msg(std::move(message)), show_buttons(show_buttons), confirmed(std::move(confirmed)), shown_ms(now) {}
    void build() override {
        make_root();
        if (show_buttons) buttons.build(root, s, icons::buttonBack, icons::buttonHome);
        message(root, s.subMenuFont, msg, style::successColor, 55, 55);
    }
    void refresh(long now) override {
        if (now - shown_ms < style::successPopUpTimeout) return;
        const auto done = confirmed;  // leave_screen takes this screen away
        m.leave_screen(now);
        if (done) done(now);
    }
    void top(long) override {}
    void bottom(long) override {}
    std::string text() const override { return msg + "\n"; }
    ButtonConfiguration buttons;
    std::string msg;
    bool show_buttons;
    std::function<void(long)> confirmed;
    long shown_ms;  // its Timer starts with it
};

struct WaitingPage : Menus::Page {
    WaitingPage(Menus& m, std::string msg, std::function<bool()> ready, std::function<void(long)> done)
        : Page(m), msg(std::move(msg)), ready(std::move(ready)), done(std::move(done)) {}
    std::string msg;
    std::function<bool()> ready;
    std::function<void(long)> done;
    bool confirmed = false;
    void build() override {
        make_root();
        ButtonConfiguration b;
        b.build(root, s, icons::buttonBack, icons::buttonHome);
        lv_obj_t* l = message(root, s.subMenuFont, msg, style::inactiveColor, 55, 55);
        lv_obj_set_style_opa(l, style::inactiveOpacity, 0);
    }
    void refresh(long now) override {
        if (confirmed || !ready || !ready()) return;
        confirmed = true;
        const auto d = done;  // it may take this screen away
        if (d) d(now);
    }
    std::string text() const override { return msg; }
};

struct SimpleInfoPage : Menus::Page {
    SimpleInfoPage(Menus& m, SimpleInfo i) : Page(m), i(std::move(i)) {}
    SimpleInfo i;
    Timer timer;
    void build() override {
        make_root();
        ButtonConfiguration b;
        b.build(root, s, icons::buttonBack, icons::buttonHome, i.show_rotary_checkmark ? icons::buttonCheck : nullptr);
        message(root, s.settingsEntryFont, i.info, style::activeColor, 55, 0);
    }
    void clicked(Click k, long now) override {
        if (k != Click::Single || !i.confirm_on_jog_dial_click) return;
        const auto c = i.confirmed;
        m.leave_screen(now);
        if (c) c(now);
    }
    void top(long now) override {
        const auto l = i.left;
        m.leave_screen(now);
        if (l) l(now);
    }
    void refresh(long now) override {
        if (i.auto_close && timer.due(now, i.auto_close_ms)) top(now);
    }
    std::string text() const override { return i.info + (i.show_rotary_checkmark ? " [check]" : ""); }
};

}  // namespace

int regex_match(const std::string& pattern, const std::string& text) {
    rx::Parser p(decode(pattern));
    const auto root = p.parse();
    if (!p.ok) return 0;  // an invalid QRegularExpression matches nothing
    const auto s = decode(text);
    int best = 0;
    for (std::size_t start = 0; start <= s.size() && best < 2; ++start) {
        const int r = rx::match(*root, s, start, [](std::size_t) { return 2; });
        // A partial match must have started within the text, or the text be empty [open: PCRE's rule for a match
        // that inspected no character].
        best = std::max(best, r == 1 && start == s.size() && !s.empty() ? 0 : r);
    }
    return best;
}

std::unique_ptr<Menus::Page> edit_string(Menus& m, EditString e) { return std::make_unique<EditStringPage>(m, std::move(e)); }

std::unique_ptr<Menus::Page> color_dialog_special(Menus& m, ColorDialog d) {
    return std::make_unique<ColorDialogPage>(m, std::move(d));
}

std::unique_ptr<Menus::Page> edit_time(Menus& m, int hours, int minutes, bool use_am_pm, std::function<void(int, int, long)> edited) {
    return std::make_unique<EditTimePage>(m, hours, minutes, use_am_pm, std::move(edited));
}

std::unique_ptr<Menus::Page> edit_date(Menus& m, int year, int month, int day, std::function<void(int, int, int, long)> edited) {
    return std::make_unique<EditDatePage>(m, year, month, day, std::move(edited));
}

std::unique_ptr<Menus::Page> success_popup(Menus& m, std::string message, bool show_buttons, long now,
                                           std::function<void(long)> done) {
    return std::make_unique<SuccessPopUp>(m, std::move(message), show_buttons, now, std::move(done));
}

std::unique_ptr<Menus::Page> simple_info(Menus& m, std::string info, bool show_rotary_checkmark, std::function<void(long)> confirmed) {
    SimpleInfo i;
    i.info = std::move(info);
    i.show_rotary_checkmark = show_rotary_checkmark;
    i.confirmed = std::move(confirmed);
    return simple_info(m, std::move(i));
}

std::unique_ptr<Menus::Page> simple_info(Menus& m, SimpleInfo i) { return std::make_unique<SimpleInfoPage>(m, std::move(i)); }

std::unique_ptr<Menus::Page> waiting_screen(Menus& m, std::string message, std::function<bool()> ready,
                                            std::function<void(long)> done) {
    return std::make_unique<WaitingPage>(m, std::move(message), std::move(ready), std::move(done));
}

}  // namespace coffee
