// ==WindhawkMod==
// @id              win11glass-dock
// @name            Win11Glass Dock
// @description     Rounded glass for the taskbar, tray and shared Windows hardware HUD
// @version         0.4.4
// @author          Win11Glass
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -lole32 -loleaut32 -lruntimeobject
// ==/WindhawkMod==

// ==WindhawkModSettings==
/*
- material: 0
  $name: Material (0 Hybrid, 1 Clear, 2 Tinted)
- tint: 0
  $name: Tint opacity override (0 adaptive, 1–100 percent)
- radius: 21
  $name: Corner radius (effective pixels)
- inset: 4
  $name: Vertical inset (effective pixels)
- rim: 45
  $name: Edge highlight (percent)
- tray: true
  $name: Style the system tray
- hardwareHud: true
  $name: Glass hardware HUD (volume, brightness and other indicators)
- hudTint: 34
  $name: Hardware HUD glass tint (25-100 percent)
- music: true
  $name: Show music player
- hideIdle: false
  $name: Hide player when no media session is available
- solid: false
  $name: Always use opaque material
*/
// ==/WindhawkModSettings==

#include <windows.h>
#include <ocidl.h>
#include <xamlom.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Media.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <optional>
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

constexpr CLSID kDiagnosticsId{0x144052c7, 0xa324, 0x4976, {0xb0, 0xe5, 0x95, 0x87, 0xf1, 0x8e, 0xab, 0xfb}};
std::atomic<bool> active;
HANDLE stopping;
HANDLE siteReady;
HANDLE worker;

struct Settings {
    int material, tint, radius, inset, rim;
    bool tray, solid, music, hideIdle, hardwareHud;
    int hudTint;
};

std::mutex stateLock;
Settings settings;
unsigned settingsRevision;

