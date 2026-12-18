#include <windows.h>
#include <ocidl.h>
#include <xamlom.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Media.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

namespace {
using namespace winrt;
using namespace Windows::Foundation;
using namespace Windows::UI;
using namespace Windows::UI::Core;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

#if WIN11GLASS_LAUNCHER
constexpr CLSID kDiagnosticsId{0xe0461abc, 0x3a54, 0x4113, {0xa8, 0xcf, 0x2c, 0xf3, 0xd2, 0x79, 0x67, 0xd1}};
#else
constexpr CLSID kDiagnosticsId{0x8506b783, 0xea3c, 0x4ce5, {0xba, 0xc1, 0xd2, 0xca, 0xd4, 0x09, 0xf7, 0x38}};
#endif
std::atomic<bool> active;
HANDLE stopping, siteReady, worker;

struct Settings {
    int radius, tint;
    bool solid;
#if WIN11GLASS_LAUNCHER
    bool reflection, search, cards, field;
#else
    bool quick, tiles, notifications;
#endif
};
std::mutex stateLock;
Settings settings;

void LoadSettings() {
    std::lock_guard lock(stateLock);
    settings = {std::clamp(Wh_GetIntSetting(L"radius"), 4, 32),
                std::clamp(Wh_GetIntSetting(L"tint"), WIN11GLASS_LAUNCHER ? 30 : 25, 100),
                Wh_GetIntSetting(L"solid") != 0
#if WIN11GLASS_LAUNCHER
                , Wh_GetIntSetting(L"reflection") != 0, Wh_GetIntSetting(L"search") != 0
                , Wh_GetIntSetting(L"cards") != 0, Wh_GetIntSetting(L"field") != 0
#else
                , Wh_GetIntSetting(L"quickSettings") != 0, Wh_GetIntSetting(L"tiles") != 0,
                Wh_GetIntSetting(L"notifications") != 0
#endif
    };
}

bool FavoriteName(std::wstring_view name) {
#if WIN11GLASS_LAUNCHER
    return name.empty() || name == L"AcrylicBorder" || name == L"LayerBorder" ||
           name == L"BorderElement" || name == L"ContentBorder" || name == L"MainContent" ||
           name == L"StartDropShadow" || name == L"RightCompanionDropShadow";
#else
    return name == L"NotificationCenterGrid" || name == L"CalendarCenterGrid" ||
           name == L"ControlCenterRegion" || name == L"MediaTransportControlsRegion" ||
           name == L"ToggleButton" || name == L"SplitL2Button" ||
           name == L"FooterGrid" || name == L"L1Grid";
#endif
}

bool ExpectedContainer(FrameworkElement const& target) {
    const auto name = target.Name();
    if (!FavoriteName(name)) return false;
#if WIN11GLASS_LAUNCHER
    if (name == L"MainContent" ? !target.try_as<Grid>() : !target.try_as<Border>()) return false;
    const auto root = VisualTreeHelper::GetParent(target).try_as<Grid>();
    if (name.empty() || name == L"BorderElement") {
        if (!root) return false;
        const auto control = VisualTreeHelper::GetParent(root);
        if (!control) return false;
        if (name.empty())
            return root.Name() == L"RootGrid" && get_class_name(control) == L"StartMenu.CategoryControl";
        return get_class_name(control) == L"StartMenu.SearchBoxToggleButton";
    }
    if (name == L"ContentBorder" && !VisualTreeHelper::GetParent(target).try_as<GridViewItem>())
        return false;
#else
    if (name == L"ToggleButton" || name == L"SplitL2Button") {
        const auto type = get_class_name(target);
        return target.try_as<Control>() && (type == L"ControlCenter.PaginatedToggleButton" ||
                                            type == L"QuickActions.AccessibleToggleButton");
    }
    if (!target.try_as<Grid>()) return false;
#endif
    auto parent = VisualTreeHelper::GetParent(target);
    for (int i = 0; parent && i < 12; ++i, parent = VisualTreeHelper::GetParent(parent)) {
        const auto type = get_class_name(parent);
#if WIN11GLASS_LAUNCHER
        if (root && type == L"StartMenu.StartBlendedFlexFrame") {
            if (name == L"MainContent")
                return root.Name() == L"MainMenu" || root.Name() == L"CompanionRoot";
            if (name == L"StartDropShadow") return root.Name() == L"AnimationRoot";
            if (name == L"RightCompanionDropShadow") return root.Name() == L"RightCompanionContainerGrid";
        }
        if (name == L"LayerBorder" && type == L"Cortana.UI.Views.TaskbarSearchPage") return true;
        if (name == L"ContentBorder" && type == L"StartDocked.PinnedList") return true;
        if (name == L"AcrylicBorder" &&
            (type == L"StartMenu.StartBlendedFlexFrame" || type == L"StartDocked.LauncherFrame")) return true;
#else
        if (name == L"NotificationCenterGrid" || name == L"CalendarCenterGrid") {
            if (type == L"ActionCenter.NotificationCenterPage") return true;
        } else if (type == L"ControlCenter.ControlCenterPage" ||
                   type == L"ControlCenter.ControlCenterView" ||
                   type == L"ControlCenter.MediaTransportControls") return true;
#endif
    }
    return false;
}

Brush Material(bool dark, Settings options) {
    const Color tint = dark ? Color{255, 19, 39, 52} : Color{255, 229, 242, 250};
    const Color fallback = dark ? Color{255, 32, 39, 50} : Color{255, 235, 241, 249};
    if (!options.solid) {
        try {
            if (!ViewManagement::UISettings().AdvancedEffectsEnabled())
                return SolidColorBrush(fallback);
            // These shell windows already feed the desktop to Backdrop.
            // Lower tint, keeping full brush coverage to blur fine detail.
            AcrylicBrush acrylic;
            acrylic.BackgroundSource(AcrylicBackgroundSource::Backdrop);
            acrylic.TintColor(tint);
            acrylic.FallbackColor(fallback);
            const double amount = options.tint / 100.0;
            acrylic.TintOpacity(amount);
            acrylic.TintLuminosityOpacity((dark ? 0.22 : 0.40) + amount * 0.44);
            return acrylic;
        } catch (const hresult_error&) {}
    }
    return SolidColorBrush(fallback);
}

struct Property {
    DependencyProperty id{nullptr};
    Windows::Foundation::IInspectable original{nullptr};
    Windows::Foundation::IInspectable applied{nullptr};
    bool owns{};

