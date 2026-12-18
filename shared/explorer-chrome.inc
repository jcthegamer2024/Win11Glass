#include <windows.h>
#include <commctrl.h>
#include <windhawk_utils.h>
#include <ocidl.h>
#include <xamlom.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace ExplorerChrome {
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Xaml::Media;
using Microsoft::UI::Dispatching::DispatcherQueue;
using Windows::UI::Color;
using Object = Windows::Foundation::IInspectable;

constexpr CLSID kDiagnosticsId{0x87bc0ec6, 0xadf1, 0x4b90, {0x86,0xc1,0x4a,0x82,0x5c,0x20,0xc8,0x9e}};
std::atomic<bool> active;
HANDLE stopping, siteReady, worker;
std::atomic<DWORD> frameThread{};
constexpr UINT kThemeRefresh = WM_APP + 16;
std::mutex stateLock;

struct Options {
    bool navigation, commands, tabs, sidebar;
    int radius, reflection, selectionRadius;
};
Options options;

void LoadSettings() {
    std::lock_guard lock(stateLock);
    options = {Wh_GetIntSetting(L"navigation") != 0, Wh_GetIntSetting(L"commands") != 0,
               Wh_GetIntSetting(L"tabs") != 0, Wh_GetIntSetting(L"sidebar") != 0,
               std::clamp(Wh_GetIntSetting(L"radius"), 4, 20),
               std::clamp(Wh_GetIntSetting(L"reflection"), 0, 100),
               std::clamp(Wh_GetIntSetting(L"selectionRadius"), 4, 14)};
}

Options Current() {
    std::lock_guard lock(stateLock);
    return options;
}

bool HighContrast() {
    HIGHCONTRASTW state{sizeof(state)};
    return !SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(state), &state, 0) ||
           (state.dwFlags & HCF_HIGHCONTRASTON);
}

bool ClassIs(HWND window, PCWSTR expected) {
    wchar_t name[96];
    return GetClassNameW(window, name, ARRAYSIZE(name)) && !wcscmp(name, expected);
}

struct TreeColor { COLORREF before, applied; };
std::unordered_map<HWND, TreeColor> trees;

bool Sidebar(HWND window) {
    return ClassIs(window, L"SysTreeView32") && ClassIs(GetParent(window), L"NamespaceTreeControl") &&
           ClassIs(GetAncestor(window, GA_ROOT), L"CabinetWClass");
}

bool ReadTree(HWND window, COLORREF& color) {
    DWORD_PTR result{};
    if (!SendMessageTimeoutW(window, TVM_GETBKCOLOR, 0, 0, SMTO_ABORTIFHUNG, 150, &result)) return false;
    color = static_cast<COLORREF>(result);
    return true;
}

void SetTree(HWND window, COLORREF color) {
    SendMessageTimeoutW(window, TVM_SETBKCOLOR, 0, color, SMTO_ABORTIFHUNG, 150, nullptr);
    InvalidateRect(window, nullptr, TRUE);
}

