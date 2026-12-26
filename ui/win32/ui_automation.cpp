#include "ui_win32.h"
#include <UIAutomation.h>
#include <cwctype>

// windows' ui automation, what narrator, nvda and the like read the ui with. it asks for objects ("providers") that stand
// for a window and everything in it. ours only hold an id and look the rest up in the window's accessibility::t_description,
// so they never hold on to anything of a frame, and may be asked from any thread. what they're told to do goes there as well

using namespace celosia;
using accessibility::e_role;
using accessibility::t_node;
using accessibility::t_tree;
using celosia_win32::narrow;
using celosia_win32::wide;

namespace {
    struct t_window { // that was asked for its objects
        HWND hwnd = nullptr;
        std::shared_ptr<accessibility::t_description> description;
    };
}
static t_window asked_for; // the one being worked with, when it was
static t_id focus_before = 0; // in it
static int asked_count = 0; // of all of them
static platform::t_preferences preferences;

static int narrow_length(const std::wstring& text, int length) { return length <= 0 ? 0 : WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr); }
static int wide_length(std::string_view text, int length) { return length <= 0 ? 0 : MultiByteToWideChar(CP_UTF8, 0, text.data(), smaller(length, (int)text.size()), nullptr, 0); }
static BSTR text_of(std::string_view text) {
    const std::wstring out = wide(text);
    return SysAllocStringLen(out.data(), (UINT)out.size());
}

using accessibility::is_picked_from;
using accessibility::can_be_picked;
using accessibility::can_press;
using accessibility::can_toggle;
using accessibility::has_range;
static bool has_value(const t_node& node) { return node.role == e_role::text_box || node.role == e_role::number || node.role == e_role::combo || node.role == e_role::color || node.role == e_role::slider || node.role == e_role::progress; }
static bool tells_text(const t_node& node) { return accessibility::has_text(node) && !(node.state & accessibility::state_password); }

static long control_type(const t_node& node) {
    switch (node.role) {
    case e_role::window: return UIA_WindowControlTypeId;
    case e_role::text: return UIA_TextControlTypeId;
    case e_role::image: return UIA_ImageControlTypeId;
    case e_role::button: case e_role::toggle: case e_role::color: return UIA_ButtonControlTypeId; // one that toggles is read as a switch
    case e_role::checkbox: return UIA_CheckBoxControlTypeId;
    case e_role::slider: return UIA_SliderControlTypeId;
    case e_role::number: return UIA_SpinnerControlTypeId;
    case e_role::text_box: return UIA_EditControlTypeId;
    case e_role::progress: return UIA_ProgressBarControlTypeId;
    case e_role::combo: return UIA_ComboBoxControlTypeId;
    case e_role::list: return UIA_ListControlTypeId;
    case e_role::option: case e_role::row: return UIA_ListItemControlTypeId;
    case e_role::table: return UIA_DataGridControlTypeId;
    case e_role::column: return UIA_HeaderItemControlTypeId;
    case e_role::table_row: return UIA_DataItemControlTypeId;
    case e_role::cell: return UIA_TextControlTypeId;
    case e_role::choice: return UIA_RadioButtonControlTypeId;
    case e_role::tabs: return UIA_TabControlTypeId;
    case e_role::tab: return UIA_TabItemControlTypeId;
    case e_role::menu: return UIA_MenuControlTypeId;
    case e_role::menu_item: return UIA_MenuItemControlTypeId;
    case e_role::dialog: return UIA_WindowControlTypeId;
    case e_role::message: case e_role::heading: return UIA_TextControlTypeId;
    case e_role::link: return UIA_HyperlinkControlTypeId;
    case e_role::group: case e_role::choices: break;
    }
    return UIA_GroupControlTypeId;
}

namespace {
    struct t_place { // something in a window
        const t_window window;
        const t_id id;

        template<class F> HRESULT look_up(const F& with) const { // with(tree, node), the tree stays as it is meanwhile
            const std::lock_guard lock(accessibility::tree_mutex);
            const t_tree& tree = window.description->tree();
            const t_node* node = tree.find(id);
            if (!node)
                return UIA_E_ELEMENTNOTAVAILABLE;
            with(tree, *node);
            return S_OK;
        }

        HRESULT perform(accessibility::t_action action) const {
            unsigned int state = 0;
            if (const HRESULT found = look_up([&](const t_tree&, const t_node& node) { state = node.state; }); FAILED(found))
                return found;
            if (state & accessibility::state_disabled)
                return UIA_E_ELEMENTNOTENABLED;
            action.id = id;
            window.description->perform(std::move(action));
            return S_OK;
        }

        UiaRect on_screen(const t_rect& rect) const {
            POINT corner = {};
            ClientToScreen(window.hwnd, &corner);
            return { corner.x + (double)rect.min.x, corner.y + (double)rect.min.y, (double)rect.width(), (double)rect.height() };
        }
    };
}