bool HighContrast() {
    HIGHCONTRASTW contrast{sizeof(contrast)};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

Brush Glass(bool dark, bool tray, Settings options) {
    const Color tint = dark ? Color{255, 30, 37, 47} : Color{255, 235, 241, 249};
    const Color fallback = dark ? Color{255, 33, 40, 51} : Color{255, 230, 237, 247};
    if (options.solid) {
        return SolidColorBrush(fallback);
    }

    try {
        AcrylicBrush brush;
        brush.BackgroundSource(AcrylicBackgroundSource::HostBackdrop);
        brush.FallbackColor(fallback);
        brush.TintColor(tint);
        const double adaptive = options.material == 1 ? 0.20 :
                                options.material == 2 ? 0.77 : tray ? 0.55 : 0.34;
        const double amount = options.tint > 0 ? options.tint / 100.0 : adaptive;
        brush.TintOpacity(amount);
        brush.TintLuminosityOpacity(0.28 + amount * 0.48);
        // Inactive taskbars can switch to Acrylic's fallback tint.
        if (ViewManagement::UISettings().AdvancedEffectsEnabled()) {
            const double minimum = tray ? 0.78 : 0.70;
            brush.Opacity(minimum + amount * (1 - minimum));
        }
        return brush;
    } catch (const hresult_error&) {
        return SolidColorBrush(fallback);
    }
}

// Keep in sync with Material in shared/shell-panels.inc. This island uses
// the Quick Settings backdrop treatment independently of taskbar tint.
Brush HudMaterial(bool dark, Settings options) {
    const Color fallback = dark ? Color{255, 32, 39, 50} : Color{255, 235, 241, 249};
    if (!options.solid) try {
        if (ViewManagement::UISettings().AdvancedEffectsEnabled()) {
            AcrylicBrush brush;
            brush.BackgroundSource(AcrylicBackgroundSource::Backdrop);
            brush.TintColor(dark ? Color{255, 19, 39, 52} : Color{255, 229, 242, 250});
            brush.FallbackColor(fallback);
            const double amount = options.hudTint / 100.0;
            brush.TintOpacity(amount);
            brush.TintLuminosityOpacity((dark ? 0.22 : 0.40) + amount * 0.44);
            return brush;
        }
    } catch (const hresult_error&) {
        Wh_Log(L"HUD acrylic unavailable, using solid tint");
    }
    return SolidColorBrush(fallback);
}

Brush Reflection(bool dark, int intensity, bool rim) {
    LinearGradientBrush gradient;
    gradient.StartPoint({0, 0});
    gradient.EndPoint({0, 1});
    auto add = [&](double offset, int alpha, bool shade = false) {
        GradientStop stop;
        stop.Offset(offset);
        const auto strength = static_cast<uint8_t>(alpha * intensity / 100);
        stop.Color(shade ? Color{strength, 14, 29, 53} : Color{strength, 225, 242, 255});
        gradient.GradientStops().Append(stop);
    };
    add(0, rim ? 202 : 67);
    add(0.22, rim ? 96 : 17);
    add(0.63, rim ? 37 : 0, !dark);
    add(0.92, rim ? 55 : 29, true);
    add(1, rim ? 119 : 12, !dark);
    return gradient;
}

struct NativeBackground {
    weak_ref<UIElement> element;
    Windows::Foundation::IInspectable original{nullptr};
    bool changed{};
    int64_t visibilityToken{};

    void Restore() {
        auto target = element.get();
        auto property = UIElement::VisibilityProperty();
        if (changed && target) {
            target.UnregisterPropertyChangedCallback(property, visibilityToken);
        }
        if (changed && target && target.Visibility() == Visibility::Collapsed) {
            if (original == DependencyProperty::UnsetValue()) {
                target.ClearValue(property);
            } else {
                target.SetValue(property, original);
            }
        }
        changed = false;
    }

    void Hide(UIElement const& target) {
        if (!target) {
            return;
        }
        if (changed && element.get() == target) return;
        Restore();
        const auto property = UIElement::VisibilityProperty();
        auto local = target.ReadLocalValue(property);
        if (local != DependencyProperty::UnsetValue() && !local.try_as<IReference<Visibility>>()) {
            return;
        }
        element = make_weak(target);
        original = local;
        visibilityToken = target.RegisterPropertyChangedCallback(property,
            [](DependencyObject const& sender, DependencyProperty const&) noexcept {
                try {
                    const auto background = sender.as<UIElement>();
                    if (active && background.Visibility() == Visibility::Visible && !HighContrast()) {
                        background.Visibility(Visibility::Collapsed);
                    }
                } catch (...) {}
            });
        changed = true;
        target.Visibility(Visibility::Collapsed);
    }
};

FrameworkElement Child(DependencyObject const& parent, std::wstring_view name,
                       std::wstring_view type = {}) {
    for (int i = 0; i < VisualTreeHelper::GetChildrenCount(parent); ++i) {
        const auto child = VisualTreeHelper::GetChild(parent, i).try_as<FrameworkElement>();
        if (child && child.Name() == name && (type.empty() || get_class_name(child) == type)) {
            return child;
        }
    }
    return nullptr;
}

std::optional<Rect> ButtonBounds(FrameworkElement const& repeater, Panel const& owner) {
    std::optional<Rect> result;
    for (int i = 0; i < VisualTreeHelper::GetChildrenCount(repeater); ++i) {
        const auto button = VisualTreeHelper::GetChild(repeater, i).try_as<FrameworkElement>();
        if (!button || button.Visibility() != Visibility::Visible || !button.IsHitTestVisible() ||
            button.ActualWidth() < 12 || button.ActualHeight() < 12) {
            continue;
        }
        const auto type = get_class_name(button);
        if (type != L"Taskbar.TaskListButton" && type != L"Taskbar.ExperienceToggleButton" &&
            type != L"Taskbar.OverflowToggleButton" &&
            !std::wstring_view(type).starts_with(L"SearchUx.SearchUI.")) {
            continue;
        }
        auto area = button.TransformToVisual(owner).TransformBounds(
            {0, 0, static_cast<float>(button.ActualWidth()), static_cast<float>(button.ActualHeight())});
        // ItemsRepeater parks recycled buttons outside the visible viewport.
        const float end = std::min(area.X + area.Width, static_cast<float>(owner.ActualWidth()));
        area.X = std::max(area.X, 0.0f);
        area.Width = end - area.X;
        if (!std::isfinite(area.Width) || area.Width < 1 || area.Y + area.Height <= 0 ||
            area.Y >= owner.ActualHeight()) continue;
        if (!result) {
            result = area;
            continue;
        }
        const float right = std::max(result->X + result->Width, area.X + area.Width);
        const float bottom = std::max(result->Y + result->Height, area.Y + area.Height);
        result->X = std::min(result->X, area.X);
        result->Y = std::min(result->Y, area.Y);
        result->Width = right - result->X;
        result->Height = bottom - result->Y;
    }
    return result;
}
namespace media = Windows::Media::Control;
using Session = media::GlobalSystemMediaTransportControlsSession;
using Manager = media::GlobalSystemMediaTransportControlsSessionManager;
using Stream = Windows::Storage::Streams::IRandomAccessStreamWithContentType;

struct Track {
    hstring title, artist;
    Stream artwork{nullptr};
    bool available{}, playing{}, previous{}, toggle{}, next{};
    double progress{}, remaining{};
};

Track track;
unsigned trackRevision = 1;
enum class Command { None, Previous, Toggle, Next };
std::atomic<Command> pending{Command::None};
HANDLE mediaWake;

FontIcon Symbol(PCWSTR glyph, double size) {
    FontIcon icon;
    icon.FontFamily(FontFamily(L"Segoe Fluent Icons"));
    icon.Glyph(glyph);
    icon.FontSize(size);
    return icon;
}

Button Transport(PCWSTR label, PCWSTR glyph, Command command, bool enabled, bool dark) {
    Button button;
    const bool primary = command == Command::Toggle;
    button.Width(28);
    button.Height(28);
    button.MinWidth(0);
    button.MinHeight(0);
    button.Padding({0, 0, 0, 0});
    button.BorderThickness({0, 0, 0, 0});
    button.CornerRadius({14, 14, 14, 14});
    button.Background(SolidColorBrush(dark ? Color{uint8_t(primary ? 44 : 0), 237, 245, 255}
                                           : Color{uint8_t(primary ? 31 : 0), 24, 34, 51}));
    button.Content(Symbol(glyph, primary ? 14 : 12));
    button.IsEnabled(enabled);
    Automation::AutomationProperties::SetName(button, label);
    ToolTipService::SetToolTip(button, box_value(label));
    button.Click([command](auto const&, auto const&) {
        if (active) {
            pending.store(command);
            SetEvent(mediaWake);
        }
    });
    return button;
}

Border PlayerBubble(Track const& song, Settings options, bool dark, double width, double height) {
    Border shell;
    shell.Width(width);
    shell.Height(height);
    const double radius = std::min(height / 2, double(options.radius));
    shell.CornerRadius({radius, radius, radius, radius});
    shell.Background(Glass(dark, true, options));
    shell.BorderBrush(Reflection(dark, options.rim, true));
    shell.BorderThickness({1, 1, 1, 1});
    Border sheen;
    sheen.CornerRadius({radius - 1, radius - 1, radius - 1, radius - 1});
    sheen.Background(Reflection(dark, options.rim, false));
    shell.Child(sheen);
    StackPanel row;
    row.Orientation(Orientation::Horizontal);
    row.VerticalAlignment(VerticalAlignment::Center);
    row.HorizontalAlignment(HorizontalAlignment::Center);
    sheen.Child(row);

    if (width >= 184) {
        Border cover;
        cover.Width(28);
        cover.Height(28);
        cover.CornerRadius({9, 9, 9, 9});
        LinearGradientBrush accent;
        accent.StartPoint({0, 0});
        accent.EndPoint({1, 1});
        GradientStop top, bottom;
        top.Color({255, 121, 187, 238});
        bottom.Color({255, 113, 79, 208});
        bottom.Offset(1);
        accent.GradientStops().Append(top);
        accent.GradientStops().Append(bottom);
        cover.Background(accent);
        auto note = Symbol(L"\uE8D6", 15);
        note.Foreground(SolidColorBrush({255, 255, 255, 255}));
        cover.Child(note);
        if (song.artwork) {
            try {
                Imaging::BitmapImage image;
                image.DecodePixelWidth(84);
                ImageBrush art;
                art.Stretch(Stretch::UniformToFill);
                art.ImageSource(image);
                image.SetSourceAsync(song.artwork.CloneStream());
                cover.Background(art);
                cover.Child(nullptr);
            } catch (...) {}
        }
        row.Children().Append(cover);
        StackPanel metadata;
        metadata.VerticalAlignment(VerticalAlignment::Center);
        metadata.Width(width - 144);
        metadata.Margin({8, 0, 4, 0});
        auto line = [&](hstring const& value, bool main) {
            TextBlock text;
            text.Text(value);
            text.FontSize(main ? 12 : 10);
            text.FontWeight(main ? Text::FontWeights::SemiBold() : Text::FontWeights::Normal());
            text.TextTrimming(TextTrimming::CharacterEllipsis);
            text.MaxLines(1);
            text.Opacity(main ? 1 : 0.78);
            metadata.Children().Append(text);
        };
        line(song.title.empty() ? hstring(L"Music") : song.title, true);
        if (!song.available) line(L"Nothing playing", false);
        else if (!song.artist.empty()) line(song.artist, false);
        if (song.remaining > 0 && height >= 38) {
            Border rail, elapsed;
            rail.Height(1.5);
            rail.Margin({0, 1, 0, 0});
            const Color ink = dark ? Color{255, 191, 224, 255} : Color{255, 36, 75, 126};
            rail.Background(SolidColorBrush({48, ink.R, ink.G, ink.B}));
            elapsed.Background(SolidColorBrush(ink));
            ScaleTransform scale;
            scale.ScaleX(song.progress);
            elapsed.RenderTransform(scale);
            rail.Child(elapsed);
            metadata.Children().Append(rail);
            if (song.playing && ViewManagement::UISettings().AnimationsEnabled()) {
                Animation::DoubleAnimation advance;
                advance.From(song.progress);
                advance.To(1.0);
                advance.Duration(DurationHelper::FromTimeSpan(
                    std::chrono::duration_cast<TimeSpan>(std::chrono::duration<double>(song.remaining))));
                Animation::Storyboard::SetTarget(advance, scale);
                Animation::Storyboard::SetTargetProperty(advance, L"ScaleX");
                Animation::Storyboard timeline;
                timeline.Children().Append(advance);
                timeline.Begin();
            }
        }
        row.Children().Append(metadata);
    }
    row.Children().Append(Transport(L"Previous track", L"\uE892", Command::Previous, song.previous, dark));
    row.Children().Append(Transport(song.playing ? L"Pause" : L"Play", song.playing ? L"\uE769" : L"\uE768",
                                    Command::Toggle, song.toggle, dark));
    row.Children().Append(Transport(L"Next track", L"\uE893", Command::Next, song.next, dark));
    return shell;
}

// The unnamed wrapper includes transparent space for the native shadow.
// Paint only ConfirmatorMainGrid, shared across indicators in this island.
Grid HardwareFrame(Panel const& slot) {
    if (!slot.try_as<Grid>()) return nullptr;
    auto frame = VisualTreeHelper::GetParent(slot).try_as<Grid>();
    if (!frame || !frame.Name().empty()) return nullptr;
    auto canvas = VisualTreeHelper::GetParent(frame).try_as<Canvas>();
    if (!canvas || canvas.Name() != L"ConfirmatorFrameCanvas") return nullptr;
    auto host = VisualTreeHelper::GetParent(canvas);
    if (!host || get_class_name(host) != L"HWConfirmatorUI.ConfirmatorHostControl") return nullptr;
    return slot.as<Grid>();
}

struct HudStyle {
    using Value = Windows::Foundation::IInspectable;
    struct Edit { DependencyProperty key; Value before, applied; };
    std::vector<Edit> edits;

    void Restore(Panel const& owner) noexcept {
        for (auto& edit : edits) try {
            auto value = owner.ReadLocalValue(edit.key);
            bool ours = value == edit.applied;
            if (auto r = edit.applied.try_as<IReference<CornerRadius>>())
                ours = value && unbox_value_or<CornerRadius>(value, {}) == r.Value();
            if (auto t = edit.applied.try_as<IReference<Thickness>>())
                ours = value && unbox_value_or<Thickness>(value, {}) == t.Value();
            if (!ours) continue;
            if (edit.before == DependencyProperty::UnsetValue()) owner.ClearValue(edit.key);
            else owner.SetValue(edit.key, edit.before);
        } catch (...) { Wh_Log(L"Hardware HUD property unavailable during restore"); }
        edits.clear();
    }

    void Apply(Panel const& owner, Settings options) {
        Restore(owner);
        if (!options.hardwareHud || HighContrast()) return;
        auto set = [&](DependencyProperty key, Value value) {
            if (owner.GetBindingExpression(key)) return false;
            auto before = owner.ReadLocalValue(key);
            if (before && before != DependencyProperty::UnsetValue() &&
                !before.try_as<Brush>() && !before.try_as<IReference<CornerRadius>>() &&
                !before.try_as<IReference<Thickness>>()) return false;
            edits.push_back({key, before, value});
            owner.SetValue(key, value);
            return true;
        };
        const bool dark = owner.ActualTheme() == ElementTheme::Dark;
        const double r = options.radius;
        if (!set(Panel::BackgroundProperty(), HudMaterial(dark, options))) {
            Wh_Log(L"Keeping bound hardware HUD background");
            return;
        }
        set(Grid::CornerRadiusProperty(), box_value(CornerRadius{r,r,r,r}));
        if (set(Grid::BorderBrushProperty(), Reflection(dark, options.rim, true)))
            set(Grid::BorderThicknessProperty(), box_value(Thickness{1,1,1,1}));
        Wh_Log(L"Styled shared hardware HUD (%u properties)", unsigned(edits.size()));
    }
};

// Only clip the native state fill. Clipping a button or its repeater would
// also trim badges, keyboard focus, running dots and drag visuals.
struct Highlight {
    weak_ref<FrameworkElement> target;
    Windows::UI::Composition::RectangleClip clip{nullptr};
    Rect last{};
    float lastLeft{}, lastRight{};

    void Clear() noexcept {
        if (!clip) return;
        try {
            if (auto item = target.get()) {
                auto visual = Hosting::ElementCompositionPreview::GetElementVisual(item);
                if (visual.Clip() == clip) visual.Clip(nullptr);
            }
        } catch (...) {}
        clip = nullptr;
    }

    void Fit(Panel const& owner, Rect bounds, float radius) noexcept try {
        const auto item = target.get();
        if (!item) return;
        const float w = float(item.ActualWidth()), h = float(item.ActualHeight());
        if (w < 1 || h < 1) return Clear();
        const auto pos = item.TransformToVisual(owner).TransformPoint({0,0});
        const float left = std::max(0.f, bounds.X - pos.X);
        const float top = std::max(0.f, bounds.Y - pos.Y);
        const float right = std::min(w, bounds.X + bounds.Width - pos.X);
        const float bottom = std::min(h, bounds.Y + bounds.Height - pos.Y);
        if (!(right > left && bottom > top && std::isfinite(pos.X) && std::isfinite(pos.Y))) return Clear();
        const Rect local{left,top,right-left,bottom-top};
        const float maxR = std::min(local.Width,local.Height) / 2;
        const float a = std::clamp(radius - (pos.X + left - bounds.X),0.f,maxR);
        const float b = std::clamp(radius - (bounds.X + bounds.Width - pos.X - right),0.f,maxR);
        if (clip && local == last && lastLeft == a && lastRight == b) return;
        if (a == 0 && b == 0 && left == 0 && right == w && top == 0 && bottom == h) return Clear();
        auto visual = Hosting::ElementCompositionPreview::GetElementVisual(item);
        auto existing = visual.Clip();
        if (existing && existing != clip) return;
        Windows::Foundation::Numerics::float2 l{a,a}, r{b,b};
        auto next = visual.Compositor().CreateRectangleClip(left, top, right, bottom, l,r,r,l);
        visual.Clip(next);
        if (!clip) Wh_Log(L"Clipped %s %.0fx%.0f at %.1f,%.1f to %.1f,%.1f-%.1f,%.1f radii %.1f/%.1f",
                          item.Name().c_str(),w,h,pos.X,pos.Y,left,top,right,bottom,a,b);
        clip = next;
        last = local;
        lastLeft = a;
        lastRight = b;
    } catch (...) { Clear(); }
};

constexpr double edgeGap = 10;
struct Surface : std::enable_shared_from_this<Surface> {
    weak_ref<Panel> panel;
    CoreDispatcher dispatcher{nullptr};
    weak_ref<Canvas> canvas;
    weak_ref<Border> capsule;
    weak_ref<Canvas> player;
    unsigned renderedTrack{};
    double playerWidth{}, playerHeight{};
    event_token layout{};
    event_token theme{};
    NativeBackground fill;
    std::optional<HudStyle> hud;
    std::vector<Highlight> highlights;
    Rect interior{};
    float innerRadius{};
    bool tray{};
    std::optional<Thickness> trayMargin;
    bool marginWasUnset{};
    bool updating{};
    unsigned revision{};
    bool lastDark{};
    bool styled{};

    void RemovePlayer(Panel const& owner) {
        if (const auto layer = player.get()) {
            uint32_t index;
            if (owner.Children().IndexOf(layer, index)) owner.Children().RemoveAt(index);
        }
        player = {};
    }

    void UpdatePlayer(Panel const& owner, Settings options, double left, double height,
                      bool dark, bool restyle) {
        // Leave room for the native Widgets entry, even when it is outside the app group.
        double start = edgeGap;
        for (int i = 0; i < VisualTreeHelper::GetChildrenCount(owner); ++i) {
            const auto child = VisualTreeHelper::GetChild(owner, i).try_as<FrameworkElement>();
            if (!child || child.Visibility() != Visibility::Visible ||
                get_class_name(child) != L"Taskbar.AugmentedEntryPointButton") continue;
            const auto edge = child.TransformToVisual(owner).TransformPoint(
                {static_cast<float>(child.ActualWidth()), 0});
            start = std::max(start, edge.X + 8.0);
        }
        Track song;
        unsigned version;
        {
            std::lock_guard lock(stateLock);
            song = track;
            version = trackRevision;
        }
        double width = std::min(248.0, left - start - 10);
        if (!options.music || (options.hideIdle && !song.available) || width < 100 || height < 31) {
            RemovePlayer(owner);
            return;
        }
        if (width < 184) width = 100;
        auto layer = player.get();
        if (!layer) {
            layer = Canvas();
            Canvas::SetZIndex(layer, 10);
            owner.Children().Append(layer);
            player = make_weak(layer);
            restyle = true;
        }
        if (restyle || version != renderedTrack || width != playerWidth || height != playerHeight) {
            auto bubble = PlayerBubble(song, options, dark, width, height);
            Canvas::SetLeft(bubble, start);
            Canvas::SetTop(bubble, options.inset);
            layer.Children().Clear();
            layer.Children().Append(bubble);
            renderedTrack = version;
            playerWidth = width;
            playerHeight = height;
        }
    }

    void Restore(Panel const& owner) {
        if (hud) return hud->Restore(owner);
        for (auto& highlight : highlights) highlight.Clear();
        if (trayMargin) {
            auto expected = *trayMargin;
            expected.Right += edgeGap;
            if (owner.Margin() == expected) {
                if (marginWasUnset) owner.ClearValue(FrameworkElement::MarginProperty());
                else owner.Margin(*trayMargin);
            }
            trayMargin.reset();
        }
        RemovePlayer(owner);
        styled = false;
        fill.Restore();
        if (auto layer = canvas.get()) {
            uint32_t index;
            if (owner.Children().IndexOf(layer, index)) {
                owner.Children().RemoveAt(index);
            }
        }
        canvas = {};
        capsule = {};
        revision = 0;
    }

    void Refresh() try {
        const auto owner = panel.get();
        if (!owner || !active || updating) {
            return;
        }
        updating = true;
        struct Reset { bool& value; ~Reset() { value = false; } } reset{updating};
        Settings options;
        if (hud) {
            {
                std::lock_guard lock(stateLock);
                options = settings;
            }
            hud->Apply(owner, options);
            return;
        }
        unsigned generation;
        {
            std::lock_guard lock(stateLock);
            options = settings;
            generation = settingsRevision;
        }

        FrameworkElement anchor = owner;
        FrameworkElement background{nullptr};
        Rect bounds{0, 0, static_cast<float>(owner.ActualWidth()),
                          static_cast<float>(owner.ActualHeight())};
        if (!tray) {
            anchor = Child(owner, L"TaskbarFrameRepeater", L"Microsoft.UI.Xaml.Controls.ItemsRepeater");
            if (!background) {
                for (int i = 0; i < VisualTreeHelper::GetChildrenCount(owner); ++i) {
                    const auto child = VisualTreeHelper::GetChild(owner, i);
                    if (get_class_name(child) == L"Taskbar.TaskbarBackground") {
                        background = child.try_as<FrameworkElement>();
                        break;
                    }
                }
            }
            const auto buttons = anchor ? ButtonBounds(anchor, owner) : std::nullopt;
            if (buttons) {
                bounds = *buttons;
                bounds.Y = 0;
                bounds.Height = static_cast<float>(owner.ActualHeight());
            } else {
                bounds = {};
            }
        }

        if (HighContrast() || (tray && !options.tray) || (!tray && !background) ||
            owner.ActualHeight() > 120) {
            Restore(owner);
            return;
        }
        if (!anchor || bounds.Width < 18 ||
            bounds.Height < 18 + 2 * options.inset ||
            bounds.Y < -1 || bounds.Y + bounds.Height > owner.ActualHeight() + 1 ||
            bounds.X < -1 || bounds.X + bounds.Width > owner.ActualWidth() + 1) {
            // Retain the last valid geometry during a transient layout pass.
            if (!anchor || !styled || !capsule.get()) Restore(owner);
            return;
        }

        // Reserve space in the native tray layout so its hit targets move with the glass.
        if (tray && !trayMargin) {
            const auto local = owner.ReadLocalValue(FrameworkElement::MarginProperty());
            marginWasUnset = local == DependencyProperty::UnsetValue();
            if (marginWasUnset || local.try_as<IReference<Thickness>>()) {
                trayMargin = owner.Margin();
                auto margin = *trayMargin;
                margin.Right += edgeGap;
                owner.Margin(margin);
            }
        }
        const double left = std::max(0.0, bounds.X - 5.0);
        const double right = std::min(owner.ActualWidth(), bounds.X + bounds.Width + 5.0);
        const double height = bounds.Height - 2 * options.inset;
        const bool dark = owner.ActualTheme() == ElementTheme::Dark;
        auto border = capsule.get();
        if (!border) {
            Canvas layer;
            layer.IsHitTestVisible(false);
            border = Border();
            border.Child(Border());
            layer.Children().Append(border);
            owner.Children().InsertAt(0, layer);
            canvas = make_weak(layer);
            capsule = make_weak(border);
        }
        const double radius = std::min<double>(height / 2, options.radius);
        if (border.CornerRadius().TopLeft != radius) {
            border.CornerRadius({radius, radius, radius, radius});
            const double inner = radius - 1;
            border.Child().as<Border>().CornerRadius({inner, inner, inner, inner});
        }
        const bool restyle = revision != generation || lastDark != dark;
        if (restyle) {
            border.Background(Glass(dark, tray, options));
            border.BorderBrush(Reflection(dark, options.rim, true));
            border.Child().as<Border>().Background(Reflection(dark, options.rim, false));
            border.BorderThickness({1, 1, 1, 1});
            revision = generation;
            lastDark = dark;
        }
        if (border.Width() != right - left) {
            border.Width(right - left);
        }
        if (border.Height() != height) {
            border.Height(height);
        }
        if (Canvas::GetLeft(border) != left) {
            Canvas::SetLeft(border, left);
        }
        const double top = bounds.Y + options.inset;
        if (Canvas::GetTop(border) != top) {
            Canvas::SetTop(border, top);
        }
        fill.Hide(background);
        interior = {float(left + 1), float(top + 1), float(right - left - 2), float(height - 2)};
        innerRadius = float(radius - 1);
        std::erase_if(highlights, [](auto const& h) { return !h.target.get(); });
        for (auto& highlight : highlights) highlight.Fit(owner, interior, innerRadius);
        if (!tray) {
            try { UpdatePlayer(owner, options, left, height, dark, restyle); }
            catch (...) { RemovePlayer(owner); }
        }
        if (!styled) {
            styled = true;
            Wh_Log(L"Matched native %s capsule (%g x %g DIP)", tray ? L"tray" : L"taskbar", right - left, height);
        }
    } catch (const hresult_error& error) {
        Wh_Log(L"Dock layout failed: 0x%08X", static_cast<unsigned>(error.code().value));
        if (auto owner = panel.get()) {
            try { Restore(owner); } catch (...) {}
        }
    }

    void Start(Panel const& owner) {
        const auto weak = weak_from_this();
        if (!hud) layout = owner.LayoutUpdated([weak](auto const&, auto const&) {
            if (const auto surface = weak.lock()) surface->Refresh();
        });
        theme = owner.ActualThemeChanged([weak](auto const&, auto const&) {
            if (const auto surface = weak.lock()) surface->Refresh();
        });
        Refresh();
    }

    void Stop() {
        if (const auto owner = panel.get()) {
            if (layout.value) owner.LayoutUpdated(layout);
            if (theme.value) owner.ActualThemeChanged(theme);
            Restore(owner);
        }
    }
};

std::vector<std::shared_ptr<Surface>> surfaces;

struct Observer : implements<Observer, IVisualTreeServiceCallback2> {
    com_ptr<IXamlDiagnostics> diagnostics;
    com_ptr<IVisualTreeService> service;
    struct Pending {
        CoreDispatcher dispatcher;
        weak_ref<Panel> owner;
        weak_ref<FrameworkElement> fill;
    };
    std::vector<Pending> pending;

    void TrackFill(FrameworkElement const& item) {
        if (!item) return;
        auto parent = VisualTreeHelper::GetParent(item);
        bool app = false, tray = false;
        for (int i = 0; parent && i < 18; ++i, parent = VisualTreeHelper::GetParent(parent)) {
            const auto type = get_class_name(parent);
            if (type == L"Taskbar.TaskListButton" || type == L"Taskbar.ExperienceToggleButton" ||
                type == L"Taskbar.OverflowToggleButton") app = true;
            if (std::wstring_view(type).starts_with(L"SystemTray.")) tray = true;
            auto owner = parent.try_as<Panel>();
            if (!owner || !((app && owner.Name() == L"RootGrid") ||
                            (tray && owner.Name() == L"SystemTrayFrameGrid"))) continue;
            auto frame = VisualTreeHelper::GetParent(owner);
            if (!frame || get_class_name(frame) != (app ? L"Taskbar.TaskbarFrame" : L"SystemTray.SystemTrayFrame"))
                continue;
            std::shared_ptr<Surface> match;
            {
                std::lock_guard lock(stateLock);
                if (!active) return;
                for (auto const& s : surfaces)
                    if (s->dispatcher.HasThreadAccess() && s->panel.get() == owner) { match = s; break; }
                if (!match) pending.push_back({item.Dispatcher(), make_weak(owner), make_weak(item)});
            }
            if (match) {
                for (const auto& h : match->highlights) if (h.target.get() == item) return;
                match->highlights.push_back({make_weak(item)});
                if (match->styled) match->highlights.back().Fit(owner, match->interior, match->innerRadius);
            }
            return;
        }
    }

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement element,
                                                VisualMutationType mutation) noexcept override try {
        if (!active || mutation != Add || !element.Name) return S_OK;
        std::wstring_view name(element.Name);
        const bool hardware = name == L"ConfirmatorMainGrid";
        const bool fill = name == L"BackgroundElement" || name == L"BackgroundBorder";
        if (!fill && !hardware && name != L"RootGrid" && name != L"SystemTrayFrameGrid") return S_OK;
        Windows::Foundation::IInspectable object;
        check_hresult(diagnostics->GetIInspectableFromHandle(element.Handle,
                        reinterpret_cast<::IInspectable**>(put_abi(object))));
        if (fill) {
            TrackFill(object.try_as<FrameworkElement>());
            return S_OK;
        }
        auto panel = object.try_as<Panel>();
        if (!panel || panel.Name() != name) return S_OK;
        const bool tray = name == L"SystemTrayFrameGrid";
        if (hardware) {
            panel = HardwareFrame(panel);
            if (!panel) return S_OK;
        } else {
            const auto parent = VisualTreeHelper::GetParent(panel);
            if (!parent || get_class_name(parent) != (tray ? L"SystemTray.SystemTrayFrame" : L"Taskbar.TaskbarFrame"))
                return S_OK;
        }
        auto surface = std::make_shared<Surface>();
        if (hardware) surface->hud.emplace();
        surface->panel = make_weak(panel);
        surface->dispatcher = panel.Dispatcher();
        surface->tray = tray;
        {
            std::lock_guard lock(stateLock);
            if (!active) return S_OK;
            for (const auto& other : surfaces) {
                if (other->dispatcher.HasThreadAccess() && other->panel.get() == panel) return S_OK;
            }
            std::erase_if(pending, [&](auto const& p) {
                if (!p.dispatcher.HasThreadAccess()) return false;
                if (!p.owner.get() || !p.fill.get()) return true;
                if (p.owner.get() != panel) return false;
                surface->highlights.push_back({p.fill});
                return true;
            });
            surfaces.push_back(surface);
        }
        surface->Start(panel);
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

void PublishTrack(Track song) {
    std::vector<std::shared_ptr<Surface>> current;
    {
        std::lock_guard lock(stateLock);
        track = std::move(song);
        ++trackRevision;
        current = surfaces;
    }
    for (const auto& surface : current) {
        if (surface->tray || surface->hud) continue;
        try {
            surface->dispatcher.RunAsync(CoreDispatcherPriority::Normal, [surface] {
                if (active) surface->Refresh();
            });
        } catch (...) {}
    }
}

template<typename T>
T AwaitMedia(IAsyncOperation<T> const& operation) {
    if (operation.wait_for(std::chrono::seconds(2)) != AsyncStatus::Completed) {
        operation.Cancel();
        throw hresult_error(E_ABORT);
    }
    return operation.GetResults();
}

Track ReadTrack(Session const& session) {
    Track song;
    const auto info = session.GetPlaybackInfo();
    if (!info) return song;
    song.available = true;
    song.playing = info.PlaybackStatus() == media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
    const auto controls = info.Controls();
    song.previous = controls.IsPreviousEnabled();
    song.next = controls.IsNextEnabled();
    song.toggle = controls.IsPlayPauseToggleEnabled() ||
                  (song.playing ? controls.IsPauseEnabled() : controls.IsPlayEnabled());
    try {
        const auto timeline = session.GetTimelineProperties();
        const auto span = timeline.EndTime() - timeline.StartTime();
        if (span.count() > 0 && span < std::chrono::hours(48)) {
            const auto playbackRate = info.PlaybackRate();
            const double rate = playbackRate ? playbackRate.Value() : 1;
            auto position = timeline.Position() - timeline.StartTime();
            if (song.playing && timeline.LastUpdatedTime().time_since_epoch().count() > 0) {
                auto delta = winrt::clock::now() - timeline.LastUpdatedTime();
                if (delta.count() > 0 && delta < span && rate > 0 && rate <= 16)
                    position += std::chrono::duration_cast<TimeSpan>(delta * rate);
            }
            song.progress = std::clamp(double(position.count()) / span.count(), 0.0, 1.0);
            song.remaining = std::chrono::duration<double>(span).count() * (1 - song.progress) /
                             (rate > 0.1 && rate <= 16 ? rate : 1.0);
        }
    } catch (...) {}
    const auto properties = AwaitMedia(session.TryGetMediaPropertiesAsync());
    if (properties) {
        song.title = properties.Title();
        song.artist = properties.Artist();
        try {
            if (auto thumbnail = properties.Thumbnail()) {
                auto stream = AwaitMedia(thumbnail.OpenReadAsync());
                if (stream && stream.Size() <= 4 * 1024 * 1024) song.artwork = stream;
            }
        } catch (...) {}
    }
    return song;
}

Session SelectSession(Manager const& manager) {
    const auto current = manager.GetCurrentSession();
    auto playing = [](Session const& candidate) {
        if (!candidate) return false;
        const auto info = candidate.GetPlaybackInfo();
        return info && info.PlaybackStatus() ==
            media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
    };
    if (playing(current)) return current;
    const auto sessions = manager.GetSessions();
    for (const auto& candidate : sessions) {
        if (playing(candidate)) return candidate;
    }
    return current || !sessions.Size() ? current : sessions.GetAt(0);
}

void WatchMedia() noexcept try {
    const HANDLE events[]{stopping, mediaWake};
    auto wake = [](auto const&, auto const&) noexcept {
        if (active) SetEvent(mediaWake);
    };
    while (active) {
        bool enabled;
        {
            std::lock_guard lock(stateLock);
            enabled = settings.music;
        }
        if (!enabled) {
            PublishTrack({});
            WaitForMultipleObjects(2, events, FALSE, INFINITE);
            continue;
        }
        auto manager = AwaitMedia(Manager::RequestAsync());
        if (!manager) break;
        auto currentChanged = manager.CurrentSessionChanged(auto_revoke, wake);
        auto sessionsChanged = manager.SessionsChanged(auto_revoke, wake);
        Session session{nullptr};
        Session::PlaybackInfoChanged_revoker playback;
        Session::MediaPropertiesChanged_revoker metadata;
        while (active) {
            {
                std::lock_guard lock(stateLock);
                if (!settings.music) break;
            }
            try {
                const auto current = SelectSession(manager);
                const auto command = pending.exchange(Command::None);
                if (current != session) {
                    playback.revoke();
                    metadata.revoke();
                    session = current;
                    if (session) {
                        playback = session.PlaybackInfoChanged(auto_revoke, wake);
                        metadata = session.MediaPropertiesChanged(auto_revoke, wake);
                    }
                } else if (session) {
                    if (command == Command::Previous) AwaitMedia(session.TrySkipPreviousAsync());
                    if (command == Command::Next) AwaitMedia(session.TrySkipNextAsync());
                    if (command == Command::Toggle) {
                        const auto info = session.GetPlaybackInfo();
                        if (info.Controls().IsPlayPauseToggleEnabled()) {
                            AwaitMedia(session.TryTogglePlayPauseAsync());
                        } else if (info.PlaybackStatus() == media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing) {
                            AwaitMedia(session.TryPauseAsync());
                        } else {
                            AwaitMedia(session.TryPlayAsync());
                        }
                    }
                }
                PublishTrack(session ? ReadTrack(session) : Track{});
            } catch (...) {
                PublishTrack({});
            }
            if (WaitForMultipleObjects(2, events, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) return;
        }
    }
} catch (...) {
    Wh_Log(L"Windows media session access unavailable");
}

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
    Wh_Log(L"Taskbar XAML diagnostics %s (0x%08X)", advised ? L"attached" : L"unavailable",
           static_cast<unsigned>(status));
    if (advised) {
        WatchMedia();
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
    Wh_Log(L"Taskbar diagnostics startup failed");
    return 0;
}

void LoadSettings() {
    std::lock_guard lock(stateLock);
    settings = {std::clamp(Wh_GetIntSetting(L"material"), 0, 2),
                std::clamp(Wh_GetIntSetting(L"tint"), 0, 100),
                std::clamp(Wh_GetIntSetting(L"radius"), 4, 40),
                std::clamp(Wh_GetIntSetting(L"inset"), 0, 12),
                std::clamp(Wh_GetIntSetting(L"rim"), 0, 100),
                Wh_GetIntSetting(L"tray") != 0, Wh_GetIntSetting(L"solid") != 0,
                Wh_GetIntSetting(L"music") != 0, Wh_GetIntSetting(L"hideIdle") != 0,
                Wh_GetIntSetting(L"hardwareHud") != 0, std::clamp(Wh_GetIntSetting(L"hudTint"), 25, 100)};
    ++settingsRevision;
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
    if (siteReady) mediaWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!mediaWake) {
        if (siteReady) CloseHandle(siteReady);
        CloseHandle(stopping);
        return FALSE;
    }
    return TRUE;
}

void Wh_ModAfterInit() {
    active = true;
    worker = CreateThread(nullptr, 0, WatchShell, nullptr, 0, nullptr);
    if (!worker) Wh_Log(L"Could not start taskbar discovery: %lu", GetLastError());
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    SetEvent(mediaWake);
    std::vector<std::shared_ptr<Surface>> current;
    {
        std::lock_guard lock(stateLock);
        current = surfaces;
    }
    for (const auto& surface : current) {
        try {
            surface->dispatcher.RunAsync(CoreDispatcherPriority::Normal, [surface] { surface->Refresh(); });
        } catch (...) {
            Wh_Log(L"Taskbar dispatcher unavailable while applying settings");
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
                    Wh_Log(L"Taskbar cleanup pending on its UI dispatcher");
                }
            }
        } catch (...) {
            Wh_Log(L"Taskbar UI dispatcher closed during restore");
        }
    }
    track = {};
    CloseHandle(mediaWake);
    CloseHandle(siteReady);
    CloseHandle(stopping);
}