// The tree paints its own text, glyphs and selection. Trim only the outer
// background of the highlighted row in the same paint pass.
void RoundRow(HWND tree, const NMCUSTOMDRAW& draw) {
    const auto style = Current();
    if (!style.sidebar || HighContrast() || !draw.hdc || !draw.dwItemSpec) return;
    const auto item = reinterpret_cast<HTREEITEM>(draw.dwItemSpec);
    RECT client{}, row{}, label{};
    if (!GetClientRect(tree, &client) || !TreeView_GetItemRect(tree, item, &row, FALSE) ||
        !TreeView_GetItemRect(tree, item, &label, TRUE)) return;
    row.left = client.left;
    row.right = client.right;
    const int dpi = GetDpiForWindow(tree);
    const int inset = MulDiv(5, dpi, 96);
    const int gap = MulDiv(2, dpi, 96);
    const int radius = std::min<int>(MulDiv(style.selectionRadius, dpi, 96),
                                     (row.bottom - row.top) / 2 - gap);
    if (radius < 2 || row.right <= 2 * (radius + inset)) return;
    const COLORREF color = TreeView_GetBkColor(tree);
    if (color == CLR_NONE || color == CLR_DEFAULT) return;
    // Let the trailing corners extend past the viewport for long labels.
    // The tree's DC clips the region and keeps the native text visible.
    const bool rtl = (GetWindowLongPtrW(tree, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    const LONG left = rtl ? std::min<LONG>(row.left + inset, label.left - radius) : row.left + inset;
    const LONG right = rtl ? row.right - inset : std::max<LONG>(row.right - inset, label.right + radius);
    HRGN outside = CreateRectRgnIndirect(&row);
    HRGN inside = CreateRoundRectRgn(left, row.top + gap,
                                    right + 1, row.bottom - gap + 1,
                                    2 * radius, 2 * radius);
    if (outside && inside && CombineRgn(outside, outside, inside, RGN_DIFF) != ERROR) {
        const auto old = SetDCBrushColor(draw.hdc, color);
        FillRgn(draw.hdc, outside, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetDCBrushColor(draw.hdc, old);
    }
    if (inside) DeleteObject(inside);
    if (outside) DeleteObject(outside);
}

LRESULT CALLBACK TreeParent(HWND parent, UINT message, WPARAM wParam, LPARAM lParam, DWORD_PTR treeId) {
    const auto tree = reinterpret_cast<HWND>(treeId);
    if (message != WM_NOTIFY || !lParam || !active)
        return DefSubclassProc(parent, message, wParam, lParam);
    const auto header = reinterpret_cast<const NMHDR*>(lParam);
    if (header->code != NM_CUSTOMDRAW || header->hwndFrom != tree)
        return DefSubclassProc(parent, message, wParam, lParam);
    const auto& draw = reinterpret_cast<const NMTVCUSTOMDRAW*>(lParam)->nmcd;
    const auto result = DefSubclassProc(parent, message, wParam, lParam);
    if (draw.dwDrawStage == CDDS_PREPAINT) return result | CDRF_NOTIFYITEMDRAW;
    if (draw.dwDrawStage == CDDS_ITEMPREPAINT &&
        ((draw.uItemState & (CDIS_SELECTED | CDIS_HOT)) ||
         TreeView_GetSelection(tree) == reinterpret_cast<HTREEITEM>(draw.dwItemSpec)))
        return result | CDRF_NOTIFYPOSTPAINT;
    if (draw.dwDrawStage == CDDS_ITEMPOSTPAINT &&
        ((draw.uItemState & (CDIS_SELECTED | CDIS_HOT)) ||
         TreeView_GetSelection(tree) == reinterpret_cast<HTREEITEM>(draw.dwItemSpec)))
        RoundRow(tree, draw);
    return result;
}

void UpdateTree(HWND window) {
    COLORREF color;
    if (!Sidebar(window) || !ReadTree(window, color)) return;
    auto existing = trees.find(window);
    if (!Current().sidebar || HighContrast()) {
        if (existing != trees.end()) {
            WindhawkUtils::RemoveWindowSubclassFromAnyThread(GetParent(window), TreeParent);
            if (color == existing->second.applied) SetTree(window, existing->second.before);
            trees.erase(existing);
        }
        return;
    }
    DWORD light = 1, bytes = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes) != ERROR_SUCCESS) return;
    const COLORREF desired = light ? RGB(241, 243, 247) : RGB(35, 36, 40);
    if (existing != trees.end() && color == existing->second.applied) {
        if (color == desired) {
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
        color = existing->second.before;
    }
    if (existing == trees.end() && !WindhawkUtils::SetWindowSubclassFromAnyThread(
            GetParent(window), TreeParent, reinterpret_cast<DWORD_PTR>(window)))
        Wh_Log(L"Sidebar custom drawing unavailable");
    trees[window] = {color, desired};
    SetTree(window, desired);
}

void Forget(HWND window) { trees.erase(window); }

void RestoreTrees() {
    WindhawkUtils::RemoveAllWindowSubclasses();
    for (const auto& [window, saved] : trees) {
        COLORREF current;
        if (Sidebar(window) && ReadTree(window, current) && current == saved.applied)
            SetTree(window, saved.before);
    }
    trees.clear();
}

bool Candidate(std::wstring_view name) {
    return name == L"NavigationCommands" || name == L"BottomBorderLine" ||
           name == L"Root" ||
           name == L"NormalModeGrid" || name == L"FileExplorerSearchBox" ||
           name == L"NavigationBarControlGrid" || name == L"CommandBarControlRootGrid" ||
           name == L"TabContainer" || name == L"AppBarButtonInnerBorder" ||
           name == L"SelectedBackgroundPath" || name == L"PART_LayoutRoot" ||
           name == L"FileExplorerAddressBarGrid" ||
           name == L"BorderElement" || name == L"FileExplorerCommandBar" ||
           name == L"FileExplorerSecondaryCommandBar";
}

enum class Part { Field, Bar, Tab, TabFill, Button, Search, FieldBase, Navigation, Divider };
std::optional<Part> Identify(FrameworkElement& element) {
    const auto name = element.Name();
    const bool grid = !!element.try_as<Grid>();
    auto parent = VisualTreeHelper::GetParent(element);
    if (name == L"Root") {
        if (!grid || !parent) return std::nullopt;
        const auto button = parent.try_as<AppBarButton>();
        if (!button || (button.Name() != L"backButton" && button.Name() != L"forwardButton"))
            return std::nullopt;
    }
    for (int depth = 0; parent && depth < 14; ++depth, parent = VisualTreeHelper::GetParent(parent)) {
        const auto type = get_class_name(parent);
        if (name == L"TabContainer" && grid && type == L"Microsoft.UI.Xaml.Controls.TabViewItem") {
            element = parent.as<FrameworkElement>();
            return Part::Tab;
        }
        if (name == L"SelectedBackgroundPath" && element.try_as<Shapes::Path>() &&
            type == L"Microsoft.UI.Xaml.Controls.TabViewItem") return Part::TabFill;
        if (name == L"PART_LayoutRoot" && grid && type == L"FileExplorerExtensions.AddressBarControl")
            return Part::FieldBase;
        if (name == L"NormalModeGrid" && grid && type == L"FileExplorerExtensions.AddressBarControl")
            return Part::Field;
        if (name == L"BorderElement" && element.try_as<Border>()) {
            auto control = parent.try_as<FrameworkElement>();
            if (control && control.Name() == L"FileExplorerSearchBox") return Part::Field;
        }
        if (type == L"FileExplorerExtensions.NavigationBarControl" ||
            type == L"FileExplorerExtensions.CommandBarControl" ||
            type == L"FileExplorerExtensions.CommandBarControl_Wave1") {
            if (name == L"NavigationCommands" && element.try_as<CommandBar>()) return Part::Bar;
            if (name == L"Root" && type == L"FileExplorerExtensions.NavigationBarControl")
                return Part::Navigation;
            if ((name == L"BottomBorderLine" && element.try_as<Border>()) ||
                element.try_as<AppBarSeparator>()) return Part::Divider;
            if (name == L"FileExplorerSearchBox" && element.try_as<Control>()) return Part::Search;
            if (name == L"FileExplorerAddressBarGrid" && grid) return Part::FieldBase;
            if (name == L"AppBarButtonInnerBorder" && element.try_as<Border>()) return Part::Button;
            if (grid && (name == L"NavigationBarControlGrid" || name == L"CommandBarControlRootGrid"))
                return Part::Bar;
            if ((name == L"FileExplorerCommandBar" || name == L"FileExplorerSecondaryCommandBar") &&
                element.try_as<CommandBar>())
                return Part::Bar;
        }
    }
    return std::nullopt;
}

SolidColorBrush Toolbar(bool dark) {
    return SolidColorBrush(dark ? Color{255, 30, 30, 32} : Color{255, 250, 250, 252});
}

SolidColorBrush Recess(bool dark, int contrast) {
    const auto opacity = static_cast<uint8_t>(8 + contrast * 0.28);
    return SolidColorBrush(dark ? Color{opacity, 242, 246, 255} : Color{opacity, 20, 26, 38});
}

struct Edit {
    DependencyProperty key;
    Object before, applied;
};

struct Surface : std::enable_shared_from_this<Surface> {
    weak_ref<FrameworkElement> target;
    DispatcherQueue dispatcher{nullptr};
    Part part;
    event_token theme{};
    std::optional<int64_t> pathChanged;
    Microsoft::UI::Composition::RectangleClip tabClip{nullptr};
    std::optional<int64_t> fillChanged;
    bool updating{}, queued{};
    std::vector<Edit> changes;

    void RoundTab(FrameworkElement const& owner) {
        // Explorer can draw outside a zero-sized Path layout slot.
        const auto geometry = owner.as<Shapes::Path>().Data();
        if (!geometry) return;
        const auto bounds = geometry.Bounds();
        const auto [x,y,width,height] = bounds;
        if (!(width >= 32 && height >= 18)) return;
        const auto visual = Hosting::ElementCompositionPreview::GetElementVisual(owner);
        if (visual.Clip() && visual.Clip() != tabClip) return;
        const float r = std::min<float>(Current().selectionRadius, (height - 6) / 2);
        const Windows::Foundation::Numerics::float2 corner{r, r};
        tabClip = visual.Compositor().CreateRectangleClip(x + 7, y + 1, x + width - 7, y + height - 3,
                                                        corner, corner, corner, corner);
        visual.Clip(tabClip);
        Wh_Log(L"Rounded tab background %.1f by %.1f", width, height);
    }

    void Restore(FrameworkElement const& owner) {
        if (tabClip) {
            try {
                const auto visual = Hosting::ElementCompositionPreview::GetElementVisual(owner);
                if (visual.Clip() == tabClip) visual.Clip(nullptr);
            } catch (...) {}
            tabClip = nullptr;
        }
        for (const auto& edit : changes) {
            try {
                const auto value = owner.ReadLocalValue(edit.key);
                bool same = value == edit.applied;
                if (auto radius = edit.applied.try_as<Windows::Foundation::IReference<CornerRadius>>())
                    same = value && unbox_value_or<CornerRadius>(value, {}) == radius.Value();
                if (auto thickness = edit.applied.try_as<Windows::Foundation::IReference<Thickness>>())
                    same = value && unbox_value_or<Thickness>(value, {}) == thickness.Value();
                if (auto opacity = edit.applied.try_as<Windows::Foundation::IReference<double>>())
                    same = value && unbox_value_or<double>(value, -1) == opacity.Value();
                if (!same) continue;
                if (edit.before == DependencyProperty::UnsetValue()) owner.ClearValue(edit.key);
                else owner.SetValue(edit.key, edit.before);
            } catch (...) {}
        }
        changes.clear();
    }

    void Refresh() noexcept try {
        auto owner = target.get();
        if (!owner || !active || updating) return;
        updating = true;
        struct Reset { bool& flag; ~Reset() { flag = false; } } reset{updating};
        Restore(owner);
        const auto style = Current();
        if (HighContrast() || ((part == Part::Tab || part == Part::TabFill) && !style.tabs) ||
            ((part == Part::Bar || part == Part::Button || part == Part::Navigation ||
              part == Part::Divider) && !style.commands) ||
            ((part == Part::Field || part == Part::FieldBase || part == Part::Search) && !style.navigation)) return;
        const bool dark = owner.ActualTheme() == ElementTheme::Dark;
        auto apply = [&](DependencyProperty key, Object value) {
            if (owner.GetBindingExpression(key)) return;
            auto before = owner.ReadLocalValue(key);
            changes.push_back({key, before, value});
            owner.SetValue(key, value);
            changes.back().applied = owner.ReadLocalValue(key);
        };
        const bool border = !!owner.try_as<Border>();
        const bool grid = !!owner.try_as<Grid>();
        auto background = border ? Border::BackgroundProperty() :
                          grid ? Panel::BackgroundProperty() : Control::BackgroundProperty();
        if (part == Part::TabFill) {
            apply(Shapes::Shape::FillProperty(), SolidColorBrush(
                dark ? Color{255, 58, 60, 66} : Color{255, 224, 230, 239}));
            RoundTab(owner);
        } else if (part == Part::Divider) {
            apply(UIElement::OpacityProperty(), box_value(0.0));
        } else if (part == Part::Bar) {
            apply(background, Toolbar(dark));
            if (grid && owner.Name() == L"NavigationBarControlGrid")
                apply(Grid::BorderThicknessProperty(), box_value(Thickness{0,0,0,0}));
        } else if (part == Part::Navigation) {
            apply(Grid::CornerRadiusProperty(), box_value(CornerRadius{10,10,10,10}));
            apply(background, Recess(dark, style.reflection));
        } else {
            const double r = part == Part::Tab ? style.selectionRadius : part == Part::Button ? 9 : style.radius * 0.66;
            apply(border ? Border::CornerRadiusProperty() : grid ? Grid::CornerRadiusProperty() :
                  Control::CornerRadiusProperty(), box_value(CornerRadius{r,r,r,r}));
            if (part == Part::FieldBase || part == Part::Search) {
                apply(background, SolidColorBrush(Color{0,0,0,0}));
            } else if (part == Part::Field) {
                // The address bar's NormalModeGrid is separate from the editable path.
                apply(background, border ? Recess(dark, style.reflection) : Toolbar(dark));
                apply(border ? Border::BorderBrushProperty() : Grid::BorderBrushProperty(),
                      SolidColorBrush(Color{0,0,0,0}));
            }
        }
    } catch (...) { Wh_Log(L"Skipped unsupported Explorer property"); }

    void Start(FrameworkElement const& owner) {
        theme = owner.ActualThemeChanged([self = weak_from_this()](auto const&, auto const&) {
            if (auto surface = self.lock()) {
                surface->Refresh();
                const DWORD thread = frameThread.load();
                if (thread && surface->part == Part::Tab)
                    PostThreadMessageW(thread, kThemeRefresh, 0, 0);
            }
        });
        if (part == Part::TabFill) {
            pathChanged = owner.RegisterPropertyChangedCallback(Shapes::Path::DataProperty(),
                [self = weak_from_this()](auto const&, auto const&) noexcept {
                try {
                    if (auto surface = self.lock(); surface && active && !surface->queued)
                        surface->QueueRefresh();
                } catch (...) {}
            });
            // Explorer applies its selected-state brush again after creating a tab.
            fillChanged = owner.RegisterPropertyChangedCallback(Shapes::Shape::FillProperty(),
                [self = weak_from_this()](auto const&, auto const&) noexcept {
                    try {
                        auto surface = self.lock();
                        if (!surface || !active || surface->updating || surface->queued) return;
                        surface->QueueRefresh();
                    } catch (...) {}
                });
            QueueRefresh();
        }
        Refresh();
        Wh_Log(L"Explorer %s: %u properties", owner.Name().c_str(), unsigned(changes.size()));
    }

    void QueueRefresh() {
        queued = dispatcher.TryEnqueue(Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
            [self = weak_from_this()] {
                if (auto surface = self.lock()) {
                    surface->queued = false;
                    surface->Refresh();
                }
            });
    }

    void Stop() {
        if (auto owner = target.get()) {
            if (pathChanged)
                owner.UnregisterPropertyChangedCallback(Shapes::Path::DataProperty(), *pathChanged);
            if (theme.value) owner.ActualThemeChanged(theme);
            if (fillChanged)
                owner.UnregisterPropertyChangedCallback(Shapes::Shape::FillProperty(), *fillChanged);
            Restore(owner);
        }
    }
};

std::vector<std::shared_ptr<Surface>> surfaces;

void Track(FrameworkElement const& target, Part part) {
    auto surface = std::make_shared<Surface>();
    surface->target = make_weak(target);
    surface->part = part;
    surface->dispatcher = target.DispatcherQueue();
    if (!surface->dispatcher || !surface->dispatcher.HasThreadAccess()) return;
    {
        std::lock_guard lock(stateLock);
        if (!active) return;
        std::erase_if(surfaces, [](const auto& item) {
            return item->dispatcher.HasThreadAccess() && !item->target.get();
        });
        for (const auto& other : surfaces) {
            if (other->dispatcher.HasThreadAccess() && other->target.get() == target) return;
        }
        surfaces.push_back(surface);
    }
    surface->Start(target);
}

struct Observer : implements<Observer, IVisualTreeServiceCallback2> {
    com_ptr<IXamlDiagnostics> diagnostics;
    com_ptr<IVisualTreeService> service;

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement element,
                                                VisualMutationType mutation) noexcept override try {
        if (!active || mutation != Add) return S_OK;
        const bool separator = element.Type && !wcscmp(element.Type, L"Microsoft.UI.Xaml.Controls.AppBarSeparator");
        if (!separator && (!element.Name || !Candidate(element.Name))) return S_OK;
        Windows::Foundation::IInspectable object;
        check_hresult(diagnostics->GetIInspectableFromHandle(element.Handle,
                        reinterpret_cast<::IInspectable**>(put_abi(object))));
        auto target = object.try_as<FrameworkElement>();
        if (!target) return S_OK;
        const auto part = Identify(target);
        if (!part) return S_OK;
        Track(target, *part);
        if (target.Name() == L"FileExplorerCommandBar") {
            auto parent = VisualTreeHelper::GetParent(target);
            for (int depth = 0; parent && depth < 14; ++depth) {
                const auto type = get_class_name(parent);
                if (type == L"FileExplorerExtensions.CommandBarControl" ||
                    type == L"FileExplorerExtensions.CommandBarControl_Wave1") break;
                if (auto grid = parent.try_as<Grid>()) Track(grid, Part::Bar);
                parent = VisualTreeHelper::GetParent(parent);
            }
        }
        return S_OK;
    } catch (...) {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle, VisualElementState, LPCWSTR) noexcept override {
        return S_OK;
    }
};

com_ptr<Observer> observer;

struct DiagnosticsSite : implements<DiagnosticsSite, IObjectWithSite> {
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* site) noexcept override try {
        std::lock_guard lock(stateLock);
        if (!site || !active || observer) return S_OK;
        auto watcher = make_self<Observer>();
        check_hresult(site->QueryInterface(IID_PPV_ARGS(watcher->diagnostics.put())));
        watcher->service = watcher->diagnostics.as<IVisualTreeService>();
        observer = std::move(watcher);
        SetEvent(siteReady);
        return S_OK;
    } catch (...) {
        return to_hresult();
    }

    HRESULT STDMETHODCALLTYPE GetSite(REFIID, void** result) noexcept override {
        if (result) *result = nullptr;
        return E_NOINTERFACE;
    }
};

