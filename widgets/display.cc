// SPDX-License-Identifier: GPL-2.0-or-later
// Display / Tiler / SeriesView implementations (see display.hh, frozen).
//
// Rendering: Instance::render() (synchronous, cached by the instance) produces
// an 8-bit PixelBuffer; we convert it to an ARGB32 cairo image surface and
// paint it inside DrawingArea's draw function with the zoom/pan transform.
// Rendering is synchronous and always full-resolution (the frozen Instance API
// has no scaled variant) — see the SeriesView note about filmstrip memory.
//
// Input: gtkmm-4.0 has no GDK vfuncs (on_button_press_event & co. are gone),
// so all interaction goes through Gtk::EventControllerLegacy + the raw
// Gdk::Event wrapper, which exposes button numbers, modifier state (including
// BUTTON1_MASK) and positions. Double-click is detected manually (GDK4 has no
// GDK_2BUTTON_PRESS event type).
//
// Composability contract used by SeriesView: Display never consumes button
// press/release/motion events (only vertical wheel scrolls it acts on), so an
// extra EventControllerLegacy attached to the same Display by SeriesView runs
// after ours and can implement click-to-activate and shift+drag walk-through.

#include "widgets/display.hh"

#include <cairomm/context.h>
#include <cairo.h>
#include <gdkmm/display.h>
#include <gdkmm/enums.h>
#include <gdkmm/event.h>
#include <glibmm/main.h>
#include <gtkmm/adjustment.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/eventcontroller.h>
#include <gtkmm/eventcontrollerlegacy.h>
#include <gtkmm/stylecontext.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace Aeskulap {

namespace {

constexpr double kMinZoom = 1.0;      ///< 1.0 == fit image into the widget
constexpr double kMaxZoom = 32.0;
constexpr gint64 kDoubleClickUs = 400000;  ///< g_get_monotonic_time() is µs
constexpr double kDoubleClickSlop = 8.0;   ///< px
constexpr double kWalkStepPx = 32.0;       ///< drag/wheel distance per instance step

unsigned modifierBits(const Gdk::Event& ev)
{
    return static_cast<unsigned>(ev.get_modifier_state());
}

bool hasShift(const Gdk::Event& ev)
{
    return (modifierBits(ev) & static_cast<unsigned>(Gdk::ModifierType::SHIFT_MASK)) != 0u;
}

/// Registers the filmstrip CSS once per display. The strip background is
/// black like the Display surfaces, so the area beside the thumbnails (few
/// instances, wide strip) is not the default window colour. GtkScrolledWindow
/// paints no background of its own, hence the CSS class on the widget.
void ensure_filmstrip_css(const Glib::RefPtr<Gdk::Display>& display)
{
    static bool applied = false;
    if (applied || display == nullptr) {
        return;
    }
    auto provider = Gtk::CssProvider::create();
    provider->load_from_data(
        ".filmstrip { background-color: black; "
        "border: 1px solid rgba(255, 255, 255, 0.25); }");
    Gtk::StyleContext::add_provider_for_display(display, provider,
                                                GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    applied = true;
}

}  // namespace

// ---------------------------------------------------------------------------
// Display
// ---------------------------------------------------------------------------

struct Display::Impl {
    /// Widget the impl belongs to (for signal emission / queue_draw).
    Display& owner;

    std::shared_ptr<Instance> instance;
    WindowLevel windowLevel;
    int frame = 0;
    Tool tool = Tool::Navigate;
    bool selected = false;

    // 3D-cursor overlay (normalized image coordinates)
    bool cursorVisible = false;
    double cursorX = 0;
    double cursorY = 0;

    // View transform: zoom (1 = fit) + top-left of the visible source rect
    // in image pixels.
    double zoom = 1.0;
    double srcX = 0;
    double srcY = 0;

    // Cached render: key + PixelBuffer + ARGB32 bytes + cairo surface.
    const Instance* keyInstance = nullptr;
    WindowLevel keyWindowLevel{};
    int keyFrame = 0;
    bool renderValid = false;
    PixelBuffer pixels;
    std::vector<std::uint32_t> rgba;
    cairo_surface_t* surface = nullptr;

    // Drag state
    int dragButton = 0;             ///< 0 none, else 1/2/3
    bool wlDragging = false;        ///< window/level adjustment in progress
    double lastX = 0;
    double lastY = 0;
    // Double-click detection
    guint64 lastPressTime = 0;
    double lastPressX = 0;
    double lastPressY = 0;