template<class... T> struct t_object : T... { // counts who holds it
    long holders = 1;
    virtual ~t_object() = default;
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&holders); }
    ULONG STDMETHODCALLTYPE Release() override {
        const long left = InterlockedDecrement(&holders);
        if (left == 0)
            delete this;
        return (ULONG)left;
    }
    template<class I> bool give(REFIID wanted, void** out) {
        if (wanted != __uuidof(I))
            return false;
        *out = static_cast<I*>(this);
        AddRef();
        return true;
    }
};

static IRawElementProviderSimple* element_of(const t_window& window, t_id id);

// a part of a text box's text, in utf-16 like all of ui automation
struct t_range : t_object<ITextRangeProvider>, t_place {
    int from, to;
    t_range(const t_place& place, int from, int to) : t_place(place), from(from), to(to) {}

    struct t_text { std::wstring text; t_rect rect; };
    HRESULT read(t_text& out) { // the text may have become shorter
        const HRESULT found = look_up([&](const t_tree&, const t_node& node) { out = { wide(node.value), node.rect }; });
        const int size = (int)out.text.size();
        from = clamp(from, 0, size);
        to = clamp(to, from, size);
        return found;
    }

    static int kind(wchar_t c) { return iswspace(c) ? 0 : iswalnum(c) || c == L'_' || c >= 0xD800 ? 1 : 2; }
    static bool starts(const std::wstring& text, TextUnit unit, int i) { // a new one there
        if (i <= 0 || i >= (int)text.size())
            return true;
        switch (unit) {
        case TextUnit_Character: return !IS_LOW_SURROGATE(text[i]);
        case TextUnit_Word: case TextUnit_Format: return (kind(text[i]) != 0 && kind(text[i]) != kind(text[i - 1])) || text[i - 1] == L'\n';
        case TextUnit_Line: case TextUnit_Paragraph: return text[i - 1] == L'\n';
        default: return false;
        }
    }
    static int step(const std::wstring& text, TextUnit unit, int i, int by) { // to the start of the next or the last one
        const int size = (int)text.size();
        do i += by; while (i > 0 && i < size && !starts(text, unit, i));
        return clamp(i, 0, size);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID wanted, void** out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        return give<IUnknown>(wanted, out) || give<ITextRangeProvider>(wanted, out) ? S_OK : E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Clone(ITextRangeProvider** out) override {
        *out = new t_range(*this, from, to);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Compare(ITextRangeProvider* other, BOOL* out) override {
        const t_range* range = static_cast<t_range*>(other);
        *out = range && range->window.hwnd == window.hwnd && range->id == id && range->from == from && range->to == to;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint own, ITextRangeProvider* other, TextPatternRangeEndpoint theirs, int* out) override {
        if (!other)
            return E_INVALIDARG;
        const t_range* range = static_cast<t_range*>(other);
        *out = (own == TextPatternRangeEndpoint_Start ? from : to) - (theirs == TextPatternRangeEndpoint_Start ? range->from : range->to);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit unit) override {
        t_text now;
        const HRESULT found = read(now);
        while (!starts(now.text, unit, from) || (from == (int)now.text.size() && from > 0 && unit != TextUnit_Character && now.text[from - 1] != L'\n'))
            from = step(now.text, unit, from, -1);
        to = step(now.text, unit, from, 1);
        return found;
    }
    HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID, VARIANT, BOOL, ITextRangeProvider** out) override {
        *out = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE FindText(BSTR what, BOOL backward, BOOL ignore_case, ITextRangeProvider** out) override {
        *out = nullptr;
        t_text now;
        const HRESULT found = read(now);
        const int length = (int)SysStringLen(what);
        for (int k = 0; length > 0 && k <= to - from - length; k++) {
            const int i = backward ? to - length - k : from + k;
            if (CompareStringOrdinal(now.text.data() + i, length, what, length, ignore_case) == CSTR_EQUAL) {
                *out = new t_range(*this, i, i + length);
                break;
            }
        }
        return found;
    }
    HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID attribute, VARIANT* out) override {
        VariantInit(out);
        if (attribute == UIA_IsReadOnlyAttributeId) {
            out->vt = VT_BOOL;
            return look_up([&](const t_tree&, const t_node& node) { out->boolVal = node.state & accessibility::state_read_only ? VARIANT_TRUE : VARIANT_FALSE; });
        }
        out->vt = VT_UNKNOWN;
        return UiaGetReservedNotSupportedValue(&out->punkVal);
    }
    HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY** out) override { // the text box, for what's in it
        t_text now;
        const HRESULT found = read(now);
        *out = SafeArrayCreateVector(VT_R8, 0, to > from ? 4 : 0);
        const UiaRect rect = on_screen(now.rect);
        double sides[] = { rect.left, rect.top, rect.width, rect.height };
        for (LONG i = 0; to > from && i < 4; i++)
            SafeArrayPutElement(*out, &i, &sides[i]);
        return found;
    }
    HRESULT STDMETHODCALLTYPE GetEnclosingElement(IRawElementProviderSimple** out) override {
        *out = element_of(window, id);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetText(int longest, BSTR* out) override {
        t_text now;
        const HRESULT found = read(now);
        *out = SysAllocStringLen(now.text.data() + from, (UINT)(longest < 0 ? to - from : smaller(longest, to - from)));
        return found;
    }
    HRESULT STDMETHODCALLTYPE Move(TextUnit unit, int count, int* moved) override {
        t_text now;
        const HRESULT found = read(now);
        const bool empty = from == to;
        *moved = 0;
        if (count == 0)
            return found;
        if (!empty) // from the start of the one it's in
            while (!starts(now.text, unit, from))
                from = step(now.text, unit, from, -1);
        for (const int by = count > 0 ? 1 : -1; *moved != count; *moved += by) {
            const int next = step(now.text, unit, from, by);
            if (next == from || (!empty && next == (int)now.text.size())) // a unit with nothing in it isn't one
                break;
            from = next;
        }
        to = empty ? from : step(now.text, unit, from, 1);
        return found;
    }
    HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint endpoint, TextUnit unit, int count, int* moved) override {
        t_text now;
        const HRESULT found = read(now);
        int& end = endpoint == TextPatternRangeEndpoint_Start ? from : to;
        *moved = 0;
        for (const int by = count > 0 ? 1 : -1; *moved != count; *moved += by) {
            const int next = step(now.text, unit, end, by);
            if (next == end)
                break;
            end = next;
        }
        keep_order(endpoint);
        return found;
    }
    HRESULT STDMETHODCALLTYPE MoveEndpointByRange(TextPatternRangeEndpoint endpoint, ITextRangeProvider* other, TextPatternRangeEndpoint theirs) override {
        if (!other)
            return E_INVALIDARG;
        const t_range* range = static_cast<t_range*>(other);
        (endpoint == TextPatternRangeEndpoint_Start ? from : to) = theirs == TextPatternRangeEndpoint_Start ? range->from : range->to;
        keep_order(endpoint);
        return S_OK;
    }
    void keep_order(TextPatternRangeEndpoint moved) { // the other end goes along when it's passed
        if (from > to)
            (moved == TextPatternRangeEndpoint_Start ? to : from) = moved == TextPatternRangeEndpoint_Start ? from : to;
    }
    HRESULT STDMETHODCALLTYPE Select() override {
        t_text now;
        if (const HRESULT found = read(now); FAILED(found))
            return found;
        return perform({ .what = accessibility::e_action::select, .from = narrow_length(now.text, from), .to = narrow_length(now.text, to) });
    }
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return UIA_E_INVALIDOPERATION; }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    HRESULT STDMETHODCALLTYPE ScrollIntoView(BOOL) override { return perform({ .what = accessibility::e_action::show }); }
    HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY** out) override {
        *out = SafeArrayCreateVector(VT_UNKNOWN, 0, 0);
        return S_OK;
    }
};