struct Factory : implements<Factory, IClassFactory> {
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** result) noexcept override try {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        return make<DiagnosticsSite>().as(iid, result);
    } catch (...) {
        return to_hresult();
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override { return S_OK; }
};

DWORD WINAPI WatchShell(void*) noexcept try {
    init_apartment(apartment_type::multi_threaded);
    struct Apartment { ~Apartment() { uninit_apartment(); } } apartment;
    HRESULT status = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    for (int attempt = 0; active && attempt < 24; ++attempt) {
        if (GetModuleHandleW(L"Microsoft.Internal.FrameworkUdk.dll")) {
            const auto xaml = GetModuleHandleW(L"Microsoft.Internal.FrameworkUdk.dll");
            const auto connect = reinterpret_cast<decltype(&InitializeXamlDiagnosticsEx)>(
                GetProcAddress(xaml, "InitializeXamlDiagnosticsEx"));
            if (!connect) break;
            HMODULE self{};
            wchar_t path[32768];
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<PCWSTR>(&WatchShell), &self)) break;
            const auto length = GetModuleFileNameW(self, path, ARRAYSIZE(path));
            if (!length || length == ARRAYSIZE(path)) break;
            for (int endpoint = 1; active && endpoint <= 32; ++endpoint) {
                wchar_t name[48];
                swprintf(name, ARRAYSIZE(name), L"WinUIVisualDiagConnection%d", endpoint);
                status = connect(name, GetCurrentProcessId(), L"", path, kDiagnosticsId, nullptr);
                if (status != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) break;
            }
            if (status != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) break;
        }
        if (WaitForSingleObject(stopping, 500) != WAIT_TIMEOUT) break;
    }
    if (active && SUCCEEDED(status)) {
        const HANDLE events[]{stopping, siteReady};
        if (WaitForMultipleObjects(ARRAYSIZE(events), events, FALSE, 6000) != WAIT_OBJECT_0 + 1) {
            status = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
    }
    com_ptr<Observer> watcher;
    {
        std::lock_guard lock(stateLock);
        watcher = observer;
    }
    bool advised = false;
    if (active && watcher && SUCCEEDED(status)) {
        status = watcher->service->AdviseVisualTreeChange(watcher.get());
        advised = SUCCEEDED(status);
    }
    Wh_Log(L"Explorer XAML diagnostics %s (0x%08X)", advised ? L"attached" : L"unavailable",
           static_cast<unsigned>(status));
    if (advised) {
        WaitForSingleObject(stopping, INFINITE);
        status = watcher->service->UnadviseVisualTreeChange(watcher.get());
        if (FAILED(status)) Wh_Log(L"Unadvise failed (0x%08X)", static_cast<unsigned>(status));
    }
    {
        std::lock_guard lock(stateLock);
        observer = nullptr;
    }
    return 0;
} catch (...) {
    Wh_Log(L"Explorer diagnostics startup failed");
    return 0;
}

}  // namespace ExplorerChrome

