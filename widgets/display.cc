// SPDX-License-Identifier: GPL-2.0-or-later
// STUB (Phase 0): compiles and links; no drawing or interaction yet.
// Owned by the view-widgets agent: implement DrawingArea rendering
// (set_draw_func + cairo image surfaces from Instance::render()), zoom/pan,
// window/level drag, value picking, cursor overlay, tiler layout and the
// SeriesView filmstrip with walk-through. Keep display.hh frozen.

#include "widgets/display.hh"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Aeskulap {

// ---------------------------------------------------------------------------
// Display
// ---------------------------------------------------------------------------

struct Display::Impl {
    std::shared_ptr<Instance> instance;
    WindowLevel windowLevel;
    int frame = 0;
    Tool tool = Tool::Navigate;
    bool selected = false;
    bool cursorVisible = false;
    double cursorX = 0;
    double cursorY = 0;
};

Display::Display()
    : d(new Impl)
{
}

Display::~Display() = default;

void Display::setInstance(const std::shared_ptr<Instance>& instance)
{
    d->instance = instance;
    d->frame = 0;
    queue_draw();
    signalImageChanged.emit();
}

std::shared_ptr<Instance> Display::instance() const
{
    return d->instance;
}

void Display::setWindowLevel(const WindowLevel& windowLevel)
{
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
    d->frame = std::clamp(frame, 0, max);
    queue_draw();
    signalFrameChanged.emit(d->frame);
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
}

Tiler::~Tiler() = default;

void Tiler::setLayout(int columns, int rows)
{
    columns = std::max(1, columns);
    rows = std::max(1, rows);
    d->columns = columns;
    d->rows = rows;

    for (auto* child = get_first_child(); child != nullptr; child = child->get_next_sibling()) {
        child->unparent();
    }
    d->displays.clear();

    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < columns; ++col) {
            auto display = std::make_shared<Display>();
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
    } else if (count == 2) {
        setLayout(2, 1);
    } else if (count <= 4) {
        setLayout(2, 2);
    } else if (count <= 6) {
        setLayout(3, 2);
    } else if (count <= 9) {
        setLayout(3, 3);
    } else {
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
    std::shared_ptr<Series> series;
    std::vector<std::shared_ptr<Display>> displays;
    int active = -1;
    Gtk::Grid* grid = nullptr;
};

SeriesView::SeriesView()
    : d(new Impl)
{
    auto grid = std::make_shared<Gtk::Grid>();
    d->grid = grid.get();
    set_child(*grid);
    grid->show();
}

SeriesView::~SeriesView() = default;

void SeriesView::setSeries(const std::shared_ptr<Series>& series)
{
    d->series = series;
    d->displays.clear();
    d->active = -1;

    for (auto* child = d->grid->get_first_child(); child != nullptr;
         child = child->get_next_sibling()) {
        child->unparent();
    }

    if (series != nullptr) {
        int col = 0;
        for (const auto& instance : series->instances) {
            auto display = std::make_shared<Display>();
            display->setInstance(instance);
            d->grid->attach(*display, col, 0, 1, 1);
            display->show();
            d->displays.push_back(std::move(display));
            ++col;
        }
        if (!d->displays.empty()) {
            d->active = 0;
        }
    }
}

std::shared_ptr<Series> SeriesView::series() const
{
    return d->series;
}

const std::vector<std::shared_ptr<Display>>& SeriesView::displays() const
{
    return d->displays;
}

int SeriesView::activeIndex() const
{
    return d->active;
}

}  // namespace Aeskulap