struct t_element : t_object<IRawElementProviderSimple, IRawElementProviderFragment, IRawElementProviderFragmentRoot, IInvokeProvider, IToggleProvider, IValueProvider,
    IRangeValueProvider, IExpandCollapseProvider, ISelectionItemProvider, ISelectionProvider, IScrollItemProvider, ITextProvider, IGridProvider, ITableProvider, IGridItemProvider, ITableItemProvider>, t_place {
    static const t_id root = 1;
    t_element(const t_window& window, t_id id) : t_place{ window, id } {}

    IRawElementProviderFragment* fragment() { return this; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID wanted, void** out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (wanted == __uuidof(IUnknown)) {
            *out = static_cast<IRawElementProviderSimple*>(this);
            AddRef();
            return S_OK;
        }
        return give<IRawElementProviderSimple>(wanted, out) || give<IRawElementProviderFragment>(wanted, out) || (id == root && give<IRawElementProviderFragmentRoot>(wanted, out))
            || give<IInvokeProvider>(wanted, out) || give<IToggleProvider>(wanted, out) || give<IValueProvider>(wanted, out) || give<IRangeValueProvider>(wanted, out)
            || give<IExpandCollapseProvider>(wanted, out) || give<ISelectionItemProvider>(wanted, out) || give<ISelectionProvider>(wanted, out)
            || give<IScrollItemProvider>(wanted, out) || give<ITextProvider>(wanted, out) || give<IGridProvider>(wanted, out) || give<ITableProvider>(wanted, out)
            || give<IGridItemProvider>(wanted, out) || give<ITableItemProvider>(wanted, out) ? S_OK : E_NOINTERFACE;
    }

    // IRawElementProviderSimple
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override {
        *out = ProviderOptions_ServerSideProvider;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override {
        *out = nullptr;
        return id == root ? UiaHostProviderFromHwnd(window.hwnd, out) : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** out) override {
        *out = nullptr;
        bool has = false;
        const HRESULT found = look_up([&](const t_tree&, const t_node& node) {
            switch (pattern) {
            case UIA_InvokePatternId: has = can_press(node); break;
            case UIA_TogglePatternId: has = can_toggle(node); break;
            case UIA_ValuePatternId: has = has_value(node); break;
            case UIA_RangeValuePatternId: has = has_range(node); break;
            case UIA_ExpandCollapsePatternId: has = (node.state & accessibility::state_opens) != 0; break;
            case UIA_SelectionItemPatternId: has = can_be_picked(node.role); break;
            case UIA_SelectionPatternId: has = is_picked_from(node.role); break;
            case UIA_ScrollItemPatternId: has = node.level > 0 || (node.surface != 0 && node.parent > 0); break;
            case UIA_TextPatternId: has = tells_text(node); break;
            case UIA_GridPatternId: case UIA_TablePatternId: has = node.role == e_role::table; break;
            case UIA_GridItemPatternId: case UIA_TableItemPatternId: has = node.role == e_role::cell; break;
            }
        });
        if (!has)
            return found;
        switch (pattern) {
        case UIA_InvokePatternId: *out = static_cast<IInvokeProvider*>(this); break;
        case UIA_TogglePatternId: *out = static_cast<IToggleProvider*>(this); break;
        case UIA_ValuePatternId: *out = static_cast<IValueProvider*>(this); break;
        case UIA_RangeValuePatternId: *out = static_cast<IRangeValueProvider*>(this); break;
        case UIA_ExpandCollapsePatternId: *out = static_cast<IExpandCollapseProvider*>(this); break;
        case UIA_SelectionItemPatternId: *out = static_cast<ISelectionItemProvider*>(this); break;
        case UIA_SelectionPatternId: *out = static_cast<ISelectionProvider*>(this); break;
        case UIA_ScrollItemPatternId: *out = static_cast<IScrollItemProvider*>(this); break;
        case UIA_TextPatternId: *out = static_cast<ITextProvider*>(this); break;
        case UIA_GridPatternId: *out = static_cast<IGridProvider*>(this); break;
        case UIA_TablePatternId: *out = static_cast<ITableProvider*>(this); break;
        case UIA_GridItemPatternId: *out = static_cast<IGridItemProvider*>(this); break;
        case UIA_TableItemPatternId: *out = static_cast<ITableItemProvider*>(this); break;
        }
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* out) override {
        VariantInit(out);
        const auto yes = [&](bool value) { out->vt = VT_BOOL; out->boolVal = value ? VARIANT_TRUE : VARIANT_FALSE; };
        const auto number = [&](long value) { out->vt = VT_I4; out->lVal = value; };
        const auto text = [&](std::string_view value) { out->vt = VT_BSTR; out->bstrVal = text_of(value); };
        const bool focused = in_front();
        return look_up([&](const t_tree& tree, const t_node& node) {
            switch (property) {
            case UIA_ControlTypePropertyId: number(control_type(node)); break;
            case UIA_NamePropertyId: if (id != root) text(node.name); break; // the window has its title
            case UIA_HelpTextPropertyId: if (node.help != node.name && node.role != e_role::cell) text(node.help); break; // a cell's is its column, which has a way of its own
            case UIA_ItemStatusPropertyId: if (node.role == e_role::column) text(node.value); break; // how it's sorted
            case UIA_FrameworkIdPropertyId: text("CelosUI"); break;
            case UIA_IsEnabledPropertyId: yes(!(node.state & accessibility::state_disabled)); break;
            case UIA_IsKeyboardFocusablePropertyId: if (id != root) yes((node.state & accessibility::state_focusable) != 0); break;
            case UIA_HasKeyboardFocusPropertyId: if (id != root) yes(focused && node.state & accessibility::state_focused); break;
            case UIA_IsOffscreenPropertyId: if (id != root) yes((node.state & accessibility::state_hidden) != 0); break;
            case UIA_IsPasswordPropertyId: yes((node.state & accessibility::state_password) != 0); break;
            case UIA_IsControlElementPropertyId: case UIA_IsContentElementPropertyId: yes(!(node.state & accessibility::state_repeats)); break;
            case UIA_IsDialogPropertyId: yes(node.role == e_role::dialog); break;
            case UIA_HeadingLevelPropertyId: if (node.role == e_role::heading) number(80050 + node.position); break; // HeadingLevel1 to HeadingLevel9
            case UIA_LiveSettingPropertyId: if (node.role == e_role::message) number(Polite); break;
            case UIA_PositionInSetPropertyId: case UIA_SizeOfSetPropertyId:
                if (const auto [position, count] = tree.position(node); position > 0)
                    number(property == UIA_PositionInSetPropertyId ? position : count);
                break;
            }
        });
    }
    bool in_front() const { return GetForegroundWindow() == window.hwnd; }

    // IRawElementProviderFragment
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** out) override {
        *out = nullptr;
        t_id to = 0;
        look_up([&](const t_tree& tree, const t_node& node) {
            const int index = direction == NavigateDirection_Parent ? node.parent : direction == NavigateDirection_NextSibling ? node.next
                : direction == NavigateDirection_PreviousSibling ? node.previous : direction == NavigateDirection_FirstChild ? node.first : node.last;
            if (index >= 0)
                to = tree.nodes[index].id;
        });
        if (to)
            *out = new t_element(window, to);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override {
        *out = nullptr;
        if (id == root) // windows makes the window's
            return S_OK;
        *out = SafeArrayCreateVector(VT_I4, 0, 2);
        int parts[] = { UiaAppendRuntimeId, (int)id };
        for (LONG i = 0; i < 2; i++)
            SafeArrayPutElement(*out, &i, &parts[i]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
        *out = {};
        return look_up([&](const t_tree&, const t_node& node) { *out = on_screen(node.rect); });
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override {
        *out = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFocus() override { return id == root ? S_OK : perform({ .what = accessibility::e_action::focus }); }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        *out = new t_element(window, root);
        return S_OK;
    }

    // IRawElementProviderFragmentRoot
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** out) override {
        *out = nullptr;
        POINT corner = {};
        ClientToScreen(window.hwnd, &corner);
        const t_vec2 pos((float)(x - corner.x), (float)(y - corner.y));
        t_id at = 0;
        look_up([&](const t_tree& tree, const t_node&) {
            if (const t_node* node = tree.at(pos))
                at = node->id;
        });
        if (at)
            *out = new t_element(window, at);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) override {
        *out = nullptr;
        t_id focused = 0;
        look_up([&](const t_tree& tree, const t_node&) {
            if (const t_node* node = tree.focused())
                focused = node->id;
        });
        if (focused)
            *out = new t_element(window, focused);
        return S_OK;
    }

    // what it does
    HRESULT STDMETHODCALLTYPE Invoke() override { return perform({ .what = accessibility::e_action::press }); }
    HRESULT STDMETHODCALLTYPE Toggle() override { return perform({ .what = accessibility::e_action::press }); }
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* out) override {
        return look_up([&](const t_tree&, const t_node& node) { *out = node.state & accessibility::state_on ? ToggleState_On : ToggleState_Off; });
    }
    HRESULT STDMETHODCALLTYPE Expand() override { return perform({ .what = accessibility::e_action::open }); }
    HRESULT STDMETHODCALLTYPE Collapse() override { return perform({ .what = accessibility::e_action::close }); }
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* out) override {
        return look_up([&](const t_tree&, const t_node& node) { *out = node.state & accessibility::state_open ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed; });
    }
    HRESULT STDMETHODCALLTYPE ScrollIntoView() override { return perform({ .what = accessibility::e_action::show }); }

    // IValueProvider and IRangeValueProvider
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override {
        bool can = false;
        look_up([&](const t_tree&, const t_node& node) { can = (node.role == e_role::text_box || node.role == e_role::number) && !(node.state & accessibility::state_read_only); });
        return can ? perform({ .what = accessibility::e_action::set_text, .text = narrow(value) }) : UIA_E_INVALIDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override {
        *out = nullptr;
        bool secret = false;
        const HRESULT found = look_up([&](const t_tree&, const t_node& node) {
            secret = (node.state & accessibility::state_password) != 0;
            if (!secret)
                *out = text_of(node.value);
        });
        return secret ? E_ACCESSDENIED : found;
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override {
        return look_up([&](const t_tree&, const t_node& node) { *out = node.state & (accessibility::state_read_only | accessibility::state_disabled) || node.role == e_role::progress || node.role == e_role::combo || node.role == e_role::color; });
    }
    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        bool can = false, in_range = false;
        look_up([&](const t_tree&, const t_node& node) {
            can = has_range(node) && node.role != e_role::progress;
            in_range = value >= node.min && value <= node.max;
        });
        return !can ? UIA_E_INVALIDOPERATION : !in_range ? E_INVALIDARG : perform({ .what = accessibility::e_action::set_number, .number = value });
    }
    HRESULT range(double* out, float t_node::* what) { return look_up([&](const t_tree&, const t_node& node) { *out = node.*what; }); }
    HRESULT STDMETHODCALLTYPE get_Value(double* out) override { return range(out, &t_node::amount); }
    HRESULT STDMETHODCALLTYPE get_Maximum(double* out) override { return range(out, &t_node::max); }
    HRESULT STDMETHODCALLTYPE get_Minimum(double* out) override { return range(out, &t_node::min); }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* out) override { return range(out, &t_node::step); }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* out) override {
        const HRESULT found = range(out, &t_node::step);
        *out *= 10.0; // with shift
        return found;
    }

    // picking
    HRESULT STDMETHODCALLTYPE Select() override { return perform({ .what = accessibility::e_action::press }); }
    HRESULT pick_more(bool on) { // or less
        bool picked = false, many = false;
        const HRESULT found = look_up([&](const t_tree& tree, const t_node& node) {
            picked = (node.state & accessibility::state_picked) != 0;
            many = node.parent >= 0 && tree.nodes[node.parent].state & accessibility::state_many;
        });
        if (FAILED(found) || picked == on)
            return found;
        return many ? perform({ .what = accessibility::e_action::pick_more }) : on ? Select() : UIA_E_INVALIDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return pick_more(true); }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return pick_more(false); }
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* out) override {
        return look_up([&](const t_tree&, const t_node& node) { *out = (node.state & accessibility::state_picked) != 0; });
    }
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** out) override {
        *out = nullptr;
        t_id parent = 0;
        const HRESULT found = look_up([&](const t_tree& tree, const t_node& node) {
            if (node.parent >= 0 && is_picked_from(tree.nodes[node.parent].role))
                parent = tree.nodes[node.parent].id;
        });
        if (parent)
            *out = new t_element(window, parent);
        return found;
    }
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* out) override {
        *out = FALSE;
        return look_up([&](const t_tree&, const t_node& node) { *out = (node.state & accessibility::state_many) != 0; });
    }
    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* out) override {
        *out = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** out) override { // of a list, and of a text box
        *out = nullptr;
        std::vector<t_id> picked;
        int from = -1, to = -1;
        const HRESULT found = look_up([&](const t_tree& tree, const t_node& node) {
            if (tells_text(node) && node.cursor >= 0) {
                from = wide_length(node.value, smaller(node.cursor, node.anchor));
                to = wide_length(node.value, larger(node.cursor, node.anchor));
            }
            for (int i = is_picked_from(node.role) ? node.first : -1; i >= 0; i = tree.nodes[i].next)
                if (tree.nodes[i].state & accessibility::state_picked)
                    picked.push_back(tree.nodes[i].id);
        });
        if (from < 0) {
            *out = all_of(picked);
            return found;
        }
        ITextRangeProvider* const selected = new t_range(*this, from, to);
        *out = SafeArrayCreateVector(VT_UNKNOWN, 0, 1);
        LONG i = 0;
        SafeArrayPutElement(*out, &i, selected); // it holds it too
        selected->Release();
        return found;
    }
    SAFEARRAY* all_of(const std::vector<t_id>& ids) const {
        SAFEARRAY* const out = SafeArrayCreateVector(VT_UNKNOWN, 0, (ULONG)ids.size());
        for (LONG i = 0; i < (LONG)ids.size(); i++) {
            IRawElementProviderSimple* const element = element_of(window, ids[(size_t)i]);
            SafeArrayPutElement(out, &i, element);
            element->Release();
        }
        return out;
    }

    // a table, which only has the rows that show
    template<class F> HRESULT find_in(IRawElementProviderSimple** out, const F& find) { // find(tree, node): one of the nodes, or null
        *out = nullptr;
        t_id at = 0;
        const HRESULT found = look_up([&](const t_tree& tree, const t_node& node) {
            if (const t_node* const one = find(tree, node))
                at = one->id;
        });
        if (at)
            *out = element_of(window, at);
        return found;
    }
    HRESULT STDMETHODCALLTYPE GetItem(int row, int column, IRawElementProviderSimple** out) override {
        *out = nullptr;
        int rows = 0, columns = 0;
        get_RowCount(&rows);
        get_ColumnCount(&columns);
        if (row < 0 || row >= rows || column < 0 || column >= columns)
            return E_INVALIDARG;
        return find_in(out, [&](const t_tree& tree, const t_node& node) { return accessibility::cell_of(tree, node, row, column); });
    }
    HRESULT STDMETHODCALLTYPE get_RowCount(int* out) override {
        *out = 0;
        return look_up([&](const t_tree&, const t_node& node) { *out = node.count; });
    }
    HRESULT STDMETHODCALLTYPE get_ColumnCount(int* out) override {
        *out = 0;
        return look_up([&](const t_tree& tree, const t_node& node) { *out = accessibility::columns_of(tree, node); });
    }
    HRESULT STDMETHODCALLTYPE GetRowHeaders(SAFEARRAY** out) override {
        *out = all_of({});
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetColumnHeaders(SAFEARRAY** out) override {
        std::vector<t_id> names;
        const HRESULT found = look_up([&](const t_tree& tree, const t_node& node) {
            for (int i = 0; const t_node* const name = accessibility::column_of(tree, node, i); i++)
                names.push_back(name->id);
        });
        *out = all_of(names);
        return found;
    }
    HRESULT STDMETHODCALLTYPE get_RowOrColumnMajor(RowOrColumnMajor* out) override {
        *out = RowOrColumnMajor_RowMajor;
        return S_OK;
    }

    // one of its cells
    HRESULT STDMETHODCALLTYPE get_Row(int* out) override {
        *out = 0;
        return look_up([&](const t_tree& tree, const t_node& node) { *out = accessibility::in_table(tree, node).at_row; });
    }
    HRESULT STDMETHODCALLTYPE get_Column(int* out) override {
        *out = 0;
        return look_up([&](const t_tree& tree, const t_node& node) { *out = accessibility::in_table(tree, node).at_column; });
    }
    HRESULT STDMETHODCALLTYPE get_RowSpan(int* out) override {
        *out = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_ColumnSpan(int* out) override {
        *out = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_ContainingGrid(IRawElementProviderSimple** out) override {
        return find_in(out, [](const t_tree& tree, const t_node& node) { return accessibility::in_table(tree, node).table; });
    }
    HRESULT STDMETHODCALLTYPE GetRowHeaderItems(SAFEARRAY** out) override { return GetRowHeaders(out); }
    HRESULT STDMETHODCALLTYPE GetColumnHeaderItems(SAFEARRAY** out) override {
        std::vector<t_id> names;
        const HRESULT found = look_up([&](const t_tree& tree, const t_node& node) {
            if (const t_node* const name = accessibility::in_table(tree, node).column)
                names.push_back(name->id);
        });
        *out = all_of(names);
        return found;
    }

    // ITextProvider
    HRESULT all(ITextRangeProvider** out) {
        int size = 0;
        const HRESULT found = look_up([&](const t_tree&, const t_node& node) { size = wide_length(node.value, (int)node.value.size()); });
        *out = new t_range(*this, 0, size);
        return found;
    }
    HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY** out) override {
        ITextRangeProvider* range = nullptr;
        const HRESULT found = all(&range);
        *out = SafeArrayCreateVector(VT_UNKNOWN, 0, 1);
        LONG i = 0;
        SafeArrayPutElement(*out, &i, range);
        range->Release();
        return found;
    }
    HRESULT STDMETHODCALLTYPE RangeFromChild(IRawElementProviderSimple*, ITextRangeProvider** out) override {
        *out = nullptr;
        return E_INVALIDARG; // there are none
    }
    HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint, ITextRangeProvider** out) override { // it isn't known where each character is
        *out = new t_range(*this, 0, 0);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_DocumentRange(ITextRangeProvider** out) override { return all(out); }
    HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection* out) override {
        *out = SupportedTextSelection_Single;
        return S_OK;
    }
};