#pragma clang diagnostic ignored "-Wdll-attribute-on-redeclaration"
using winrt::to_hresult;
extern "C" __declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID id, REFIID iid, void** result) try {
    if (!result) return E_POINTER;
    *result = nullptr;
    if (id != ExplorerChrome::kDiagnosticsId) return CLASS_E_CLASSNOTAVAILABLE;
    return winrt::make<ExplorerChrome::Factory>().as(iid, result);
} catch (...) {
    return to_hresult();
}

extern "C" __declspec(dllexport) HRESULT WINAPI DllCanUnloadNow() {
    return winrt::get_module_lock() ? S_FALSE : S_OK;
}

namespace ExplorerChrome {
bool Initialize() {
    LoadSettings();
    stopping = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopping) return FALSE;
    siteReady = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!siteReady) CloseHandle(stopping);
    return siteReady != nullptr;
}

void InspectWindow(HWND window) {
    frameThread = GetCurrentThreadId();
    if (Sidebar(window)) {
        UpdateTree(window);
        return;
    }
    if (!ClassIs(window, L"CabinetWClass")) return;
    EnumChildWindows(window, [](HWND child, LPARAM) -> BOOL {
        try { if (Sidebar(child)) UpdateTree(child); } catch (...) {}
        return TRUE;
    }, 0);
    if (worker) return;
    active = true;
    worker = CreateThread(nullptr, 0, WatchShell, nullptr, 0, nullptr);
    if (!worker) Wh_Log(L"Could not start Explorer discovery: %lu", GetLastError());
}