    explicit Impl(Display& o)
        : owner(o)
    {
    }

    ~Impl()
    {
        clearSurface();
    }

    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    void clearSurface()
    {
        if (surface != nullptr) {
            cairo_surface_destroy(surface);
            surface = nullptr;
        }
        renderValid = false;
        keyInstance = nullptr;
        pixels = PixelBuffer{};
        rgba.clear();
    }

    /// (Re-)render the instance into the cached surface if the key changed.
    bool ensureRendered()
    {
        if (instance == nullptr) {
            clearSurface();
            return false;
        }
        if (renderValid && surface != nullptr && keyInstance == instance.get() &&
            keyFrame == frame && keyWindowLevel.center == windowLevel.center &&
            keyWindowLevel.width == windowLevel.width &&
            keyWindowLevel.invert == windowLevel.invert) {
            return true;
        }

        PixelBuffer pb = instance->render(windowLevel, frame);
        if (pb.empty() || pb.width <= 0 || pb.height <= 0) {
            clearSurface();
            return false;
        }
        const int channels = (pb.channels == 3) ? 3 : 1;
        const std::size_t npix = static_cast<std::size_t>(pb.width) * static_cast<std::size_t>(pb.height);
        if (pb.data.size() < npix * static_cast<std::size_t>(channels)) {
            clearSurface();
            return false;
        }

        // The surface wraps rgba.data(): destroy the old one before reallocating.
        if (surface != nullptr) {
            cairo_surface_destroy(surface);
            surface = nullptr;
        }
        rgba.resize(npix);
        if (channels == 3) {
            for (std::size_t i = 0; i < npix; ++i) {
                const std::uint32_t r = pb.data[i * 3];
                const std::uint32_t g = pb.data[i * 3 + 1];
                const std::uint32_t b = pb.data[i * 3 + 2];
                // Each element is a native-endian 32-bit word 0xAARRGGBB
                // (cairo stores it as B,G,R,A bytes on little-endian hosts).
                rgba[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
        else {
            for (std::size_t i = 0; i < npix; ++i) {
                const std::uint32_t v = pb.data[i];
                rgba[i] = 0xFF000000u | (v << 16) | (v << 8) | v;
            }
        }

        surface = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(rgba.data()),
                                                      CAIRO_FORMAT_ARGB32, pb.width, pb.height,
                                                      pb.width * 4);
        if (surface == nullptr || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
            clearSurface();
            return false;
        }

        // Keep the rendered buffer around: sampleValue() reads it to report
        // the pixel value under the cursor.
        pixels = std::move(pb);
        keyInstance = instance.get();
        keyWindowLevel = windowLevel;
        keyFrame = frame;
        renderValid = true;
        return true;
    }

    /// Geometry of the current view; false when there is nothing to show.
    struct View {
        double imgW = 0;   ///< image size in pixels
        double imgH = 0;
        double drawW = 0;  ///< fitted image rect inside the widget
        double drawH = 0;
        double offX = 0;   ///< its top-left inside the widget
        double offY = 0;
        double srcX = 0;   ///< visible source rect, image pixels (clamped)
        double srcY = 0;
        double srcW = 0;
        double srcH = 0;
        double scale = 1;  ///< widget px per image px
    };

    bool computeView(int w, int h, View& v) const
    {
        if (surface == nullptr || w <= 0 || h <= 0) {
            return false;
        }
        const int iw = cairo_image_surface_get_width(surface);
        const int ih = cairo_image_surface_get_height(surface);
        if (iw <= 0 || ih <= 0) {
            return false;
        }
        const double fit = std::min(w / static_cast<double>(iw), h / static_cast<double>(ih));
        v.imgW = iw;
        v.imgH = ih;
        v.drawW = iw * fit;
        v.drawH = ih * fit;
        v.offX = (w - v.drawW) / 2.0;
        v.offY = (h - v.drawH) / 2.0;
        v.srcW = iw / zoom;
        v.srcH = ih / zoom;
        v.srcX = std::clamp(srcX, 0.0, iw - v.srcW);
        v.srcY = std::clamp(srcY, 0.0, ih - v.srcH);
        v.scale = v.drawW / v.srcW;
        return true;
    }

    void clampSrc()
    {
        if (surface == nullptr) {
            return;
        }
        const int iw = cairo_image_surface_get_width(surface);
        const int ih = cairo_image_surface_get_height(surface);
        const double sw = iw / zoom;
        const double sh = ih / zoom;
        srcX = std::clamp(srcX, 0.0, std::max(0.0, iw - sw));
        srcY = std::clamp(srcY, 0.0, std::max(0.0, ih - sh));
    }

    void screenToImage(const View& v, double px, double py, double& ix, double& iy) const
    {
        ix = v.srcX + (px - v.offX) / v.scale;
        iy = v.srcY + (py - v.offY) / v.scale;
    }

    void imageToScreen(const View& v, double ix, double iy, double& px, double& py) const
    {
        px = v.offX + (ix - v.srcX) * v.scale;
        py = v.offY + (iy - v.srcY) * v.scale;
    }

    void zoomAt(double px, double py, double factor)
    {
        const int w = owner.get_width();
        const int h = owner.get_height();
        View v;
        if (!computeView(w, h, v)) {
            return;
        }
        const double newZoom = std::clamp(zoom * factor, kMinZoom, kMaxZoom);
        if (newZoom == zoom) {
            return;
        }
        double ix = 0;
        double iy = 0;
        screenToImage(v, px, py, ix, iy);
        const double scale2 = v.drawW / (v.imgW / newZoom);
        zoom = newZoom;
        if (zoom <= kMinZoom) {
            zoom = kMinZoom;
            srcX = 0;
            srcY = 0;
        }
        else {
            // Keep the image point under the cursor fixed.
            srcX = ix - (px - v.offX) / scale2;
            srcY = iy - (py - v.offY) / scale2;
        }
        clampSrc();
        owner.queue_draw();
    }

    void panBy(double dxPx, double dyPx)
    {
        const int w = owner.get_width();
        const int h = owner.get_height();
        View v;
        if (!computeView(w, h, v)) {
            return;
        }
        srcX -= dxPx * v.srcW / v.drawW;
        srcY -= dyPx * v.srcH / v.drawH;
        clampSrc();
        owner.queue_draw();
    }

    /// Estimate of the stored-pixel range (used for window/level drag scaling).
    /// Mirrors the old ADisplay::set_window_palette which used the image
    /// min/max; the frozen Instance API only exposes the dataset window, so
    /// fall back to 2^bitsStored.
    double storedRange() const
    {
        if (instance == nullptr) {
            return 255.0;
        }
        const InstanceInfo& info = instance->info();
        if (info.windowWidth > 0) {
            return 2.0 * info.windowWidth;
        }
        int bits = info.bitsStored;
        if (bits <= 0) {
            bits = 8;  // not present in the dataset -> assume 8-bit
        }
        bits = std::clamp(bits, 1, 16);
        return static_cast<double>(1u << bits);
    }

    void adjustWindowLevel(double dxPx, double dyPx)
    {
        const int w = std::max(1, owner.get_width());
        const int h = std::max(1, owner.get_height());
        const double range = storedRange();
        windowLevel.center += (dxPx / w) * (range / 2.0);
        windowLevel.width += (dyPx / h) * (range / 2.0);
        windowLevel.width = std::clamp(windowLevel.width, 1.0, range * 4.0);
        windowLevel.center = std::clamp(windowLevel.center, -range, 2.0 * range);
        owner.queue_draw();  // render key mismatch triggers the re-render
    }

    void sampleValue(double px, double py)
    {
        if (!ensureRendered()) {
            return;
        }
        const int w = owner.get_width();
        const int h = owner.get_height();
        View v;
        if (!computeView(w, h, v)) {
            return;
        }
        double ix = 0;
        double iy = 0;
        screenToImage(v, px, py, ix, iy);
        const int cw = static_cast<int>(v.imgW);
        const int ch = static_cast<int>(v.imgH);
        const int cx = std::clamp(static_cast<int>(std::lround(ix)), 0, cw - 1);
        const int cy = std::clamp(static_cast<int>(std::lround(iy)), 0, ch - 1);
        int value = 0;
        if (!pixels.empty()) {
            const std::size_t idx = static_cast<std::size_t>(cy) * static_cast<std::size_t>(cw) +
                                    static_cast<std::size_t>(cx);
            value = (pixels.channels == 3) ? pixels.data[idx * 3] : pixels.data[idx];
        }
        const double nx = std::clamp(ix / v.imgW, 0.0, 1.0);
        const double ny = std::clamp(iy / v.imgH, 0.0, 1.0);
        owner.signalValuePicked.emit(nx, ny, value);
    }

    void reportCursor(double px, double py)
    {
        const int w = owner.get_width();
        const int h = owner.get_height();
        View v;
        if (!computeView(w, h, v)) {
            return;
        }
        double ix = 0;
        double iy = 0;
        screenToImage(v, px, py, ix, iy);
        owner.signalCursorMoved.emit(std::clamp(ix / v.imgW, 0.0, 1.0),
                                     std::clamp(iy / v.imgH, 0.0, 1.0));
    }

    // --- Input (Gtk::EventControllerLegacy) ---

    bool onEvent(const Glib::RefPtr<const Gdk::Event>& ev)
    {
        switch (ev->get_event_type()) {
        case Gdk::Event::Type::BUTTON_PRESS:
            return onButtonPress(*ev);
        case Gdk::Event::Type::BUTTON_RELEASE:
            return onButtonRelease(*ev);
        case Gdk::Event::Type::MOTION_NOTIFY:
            return onMotion(*ev);
        case Gdk::Event::Type::SCROLL:
            return onScroll(*ev);
        default:
            return false;
        }
    }

    bool onButtonPress(const Gdk::Event& ev)
    {
        const unsigned button = ev.get_button();
        double x = 0;
        double y = 0;
        ev.get_position(x, y);
        lastX = x;
        lastY = y;

        if (button == 1u) {
            // GDK4 has no 2BUTTON_PRESS event: detect double clicks manually.
            const gint64 now = g_get_monotonic_time();
            const bool isDouble = lastPressTime != 0 &&
                                  (now - lastPressTime) < kDoubleClickUs &&
                                  std::abs(x - lastPressX) < kDoubleClickSlop &&
                                  std::abs(y - lastPressY) < kDoubleClickSlop;
            if (isDouble) {
                lastPressTime = 0;
                dragButton = 0;
                wlDragging = false;
                owner.signalDoubleClicked.emit();
                return false;
            }
            lastPressTime = now;
            lastPressX = x;
            lastPressY = y;

            if (hasShift(ev)) {
                return false;  // walk-through belongs to SeriesView
            }
            dragButton = 1;
            wlDragging = (tool == Tool::WindowLevel);
            if (tool == Tool::ValuePick) {
                sampleValue(x, y);
            }
            return false;
        }

        if (button == 2u || button == 3u) {
            dragButton = static_cast<int>(button);  // middle/right: pan
        }
        return false;
    }

    bool onButtonRelease(const Gdk::Event& ev)
    {
        const unsigned button = ev.get_button();
        double x = 0;
        double y = 0;
        ev.get_position(x, y);
        lastX = x;
        lastY = y;

        if (dragButton != 0 && button == static_cast<unsigned>(dragButton)) {
            if (dragButton == 1 && wlDragging) {
                owner.signalWindowLevelChanged.emit(windowLevel.center, windowLevel.width);
            }
            dragButton = 0;
            wlDragging = false;
        }
        return false;
    }

    bool onMotion(const Gdk::Event& ev)
    {
        double x = 0;
        double y = 0;
        if (!ev.get_position(x, y)) {
            return false;
        }

        if (dragButton == 0) {
            if (tool == Tool::Cursor) {
                reportCursor(x, y);
            }
            lastX = x;
            lastY = y;
            return false;
        }

        const double dx = x - lastX;
        const double dy = y - lastY;
        lastX = x;
        lastY = y;

        if (dragButton == 1) {
            if (hasShift(ev)) {
                return false;  // walk-through takes over
            }
            if (tool == Tool::WindowLevel && wlDragging) {
                adjustWindowLevel(dx, dy);
            }
            else if (tool == Tool::Cursor) {
                reportCursor(x, y);
            }
            // Navigate / ValuePick: no drag behaviour.
            return false;
        }

        panBy(dx, dy);
        return false;
    }

    bool onScroll(const Gdk::Event& ev)
    {
        double dx = 0;
        double dy = 0;
        ev.get_deltas(dx, dy);
        if (dy == 0.0) {
            return false;  // horizontal scroll bubbles (filmstrip panning)
        }

        // Pixel-based (smooth/touchpad) vs discrete wheel notches.
        double factor;
        if (std::abs(dy) >= 3.0) {
            factor = std::exp(-dy * 0.002);
        }
        else {
            factor = std::pow(1.2, -dy);
        }
        factor = std::clamp(factor, 0.5, 2.0);

        double px = lastX;
        double py = lastY;
        ev.get_position(px, py);
        lastX = px;
        lastY = py;
        zoomAt(px, py, factor);
        return true;  // the display owns the vertical wheel
    }

    // --- Drawing ---

    static void drawCross(cairo_t* cr, double x, double y)
    {
        constexpr double arm = 8.0;
        // Dark halo first so the marker stays visible on bright images.
        cairo_set_line_width(cr, 3.0);
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.8);
        cairo_move_to(cr, x - arm, y);
        cairo_line_to(cr, x + arm, y);
        cairo_move_to(cr, x, y - arm);
        cairo_line_to(cr, x, y + arm);
        cairo_stroke(cr);
        cairo_set_line_width(cr, 1.0);
        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_move_to(cr, x - arm, y);
        cairo_line_to(cr, x + arm, y);
        cairo_move_to(cr, x, y - arm);
        cairo_line_to(cr, x, y + arm);
        cairo_stroke(cr);
    }

    void draw(const Cairo::RefPtr<Cairo::Context>& ctx, int w, int h)
    {
        cairo_t* cr = ctx->cobj();

        cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
        cairo_paint(cr);

        if (!ensureRendered()) {
            return;
        }
        View v;
        if (!computeView(w, h, v)) {
            return;
        }

        cairo_save(cr);
        cairo_translate(cr, v.offX - v.srcX * v.scale, v.offY - v.srcY * v.scale);
        cairo_scale(cr, v.scale, v.scale);
        cairo_rectangle(cr, v.srcX, v.srcY, v.srcW, v.srcH);
        cairo_clip(cr);
        cairo_set_source_surface(cr, surface, 0.0, 0.0);
        // Nearest-neighbour when zoomed in (pixel inspection), smooth otherwise.
        if (cairo_pattern_t* pattern = cairo_get_source(cr)) {
            cairo_pattern_set_filter(pattern,
                                     (zoom > 1.5) ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_GOOD);
        }
        cairo_paint(cr);
        cairo_restore(cr);

        // Thin frame around the image ...
        cairo_set_line_width(cr, 1.0);
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.25);
        cairo_rectangle(cr, v.offX + 0.5, v.offY + 0.5, v.drawW - 1.0, v.drawH - 1.0);
        cairo_stroke(cr);

        // ... and the selection highlight (old Display::set_selected).
        if (selected) {
            cairo_set_line_width(cr, 2.0);
            cairo_set_source_rgb(cr, 0.2, 0.9, 0.3);
            cairo_rectangle(cr, v.offX + 1.0, v.offY + 1.0, v.drawW - 2.0, v.drawH - 2.0);
            cairo_stroke(cr);
        }

        if (cursorVisible) {
            double px = 0;
            double py = 0;
            imageToScreen(v, cursorX * v.imgW, cursorY * v.imgH, px, py);
            drawCross(cr, px, py);
        }
    }
};

Display::Display()
    : d(new Impl(*this))
{
    set_draw_func([this](const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
        d->draw(cr, w, h);
    });

    auto controller = Gtk::EventControllerLegacy::create();
    controller->signal_event().connect(
        [this](const Glib::RefPtr<const Gdk::Event>& ev) { return d->onEvent(ev); }, false);
    add_controller(controller);
}

Display::~Display() = default;

void Display::setInstance(const std::shared_ptr<Instance>& instance)
{
    d->instance = instance;
    d->frame = 0;
    d->zoom = 1.0;
    d->srcX = 0;
    d->srcY = 0;
    d->dragButton = 0;
    d->wlDragging = false;
    queue_draw();
    signalImageChanged.emit();
}

std::shared_ptr<Instance> Display::instance() const
{
    return d->instance;
}

void Display::setWindowLevel(const WindowLevel& windowLevel)
{
    if (d->windowLevel.center == windowLevel.center && d->windowLevel.width == windowLevel.width &&
        d->windowLevel.invert == windowLevel.invert) {
        return;
    }
    d->windowLevel = windowLevel;
    queue_draw();
    signalImageChanged.emit();
}

WindowLevel Display::windowLevel() const
{
    return d->windowLevel;
}

int Display::frame() const
{
    return d->frame;
}

void Display::setFrame(int frame)
{
    const int max = (d->instance != nullptr) ? std::max(0, d->instance->frameCount() - 1) : 0;
    const int next = std::clamp(frame, 0, max);
    if (next == d->frame) {
        return;
    }
    d->frame = next;
    queue_draw();
    signalFrameChanged.emit(d->frame);
    signalImageChanged.emit();
}

void Display::setTool(Tool tool)
{
    d->tool = tool;
}

Display::Tool Display::tool() const
{
    return d->tool;
}

void Display::setSelected(bool selected)
{
    if (d->selected == selected) {
        return;
    }
    d->selected = selected;
    queue_draw();
}

bool Display::selected() const
{
    return d->selected;
}

void Display::setCursorOverlay(bool visible, double nx, double ny)
{
    d->cursorVisible = visible;
    d->cursorX = nx;
    d->cursorY = ny;
    queue_draw();
}

// ---------------------------------------------------------------------------
// Tiler
// ---------------------------------------------------------------------------

struct Tiler::Impl {
    int columns = 1;
    int rows = 1;
    std::vector<std::shared_ptr<Display>> displays;
};

Tiler::Tiler()
    : d(new Impl)
{
    set_hexpand(true);
    set_vexpand(true);
}

Tiler::~Tiler() = default;

void Tiler::setLayout(int columns, int rows)
{
    columns = std::max(1, columns);
    rows = std::max(1, rows);
    d->columns = columns;
    d->rows = rows;

    // Remove all children. NOTE: unparent() detaches the child from the
    // sibling list, so the next sibling must be fetched BEFORE unparenting.
    for (auto* child = get_first_child(); child != nullptr;) {
        auto* next = child->get_next_sibling();
        child->unparent();
        child = next;
    }
    d->displays.clear();

    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < columns; ++col) {
            auto display = std::make_shared<Display>();
            display->set_hexpand(true);
            display->set_vexpand(true);
            attach(*display, col, row, 1, 1);
            display->show();
            d->displays.push_back(std::move(display));
        }
    }
}

