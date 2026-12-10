#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>

#include "cells/core.hpp"
#include "svg_export.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cwchar>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kWindowClass[] = L"CellsWin32Window";
constexpr wchar_t kWindowTitle[] = L"Cells — Poisson / Delaunay / Voronoi";

// Menu command ids (avoid the small ids used by system menus).
constexpr int kMenuNewBoard = 40001;
constexpr int kMenuExit = 40002;
constexpr int kMenuEditParameters = 40003;
constexpr int kMenuResetDefaults = 40004;
constexpr int kMenuControls = 40005;

constexpr int kParameterCount = 5; // w, h, r, k, n
const wchar_t* const kParameterLabels[kParameterCount] = {
    L"width  w", L"height  h", L"radius  r", L"candidates  k", L"max score  n"};

cells::BoardOptions defaultOptions() {
    cells::BoardOptions options;
    options.width = 1000.0;
    options.height = 700.0;
    options.minDistance = 48.0;
    options.attempts = 30;
    options.maxScore = 9;
    return options;
}

std::wstring formatNumber(double value) {
    std::wostringstream out;
    if (std::abs(value - std::round(value)) < 1e-9) {
        out << static_cast<long long>(std::llround(value));
    } else {
        out << std::fixed << std::setprecision(2) << value;
    }
    return out.str();
}