    void Set(FrameworkElement const& owner, DependencyProperty key,
             Windows::Foundation::IInspectable const& value) {
        if (owner.GetBindingExpression(key)) return;
        id = key;
        original = owner.ReadLocalValue(key);
        owner.SetValue(key, value);
        applied = owner.ReadLocalValue(key);
        owns = true;
    }

    void Restore(FrameworkElement const& owner) {
        if (!owns) return;
        const auto current = owner.ReadLocalValue(id);
        bool matches = current == applied;
        if (auto radius = applied.try_as<IReference<CornerRadius>>())
            matches = current && unbox_value_or<CornerRadius>(current, {}) == radius.Value();
        if (auto width = applied.try_as<IReference<Thickness>>())
            matches = current && unbox_value_or<Thickness>(current, {}) == width.Value();
        if (matches) {
            if (original == DependencyProperty::UnsetValue()) owner.ClearValue(id);
            else owner.SetValue(id, original);
        }
        owns = false;
    }
};

struct Surface : std::enable_shared_from_this<Surface> {
    weak_ref<FrameworkElement> target;
    CoreDispatcher dispatcher{nullptr};
    event_token theme{};
    Property background, corners, rim, thickness;

    void Restore(FrameworkElement const& owner) {
        background.Restore(owner);
        corners.Restore(owner);
        rim.Restore(owner);
        thickness.Restore(owner);
    }

