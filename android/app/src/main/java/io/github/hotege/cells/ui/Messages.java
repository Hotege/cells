package io.github.hotege.cells.ui;

import android.content.res.Resources;

import io.github.hotege.cells.R;
import io.github.hotege.cells.engine.BoardParams;
import io.github.hotege.cells.engine.GameController;
import io.github.hotege.cells.engine.GameState;
import io.github.hotege.cells.engine.MoveInfo;
import io.github.hotege.cells.engine.OpponentSettings;

/** Words for what happens in a game. */
final class Messages {
    private Messages() {}

    /** The few lines under the board. */
    static String status(Resources text, GameController game, boolean edgePending) {
        GameState state = game.state();
        MoveInfo move = game.lastMove();
        StringBuilder out = new StringBuilder();
        if (move != null) {
            out.append(move.byComputer ? computerMove(text, move) : userMove(text, move));
        }
        String next;
        if (state.over) {
            next = result(text, state, game.opponent());
        } else if (edgePending) {
            next = text.getString(R.string.status_confirm);
        } else if (state.computersTurn) {
            next = text.getString(R.string.status_computer_turn);
        } else if (move == null) {
            next = text.getString(R.string.status_start);
        } else if (game.opponent().seat1 || game.opponent().seat2) {
            next = text.getString(R.string.status_your_move);
        } else {
            next = text.getString(R.string.status_player_to_move, state.currentPlayer);
        }
        if (out.length() > 0) {
            out.append('\n');
        }
        return out.append(next).toString();
    }

    static String boardProblem(Resources text, BoardParams.Problem problem) {
        switch (problem) {
            case SIZE:
                return text.getString(R.string.error_size, (int) BoardParams.MIN_SIZE,
                        (int) BoardParams.MAX_SIZE);
            case RADIUS:
                return text.getString(R.string.error_radius, (int) BoardParams.MIN_RADIUS,
                        (int) BoardParams.MAX_RADIUS);
            case ATTEMPTS:
                return text.getString(R.string.error_attempts, BoardParams.MAX_ATTEMPTS);
            case SCORE:
                return text.getString(R.string.error_score, BoardParams.MAX_SCORE);
            default:
                return text.getString(R.string.error_dense);
        }
    }

    private static String userMove(Resources text, MoveInfo move) {
        if (move.closedCells > 0) {
            return text.getQuantityString(R.plurals.user_closed, move.closedCells, move.player,
                    move.closedCells, move.points);
        }
        return text.getString(R.string.user_connected, move.player);
    }

    private static String computerMove(Resources text, MoveInfo move) {
        StringBuilder out = new StringBuilder();
        if (move.closedCells > 0) {
            out.append(text.getQuantityString(R.plurals.computer_closed, move.closedCells,
                    move.player, move.closedCells, move.points));
        } else {
            out.append(text.getString(R.string.computer_connected, move.player));
        }
        if (move.turnEdges > 1) {
            out.append('\n').append(
                    text.getString(R.string.computer_turn, move.turnEdges, move.turnPoints));
        }
        if (move.level == OpponentSettings.SEARCH && move.candidates > 1) {
            out.append('\n');
            if (move.rollouts == 0) {
                out.append(text.getString(R.string.computer_no_time));
            } else {
                out.append(text.getString(R.string.computer_search, move.seconds, move.rollouts,
                        Math.round(move.margin)));
            }
        }
        return out.toString();
    }

    private static String result(Resources text, GameState state, OpponentSettings opponent) {
        if (state.winner == 0) {
            return text.getString(R.string.result_draw, state.score(1), state.score(2));
        }
        if (opponent.seat1 != opponent.seat2) {
            int id = opponent.plays(state.winner) ? R.string.result_lost : R.string.result_won;
            return text.getString(id, state.score(1), state.score(2));
        }
        return text.getString(R.string.result_winner, state.winner, state.score(1),
                state.score(2));
    }
}
