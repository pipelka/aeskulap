// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap display widgets: image surface, tiler grid, series filmstrip.
//
// Frozen interface (Phase 0). Widgets consume Aeskulap::Instance /
// PixelBuffer / WindowLevel from imagepool; this module never touches
// DCMTK. Rendering happens inside Display via Instance::render()
// (synchronous, cached by the instance); repaint via queue_draw().
//
// Replaces the old widgets/ADisplay (Gdk::Window/GC drawing), ATiler,
// ASeriesView, AStudyTab, AValueTool, AWindowLevelToolButton etc.

#pragma once

#include <memory>
#include <vector>

#include <gtkmm/drawingarea.h>
#include <gtkmm/grid.h>
#include <gtkmm/scrolledwindow.h>
#include <sigc++/sigc++.h>

#include "imagepool/pool.hh"  // Instance, Series, PixelBuffer, WindowLevel

namespace Aeskulap {

/// A single image surface: renders one instance frame with zoom/pan,
/// window/level dragging, value picking and 3D-cursor reporting.
///
/// Interaction model (GTK4 DrawingArea, implemented by the widgets agent):
///  - wheel: zoom at cursor position
///  - left drag: behaviour depends on the active Tool
///  - middle/right drag: pan
///  - double click: signalDoubleClicked (old: toggled single-series mode)
///
/// Interaction is mouse-driven by design: no touch gestures or keyboard
/// handling (key navigation belongs to the main window's accelerators).
class Display : public Gtk::DrawingArea {
public:
    enum class Tool {
        Navigate,    ///< Plain navigation/selection; no edit drags
        WindowLevel, ///< Left drag adjusts window center/width
        ValuePick,   ///< Left click reports the pixel value under the cursor
        Cursor,      ///< Reports cursor position for 3D-cursor synchronization
    };

    Display();
    ~Display() override;

    /// Set/clear the displayed instance. nullptr clears the surface.
    void setInstance(const std::shared_ptr<Instance>& instance);
    std::shared_ptr<Instance> instance() const;

    /// Window/level used for rendering. Setting triggers a re-render.
    void setWindowLevel(const WindowLevel& windowLevel);
    WindowLevel windowLevel() const;

    /// Current frame (0-based) for multiframe instances; clamped to range.
    int frame() const;
    void setFrame(int frame);

    void setTool(Tool tool);
    Tool tool() const;

    /// Selection highlight (old Display::set_selected).
    void setSelected(bool selected);
    bool selected() const;

    /// Show/hide a synchronized 3D-cursor marker at normalized coordinates
    /// (fed by other displays' signalCursorMoved; drawn as cross/point).
    void setCursorOverlay(bool visible, double nx, double ny);

    // --- Signals (emitted on the main/GTK thread) ---

    /// The rendered image changed (new instance, window/level or frame).
    sigc::signal<void()> signalImageChanged;
    /// User adjusted window/level (values already applied to this display).
    sigc::signal<void(double center, double width)> signalWindowLevelChanged;
    /// Multiframe navigation changed.
    sigc::signal<void(int frame)> signalFrameChanged;
    /// Value picker: normalized (0..1) image coordinates + sampled 8-bit value.
    /// The value is the rendered (window/level-applied) 8-bit sample; for
    /// colour instances only the red channel is reported (the signal carries
    /// a single int).
    sigc::signal<void(double nx, double ny, int value)> signalValuePicked;
    /// 3D cursor moved: normalized (0..1) image coordinates.
    sigc::signal<void(double nx, double ny)> signalCursorMoved;
    /// Double click.
    sigc::signal<void()> signalDoubleClicked;

    Display(const Display&) = delete;
    Display& operator=(const Display&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

/// An N×M grid of Displays (old ATiler). Owns its displays.
class Tiler : public Gtk::Grid {
public:
    Tiler();
    ~Tiler() override;

    /// Resize to columns×rows (each >= 1), recreating the managed displays.
    void setLayout(int columns, int rows);
    int columns() const;
    int rows() const;

    /// Choose a sensible layout for `count` images (old "autolayout"
    /// heuristic, e.g. 1→1×1, 2→2×1, 4→2×2, 6→3×2, 9→3×3, ...).
    void autoLayout(int count);

    /// Access managed displays (valid after setLayout/autoLayout).
    /// Throws std::out_of_range if `index` is not in [0, displayCount()).
    Display& display(int index);
    int displayCount() const;

    Tiler(const Tiler&) = delete;
    Tiler& operator=(const Tiler&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

/// Filmstrip of Displays for one series (old ASeriesView): horizontally
/// scrolling strip with one Display per instance; shift+left-drag anywhere
/// scrolls/walks through the instances ("walk through" browsing).
///
/// Sizing: the strip's natural height follows its content (one row of
/// square cells) and is never smaller than a cell, so thumbnails are
/// not clipped vertically; only the horizontal axis scrolls. The cell
/// edge length is configurable (setCellSize, default 192 px). The whole
/// strip paints black and carries a thin frame (CSS class "filmstrip"),
/// like the Display surfaces.
///
/// Known limitation: the frozen Instance API only renders at full resolution,
/// so every visible cell decodes + caches a full-size buffer even though it is
/// displayed downscaled. Long series can therefore use significant memory and
/// the first paint of each cell is a synchronous full decode. A scaled-render
/// overload on Instance would address both (future phase).
class SeriesView : public Gtk::ScrolledWindow {
public:
    SeriesView();
    ~SeriesView() override;

    /// (Re)build the strip: one Display per instance of the series.
    void setSeries(const std::shared_ptr<Series>& series);
    std::shared_ptr<Series> series() const;

    /// Thumbnail edge length in px (square cells); clamped to
    /// [kMinCellSize, kMaxCellSize]. Changing it resizes the existing cells
    /// in place. MainWindow applies Settings::filmstripThumbnailSize().
    void setCellSize(int size);
    int cellSize() const;

    static constexpr int kMinCellSize = 64;
    static constexpr int kMaxCellSize = 512;

    /// All displays in the strip (stable after setSeries).
    const std::vector<std::shared_ptr<Display>>& displays() const;

    /// Index of the active (selected) display, -1 when empty.
    int activeIndex() const;

    /// Make display `index` the active one (selection frame, status signal
    /// and scrolling follow). Out-of-range indices are ignored.
    void setActiveIndex(int index);

    // --- Signals (emitted on the main/GTK thread) ---

    /// The active display changed.
    sigc::signal<void(int index)> signalActiveChanged;
    /// Walk-through scrolling moved to a new instance index.
    sigc::signal<void(int index)> signalWalkThrough;

    SeriesView(const SeriesView&) = delete;
    SeriesView& operator=(const SeriesView&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace Aeskulap