    static LinearGradientBrush Edge(bool dark) {
        LinearGradientBrush brush;
        brush.StartPoint({0, 0});
        brush.EndPoint({0, 1});
        auto add = [&](double offset, Color color) {
            GradientStop stop;
            stop.Offset(offset);
            stop.Color(color);
            brush.GradientStops().Append(stop);
        };
        add(0, dark ? Color{104, 224, 242, 255} : Color{206, 255, 255, 255});
        add(0.32, {33, 166, 198, 232});
        add(0.84, {42, 46, 69, 93});
        add(1, {68, 158, 192, 228});
        return brush;
    }

#if !WIN11GLASS_LAUNCHER
    void StyleQuick(FrameworkElement const& owner, Settings options) {
        if (!options.quick) return;
        const bool dark = owner.ActualTheme() == ElementTheme::Dark;
        const auto name = owner.Name();
        const double radius = options.radius;
        if (auto control = owner.try_as<Control>()) {
            if (!options.tiles) return;
            double left = std::min(16.0, radius * 0.72), right = left;
            if (name == L"SplitL2Button") left = 2;
            else {
                const auto parent = VisualTreeHelper::GetParent(control);
                if (parent) {
                    for (int i = 0; i < VisualTreeHelper::GetChildrenCount(parent); ++i) {
                        const auto item = VisualTreeHelper::GetChild(parent, i).try_as<FrameworkElement>();
                        if (item && item.Name() == L"SplitL2Button") right = 2;
                    }
                }
            }
            corners.Set(owner, Control::CornerRadiusProperty(), box_value(CornerRadius{left,right,right,left}));
            rim.Set(owner, Control::BorderBrushProperty(), Edge(dark));
        } else if (name == L"FooterGrid") {
            background.Set(owner, Panel::BackgroundProperty(), SolidColorBrush(
                dark ? Color{62, 12, 20, 33} : Color{65, 214, 229, 245}));
            corners.Set(owner, Grid::CornerRadiusProperty(), box_value(CornerRadius{0,0,radius,radius}));
        } else if (name == L"L1Grid") {
            background.Set(owner, Panel::BackgroundProperty(), SolidColorBrush(Color{0,0,0,0}));
            corners.Set(owner, Grid::CornerRadiusProperty(), box_value(CornerRadius{radius,radius,radius,radius}));
        } else {
            background.Set(owner, Panel::BackgroundProperty(), Material(dark, options));
            corners.Set(owner, Grid::CornerRadiusProperty(), box_value(CornerRadius{radius,radius,radius,radius}));
            rim.Set(owner, Grid::BorderBrushProperty(), Edge(dark));
            thickness.Set(owner, Grid::BorderThicknessProperty(), box_value(Thickness{1,1,1,1}));
        }
        Wh_Log(L"Quick Settings %s: corner=%d, background=%d", name.c_str(), corners.owns, background.owns);
    }
#endif

    void Refresh() {
        const auto owner = target.get();
        if (!owner || !active) return;
        Restore(owner);
        HIGHCONTRASTW contrast{sizeof(contrast)};
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
            (contrast.dwFlags & HCF_HIGHCONTRASTON)) return;