COLORREF color(unsigned rgb) {
    return RGB((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff);
}

std::wstring wstringOf(int value) {
    return std::to_wstring(value);
}

struct App {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    UINT dpi = 96;
    int width = 0;
    int height = 0;
    cells::BoardOptions options;
    std::unique_ptr<cells::Game> game;
    std::mt19937_64 random;

    RECT boardCard{};
    RECT boardInner{};
    RECT panelCard{};
    RECT newButton{};
    double scale = 1.0;
    double offsetX = 0.0;
    double offsetY = 0.0;
    int hoverEdge = -1;
    bool trackingMouse = false;
    std::wstring status;

    // Inline parameter editor (opened from the menu, no modal dialogs).
    bool settingsOpen = false;
    int settingsRow = 0;
    std::array<std::wstring, kParameterCount> settingsText;
    std::wstring settingsError;
    std::array<RECT, kParameterCount> settingsFields{};
    RECT settingsApply{};
    RECT settingsCancel{};

    HFONT fontTitle = nullptr;
    HFONT fontSubtitle = nullptr;
    HFONT fontHeading = nullptr;
    HFONT fontBody = nullptr;
    HFONT fontSmall = nullptr;
    HFONT fontCell = nullptr;
    HFONT fontScore = nullptr;
    HFONT fontTurn = nullptr;

    ~App() {
        destroyFonts();
    }

    int px(int value) const {
        return MulDiv(value, static_cast<int>(dpi), 96);
    }

    HFONT makeFont(int logicalHeight, int weight) {
        return CreateFontW(-px(logicalHeight), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }

    void createFonts() {
        destroyFonts();
        fontTitle = makeFont(34, FW_BOLD);
        fontSubtitle = makeFont(13, FW_NORMAL);
        fontHeading = makeFont(14, FW_BOLD);
        fontBody = makeFont(14, FW_NORMAL);
        fontSmall = makeFont(12, FW_NORMAL);
        fontCell = makeFont(13, FW_SEMIBOLD);
        fontScore = makeFont(32, FW_BOLD);
        fontTurn = makeFont(15, FW_BOLD);
    }

    void destroyFonts() {
        for (HFONT* font : {&fontTitle, &fontSubtitle, &fontHeading, &fontBody,
                            &fontSmall, &fontCell, &fontScore, &fontTurn}) {
            if (*font) {
                DeleteObject(*font);
                *font = nullptr;
            }
        }
    }

    cells::Vec2 screenPoint(const cells::Vec2& p) const {
        return {offsetX + p.x * scale, offsetY + p.y * scale};
    }

    POINT gdiPoint(const cells::Vec2& p) const {
        const cells::Vec2 s = screenPoint(p);
        return POINT{static_cast<LONG>(std::lround(s.x)), static_cast<LONG>(std::lround(s.y))};
    }

    void layout() {
        const int margin = px(28);
        const int header = px(96);
        const int gap = px(22);
        const int panelWidth = px(300);
        boardCard = RECT{margin, header, width - margin - panelWidth - gap, height - margin};
        panelCard = RECT{width - margin - panelWidth, header, width - margin, height - margin};
        const int pad = px(18);
        boardInner = RECT{boardCard.left + pad, boardCard.top + pad,
                          boardCard.right - pad, boardCard.bottom - pad};

        const double availableWidth = std::max(1, static_cast<int>(boardInner.right - boardInner.left));
        const double availableHeight = std::max(1, static_cast<int>(boardInner.bottom - boardInner.top));
        const cells::Rect bounds = game ? game->board().bounds
                                        : cells::Rect{0.0, 0.0, options.width, options.height};
        scale = std::min(availableWidth / bounds.width, availableHeight / bounds.height);
        const double drawnWidth = bounds.width * scale;
        const double drawnHeight = bounds.height * scale;
        offsetX = boardInner.left + (availableWidth - drawnWidth) * 0.5;
        offsetY = boardInner.top + (availableHeight - drawnHeight) * 0.5;

        newButton = RECT{panelCard.left + px(22), panelCard.bottom - px(76),
                         panelCard.right - px(22), panelCard.bottom - px(38)};
        updateSettingsLayout();
    }

    void updateSettingsLayout() {
        const int left = panelCard.left + px(22);
        const int right = panelCard.right - px(22);
        int y = panelCard.top + px(84);
        const int rowHeight = px(48);
        for (int i = 0; i < kParameterCount; ++i) {
            settingsFields[static_cast<std::size_t>(i)] =
                RECT{left, y, right, y + px(34)};
            y += rowHeight;
        }
        // Room for two hint lines plus one error line before the buttons.
        const int fieldsEnd = settingsFields[static_cast<std::size_t>(kParameterCount - 1)].bottom;
        const int buttonsTop = fieldsEnd + px(84);
        const int half = (right - left - px(12)) / 2;
        settingsApply = RECT{left, buttonsTop, left + half, buttonsTop + px(40)};
        settingsCancel = RECT{left + half + px(12), buttonsTop, right, buttonsTop + px(40)};
    }

    RECT settingsHintLine1() const {
        const int top = settingsFields[static_cast<std::size_t>(kParameterCount - 1)].bottom + px(10);
        return RECT{panelCard.left + px(22), top, panelCard.right - px(22), top + px(18)};
    }

    RECT settingsHintLine2() const {
        const RECT first = settingsHintLine1();
        return RECT{first.left, first.bottom, first.right, first.bottom + px(18)};
    }

    RECT settingsErrorLine() const {
        const RECT second = settingsHintLine2();
        return RECT{second.left, second.bottom + px(8), second.right, second.bottom + px(30)};
    }

    void rebuildBoard() {
        game = std::make_unique<cells::Game>(cells::buildBoard(options));
        hoverEdge = -1;
        layout();
        InvalidateRect(window, nullptr, FALSE);
    }

    void newBoard(std::uint64_t seed) {
        options.seed = seed;
        rebuildBoard();
        status = L"Click an open edge. Complete a cell to score and play again.";
        InvalidateRect(window, nullptr, FALSE);
    }

    void openSettings() {
        settingsOpen = true;
        settingsRow = 0;
        settingsError.clear();
        settingsText[0] = formatNumber(options.width);
        settingsText[1] = formatNumber(options.height);
        settingsText[2] = formatNumber(options.minDistance);
        settingsText[3] = std::to_wstring(options.attempts);
        settingsText[4] = std::to_wstring(options.maxScore);
        setHover(-1);
        layout();
        InvalidateRect(window, nullptr, FALSE);
    }

    void closeSettings() {
        settingsOpen = false;
        settingsError.clear();
        layout();
        InvalidateRect(window, nullptr, FALSE);
    }

    static bool parseDouble(const std::wstring& text, double& out) {
        if (text.empty()) {
            return false;
        }
        wchar_t* end = nullptr;
        errno = 0;
        const double value = std::wcstod(text.c_str(), &end);
        if (end == text.c_str() || *end != L'\0' || errno == ERANGE || !std::isfinite(value)) {
            return false;
        }
        out = value;
        return true;
    }

    static bool parseInteger(const std::wstring& text, int& out) {
        if (text.empty()) {
            return false;
        }
        wchar_t* end = nullptr;
        errno = 0;
        const long value = std::wcstol(text.c_str(), &end, 10);
        if (end == text.c_str() || *end != L'\0' || errno == ERANGE || value > 1000000L) {
            return false;
        }
        out = static_cast<int>(value);
        return true;
    }

    void applySettings() {
        double size = 0.0;
        double height = 0.0;
        double radius = 0.0;
        int attempts = 0;
        int maxScore = 0;
        if (!parseDouble(settingsText[0], size) || !parseDouble(settingsText[1], height) ||
            !parseDouble(settingsText[2], radius) || !parseInteger(settingsText[3], attempts) ||
            !parseInteger(settingsText[4], maxScore)) {
            settingsError = L"Enter valid numbers in every field.";
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
        // Keep the editor within ranges the renderer and the game stay
        // comfortable with; the CLI keeps unrestricted access.
        if (size < 100.0 || size > 20000.0 || height < 100.0 || height > 20000.0) {
            settingsError = L"Width and height must be between 100 and 20000.";
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
        if (radius < 2.0 || radius > 5000.0) {
            settingsError = L"Radius must be between 2 and 5000.";
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
        if (attempts < 1 || attempts > 500) {
            settingsError = L"Candidates must be between 1 and 500.";
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
        if (maxScore < 1 || maxScore > 999) {
            settingsError = L"Max score must be between 1 and 999.";
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
        cells::BoardOptions next = options;
        next.width = size;
        next.height = height;
        next.minDistance = radius;
        next.attempts = attempts;
        next.maxScore = maxScore;
        const std::string problem = cells::validateBoardOptions(next);
        if (!problem.empty()) {
            settingsError.assign(problem.begin(), problem.end());
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
        options = next;
        settingsOpen = false;
        settingsError.clear();
        rebuildBoard();
        status = L"Parameters applied. Press R for a new board.";
        InvalidateRect(window, nullptr, FALSE);
    }

    // Returns true when the key was consumed by the parameter editor.
    bool settingsKeyDown(WPARAM key) {
        switch (key) {
        case VK_UP:
            settingsRow = (settingsRow + kParameterCount - 1) % kParameterCount;
            break;
        case VK_DOWN:
        case VK_TAB:
            settingsRow = (settingsRow + 1) % kParameterCount;
            break;
        case VK_BACK:
            if (!settingsText[static_cast<std::size_t>(settingsRow)].empty()) {
                settingsText[static_cast<std::size_t>(settingsRow)].pop_back();
                settingsError.clear();
            }
            break;
        case VK_RETURN:
            applySettings();
            return true;
        case VK_ESCAPE:
            closeSettings();
            return true;
        default:
            return false;
        }
        InvalidateRect(window, nullptr, FALSE);
        return true;
    }

    void settingsChar(wchar_t ch) {
        if (settingsOpen == false) {
            return;
        }
        const bool integerField = settingsRow >= 3;
        const bool isDigit = ch >= L'0' && ch <= L'9';
        const bool isDot = ch == L'.' && !integerField;
        if (!isDigit && !isDot) {
            return;
        }
        std::wstring& text = settingsText[static_cast<std::size_t>(settingsRow)];
        if (text.size() >= 9) {
            return;
        }
        if (isDot && text.find(L'.') != std::wstring::npos) {
            return;
        }
        text.push_back(ch);
        settingsError.clear();
        InvalidateRect(window, nullptr, FALSE);
    }

    int edgeAt(int x, int y) const {
        if (!game || game->isOver()) {
            return -1;
        }
        const double threshold = static_cast<double>(px(9));
        double best = threshold * threshold;
        int result = -1;
        for (const cells::Edge& edge : game->board().edges) {
            if (game->edgeConnected(edge.id)) {
                continue;
            }
            const cells::Vec2 a = screenPoint(edge.a);
            const cells::Vec2 b = screenPoint(edge.b);
            const double distance2 = cells::squaredDistanceToSegment({static_cast<double>(x), static_cast<double>(y)}, a, b);
            if (distance2 <= best) {
                best = distance2;
                result = edge.id;
            }
        }
        return result;
    }

    void setHover(int edge) {
        if (edge != hoverEdge) {
            hoverEdge = edge;
            InvalidateRect(window, nullptr, FALSE);
        }
    }

    void playHovered() {
        if (!game || game->isOver() || hoverEdge < 0) {
            return;
        }
        const int edgeId = hoverEdge;
        const cells::MoveResult result = game->play(edgeId);
        if (result.status != cells::MoveStatus::Ok) {
            return;
        }
        hoverEdge = -1;
        std::wostringstream message;
        message << L"P" << result.player << L" connected edge " << edgeId;
        if (!result.closedCells.empty()) {
            message << L", closed ";
            if (result.closedCells.size() == 1) {
                message << L"1 cell";
            } else {
                message << result.closedCells.size() << L" cells";
            }
            message << L" (+" << result.pointsGained << L") and plays again.";
        } else {
            message << L". P" << game->currentPlayer() << L" is next.";
        }
        if (result.gameOver) {
            if (game->winner() == 0) {
                message << L" Final result: draw.";
            } else {
                message << L" Final result: P" << game->winner() << L" wins "
                        << game->score(1) << L":" << game->score(2) << L".";
            }
        }
        status = message.str();
        InvalidateRect(window, nullptr, FALSE);
    }

    void saveSnapshot() {
        if (!game) {
            return;
        }
        const char* path = "cells_ui_snapshot.svg";
        std::ofstream file(path, std::ios::binary);
        if (!file) {
            status = L"Could not write cells_ui_snapshot.svg.";
        } else {
            file << cells::svg::render(*game, "Win32 UI snapshot");
            status = L"Saved cells_ui_snapshot.svg.";
        }
        InvalidateRect(window, nullptr, FALSE);
    }
};

App* gApp = nullptr;

void fillRectColor(HDC dc, const RECT& rect, COLORREF fill) {
    HBRUSH brush = CreateSolidBrush(fill);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void fillRound(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border, int borderWidth) {
    HPEN pen = CreatePen(PS_SOLID, borderWidth, border);
    HBRUSH brush = CreateSolidBrush(fill);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void drawText(HDC dc,
              const std::wstring& text,
              RECT rect,
              HFONT font,
              COLORREF textColor,
              UINT flags) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    const int oldMode = SetBkMode(dc, TRANSPARENT);
    const COLORREF oldColor = SetTextColor(dc, textColor);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rect, flags);
    SetTextColor(dc, oldColor);
    SetBkMode(dc, oldMode);
    SelectObject(dc, oldFont);
}

void drawLine(HDC dc, POINT a, POINT b, COLORREF lineColor, int lineWidth) {
    HPEN pen = CreatePen(PS_SOLID, lineWidth, lineColor);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    MoveToEx(dc, a.x, a.y, nullptr);
    LineTo(dc, b.x, b.y);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}
// Square marker drawn on top of edges that are shorter than a few pixels, so
// they are always visible against the round Voronoi site dots.
void drawMarker(HDC dc, POINT center, int radius, COLORREF fill) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Rectangle(dc, center.x - radius, center.y - radius, center.x + radius + 1, center.y + radius + 1);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
    DeleteObject(pen);
}

void drawEdgeWithMarker(HDC dc, POINT a, POINT b, COLORREF lineColor, int lineWidth) {
    drawLine(dc, a, b, lineColor, lineWidth);
    // Sub-10px edges would be invisible on their own: mark them with a dot so
    // the player can always see and click every still-open edge.
    const double dx = static_cast<double>(b.x - a.x);
    const double dy = static_cast<double>(b.y - a.y);
    if (std::hypot(dx, dy) < 10.0) {
        drawMarker(dc, POINT{(a.x + b.x) / 2, (a.y + b.y) / 2}, std::max(3, lineWidth), lineColor);
    }
}


void paintBoard(App& app, HDC dc) {
    if (!app.game) {
        return;
    }
    const cells::Board& board = app.game->board();

    fillRound(dc, app.boardCard, app.px(18), color(0xffffff), color(0xe5ebf2), 1);

    for (const cells::Cell& cell : board.cells) {
        std::vector<POINT> points;
        points.reserve(cell.polygon.size());
        for (const cells::Vec2& p : cell.polygon) {
            points.push_back(app.gdiPoint(p));
        }
        if (points.size() < 3) {
            continue;
        }
        const int owner = app.game->cellOwner(cell.id);
        COLORREF fill = color(0xf8fafc);
        if (owner == 1) {
            fill = color(0xfbe1dc);
        } else if (owner == 2) {
            fill = color(0xdce8ff);
        } else if (cell.dead()) {
            fill = color(0xe2e6eb);
        }
        HBRUSH brush = CreateSolidBrush(fill);
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Polygon(dc, points.data(), static_cast<int>(points.size()));
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(brush);
    }

    // Degenerate slivers are already part of the finished boundary: draw them
    // exactly like a connected edge (`#40566e`, same width and marker).
    for (const cells::Segment& segment : board.collapsedSegments) {
        drawEdgeWithMarker(dc, app.gdiPoint(segment.a), app.gdiPoint(segment.b),
                           color(0x40566e), std::max(2, app.px(4)));
    }

    for (const cells::Edge& edge : board.edges) {
        if (app.game->edgeConnected(edge.id)) {
            continue;
        }
        drawEdgeWithMarker(dc, app.gdiPoint(edge.a), app.gdiPoint(edge.b), color(0x96a3b2), std::max(1, app.px(2)));
    }

    if (app.hoverEdge >= 0 && !app.game->edgeConnected(app.hoverEdge)) {
        const cells::Edge& edge = board.edges[static_cast<std::size_t>(app.hoverEdge)];
        drawEdgeWithMarker(dc, app.gdiPoint(edge.a), app.gdiPoint(edge.b), color(0xf2994a), std::max(2, app.px(4)));
    }

    for (const cells::Edge& edge : board.edges) {
        if (!app.game->edgeConnected(edge.id)) {
            continue;
        }
        // Connections are not attributed to a player: one uniform colour.
        const COLORREF lineColor = color(0x40566e);
        drawEdgeWithMarker(dc, app.gdiPoint(edge.a), app.gdiPoint(edge.b), lineColor, std::max(2, app.px(4)));
    }

    const POINT topLeft = app.gdiPoint({0.0, 0.0});
    const POINT bottomRight = app.gdiPoint({board.bounds.width, board.bounds.height});
    HPEN borderPen = CreatePen(PS_SOLID, std::max(2, app.px(3)), color(0x27384a));
    HGDIOBJ oldPen = SelectObject(dc, borderPen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, topLeft.x, topLeft.y, bottomRight.x, bottomRight.y);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(borderPen);

    for (const cells::Cell& cell : board.cells) {
        if (cell.dead()) {
            continue; // a dead cell shows no score
        }
        const cells::Vec2 center = cells::polygonCentroid(cell.polygon);
        const POINT p = app.gdiPoint(center);
        const int margin = app.px(20);
        const int minX = static_cast<int>(std::lround(app.offsetX)) + margin;
        const int maxX = static_cast<int>(std::lround(app.offsetX + board.bounds.width * app.scale)) - margin;
        const int minY = static_cast<int>(std::lround(app.offsetY)) + margin;
        const int maxY = static_cast<int>(std::lround(app.offsetY + board.bounds.height * app.scale)) - margin;
        const int cx = std::clamp(static_cast<int>(p.x), minX, maxX);
        const int cy = std::clamp(static_cast<int>(p.y), minY, maxY);
        RECT box{cx - app.px(28), cy - app.px(12), cx + app.px(28), cy + app.px(12)};
        drawText(dc, std::to_wstring(cell.score), box, app.fontCell, color(0x344255),
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

void paintSettings(App& app, HDC dc) {
    fillRound(dc, app.panelCard, app.px(18), color(0xffffff), color(0xe5ebf2), 1);
    const int left = app.panelCard.left + app.px(22);
    const int right = app.panelCard.right - app.px(22);

    drawText(dc, L"PARAMETERS", RECT{left, app.panelCard.top + app.px(20), right, app.panelCard.top + app.px(42)},
             app.fontHeading, color(0x7a8898), DT_LEFT | DT_SINGLELINE);
    drawText(dc, L"Applies to a new board",
             RECT{left, app.panelCard.top + app.px(44), right, app.panelCard.top + app.px(64)},
             app.fontSmall, color(0x93a1af), DT_LEFT | DT_SINGLELINE);

    for (int i = 0; i < kParameterCount; ++i) {
        const RECT field = app.settingsFields[static_cast<std::size_t>(i)];
        const bool focused = i == app.settingsRow;
        const int labelBottom = field.top + (field.bottom - field.top) / 2;
        drawText(dc, kParameterLabels[i], RECT{left, field.top, left + app.px(150), labelBottom + app.px(10)},
                 app.fontBody, focused ? color(0x233142) : color(0x6b7a8c),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        RECT box{right - app.px(150), field.top, right, field.bottom};
        fillRound(dc, box, app.px(8), focused ? color(0xf2f6fb) : color(0xf8fafc),
                  focused ? color(0x40566e) : color(0xdfe6ee), focused ? 2 : 1);
        std::wstring value = app.settingsText[static_cast<std::size_t>(i)];
        if (focused) {
            value += L"|";
        }
        drawText(dc, value, RECT{box.left + app.px(10), box.top, box.right - app.px(10), box.bottom},
                 app.fontBody, color(0x233142), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    drawText(dc, L"Tab / arrows switch field, type to edit", app.settingsHintLine1(),
             app.fontSmall, color(0x93a1af), DT_LEFT | DT_SINGLELINE);
    drawText(dc, L"Enter applies, Esc cancels", app.settingsHintLine2(), app.fontSmall,
             color(0x93a1af), DT_LEFT | DT_SINGLELINE);

    if (!app.settingsError.empty()) {
        drawText(dc, app.settingsError, app.settingsErrorLine(), app.fontSmall, color(0xc0392b),
                 DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    fillRound(dc, app.settingsApply, app.px(10), color(0x40566e), color(0x40566e), 1);
    drawText(dc, L"Apply", app.settingsApply, app.fontTurn, color(0xffffff),
             DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    fillRound(dc, app.settingsCancel, app.px(10), color(0xf2f6fb), color(0xd7e2ed), 1);
    drawText(dc, L"Cancel", app.settingsCancel, app.fontTurn, color(0x2d4f73),
             DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    int footerTop = app.settingsCancel.bottom + app.px(16);
    std::wostringstream current;
    current << L"current  w " << formatNumber(app.options.width) << L"  h "
            << formatNumber(app.options.height) << L"  r " << formatNumber(app.options.minDistance)
            << L"  k " << app.options.attempts << L"  n " << app.options.maxScore;
    drawText(dc, current.str(),
             RECT{left, footerTop, right, footerTop + app.px(18)}, app.fontSmall,
             color(0x93a1af), DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    footerTop += app.px(18);
    std::wostringstream seed;
    seed << L"seed " << app.options.seed;
    drawText(dc, seed.str(),
             RECT{left, footerTop, right, footerTop + app.px(18)}, app.fontSmall,
             color(0x93a1af), DT_LEFT | DT_SINGLELINE);
    footerTop += app.px(22);
    drawText(dc, L"A smaller radius packs more cells.", 
             RECT{left, footerTop, right, footerTop + app.px(18)}, app.fontSmall,
             color(0xb3bfca), DT_LEFT | DT_SINGLELINE);
}

void paintPanel(App& app, HDC dc) {
    if (!app.game) {
        return;
    }
    if (app.settingsOpen) {
        paintSettings(app, dc);
        return;
    }
    const cells::Board& board = app.game->board();
    fillRound(dc, app.panelCard, app.px(18), color(0xffffff), color(0xe5ebf2), 1);
    const int left = app.panelCard.left + app.px(22);
    const int right = app.panelCard.right - app.px(22);
    int y = app.panelCard.top + app.px(22);

    drawText(dc, L"MATCH", RECT{left, y, right, y + app.px(20)}, app.fontHeading,
             color(0x7a8898), DT_LEFT | DT_SINGLELINE);
    drawText(dc, L"Total points " + std::to_wstring(board.totalScore()),
             RECT{left, y, right, y + app.px(20)}, app.fontBody, color(0x334155),
             DT_RIGHT | DT_SINGLELINE);
    y += app.px(28);

    auto playerCard = [&](int player, int top, const std::wstring& name, COLORREF accent) {
        RECT card{left, top, right, top + app.px(78)};
        fillRound(dc, card, app.px(12), color(0xf8fafc), color(0xe1e8ef), 1);
        RECT bar{left, top, left + app.px(6), top + app.px(78)};
        fillRound(dc, bar, app.px(3), accent, accent, 1);

        drawText(dc, name, RECT{left + app.px(20), top + app.px(10), right - app.px(12), top + app.px(30)},
                 app.fontBody, color(0x5d6b7b), DT_LEFT | DT_SINGLELINE);
        drawText(dc, std::to_wstring(app.game->score(player)),
                 RECT{left + app.px(20), top + app.px(28), right - app.px(14), top + app.px(66)},
                 app.fontScore, color(0x233142), DT_RIGHT | DT_SINGLELINE);
        if (!app.game->isOver() && app.game->currentPlayer() == player) {
            drawText(dc, L"playing now",
                     RECT{left + app.px(20), top + app.px(50), right - app.px(14), top + app.px(70)},
                     app.fontSmall, accent, DT_LEFT | DT_SINGLELINE);
        }
    };
    playerCard(1, y, L"Player 1", color(0xe25845));
    y += app.px(88);
    playerCard(2, y, L"Player 2", color(0x2f6fdd));
    y += app.px(104);

    drawText(dc, L"BOARD", RECT{left, y, right, y + app.px(20)}, app.fontHeading,
             color(0x7a8898), DT_LEFT | DT_SINGLELINE);
    y += app.px(27);

    auto infoRow = [&](const std::wstring& key, const std::wstring& value) {
        drawText(dc, key, RECT{left, y, right - app.px(8), y + app.px(20)}, app.fontBody,
                 color(0x6b7a8c), DT_LEFT | DT_SINGLELINE);
        drawText(dc, value, RECT{left, y, right, y + app.px(20)}, app.fontBody,
                 color(0x334155), DT_RIGHT | DT_SINGLELINE);
        y += app.px(24);
    };
    infoRow(L"Poisson sites", wstringOf(static_cast<int>(board.stats.points)));
    infoRow(L"Voronoi cells", wstringOf(static_cast<int>(board.stats.cells)));
    infoRow(L"Playable edges", wstringOf(static_cast<int>(board.stats.edges)));
    infoRow(L"Removed triangles", wstringOf(static_cast<int>(board.stats.removedTriangles)));
    infoRow(L"Closed cells", wstringOf(app.game->closedCellCount()) + L" / " +
                                wstringOf(static_cast<int>(board.stats.cells)));
    y += app.px(8);

    drawText(dc, L"PROGRESS", RECT{left, y, right, y + app.px(18)}, app.fontSmall,
             color(0x7a8898), DT_LEFT | DT_SINGLELINE);
    y += app.px(22);
    RECT track{left, y, right, y + app.px(8)};
    fillRound(dc, track, app.px(4), color(0xe8eef4), color(0xe8eef4), 1);
    const double ratio = board.stats.edges == 0
                             ? 1.0
                             : 1.0 - static_cast<double>(app.game->remainingEdges()) /
                                         static_cast<double>(board.stats.edges);
    RECT progress{left, y, left + static_cast<LONG>(std::lround((right - left) * ratio)), y + app.px(8)};
    if (progress.right > progress.left) {
        fillRound(dc, progress, app.px(4), color(0x5f7f9e), color(0x5f7f9e), 1);
    }
    y += app.px(26);

    HPEN separator = CreatePen(PS_SOLID, 1, color(0xe4ebf1));
    HGDIOBJ oldPen = SelectObject(dc, separator);
    MoveToEx(dc, left, y, nullptr);
    LineTo(dc, right, y);
    SelectObject(dc, oldPen);
    DeleteObject(separator);
    y += app.px(16);

    const int statusBottom = app.newButton.top - app.px(16);
    RECT statusBox{left, y, right, statusBottom};
    drawText(dc, app.status, statusBox, app.fontSmall, color(0x5d6b7b),
             DT_LEFT | DT_TOP | DT_WORDBREAK);

    fillRound(dc, app.newButton, app.px(11), color(0xeef4fa), color(0xd7e2ed), 1);
    drawText(dc, L"New board  (R)", app.newButton, app.fontTurn, color(0x2d4f73),
             DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    RECT footer{left, app.panelCard.bottom - app.px(32), right, app.panelCard.bottom - app.px(12)};
    std::wostringstream footerText;
    footerText << L"w " << board.options.width << L"  h " << board.options.height
               << L"  r " << board.options.minDistance << L"  k " << board.options.attempts
               << L"  n " << board.options.maxScore;
    drawText(dc, footerText.str(), footer, app.fontSmall, color(0x93a1af),
             DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void renderFrame(App& app, HDC dc, int w, int h) {
    if (w <= 0 || h <= 0) {
        return;
    }
    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, w, h);
    HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
    fillRectColor(memory, RECT{0, 0, w, h}, color(0xf3f6fa));

    drawText(memory, L"CELLS", RECT{app.px(40), app.px(22), app.px(320), app.px(72)},
             app.fontTitle, color(0x1f2b3a), DT_LEFT | DT_SINGLELINE);
    drawText(memory, L"Poisson-disk sampling  ·  CDT Delaunay  ·  clipped Voronoi",
             RECT{app.px(42), app.px(66), app.px(700), app.px(90)}, app.fontSubtitle,
             color(0x6b7a8c), DT_LEFT | DT_SINGLELINE);

    if (app.game) {
        const cells::Board& board = app.game->board();
        std::wostringstream info;
        info << L"seed " << board.options.seed << L"  ·  " << board.stats.edges
             << L" playable edges";
        drawText(memory, info.str(),
                 RECT{app.width - app.px(430), app.px(40), app.width - app.px(40), app.px(66)},
                 app.fontSubtitle, color(0x7a8898), DT_RIGHT | DT_SINGLELINE);
    }

    paintBoard(app, memory);
    paintPanel(app, memory);

    BitBlt(dc, 0, 0, w, h, memory, 0, 0, SRCCOPY);
    SelectObject(memory, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void paint(App& app) {
    PAINTSTRUCT paintStruct;
    HDC dc = BeginPaint(app.window, &paintStruct);
    RECT client{};
    GetClientRect(app.window, &client);
    const int w = static_cast<int>(std::max<LONG>(1, client.right - client.left));
    const int h = static_cast<int>(std::max<LONG>(1, client.bottom - client.top));
    renderFrame(app, dc, w, h);
    EndPaint(app.window, &paintStruct);
}

void updateMouseTracking(App& app) {
    if (!app.trackingMouse) {
        TRACKMOUSEEVENT track{};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = app.window;
        TrackMouseEvent(&track);
        app.trackingMouse = true;
    }
}

void setDefaultStatus(App& app) {
    if (!app.game) {
        app.status = L"";
    } else if (app.game->isOver()) {
        if (app.game->winner() == 0) {
            app.status = L"Game over. It is a draw. Press R for a new board.";
        } else {
            std::wostringstream out;
            out << L"Game over. Player " << app.game->winner() << L" wins "
                << app.game->score(1) << L":" << app.game->score(2)
                << L". Press R for a new board.";
            app.status = out.str();
        }
    } else {
        app.status = L"Click an open edge. Complete a cell to score and play again.";
    }
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    App* app = gApp;
    switch (message) {
    case WM_GETMINMAXINFO:
        if (app) {
            MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = app->px(980);
            info->ptMinTrackSize.y = app->px(760);
        }
        return 0;

    case WM_CREATE:
        if (app) {
            app->window = hwnd;
            app->dpi = GetDpiForWindow(hwnd);
            if (app->dpi == 0) {
                app->dpi = 96;
            }
            app->createFonts();
            RECT client{};
            GetClientRect(hwnd, &client);
            app->width = static_cast<int>(client.right - client.left);
            app->height = static_cast<int>(client.bottom - client.top);
            app->layout();
            setDefaultStatus(*app);
        }
        return 0;

    case WM_SIZE:
        if (app) {
            app->width = LOWORD(lParam);
            app->height = HIWORD(lParam);
            app->layout();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_DPICHANGED:
        if (app) {
            app->dpi = HIWORD(wParam);
            app->createFonts();
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            app->layout();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        if (app) {
            paint(*app);
        }
        return 0;

    case WM_MOUSEMOVE:
        if (app) {
            updateMouseTracking(*app);
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            if (!app->settingsOpen && PtInRect(&app->boardInner, POINT{x, y})) {
                app->setHover(app->edgeAt(x, y));
            } else {
                app->setHover(-1);
            }
        }
        return 0;

    case WM_MOUSELEAVE:
        if (app) {
            app->trackingMouse = false;
            app->setHover(-1);
        }
        return 0;

    case WM_SETCURSOR:
        if (app) {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(hwnd, &point);
            bool overButton = PtInRect(&app->newButton, point) != 0;
            if (app->settingsOpen) {
                overButton = PtInRect(&app->settingsApply, point) != 0 ||
                             PtInRect(&app->settingsCancel, point) != 0;
                for (const RECT& field : app->settingsFields) {
                    overButton = overButton || PtInRect(&field, point) != 0;
                }
            }
            if (app->hoverEdge >= 0 || overButton) {
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));
            } else {
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            }
            return TRUE;
        }
        break;

    case WM_LBUTTONDOWN:
        if (app) {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const POINT point{x, y};
            if (app->settingsOpen) {
                for (int i = 0; i < kParameterCount; ++i) {
                    if (PtInRect(&app->settingsFields[static_cast<std::size_t>(i)], point)) {
                        app->settingsRow = i;
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
                if (PtInRect(&app->settingsApply, point)) {
                    app->applySettings();
                } else if (PtInRect(&app->settingsCancel, point)) {
                    app->closeSettings();
                }
                return 0;
            }
            if (PtInRect(&app->newButton, point)) {
                app->newBoard(app->random());
            } else if (PtInRect(&app->boardInner, point)) {
                app->setHover(app->edgeAt(x, y));
                app->playHovered();
            }
        }
        return 0;

    case WM_CHAR:
        if (app && app->settingsOpen) {
            app->settingsChar(static_cast<wchar_t>(wParam));
            return 0;
        }
        break;

    case WM_KEYDOWN:
        if (app) {
            if (app->settingsOpen) {
                app->settingsKeyDown(wParam);
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (wParam == 'R' || wParam == VK_F5) {
                app->newBoard(app->random());
                return 0;
            }
            if (wParam == 'P') {
                app->openSettings();
                return 0;
            }
            if (wParam == 'S') {
                app->saveSnapshot();
                return 0;
            }
        }
        return 0;

    case WM_COMMAND:
        if (app) {
            switch (LOWORD(wParam)) {
            case kMenuNewBoard:
                app->newBoard(app->random());
                return 0;
            case kMenuEditParameters:
                app->openSettings();
                return 0;
            case kMenuResetDefaults: {
                const std::uint64_t seed = app->options.seed;
                app->options = defaultOptions();
                app->options.seed = seed;
                app->settingsOpen = false;
                app->rebuildBoard();
                app->status = L"Parameters reset to defaults.";
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            case kMenuControls:
                app->status =
                    L"Click an edge to connect it. R / F5 new board. P parameters. "
                    L"S snapshot. Esc quits.";
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            case kMenuExit:
                DestroyWindow(hwnd);
                return 0;
            default:
                break;
            }
        }
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

// Exercises the parameter editor's parsing/validation without creating any
// window, so the UI logic can be checked from a terminal:
//   cells_win32.exe --selftest   (exit code 0 = pass)
int runSelfTest() {
    int failures = 0;
    auto expectParse = [&](const wchar_t* text, bool expected) {
        double value = 0.0;
        const bool ok = App::parseDouble(text, value);
        if (ok != expected) {
            std::fprintf(stderr, "parseDouble(\"%ls\") = %d, expected %d\n", text, ok ? 1 : 0,
                         expected ? 1 : 0);
            ++failures;
        }
    };
    auto expectInt = [&](const wchar_t* text, bool expected) {
        int value = 0;
        const bool ok = App::parseInteger(text, value);
        if (ok != expected) {
            std::fprintf(stderr, "parseInteger(\"%ls\") = %d, expected %d\n", text, ok ? 1 : 0,
                         expected ? 1 : 0);
            ++failures;
        }
    };
    expectParse(L"1000", true);
    expectParse(L"48.5", true);
    expectParse(L"", false);
    expectParse(L"abc", false);
    expectParse(L"12x", false);
    expectParse(L"-5", true); // parsed fine, rejected by validation
    expectInt(L"30", true);
    expectInt(L"9", true);
    expectInt(L"", false);
    expectInt(L"3.5", false);
    expectInt(L"abc", false);

    cells::BoardOptions options = defaultOptions();
    if (!cells::validateBoardOptions(options).empty()) {
        std::fprintf(stderr, "defaults rejected: %s\n", cells::validateBoardOptions(options).c_str());
        ++failures;
    }
    auto expectRejected = [&](cells::BoardOptions candidate, const char* what) {
        if (cells::validateBoardOptions(candidate).empty()) {
            std::fprintf(stderr, "expected rejection: %s\n", what);
            ++failures;
        }
    };
    cells::BoardOptions bad = options;
    bad.width = 0.0;
    expectRejected(bad, "width 0");
    bad = options;
    bad.height = -1.0;
    expectRejected(bad, "height -1");
    bad = options;
    bad.minDistance = 0.0;
    expectRejected(bad, "radius 0");
    bad = options;
    bad.attempts = 0;
    expectRejected(bad, "attempts 0");
    bad = options;
    bad.maxScore = 0;
    expectRejected(bad, "max score 0");
    bad = options;
    bad.width = 5000.0;
    bad.height = 5000.0;
    bad.minDistance = 0.5;
    expectRejected(bad, "too dense");

    // Parameter panel geometry: every widget must sit inside the side panel and
    // the rows must not overlap. `layout()` needs no window handle.
    {
        App probe;
        probe.dpi = 96;
        probe.width = 1220;
        probe.height = 800;
        probe.options = defaultOptions();
        probe.layout();
        const RECT panel = probe.panelCard;
        auto inside = [](const RECT& inner, const RECT& outer) {
            return inner.left >= outer.left && inner.right <= outer.right &&
                   inner.top >= outer.top && inner.bottom <= outer.bottom;
        };
        for (int i = 0; i < kParameterCount; ++i) {
            const RECT& field = probe.settingsFields[static_cast<std::size_t>(i)];
            if (!inside(field, panel)) {
                std::fprintf(stderr, "settings field %d is outside the panel\n", i);
                ++failures;
            }
            if (field.bottom - field.top <= 0 || field.right - field.left <= 0) {
                std::fprintf(stderr, "settings field %d is empty\n", i);
                ++failures;
            }
            if (i > 0 &&
                field.top <= probe.settingsFields[static_cast<std::size_t>(i - 1)].bottom) {
                std::fprintf(stderr, "settings fields overlap at %d\n", i);
                ++failures;
            }
        }
        if (!inside(probe.settingsApply, panel) || !inside(probe.settingsCancel, panel)) {
            std::fprintf(stderr, "settings buttons are outside the panel\n");
            ++failures;
        }
        if (probe.settingsApply.right >= probe.settingsCancel.left ||
            probe.settingsApply.top - probe.settingsFields[kParameterCount - 1].bottom < 70 ||
            probe.settingsErrorLine().bottom >= probe.settingsApply.top) {
            std::fprintf(stderr, "settings buttons overlap the fields\n");
            ++failures;
        }

        // Full edit -> apply path, still without a window.
        probe.openSettings();
        if (probe.settingsText[0] != L"1000" || probe.settingsText[4] != L"9") {
            std::fprintf(stderr, "settings fields were not prefilled from the options\n");
            ++failures;
        }
        probe.settingsText[0] = L"820";
        probe.settingsText[1] = L"540";
        probe.settingsText[2] = L"36";
        probe.settingsText[3] = L"18";
        probe.settingsText[4] = L"7";
        probe.applySettings();
        if (probe.settingsOpen) {
            std::fprintf(stderr, "applying valid parameters kept the editor open\n");
            ++failures;
        }
        if (!probe.game || probe.game->board().options.maxScore != 7 ||
            std::abs(probe.game->board().options.width - 820.0) > 1e-9) {
            std::fprintf(stderr, "applied parameters did not reach the new board\n");
            ++failures;
        }
        // Out-of-range values are rejected by the editor's own guards.
        probe.openSettings();
        probe.settingsText[0] = L"50";
        probe.applySettings();
        if (!probe.settingsOpen || probe.settingsError.empty()) {
            std::fprintf(stderr, "too small a width was not rejected\n");
            ++failures;
        }
        probe.settingsText[0] = L"820";
        probe.settingsText[3] = L"0";
        probe.applySettings();
        if (!probe.settingsOpen || probe.settingsError.empty()) {
            std::fprintf(stderr, "candidates = 0 was not rejected\n");
            ++failures;
        }
        probe.closeSettings();

        // Invalid input keeps the editor open and reports a reason.
        probe.openSettings();
        probe.settingsText[2] = L"0";
        probe.applySettings();
        if (!probe.settingsOpen || probe.settingsError.empty()) {
            std::fprintf(stderr, "invalid radius was not rejected in the editor\n");
            ++failures;
        }
        probe.closeSettings();
        if (probe.settingsOpen) {
            std::fprintf(stderr, "closing the editor failed\n");
            ++failures;
        }
    }

    // Applying a new parameter set must produce a playable board.
    cells::BoardOptions applied = options;
    applied.width = 800.0;
    applied.height = 500.0;
    applied.minDistance = 40.0;
    applied.attempts = 20;
    applied.maxScore = 6;
    cells::Game game(cells::buildBoard(applied));
    if (game.board().options.maxScore != 6 || game.availableEdges().empty()) {
        std::fprintf(stderr, "applied parameters did not produce a board\n");
        ++failures;
    }
    std::fprintf(stderr, "self-test: %s (%d failures)\n", failures == 0 ? "ok" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}

bool writePreview(App& app, const std::wstring& path, int width, int height) {
    HDC screen = CreateCompatibleDC(nullptr);
    if (!screen) {
        return false;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height; // bottom-up, as stored in a BMP
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits) {
        DeleteDC(screen);
        return false;
    }
    HGDIOBJ oldBitmap = SelectObject(screen, bitmap);
    renderFrame(app, screen, width, height);
    GdiFlush();

    const std::size_t stride = static_cast<std::size_t>(width) * 4u;
    const std::size_t imageSize = stride * static_cast<std::size_t>(height);
    // Copy the pixels before releasing the DIB section.
    std::vector<unsigned char> pixels(imageSize);
    std::memcpy(pixels.data(), bits, imageSize);
    SelectObject(screen, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(screen);

    std::ofstream file(std::filesystem::path(path), std::ios::binary);
    if (!file) {
        return false;
    }
    const std::uint32_t fileSize = static_cast<std::uint32_t>(54 + imageSize);
    const std::uint32_t zero = 0;
    const std::uint32_t offset = 54;
    const std::uint32_t headerSize = 40;
    const std::uint16_t planes = 1;
    const std::uint16_t bpp = 32;
    const std::uint32_t compression = 0;
    const std::uint32_t dpi = 2835;
    file.write("BM", 2);
    file.write(reinterpret_cast<const char*>(&fileSize), 4);
    file.write(reinterpret_cast<const char*>(&zero), 4);
    file.write(reinterpret_cast<const char*>(&offset), 4);
    file.write(reinterpret_cast<const char*>(&headerSize), 4);
    file.write(reinterpret_cast<const char*>(&info.bmiHeader.biWidth), 4);
    file.write(reinterpret_cast<const char*>(&info.bmiHeader.biHeight), 4);
    file.write(reinterpret_cast<const char*>(&planes), 2);
    file.write(reinterpret_cast<const char*>(&bpp), 2);
    file.write(reinterpret_cast<const char*>(&compression), 4);
    file.write(reinterpret_cast<const char*>(&imageSize), 4);
    file.write(reinterpret_cast<const char*>(&dpi), 4);
    file.write(reinterpret_cast<const char*>(&dpi), 4);
    file.write(reinterpret_cast<const char*>(&zero), 4);
    file.write(reinterpret_cast<const char*>(&zero), 4);
    file.write(reinterpret_cast<const char*>(pixels.data()),
               static_cast<std::streamsize>(imageSize));
    file.flush();
    return static_cast<bool>(file);
}

std::uint64_t timeSeed() {
    return static_cast<std::uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
}

void parseCommandLine(cells::BoardOptions& options,
                      std::wstring& previewPath,
                      bool& previewSettings) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        return;
    }
    auto value = [&](int& index, const std::wstring& option) -> std::wstring {
        if (index + 1 >= argc) {
            MessageBoxW(nullptr, (L"Missing value for " + option).c_str(), L"Cells", MB_ICONERROR);
            std::exit(1);
        }
        return argv[++index];
    };
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--width" || arg == L"--w") {
            options.width = std::stod(value(i, arg));
        } else if (arg == L"--height" || arg == L"--h") {
            options.height = std::stod(value(i, arg));
        } else if (arg == L"--radius" || arg == L"--r") {
            options.minDistance = std::stod(value(i, arg));
        } else if (arg == L"--attempts" || arg == L"--k") {
            options.attempts = std::stoi(value(i, arg));
        } else if (arg == L"--max-score" || arg == L"--n") {
            options.maxScore = std::stoi(value(i, arg));
        } else if (arg == L"--seed" || arg == L"--s") {
            options.seed = std::stoull(value(i, arg));
        } else if (arg == L"--selftest") {
            std::exit(runSelfTest());
        } else if (arg == L"--preview") {
            previewPath = value(i, arg);
            if (i + 1 < argc && std::wstring(argv[i + 1]) == L"--settings") {
                ++i;
                previewSettings = true;
            }
        } else if (arg == L"--settings") {
            previewSettings = true;
        } else if (arg == L"--help" || arg == L"-h") {
            MessageBoxW(nullptr,
                        L"Cells options:\n"
                        L"  --width <w>  --height <h>  --radius <r>\n"
                        L"  --attempts <k>  --max-score <n>  --seed <integer>\n"
                        L"  --selftest  (headless check of the parameter editor)\n\n"
                        L"Menu: Game / Parameters (edit w, h, r, k, n) / Help\n"
                        L"Keys: R or F5 new board, P parameters, S snapshot, Esc quit\n\n"
                        L"Mouse: click an open edge\n"
                        L"R / F5: new board   S: save SVG snapshot   Esc: quit",
                        L"Cells", MB_ICONINFORMATION);
            std::exit(0);
        } else {
            MessageBoxW(nullptr, (L"Unknown option: " + arg).c_str(), L"Cells", MB_ICONERROR);
            std::exit(1);
        }
    }
    LocalFree(argv);
}

} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCommand) {
    SetProcessDPIAware();
    try {
        App app;
        app.instance = instance;
        app.options = defaultOptions();
        app.options.seed = timeSeed();
        std::wstring previewPath;
        bool previewSettings = false;
        parseCommandLine(app.options, previewPath, previewSettings);
        app.random.seed(timeSeed() ^ 0x9e3779b97f4a7c15ULL);
        app.game = std::make_unique<cells::Game>(cells::buildBoard(app.options));

        if (!previewPath.empty()) {
            // Headless layout preview: draw the frame into a bitmap and exit
            // without ever creating a window.
            app.dpi = 96;
            app.width = 1220;
            app.height = 760;
            app.layout();
            if (previewSettings) {
                app.openSettings();
            } else {
                setDefaultStatus(app);
            }
            if (!writePreview(app, previewPath, app.width, app.height)) {
                std::fprintf(stderr, "failed to write preview\n");
                return 1;
            }
            std::fprintf(stderr, "wrote preview\n");
            return 0;
        }

        gApp = &app;

        // Menu bar: all board parameters can be edited at runtime.
        HMENU menuBar = CreateMenu();
        HMENU gameMenu = CreatePopupMenu();
        HMENU parameterMenu = CreatePopupMenu();
        HMENU helpMenu = CreatePopupMenu();
        if (!menuBar || !gameMenu || !parameterMenu || !helpMenu) {
            throw std::runtime_error("failed to create the menu bar");
        }
        AppendMenuW(gameMenu, MF_STRING, kMenuNewBoard, L"&New board\tR");
        AppendMenuW(gameMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(gameMenu, MF_STRING, kMenuExit, L"E&xit");
        AppendMenuW(parameterMenu, MF_STRING, kMenuEditParameters, L"&Edit parameters...\tP");
        AppendMenuW(parameterMenu, MF_STRING, kMenuResetDefaults, L"Reset to &defaults");
        AppendMenuW(helpMenu, MF_STRING, kMenuControls, L"&Controls");
        AppendMenuW(menuBar, MF_POPUP, reinterpret_cast<UINT_PTR>(gameMenu), L"&Game");
        AppendMenuW(menuBar, MF_POPUP, reinterpret_cast<UINT_PTR>(parameterMenu), L"&Parameters");
        AppendMenuW(menuBar, MF_POPUP, reinterpret_cast<UINT_PTR>(helpMenu), L"&Help");

        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = windowProc;
        windowClass.hInstance = instance;
        windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        windowClass.hbrBackground = nullptr;
        windowClass.lpszClassName = kWindowClass;
        if (!RegisterClassExW(&windowClass)) {
            throw std::runtime_error("RegisterClassExW failed");
        }

        const int dpi = GetDpiForSystem();
        int windowWidth = MulDiv(1220, dpi, 96);
        int windowHeight = MulDiv(800, dpi, 96);
        RECT workArea{};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0)) {
            const int maxWidth = static_cast<int>(workArea.right - workArea.left) - MulDiv(48, dpi, 96);
            const int maxHeight = static_cast<int>(workArea.bottom - workArea.top) - MulDiv(48, dpi, 96);
            windowWidth = std::min(windowWidth, std::max(MulDiv(980, dpi, 96), maxWidth));
            windowHeight = std::min(windowHeight, std::max(MulDiv(700, dpi, 96), maxHeight));
        }
        RECT desired{0, 0, windowWidth, windowHeight};
        AdjustWindowRectEx(&desired, WS_OVERLAPPEDWINDOW, TRUE, 0);
        const int screenWidth = GetSystemMetrics(SM_CXSCREEN);
        const int screenHeight = GetSystemMetrics(SM_CYSCREEN);
        const int x = std::max(0, static_cast<int>((screenWidth - (desired.right - desired.left)) / 2));
        const int y = std::max(0, static_cast<int>((screenHeight - (desired.bottom - desired.top)) / 2));

        HWND hwnd = CreateWindowExW(0, kWindowClass, kWindowTitle, WS_OVERLAPPEDWINDOW,
                                    x, y, desired.right - desired.left, desired.bottom - desired.top,
                                    nullptr, nullptr, instance, nullptr);
        if (!hwnd) {
            throw std::runtime_error("CreateWindowExW failed");
        }
        SetMenu(hwnd, menuBar);
        DrawMenuBar(hwnd);

        ShowWindow(hwnd, showCommand);
        UpdateWindow(hwnd);

        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        gApp = nullptr;
        return static_cast<int>(message.wParam);
    } catch (const std::exception& error) {
        MessageBoxA(nullptr, error.what(), "Cells failed to start", MB_ICONERROR);
        return 1;
    }
}