int Tiler::columns() const
{
    return d->columns;
}

int Tiler::rows() const
{
    return d->rows;
}

void Tiler::autoLayout(int count)
{
    if (count <= 1) {
        setLayout(1, 1);
    }
    else if (count == 2) {
        setLayout(2, 1);
    }
    else if (count <= 4) {
        setLayout(2, 2);
    }
    else if (count <= 6) {
        setLayout(3, 2);
    }
    else if (count <= 9) {
        setLayout(3, 3);
    }
    else {
        const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(count))));
        const int rows = (count + cols - 1) / cols;
        setLayout(cols, rows);
    }
}

Display& Tiler::display(int index)
{
    return *d->displays.at(static_cast<std::size_t>(index));
}

int Tiler::displayCount() const
{
    return static_cast<int>(d->displays.size());
}

// ---------------------------------------------------------------------------
// SeriesView
// ---------------------------------------------------------------------------

struct SeriesView::Impl {
    SeriesView& owner;

    std::shared_ptr<Series> series;
    std::vector<std::shared_ptr<Display>> displays;
    int active = -1;
    /// Owns the grid's C++ wrapper for the widget's whole lifetime: gtkmm
    /// wrappers unref their C object on destruction, and a dangling wrapper
    /// pointer would crash on the next method call. (The C object itself is
    /// reference-managed by GTK — inside an auto-created GtkViewport.)
    std::shared_ptr<Gtk::Grid> grid;
    Glib::RefPtr<Gtk::Adjustment> hadjustment;