static IRawElementProviderSimple* element_of(const t_window& window, t_id id) { return static_cast<IRawElementProviderSimple*>(new t_element(window, id)); }

LRESULT celosia_win32::ui_automation::asked(HWND hwnd, WPARAM w_param, LPARAM l_param) {
    if (!asked_for.hwnd) {
        asked_for = { hwnd, accessibility::description() };
        if (asked_count++ == 0)
            accessibility::system_asks(true); // from the next frame on
    }
    IRawElementProviderSimple* root = element_of(asked_for, t_element::root);
    const LRESULT result = UiaReturnRawElementProvider(hwnd, w_param, l_param, root);
    root->Release();
    return result;
}

void celosia_win32::ui_automation::destroy(HWND hwnd) {
    if (!asked_for.hwnd)
        return;
    UiaReturnRawElementProvider(hwnd, 0, 0, nullptr); // it lets go of the window's
    {
        const std::lock_guard lock(accessibility::tree_mutex); // what a reader still has isn't there anymore
        for (t_tree& tree : asked_for.description->trees) {
            tree.count = 0;
            tree.ids.clear();
        }
    }
    asked_for = {};
    focus_before = 0;
    if (--asked_count == 0)
        accessibility::system_asks(false);
}

void celosia_win32::ui_automation::refresh_preferences() {
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0))
        preferences.reduced_motion = !animations;
    HIGHCONTRASTW contrast = { sizeof(contrast) };
    preferences.high_contrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) && contrast.dwFlags & HCF_HIGHCONTRASTON;
    const auto color = [](int which) {
        const COLORREF c = GetSysColor(which);
        return t_color((int)GetRValue(c), (int)GetGValue(c), (int)GetBValue(c));
    };
    preferences.background = color(COLOR_WINDOW);
    preferences.text = color(COLOR_WINDOWTEXT);
    preferences.accent = color(COLOR_HIGHLIGHT);
}