        Settings options;
        {
            std::lock_guard lock(stateLock);
            options = settings;
        }
#if WIN11GLASS_LAUNCHER
        if (owner.Name() == L"LayerBorder" && !options.search) return;
        const bool inner = owner.Name() == L"MainContent";
        if (inner || owner.Name() == L"StartDropShadow" || owner.Name() == L"RightCompanionDropShadow") {
            // The content grid sits one effective pixel inside the glass on all sides.
            const double r = options.radius - (inner ? 1 : 0);
            corners.Set(owner, corners.id, box_value(CornerRadius{r,r,r,r}));
            Wh_Log(L"Start %s radius %.0f applied=%d", owner.Name().c_str(), r, corners.owns);
            return;
        }
        const bool field = owner.Name() == L"BorderElement";
        const bool highlight = owner.Name() == L"ContentBorder";
        if (field || highlight || owner.Name().empty()) {
            if (field ? !options.field : !options.cards) return;
            const double r = field ? 16.0 : std::min(highlight ? 13.0 : 20.0, options.radius * 0.72);
            corners.Set(owner, Border::CornerRadiusProperty(), box_value(CornerRadius{r,r,r,r}));
            // Keep native visual-state fills for hover, keyboard focus and press.
            if (!highlight && corners.owns) {
                const bool dark = owner.ActualTheme() == ElementTheme::Dark;
                if (field)
                    background.Set(owner, Border::BackgroundProperty(), SolidColorBrush(
                        dark ? Color{31, 215, 232, 255} : Color{158, 255, 255, 255}));
                if (options.reflection) {
                    auto edge = Edge(dark);
                    edge.Opacity(field ? 0.78 : 0.52);
                    rim.Set(owner, Border::BorderBrushProperty(), edge);
                }
            }
            Wh_Log(L"Start %s corners=%d", field ? L"field" : highlight ? L"pin" : L"category", corners.owns);
            return;
        }
#else
        if (owner.Name() != L"NotificationCenterGrid" && owner.Name() != L"CalendarCenterGrid") {
            StyleQuick(owner, options);
            return;
        }
        if (!options.notifications) return;
        options.tint = std::max(options.tint, 85);
#endif
        if (!owner.GetBindingExpression(background.id)) {
            background.original = owner.ReadLocalValue(background.id);
            if (background.original == DependencyProperty::UnsetValue() ||
                background.original.try_as<SolidColorBrush>() || background.original.try_as<AcrylicBrush>()) {
                owner.SetValue(background.id, Material(owner.ActualTheme() == ElementTheme::Dark, options));
                background.applied = owner.ReadLocalValue(background.id);
                background.owns = true;
            }
        }
        if (background.owns && !owner.GetBindingExpression(corners.id)) {
            corners.original = owner.ReadLocalValue(corners.id);
            if (corners.original == DependencyProperty::UnsetValue() ||
                corners.original.try_as<IReference<CornerRadius>>()) {
                const double radius = options.radius;
                owner.SetValue(corners.id, box_value(CornerRadius{radius, radius, radius, radius}));
                corners.applied = owner.ReadLocalValue(corners.id);
                corners.owns = true;
            }
        }
#if WIN11GLASS_LAUNCHER
        if (background.owns && corners.owns && options.reflection) {
            rim.Set(owner, Border::BorderBrushProperty(), Edge(owner.ActualTheme() == ElementTheme::Dark));
            if (rim.owns)
                thickness.Set(owner, Border::BorderThicknessProperty(), box_value(Thickness{1,1,1,1}));
        }
#endif
        if (background.owns) Wh_Log(L"Styled native panel %s", owner.Name().c_str());
    }

    void Start(FrameworkElement const& owner) {
        if (owner.try_as<Border>()) {
            background.id = Border::BackgroundProperty();
            corners.id = Border::CornerRadiusProperty();
        } else {
            background.id = Panel::BackgroundProperty();
            corners.id = Grid::CornerRadiusProperty();
        }
        const auto weak = weak_from_this();
        theme = owner.ActualThemeChanged([weak](auto const&, auto const&) {
            try { if (auto self = weak.lock()) self->Refresh(); } catch (...) {}
        });
        Refresh();
    }

    void Stop() {
        if (const auto owner = target.get()) {
            if (theme.value) owner.ActualThemeChanged(theme);
            Restore(owner);
        }
    }
};

std::vector<std::shared_ptr<Surface>> surfaces;