    // Cell geometry for scroll<->index mapping (fixed by the size request).
    int cell_size = 192;

    // Walk-through state (shift+left-drag or shift+wheel)
    bool walking = false;
    int walkAnchor = 0;     ///< active index when the walk started
    double walkStartX = 0;  ///< pointer position when the walk started
    double walkStartY = 0;

    /// True while setSeries() rebuilds the strip: suppresses the
    /// hadjustment handler so signalActiveChanged cannot fire re-entrantly
    /// before the new displays are fully set up.
    bool rebuilding = false;

    explicit Impl(SeriesView& o)
        : owner(o)
    {
    }

    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    void setActive(int index, bool emitSignal = true)
    {
        if (index < -1 || index >= static_cast<int>(displays.size())) {
            return;
        }
        if (index == active) {
            return;
        }
        active = index;
        for (std::size_t i = 0; i < displays.size(); ++i) {
            displays[i]->setSelected(static_cast<int>(i) == active);
        }
        if (emitSignal) {
            owner.signalActiveChanged.emit(active);
        }
    }

    /// Scroll so that display `index` is fully visible (cells are
    /// cell_size wide, no spacing).
    void scrollToVisible(int index)
    {
        if (hadjustment == nullptr || index < 0 || index >= static_cast<int>(displays.size())) {
            return;
        }
        const double x0 = static_cast<double>(index) * cell_size;
        const double x1 = x0 + cell_size;
        const double value = hadjustment->get_value();
        const double page = hadjustment->get_page_size();
        if (x0 < value) {
            hadjustment->set_value(x0);
        }
        else if (x1 > value + page) {
            hadjustment->set_value(x1 - page);
        }
    }