void Reload() {
    LoadSettings();
    std::vector<std::shared_ptr<Surface>> current;
    {
        std::lock_guard lock(stateLock);
        current = surfaces;
    }
    for (const auto& surface : current) {
        try {
            surface->dispatcher.TryEnqueue([surface] { surface->Refresh(); });
        } catch (...) {
            Wh_Log(L"Explorer dispatcher unavailable while applying settings");
        }
    }
}

void Shutdown() {
    frameThread = 0;
    active = false;
    SetEvent(stopping);
    if (worker) {
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
    }
    std::vector<std::shared_ptr<Surface>> current;
    {
        std::lock_guard lock(stateLock);
        current.swap(surfaces);
    }
    for (const auto& surface : current) {
        try {
            if (surface->dispatcher.HasThreadAccess()) {
                surface->Stop();
            } else {
                auto done = std::make_shared<winrt::handle>(CreateEventW(nullptr, TRUE, FALSE, nullptr));
                if (*done && surface->dispatcher.TryEnqueue([surface, done] {
                        try { surface->Stop(); } catch (...) {}
                        SetEvent(done->get());
                    })) {
                    WaitForSingleObject(done->get(), 2000);
                }
            }
        } catch (...) {
            Wh_Log(L"Explorer UI dispatcher closed during restore");
        }
    }
    CloseHandle(siteReady);
    CloseHandle(stopping);
}

}  // namespace ExplorerChrome