struct Observer : implements<Observer, IVisualTreeServiceCallback2> {
    com_ptr<IXamlDiagnostics> diagnostics;
    com_ptr<IVisualTreeService> service;

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement element,
                                                VisualMutationType mutation) noexcept override try {
        if (!active || mutation != Add) return S_OK;
#if WIN11GLASS_LAUNCHER
        if (!element.Type) return S_OK;
        if (std::wstring_view(element.Type) != L"Windows.UI.Xaml.Controls.Border" &&
            !(element.Name && std::wstring_view(element.Name) == L"MainContent" &&
              std::wstring_view(element.Type) == L"Windows.UI.Xaml.Controls.Grid")) return S_OK;
#endif
        if (!FavoriteName(element.Name ? element.Name : L"")) return S_OK;
        Windows::Foundation::IInspectable object;
        check_hresult(diagnostics->GetIInspectableFromHandle(element.Handle,
                        reinterpret_cast<::IInspectable**>(put_abi(object))));
        const auto target = object.try_as<FrameworkElement>();
        if (!target || !ExpectedContainer(target)) return S_OK;
        auto surface = std::make_shared<Surface>();
        surface->target = make_weak(target);
        surface->dispatcher = target.Dispatcher();
        {
            std::lock_guard lock(stateLock);
            if (!active) return S_OK;
            std::erase_if(surfaces, [](const auto& item) {
                return item->dispatcher.HasThreadAccess() && !item->target.get();
            });
            for (const auto& other : surfaces) {
                if (other->dispatcher.HasThreadAccess() && other->target.get() == target) return S_OK;
            }
            surfaces.push_back(surface);
        }
        surface->Start(target);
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
        if (GetModuleHandleW(L"Windows.UI.Xaml.dll")) {
            const auto xaml = GetModuleHandleW(L"Windows.UI.Xaml.dll");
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
                swprintf(name, ARRAYSIZE(name), L"VisualDiagConnection%d", endpoint);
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
    Wh_Log(L"Shell panel XAML diagnostics %s (0x%08X)", advised ? L"attached" : L"unavailable",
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
    Wh_Log(L"Shell panel diagnostics startup failed");
    return 0;
}

}  // namespace

#pragma clang diagnostic ignored "-Wdll-attribute-on-redeclaration"
extern "C" __declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID id, REFIID iid, void** result) try {
    if (!result) return E_POINTER;
    *result = nullptr;
    if (id != kDiagnosticsId) return CLASS_E_CLASSNOTAVAILABLE;
    return make<Factory>().as(iid, result);
} catch (...) {
    return to_hresult();
}

extern "C" __declspec(dllexport) HRESULT WINAPI DllCanUnloadNow() {
    return winrt::get_module_lock() ? S_FALSE : S_OK;
}

BOOL Wh_ModInit() {
    LoadSettings();
    stopping = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopping) return FALSE;
    siteReady = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!siteReady) CloseHandle(stopping);
    return siteReady != nullptr;
}

void Wh_ModAfterInit() {
    active = true;
    worker = CreateThread(nullptr, 0, WatchShell, nullptr, 0, nullptr);
    if (!worker) Wh_Log(L"Could not start shell panel discovery: %lu", GetLastError());
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    std::vector<std::shared_ptr<Surface>> current;
    {
        std::lock_guard lock(stateLock);
        current = surfaces;
    }
    for (const auto& surface : current) {
        try {
            surface->dispatcher.RunAsync(CoreDispatcherPriority::Normal, [surface] { surface->Refresh(); });
        } catch (...) {
            Wh_Log(L"Shell panel dispatcher unavailable while applying settings");
        }
    }
}

void Wh_ModUninit() {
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
                const auto cleanup = surface->dispatcher.RunAsync(CoreDispatcherPriority::Normal,
                    [surface] { surface->Stop(); });
                if (cleanup.wait_for(std::chrono::seconds(2)) != AsyncStatus::Completed) {
                    Wh_Log(L"Shell panel cleanup pending on its UI dispatcher");
                }
            }
        } catch (...) {
            Wh_Log(L"Shell panel UI dispatcher closed during restore");
        }
    }
    CloseHandle(siteReady);
    CloseHandle(stopping);
}