    /// Step the walk-through to `index` (clamped), scroll it into view and
    /// notify.
    void walkTo(int index)
    {
        if (index < 0) {
            index = 0;
        }
        if (index >= static_cast<int>(displays.size())) {
            index = static_cast<int>(displays.size()) - 1;
        }
        if (index == active) {
            return;
        }
        setActive(index);
        scrollToVisible(index);
        owner.signalWalkThrough.emit(index);
    }

    void startWalk(double x, double y)
    {
        walking = true;
        walkAnchor = (active >= 0) ? active : 0;
        walkStartX = x;
        walkStartY = y;
    }

    void updateWalk(double x, double y)
    {
        if (!walking) {
            return;
        }
        // Dominant drag axis: horizontal feels natural on a horizontal
        // filmstrip, vertical matches the old shift+drag gesture.
        const double dx = x - walkStartX;
        const double dy = y - walkStartY;
        const double delta = (std::abs(dx) >= std::abs(dy)) ? dx : dy;
        const int steps = static_cast<int>(std::lround(delta / kWalkStepPx));
        walkTo(walkAnchor + steps);
    }

    void endWalk()
    {
        walking = false;
    }

    /// Per-display click/walk controller. Runs after the Display's own
    /// controller (added later on the same widget) and only sees events the
    /// display did not consume — Display consumes nothing but vertical wheel.
    bool onDisplayEvent(Display& display, const Glib::RefPtr<const Gdk::Event>& ev)
    {
        const Gdk::Event::Type type = ev->get_event_type();

        if (type == Gdk::Event::Type::BUTTON_PRESS && ev->get_button() == 1u && hasShift(*ev)) {
            double x = 0;
            double y = 0;
            ev->get_position(x, y);
            startWalk(x, y);
            return true;  // consume: walk-through owns this drag
        }

        if (type == Gdk::Event::Type::BUTTON_PRESS && ev->get_button() == 1u) {
            // Plain click: make this display active.
            for (std::size_t i = 0; i < displays.size(); ++i) {
                if (displays[i].get() == &display) {
                    setActive(static_cast<int>(i));
                    break;
                }
            }
            return false;
        }

        if (walking) {
            if (type == Gdk::Event::Type::MOTION_NOTIFY) {
                double x = 0;
                double y = 0;
                if (ev->get_position(x, y)) {
                    updateWalk(x, y);
                }
                return true;
            }
            if (type == Gdk::Event::Type::BUTTON_RELEASE && ev->get_button() == 1u) {
                endWalk();
                return true;
            }
        }
        return false;
    }