const platform::t_preferences& celosia::platform::preferences() { return ::preferences; }

void celosia::platform::describe(const t_tree& before, const t_tree& now) { // on the ui's thread, the only one that changes them
    if (!asked_for.hwnd || !UiaClientsAreListening())
        return;
    const auto with = [](t_id id, const auto& raise) {
        IRawElementProviderSimple* element = element_of(asked_for, id);
        raise(element);
        element->Release();
    };
    const auto changed = [&](t_id id, PROPERTYID property, VARIANT to) {
        VARIANT from;
        VariantInit(&from);
        with(id, [&](IRawElementProviderSimple* element) { UiaRaiseAutomationPropertyChangedEvent(element, property, from, to); });
        VariantClear(&to);
    };
    const auto happened = [&](t_id id, EVENTID event) { with(id, [&](IRawElementProviderSimple* element) { UiaRaiseAutomationEvent(element, event); }); };
    const auto text = [](const std::string& value) {
        VARIANT out;
        VariantInit(&out);
        out.vt = VT_BSTR;
        out.bstrVal = text_of(value);
        return out;
    };
    const auto number = [](VARTYPE type, long value) {
        VARIANT out;
        VariantInit(&out);
        out.vt = type;
        if (type == VT_BOOL)
            out.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
        else
            out.lVal = value;
        return out;
    };

    const auto picked_in = [&](const t_node& list) { // the one that's picked alone says so, others that they came along or went
        const auto each = [&](const auto& with) { // with(node, picked, whether it wasn't before)
            for (int i = list.first; i >= 0; i = now.nodes[i].next) {
                const t_node& node = now.nodes[i];
                const t_node* const old = can_be_picked(node.role) ? before.find(node.id) : nullptr;
                with(node, (node.state & accessibility::state_picked) != 0, old && (node.state ^ old->state) & accessibility::state_picked);
            }
        };
        int picked = 0, changes = 0;
        t_id fresh = 0;
        each([&](const t_node& node, bool on, bool changed) {
            picked += on;
            changes += changed;
            fresh = on && changed ? node.id : fresh;
        });
        const bool many = (list.state & accessibility::state_many) != 0, a_lot = changes > 20; // then what they're in says it for all of them
        if (fresh && picked == 1)
            return happened(fresh, UIA_SelectionItem_ElementSelectedEventId);
        if (many && a_lot)
            happened(list.id, UIA_Selection_InvalidatedEventId);
        each([&](const t_node& node, bool on, bool changed) {
            if (many && changed && (!a_lot || node.state & accessibility::state_focused))
                happened(node.id, on ? UIA_SelectionItem_ElementAddedToSelectionEventId : UIA_SelectionItem_ElementRemovedFromSelectionEventId);
        });
    };

    bool rebuilt = before.count != now.count;
    for (int i = 1; i < now.count; i++) {
        const t_node& node = now.nodes[i];
        const t_node* old = before.find(node.id);
        if (!old) {
            rebuilt = true;
            if (node.role == e_role::menu)
                happened(node.id, UIA_MenuOpenedEventId);
            continue;
        }
        const unsigned int flipped = node.state ^ old->state;
        if (node.name != old->name)
            changed(node.id, UIA_NamePropertyId, text(node.name));
        if (node.value != old->value && !(node.state & accessibility::state_password)) {
            if (has_value(node))
                changed(node.id, UIA_ValueValuePropertyId, text(node.value));
            if (has_range(node)) {
                VARIANT amount;
                VariantInit(&amount);
                amount.vt = VT_R8;
                amount.dblVal = node.amount;
                changed(node.id, UIA_RangeValueValuePropertyId, amount);
            }
            if (tells_text(node))
                happened(node.id, UIA_Text_TextChangedEventId);
            if (node.role == e_role::column)
                changed(node.id, UIA_ItemStatusPropertyId, text(node.value));
        }
        if (tells_text(node) && node.cursor >= 0 && (node.cursor != old->cursor || node.anchor != old->anchor))
            happened(node.id, UIA_Text_TextSelectionChangedEventId);
        if (flipped & accessibility::state_on && can_toggle(node))
            changed(node.id, UIA_ToggleToggleStatePropertyId, number(VT_I4, node.state & accessibility::state_on ? ToggleState_On : ToggleState_Off));
        if (flipped & accessibility::state_open)
            changed(node.id, UIA_ExpandCollapseExpandCollapseStatePropertyId, number(VT_I4, node.state & accessibility::state_open ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed));
        if (flipped & accessibility::state_disabled)
            changed(node.id, UIA_IsEnabledPropertyId, number(VT_BOOL, !(node.state & accessibility::state_disabled)));
        if (is_picked_from(node.role))
            picked_in(node);
    }
    if (rebuilt) {
        for (int i = 1; i < before.count; i++)
            if (before.nodes[i].role == e_role::menu && !now.find(before.nodes[i].id))
                happened(t_element::root, UIA_MenuClosedEventId);
        with(t_element::root, [](IRawElementProviderSimple* root) { UiaRaiseStructureChangedEvent(root, StructureChangeType_ChildrenInvalidated, nullptr, 0); });
    }

    const t_node* focused = input::focused() ? now.focused() : nullptr;
    const t_id focus = focused ? focused->id : 0;
    if (focus && focus != focus_before)
        happened(focus, UIA_AutomationFocusChangedEventId);
    focus_before = focus;
    const t_node* const row = accessibility::suggested(now), * const old_row = accessibility::suggested(before);
    if (row && (!old_row || old_row->id != row->id || old_row->name != row->name))
        platform::announce(row->name.c_str(), true);
}

void celosia::platform::announce(const char* text, bool now) {
    // windows 10 has it since 1709
    using t_raise = HRESULT(WINAPI*)(IRawElementProviderSimple*, NotificationKind, NotificationProcessing, BSTR, BSTR);
    static const t_raise raise = [] {
        const HMODULE library = GetModuleHandleW(L"uiautomationcore.dll");
        return library ? (t_raise)(void*)GetProcAddress(library, "UiaRaiseNotificationEvent") : nullptr;
    }();
    if (!asked_for.hwnd || !raise || !UiaClientsAreListening())
        return;
    const BSTR what = text_of(text), kind = SysAllocString(L"CelosUI");
    IRawElementProviderSimple* root = element_of(asked_for, t_element::root);
    raise(root, NotificationKind_Other, now ? NotificationProcessing_ImportantMostRecent : NotificationProcessing_All, what, kind);
    root->Release();
    SysFreeString(what);
    SysFreeString(kind);
}

static const ui::t_kept kept(ui::of_window, asked_for, focus_before);
