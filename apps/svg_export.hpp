#pragma once

// Headless SVG renderer shared by the command-line tools. It deliberately
// lives outside cells_core: the game library knows nothing about presentation.

#include "cells/core.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace cells::svg {

inline std::string escape(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (char c : text) {
        switch (c) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '"': result += "&quot;"; break;
        case '\'': result += "&apos;"; break;
        default: result += c; break;
        }
    }
    return result;
}

inline std::string number(double value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << value;
    return out.str();
}

inline std::string points(const std::vector<Vec2>& polygon,
                          double scale,
                          double offsetX,
                          double offsetY) {
    std::ostringstream out;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        if (i) {
            out << ' ';
        }
        out << number(offsetX + polygon[i].x * scale) << ','
            << number(offsetY + polygon[i].y * scale);
    }
    return out.str();
}

inline std::string render(const Game& game, const std::string& title = "Cells") {
    const Board& board = game.board();
    constexpr double canvasWidth = 1280.0;
    constexpr double canvasHeight = 820.0;
    constexpr double panelX = 936.0;
    constexpr double panelWidth = 304.0;
    constexpr double boardX = 40.0;
    constexpr double boardY = 116.0;
    constexpr double boardWidth = 856.0;
    constexpr double boardHeight = 664.0;

    const double scale = std::min(boardWidth / board.bounds.width,
                                  boardHeight / board.bounds.height);
    const double drawnWidth = board.bounds.width * scale;
    const double drawnHeight = board.bounds.height * scale;
    const double offsetX = boardX + (boardWidth - drawnWidth) * 0.5;
    const double offsetY = boardY + (boardHeight - drawnHeight) * 0.5;

    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << static_cast<int>(canvasWidth)
        << "\" height=\"" << static_cast<int>(canvasHeight) << "\" viewBox=\"0 0 "
        << static_cast<int>(canvasWidth) << ' ' << static_cast<int>(canvasHeight) << "\">\n";
    out << "<defs>"
           "<filter id=\"shadow\" x=\"-20%\" y=\"-20%\" width=\"140%\" height=\"140%\">"
           "<feDropShadow dx=\"0\" dy=\"3\" stdDeviation=\"5\" flood-color=\"#233142\" flood-opacity=\"0.12\"/>"
           "</filter>"
           "<linearGradient id=\"bg\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\">"
           "<stop offset=\"0\" stop-color=\"#f7f9fc\"/><stop offset=\"1\" stop-color=\"#edf2f8\"/>"
           "</linearGradient>"
           "</defs>\n";
    out << "<rect width=\"1280\" height=\"820\" fill=\"url(#bg)\"/>\n";
    out << "<text x=\"40\" y=\"58\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"34\" "
           "font-weight=\"700\" letter-spacing=\"4\" fill=\"#1f2b3a\">CELLS</text>\n";
    out << "<text x=\"42\" y=\"86\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"13\" "
           "fill=\"#6b7a8c\">Poisson-disk sampling · CDT Delaunay · clipped Voronoi</text>\n";
    out << "<text x=\"1240\" y=\"58\" text-anchor=\"end\" font-family=\"Segoe UI,Arial,sans-serif\" "
           "font-size=\"14\" fill=\"#6b7a8c\">" << escape(title) << "</text>\n";

    out << "<rect x=\"" << number(boardX) << "\" y=\"" << number(boardY) << "\" width=\"" 
        << number(boardWidth) << "\" height=\"" << number(boardHeight)
        << "\" rx=\"18\" fill=\"#ffffff\" filter=\"url(#shadow)\"/>\n";

    // Cell fills and score labels.
    for (const Cell& cell : board.cells) {
        const int owner = game.cellOwner(cell.id);
        std::string fill = "#f8fafc";
        if (owner == 1) {
            fill = "#fbe1dc";
        } else if (owner == 2) {
            fill = "#dce8ff";
        } else if (cell.dead()) {
            fill = "#e2e6eb";
        }
        out << "<polygon points=\"" << points(cell.polygon, scale, offsetX, offsetY)
            << "\" fill=\"" << fill << "\" stroke=\"#d5dee8\" stroke-width=\"0.8\"/>\n";
        if (cell.dead()) {
            continue; // a dead cell shows no score
        }

        const Vec2 center = polygonCentroid(cell.polygon);
        const double margin = 20.0;
        const double cx = std::clamp(offsetX + center.x * scale, offsetX + margin,
                                     offsetX + drawnWidth - margin);
        const double cy = std::clamp(offsetY + center.y * scale, offsetY + margin,
                                     offsetY + drawnHeight - margin);
        out << "<text x=\"" << number(cx) << "\" y=\"" << number(cy + 5.0)
            << "\" text-anchor=\"middle\" font-family=\"Segoe UI,Arial,sans-serif\" "
               "font-size=\"15\" font-weight=\"600\" fill=\"#344255\">"
            << cell.score << "</text>\n";
    }

    // Collapsed degenerate edges are already finished boundary: draw them like
    // a connected edge so the snapshot matches the Win32 window.
    for (const Segment& segment : board.collapsedSegments) {
        const double ax = offsetX + segment.a.x * scale;
        const double ay = offsetY + segment.a.y * scale;
        const double bx = offsetX + segment.b.x * scale;
        const double by = offsetY + segment.b.y * scale;
        out << "<line x1=\"" << number(ax) << "\" y1=\"" << number(ay) << "\" x2=\""
            << number(bx) << "\" y2=\"" << number(by)
            << "\" stroke=\"#40566e\" stroke-width=\"4\" stroke-linecap=\"round\"/>\n";
        if (std::hypot(bx - ax, by - ay) < 10.0) {
            out << "<rect x=\"" << number((ax + bx) * 0.5 - 3.2) << "\" y=\""
                << number((ay + by) * 0.5 - 3.2)
                << "\" width=\"6.4\" height=\"6.4\" rx=\"1.5\" fill=\"#40566e\" "
                   "stroke=\"#ffffff\" stroke-width=\"1\"/>\n";
        }
    }

    // Unconnected playable edges. Very short ones get a dot so they stay
    // visible and clickable instead of looking like the cell is already closed.
    for (const Edge& edge : board.edges) {
        if (game.edgeConnected(edge.id)) {
            continue;
        }
        const double ax = offsetX + edge.a.x * scale;
        const double ay = offsetY + edge.a.y * scale;
        const double bx = offsetX + edge.b.x * scale;
        const double by = offsetY + edge.b.y * scale;
        out << "<line x1=\"" << number(ax) << "\" y1=\"" << number(ay) << "\" x2=\""
            << number(bx) << "\" y2=\"" << number(by)
            << "\" stroke=\"#96a3b2\" stroke-width=\"1.7\" stroke-linecap=\"round\"/>\n";
        if (std::hypot(bx - ax, by - ay) < 10.0) {
            out << "<rect x=\"" << number((ax + bx) * 0.5 - 2.6) << "\" y=\""
                << number((ay + by) * 0.5 - 2.6)
                << "\" width=\"5.2\" height=\"5.2\" rx=\"1\" fill=\"#8b9aab\" "
                   "stroke=\"#ffffff\" stroke-width=\"1\"/>\n";
        }
    }

    // Connected playable edges.
    for (const Edge& edge : board.edges) {
        if (!game.edgeConnected(edge.id)) {
            continue;
        }
        // Connections are not attributed to a player: one uniform colour.
        const std::string stroke = "#40566e";
        const double ax = offsetX + edge.a.x * scale;
        const double ay = offsetY + edge.a.y * scale;
        const double bx = offsetX + edge.b.x * scale;
        const double by = offsetY + edge.b.y * scale;
        out << "<line x1=\"" << number(ax) << "\" y1=\"" << number(ay) << "\" x2=\""
            << number(bx) << "\" y2=\"" << number(by) << "\" stroke=\"" << stroke
            << "\" stroke-width=\"4\" stroke-linecap=\"round\"/>\n";
        if (std::hypot(bx - ax, by - ay) < 10.0) {
            out << "<rect x=\"" << number((ax + bx) * 0.5 - 3.2) << "\" y=\""
                << number((ay + by) * 0.5 - 3.2)
                << "\" width=\"6.4\" height=\"6.4\" rx=\"1.5\" fill=\"" << stroke
                << "\" stroke=\"#ffffff\" stroke-width=\"1\"/>\n";
        }
    }

    // Rectangle walls and site dots.
    out << "<rect x=\"" << number(offsetX) << "\" y=\"" << number(offsetY) << "\" width=\""
        << number(drawnWidth) << "\" height=\"" << number(drawnHeight)
        << "\" fill=\"none\" stroke=\"#27384a\" stroke-width=\"3\" rx=\"2\"/>\n";
    for (const Vec2& site : board.sites) {
        out << "<circle cx=\"" << number(offsetX + site.x * scale) << "\" cy=\""
            << number(offsetY + site.y * scale)
            << "\" r=\"1.7\" fill=\"#425466\" opacity=\"0.7\"/>\n";
    }

    // Side panel.
    out << "<rect x=\"" << number(panelX) << "\" y=\"116\" width=\"" << number(panelWidth)
        << "\" height=\"664\" rx=\"18\" fill=\"#ffffff\" filter=\"url(#shadow)\"/>\n";
    out << "<text x=\"" << number(panelX + 24) << "\" y=\"160\" font-family=\"Segoe UI,Arial,sans-serif\" "
           "font-size=\"13\" font-weight=\"700\" letter-spacing=\"2\" fill=\"#7a8898\">MATCH</text>\n";
    out << "<text x=\"" << number(panelX + 280) << "\" y=\"160\" text-anchor=\"end\" "
           "font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"13\" fill=\"#334155\">"
           "Total points " << board.totalScore() << "</text>\n";

    auto playerCard = [&](int player, double y, const std::string& name, const std::string& color) {
        out << "<rect x=\"" << number(panelX + 24) << "\" y=\"" << number(y)
            << "\" width=\"256\" height=\"76\" rx=\"12\" fill=\"#f8fafc\" stroke=\"#e1e8ef\"/>\n";
        out << "<rect x=\"" << number(panelX + 24) << "\" y=\"" << number(y)
            << "\" width=\"6\" height=\"76\" rx=\"3\" fill=\"" << color << "\"/>\n";
        out << "<text x=\"" << number(panelX + 44) << "\" y=\"" << number(y + 29)
            << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"14\" fill=\"#5d6b7b\">"
            << escape(name) << "</text>\n";
        out << "<text x=\"" << number(panelX + 262) << "\" y=\"" << number(y + 52)
            << "\" text-anchor=\"end\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"34\" "
               "font-weight=\"700\" fill=\"#233142\">" << game.score(player) << "</text>\n";
        if (!game.isOver() && game.currentPlayer() == player) {
            out << "<text x=\"" << number(panelX + 44) << "\" y=\"" << number(y + 54)
                << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"12\" fill=\"" << color
                << "\">playing now</text>\n";
        }
    };
    playerCard(1, 178, "Player 1", "#e25845");
    playerCard(2, 266, "Player 2", "#2f6fdd");

    out << "<text x=\"" << number(panelX + 24) << "\" y=\"386"
        << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"13\" font-weight=\"700\" "
           "letter-spacing=\"2\" fill=\"#7a8898\">BOARD</text>\n";
    auto infoRow = [&](double y, const std::string& key, const std::string& value) {
        out << "<text x=\"" << number(panelX + 24) << "\" y=\"" << number(y)
            << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"13\" fill=\"#6b7a8c\">"
            << escape(key) << "</text>\n";
        out << "<text x=\"" << number(panelX + 280) << "\" y=\"" << number(y)
            << "\" text-anchor=\"end\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"13\" "
               "font-weight=\"600\" fill=\"#334155\">" << escape(value) << "</text>\n";
    };
    infoRow(414, "Poisson sites", std::to_string(board.stats.points));
    infoRow(438, "Voronoi cells", std::to_string(board.stats.cells));
    infoRow(462, "Playable edges", std::to_string(board.stats.edges));
    infoRow(486, "Removed triangles", std::to_string(board.stats.removedTriangles));
    infoRow(510, "Closed cells", std::to_string(game.closedCellCount()) + " / " +
                                     std::to_string(board.stats.cells));

    const double progress = board.stats.edges == 0
                                ? 1.0
                                : 1.0 - static_cast<double>(game.remainingEdges()) /
                                            static_cast<double>(board.stats.edges);
    out << "<text x=\"" << number(panelX + 24) << "\" y=\"548"
        << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"12\" fill=\"#7a8898\">PROGRESS</text>\n";
    out << "<rect x=\"" << number(panelX + 24) << "\" y=\"560\" width=\"256\" height=\"8\" rx=\"4\" fill=\"#e8eef4\"/>\n";
    out << "<rect x=\"" << number(panelX + 24) << "\" y=\"560\" width=\"" << number(256.0 * progress)
        << "\" height=\"8\" rx=\"4\" fill=\"#5f7f9e\"/>\n";

    out << "<line x1=\"" << number(panelX + 24) << "\" y1=\"602\" x2=\"" << number(panelX + 280)
        << "\" y2=\"602\" stroke=\"#e4ebf1\"/>\n";
    out << "<text x=\"" << number(panelX + 24) << "\" y=\"628"
        << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"12\" fill=\"#7a8898\">"
           "Connect one line on your turn.</text>\n";
    out << "<text x=\"" << number(panelX + 24) << "\" y=\"646"
        << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"12\" fill=\"#7a8898\">"
           "Complete a cell: score + extra move.</text>\n";

    if (game.isOver()) {
        std::string status = "Draw";
        if (game.winner() == 1) {
            status = "Player 1 wins";
        } else if (game.winner() == 2) {
            status = "Player 2 wins";
        }
        out << "<rect x=\"" << number(panelX + 24) << "\" y=\"660\" width=\"256\" height=\"44\" "
               "rx=\"10\" fill=\"#eef4fa\"/>\n";
        out << "<text x=\"" << number(panelX + 152) << "\" y=\"687\" text-anchor=\"middle\" "
               "font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"15\" font-weight=\"700\" "
               "fill=\"#2d4f73\">" << escape(status) << "</text>\n";
    } else {
        const std::string turn = "Player " + std::to_string(game.currentPlayer()) + " to move";
        out << "<rect x=\"" << number(panelX + 24) << "\" y=\"660\" width=\"256\" height=\"44\" "
               "rx=\"10\" fill=\"#eef4fa\"/>\n";
        out << "<text x=\"" << number(panelX + 152) << "\" y=\"687\" text-anchor=\"middle\" "
               "font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"15\" font-weight=\"700\" "
               "fill=\"#2d4f73\">" << escape(turn) << "</text>\n";
    }

    out << "<text x=\"" << number(panelX + 24) << "\" y=\"740"
        << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"11\" fill=\"#93a1af\">"
           "w " << number(board.options.width) << " × h " << number(board.options.height)
        << "  ·  r " << number(board.options.minDistance) << "  ·  k " << board.options.attempts
        << "  ·  n " << board.options.maxScore << "</text>\n";
    out << "<text x=\"" << number(panelX + 24) << "\" y=\"760"
        << "\" font-family=\"Segoe UI,Arial,sans-serif\" font-size=\"11\" fill=\"#93a1af\">"
           "Delaunay by artem-ogre/CDT</text>\n";
    out << "</svg>\n";
    return out.str();
}

} // namespace cells::svg