    /// Capture-phase controller on the SeriesView: shift+wheel walks through
    /// the instances; everything else falls through (display zooms, or the
    /// scrolled window pans natively).
    bool onCaptureEvent(const Glib::RefPtr<const Gdk::Event>& ev)
    {
        if (ev->get_event_type() != Gdk::Event::Type::SCROLL || !hasShift(*ev)) {
            return false;
        }
        double dx = 0;
        double dy = 0;
        ev->get_deltas(dx, dy);
        const double delta = (dy != 0.0) ? dy : dx;
        if (delta == 0.0) {
            return false;
        }
        const int dir = (delta > 0) ? 1 : -1;
        const int base = (active >= 0) ? active : 0;
        walkTo(base + dir);
        return true;
    }

    void onScrollPositionChanged()
    {
        if (rebuilding || hadjustment == nullptr || displays.empty()) {
            return;
        }
        // Active == left-most (partially) visible cell.
        int index = static_cast<int>(hadjustment->get_value() / cell_size);
        index = std::clamp(index, 0, static_cast<int>(displays.size()) - 1);
        setActive(index);
    }
};

SeriesView::SeriesView()
    : d(new Impl(*this))
{
    d->grid = std::make_shared<Gtk::Grid>();
    set_child(*d->grid);
    d->grid->show();

    set_policy(Gtk::PolicyType::AUTOMATIC, Gtk::PolicyType::AUTOMATIC);

    // The strip must be as tall as its cells: GtkScrolledWindow does not
    // propagate its content's natural height by default, so a parent box
    // would allocate only the minimum and clip the (cell-sized) thumbnails.
    set_propagate_natural_height(true);
    set_size_request(-1, d->cell_size);

    // Black background over the whole strip (see ensure_filmstrip_css); the
    // GdkDisplay only exists once the widget is mapped.
    add_css_class("filmstrip");
    signal_map().connect([this]() { ensure_filmstrip_css(get_display()); });

    d->hadjustment = get_hadjustment();
    if (d->hadjustment) {
        d->hadjustment->signal_value_changed().connect([this] { d->onScrollPositionChanged(); });
    }

    // Capture phase: see shift+wheel before the child displays do.
    auto capture = Gtk::EventControllerLegacy::create();
    capture->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    capture->signal_event().connect(
        [this](const Glib::RefPtr<const Gdk::Event>& ev) { return d->onCaptureEvent(ev); }, false);
    add_controller(capture);
}

SeriesView::~SeriesView() = default;

void SeriesView::setSeries(const std::shared_ptr<Series>& series)
{
    d->series = series;
    d->active = -1;
    d->walking = false;
    d->rebuilding = true;

    // Remove the old displays from the grid FIRST: the C++ wrappers in
    // d->displays hold the last references to the C widgets, so they must
    // stay alive while we iterate (unparent drops the grid's reference).
    // The next sibling must be fetched before unparenting the current child.
    for (auto* child = d->grid->get_first_child(); child != nullptr;) {
        auto* next = child->get_next_sibling();
        child->unparent();
        child = next;
    }
    d->displays.clear();

    if (series != nullptr) {
        int col = 0;
        for (const auto& instance : series->instances) {
            auto display = std::make_shared<Display>();
            display->setInstance(instance);
            display->set_size_request(d->cell_size, d->cell_size);
            d->grid->attach(*display, col, 0, 1, 1);
            display->show();

            // Click-to-activate + shift+drag walk-through. Added after the
            // display's own controller, so it runs second.
            auto controller = Gtk::EventControllerLegacy::create();
            Display* raw = display.get();
            controller->signal_event().connect(
                [this, raw](const Glib::RefPtr<const Gdk::Event>& ev) {
                    return d->onDisplayEvent(*raw, ev);
                },
                false);
            display->add_controller(controller);

            d->displays.push_back(std::move(display));
            ++col;
        }
    }

    if (d->hadjustment) {
        d->hadjustment->set_value(0);  // handler suppressed while rebuilding
    }
    d->rebuilding = false;
    if (!d->displays.empty()) {
        d->setActive(0);
    }
}

std::shared_ptr<Series> SeriesView::series() const
{
    return d->series;
}

void SeriesView::setCellSize(int size)
{
    const int clamped = std::clamp(size, kMinCellSize, kMaxCellSize);
    if (clamped == d->cell_size) {
        return;
    }
    d->cell_size = clamped;
    for (const auto& display : d->displays) {
        if (display) {
            display->set_size_request(clamped, clamped);
        }
    }
    // The strip's minimum height follows the cells (propagate-natural-height
    // handles the rest on the next layout).
    set_size_request(-1, clamped);
}

int SeriesView::cellSize() const
{
    return d->cell_size;
}

const std::vector<std::shared_ptr<Display>>& SeriesView::displays() const
{
    return d->displays;
}

int SeriesView::activeIndex() const
{
    return d->active;
}

void SeriesView::setActiveIndex(int index)
{
    d->setActive(index);
    d->scrollToVisible(index);
    // scrollToVisible() moves the hadjustment, whose value-changed handler
    // re-derives the active index as the left-most visible cell; restore
    // the requested one (no redraw happens between the three sets).
    d->setActive(index);
}

}  // namespace Aeskulap