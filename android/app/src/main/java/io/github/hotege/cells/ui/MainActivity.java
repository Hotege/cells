package io.github.hotege.cells.ui;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.PopupMenu;
import android.widget.ProgressBar;
import android.widget.RadioGroup;
import android.widget.RadioButton;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;
import java.io.OutputStream;
import java.util.Random;

import io.github.hotege.cells.R;
import io.github.hotege.cells.engine.BoardData;
import io.github.hotege.cells.engine.BoardParams;
import io.github.hotege.cells.engine.GameController;
import io.github.hotege.cells.engine.GameState;
import io.github.hotege.cells.engine.OpponentSettings;
import io.github.hotege.cells.engine.SavedGame;

/**
 * The only screen. Rotation is handled in place (see the manifest); the game is
 * saved whenever the app leaves the screen and restored when it starts again.
 */
public final class MainActivity extends Activity
        implements GameController.Listener, BoardView.Listener {
    private static final String PREFERENCES = "cells";
    private static final String KEY_GAME = "game";
    private static final String KEY_CONFIRM = "confirmTaps";
    private static final int REQUEST_EXPORT = 1;
    private static final int MIN_MOVE_MILLIS = 350;
    private static final int[] THINK_BUTTONS = {
            R.id.think_0, R.id.think_1, R.id.think_2, R.id.think_3};

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Random seeds = new Random();
    private GameController controller;
    private boolean confirmTaps;
    private AlertDialog dialog;

    private BoardView boardView;
    private TextView status;
    private TextView info;
    private ProgressBar progress;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        SharedPreferences preferences = getSharedPreferences(PREFERENCES, MODE_PRIVATE);
        confirmTaps = preferences.getBoolean(KEY_CONFIRM, false);
        SavedGame saved = SavedGame.decode(preferences.getString(KEY_GAME, null));

        // One processor is left to the user interface.
        int threads = Math.max(1, Runtime.getRuntime().availableProcessors() - 1);
        controller = new GameController(handler::post, threads, MIN_MOVE_MILLIS,
                saved != null ? saved.opponent : OpponentSettings.defaults());
        if (!controller.restore(saved)
                && !(saved != null && startGame(saved.params, saved.seed))) {
            controller.newGame(
                    BoardParams.preset(BoardParams.Preset.MEDIUM, isLandscape()),
                    seeds.nextLong());
        }
        bindViews();
        controller.setListener(this);
        render();
    }

    @Override
    protected void onStart() {
        super.onStart();
        controller.setForeground(true);
    }

    @Override
    protected void onStop() {
        controller.setForeground(false);
        save();
        super.onStop();
    }

    @Override
    protected void onDestroy() {
        if (dialog != null) {
            dialog.setOnDismissListener(null);
            dialog.dismiss();
            dialog = null;
        }
        controller.setListener(null);
        controller.close();
        super.onDestroy();
    }

    @Override
    public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        bindViews(); // picks the layout of the new orientation
        render();
    }

    @Override
    public void onGameChanged() {
        render();
    }

    @Override
    public void onComputerFailed(String message) {
        toast(getString(R.string.computer_failed, message));
    }

    @Override
    public void onEdgeChosen(int edgeId) {
        controller.play(edgeId);
    }

    @Override
    public void onPendingEdgeChanged() {
        render();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_EXPORT || resultCode != RESULT_OK || data == null
                || data.getData() == null) {
            return;
        }
        Uri target = data.getData();
        try (OutputStream out = getContentResolver().openOutputStream(target)) {
            if (out == null) {
                throw new IOException("no output stream");
            }
            out.write(controller.svg());
            toast(getString(R.string.export_done));
        } catch (IOException | RuntimeException e) {
            toast(getString(R.string.export_failed));
        }
    }

    private void bindViews() {
        setContentView(R.layout.activity_main);
        boardView = findViewById(R.id.board);
        status = findViewById(R.id.status);
        info = findViewById(R.id.info);
        progress = findViewById(R.id.progress);
        boardView.setListener(this);
        boardView.setAlwaysConfirm(confirmTaps);
        findViewById(R.id.new_game).setOnClickListener(v -> askForNewGame());
        findViewById(R.id.board_settings).setOnClickListener(v -> editBoard());
        findViewById(R.id.computer_settings).setOnClickListener(v -> editComputer());
        findViewById(R.id.more).setOnClickListener(this::showMore);
        for (int player = 1; player <= 2; player++) {
            final int seat = player;
            playerCard(player).findViewById(R.id.player_tag).setOnClickListener(
                    v -> controller.setOpponent(controller.opponent().withSeatToggled(seat)));
        }
    }

    private View playerCard(int player) {
        return findViewById(player == 1 ? R.id.player1 : R.id.player2);
    }

    private void render() {
        BoardData board = controller.board();
        GameState state = controller.state();
        boardView.show(board, state);
        boardView.setKeepScreenOn(state.thinking);
        progress.setMax(board.edgeCount());
        progress.setProgress(controller.movesMade());
        info.setText(getString(R.string.info_line, board.totalScore(), state.remainingEdges,
                state.closedCells, board.cellCount()));
        status.setText(Messages.status(getResources(), controller, boardView.pendingEdge() >= 0));
        renderPlayer(1, state);
        renderPlayer(2, state);
    }

    private void renderPlayer(int player, GameState state) {
        View card = playerCard(player);
        int accent = getColor(player == 1 ? R.color.player1 : R.color.player2);
        boolean computer = controller.opponent().plays(player);
        boolean active = !state.over && state.currentPlayer == player;

        card.findViewById(R.id.player_bar).setBackgroundColor(accent);
        card.setBackgroundResource(active
                ? (player == 1 ? R.drawable.card_active1 : R.drawable.card_active2)
                : R.drawable.card);
        ((TextView) card.findViewById(R.id.player_name))
                .setText(getString(R.string.player_name, player));
        ((TextView) card.findViewById(R.id.player_score))
                .setText(String.valueOf(state.score(player)));

        TextView tag = card.findViewById(R.id.player_tag);
        tag.setText(computer ? R.string.seat_computer : R.string.seat_human);
        tag.setBackgroundResource(!computer ? R.drawable.tag
                : player == 1 ? R.drawable.tag_player1 : R.drawable.tag_player2);
        tag.setTextColor(getColor(computer ? R.color.on_accent : R.color.muted));
        tag.setContentDescription(getString(
                computer ? R.string.seat_computer_hint : R.string.seat_human_hint, player));

        TextView activity = card.findViewById(R.id.player_activity);
        activity.setTextColor(accent);
        if (active) {
            activity.setText(!computer ? R.string.activity_playing
                    : state.thinking ? R.string.activity_thinking : R.string.activity_waiting);
        } else if (state.over && state.winner == player) {
            activity.setText(R.string.activity_winner);
        } else {
            activity.setText("");
        }
    }

    private boolean isLandscape() {
        return getResources().getConfiguration().orientation == Configuration.ORIENTATION_LANDSCAPE;
    }

    private boolean startGame(BoardParams params, long seed) {
        try {
            controller.newGame(params, seed);
            return true;
        } catch (IllegalArgumentException | IllegalStateException | OutOfMemoryError e) {
            return false;
        }
    }

    private void newRandomGame() {
        if (!startGame(controller.params().forScreen(isLandscape()), seeds.nextLong())) {
            toast(getString(R.string.error_board));
        }
    }

    private void askForNewGame() {
        if (controller.state().over || controller.movesMade() == 0) {
            newRandomGame();
            return;
        }
        showPausing(new AlertDialog.Builder(this)
                .setMessage(R.string.confirm_new_game)
                .setPositiveButton(R.string.new_game, (d, which) -> newRandomGame())
                .setNegativeButton(android.R.string.cancel, null)
                .create());
    }

    private void editBoard() {
        View form = getLayoutInflater().inflate(R.layout.dialog_board, null);
        EditText[] fields = {
                form.findViewById(R.id.field_width), form.findViewById(R.id.field_height),
                form.findViewById(R.id.field_radius), form.findViewById(R.id.field_attempts),
                form.findViewById(R.id.field_score)};
        TextView error = form.findViewById(R.id.board_error);
        fill(fields, controller.params());
        int[] presetButtons = {R.id.preset_small, R.id.preset_medium, R.id.preset_large};
        for (int i = 0; i < presetButtons.length; i++) {
            BoardParams.Preset preset = BoardParams.Preset.values()[i];
            form.findViewById(presetButtons[i]).setOnClickListener(v -> {
                fill(fields, BoardParams.preset(preset, isLandscape()));
                error.setVisibility(View.GONE);
            });
        }

        AlertDialog editor = new AlertDialog.Builder(this)
                .setTitle(R.string.board_title)
                .setView(form)
                .setPositiveButton(R.string.apply, null)
                .setNegativeButton(android.R.string.cancel, null)
                .create();
        showPausing(editor);
        // Set after show(), so that bad input leaves the dialog open.
        Button apply = editor.getButton(AlertDialog.BUTTON_POSITIVE);
        apply.setOnClickListener(v -> {
            BoardParams params = BoardParams.parse(text(fields[0]), text(fields[1]),
                    text(fields[2]), text(fields[3]), text(fields[4]));
            String problem = null;
            if (params == null) {
                problem = getString(R.string.error_number);
            } else if (params.problem() != null) {
                problem = Messages.boardProblem(getResources(), params.problem());
            } else if (!startGame(params, controller.seed())) { // same seed, to compare
                problem = getString(R.string.error_board);
            }
            if (problem == null) {
                editor.dismiss();
            } else {
                error.setText(problem);
                error.setVisibility(View.VISIBLE);
            }
        });
    }

    private static void fill(EditText[] fields, BoardParams params) {
        fields[0].setText(BoardParams.format(params.width));
        fields[1].setText(BoardParams.format(params.height));
        fields[2].setText(BoardParams.format(params.radius));
        fields[3].setText(String.valueOf(params.attempts));
        fields[4].setText(String.valueOf(params.maxScore));
    }

    private static String text(EditText field) {
        return field.getText().toString();
    }

    private void editComputer() {
        View form = getLayoutInflater().inflate(R.layout.dialog_computer, null);
        OpponentSettings current = controller.opponent();
        RadioGroup mode = form.findViewById(R.id.mode);
        RadioGroup level = form.findViewById(R.id.level);
        RadioGroup think = form.findViewById(R.id.think);
        int[] modeButtons = {R.id.mode_human_first, R.id.mode_computer_first,
                R.id.mode_two_players, R.id.mode_watch};
        int[] levelButtons = {R.id.level_random, R.id.level_greedy, R.id.level_search};
        mode.check(modeButtons[current.mode()]);
        level.check(levelButtons[current.level]);
        double[] choices = OpponentSettings.thinkChoices();
        int closest = 0;
        for (int i = 0; i < choices.length; i++) {
            RadioButton button = form.findViewById(THINK_BUTTONS[i]);
            button.setText(getString(R.string.seconds, BoardParams.format(choices[i])));
            if (Math.abs(choices[i] - current.thinkSeconds)
                    < Math.abs(choices[closest] - current.thinkSeconds)) {
                closest = i;
            }
        }
        think.check(THINK_BUTTONS[closest]);
        // The level and the thinking time only matter when the computer plays.
        View[] computerOnly = {form.findViewById(R.id.level_title), level,
                form.findViewById(R.id.think_title), think};
        Runnable showComputerSettings = () -> {
            boolean computerPlays =
                    mode.getCheckedRadioButtonId() != R.id.mode_two_players;
            for (View view : computerOnly) {
                setEnabledDeep(view, computerPlays);
            }
        };
        mode.setOnCheckedChangeListener((group, id) -> showComputerSettings.run());
        showComputerSettings.run();

        showPausing(new AlertDialog.Builder(this)
                .setTitle(R.string.computer_title)
                .setView(form)
                .setPositiveButton(R.string.apply, (d, which) -> {
                    int chosenLevel = current.level;
                    for (int i = 0; i < levelButtons.length; i++) {
                        if (level.getCheckedRadioButtonId() == levelButtons[i]) {
                            chosenLevel = i;
                        }
                    }
                    double seconds = current.thinkSeconds;
                    for (int i = 0; i < choices.length; i++) {
                        if (think.getCheckedRadioButtonId() == THINK_BUTTONS[i]) {
                            seconds = choices[i];
                        }
                    }
                    int chosenMode = current.mode();
                    for (int i = 0; i < modeButtons.length; i++) {
                        if (mode.getCheckedRadioButtonId() == modeButtons[i]) {
                            chosenMode = i;
                        }
                    }
                    controller.setOpponent(
                            OpponentSettings.of(chosenMode, chosenLevel, seconds));
                })
                .setNegativeButton(android.R.string.cancel, null)
                .create());
    }

    /** Enables or disables a view and what is inside it, greying it out when off. */
    private static void setEnabledDeep(View view, boolean enabled) {
        view.setEnabled(enabled);
        view.setAlpha(enabled ? 1f : 0.4f);
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                group.getChildAt(i).setEnabled(enabled);
            }
        }
    }

    private void showMore(View anchor) {
        PopupMenu menu = new PopupMenu(this, anchor);
        menu.getMenuInflater().inflate(R.menu.more, menu.getMenu());
        menu.getMenu().findItem(R.id.confirm_taps).setChecked(confirmTaps);
        menu.setOnMenuItemClickListener(this::onMoreItem);
        menu.show();
    }

    private boolean onMoreItem(MenuItem item) {
        int id = item.getItemId();
        if (id == R.id.reset_view) {
            boardView.resetView();
        } else if (id == R.id.confirm_taps) {
            confirmTaps = !confirmTaps;
            boardView.setAlwaysConfirm(confirmTaps);
            render();
        } else if (id == R.id.export_svg) {
            export();
        } else if (id == R.id.rules) {
            showText(R.string.rules, getString(R.string.rules_text));
        } else if (id == R.id.about) {
            showAbout();
        } else {
            return false;
        }
        return true;
    }

    private void showAbout() {
        BoardData board = controller.board();
        BoardParams params = controller.params();
        showText(R.string.about, getString(R.string.about_text,
                BoardParams.format(params.width), BoardParams.format(params.height),
                BoardParams.format(params.radius), params.attempts, params.maxScore,
                Long.toHexString(controller.seed()), board.sites, board.cellCount(),
                board.edgeCount(), board.removedTriangles));
    }

    private void showText(int title, String message) {
        showPausing(new AlertDialog.Builder(this)
                .setTitle(title)
                .setMessage(message)
                .setPositiveButton(android.R.string.ok, null)
                .create());
    }

    private void export() {
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE)
                .setType("image/svg+xml")
                .putExtra(Intent.EXTRA_TITLE,
                        "cells-" + Long.toHexString(controller.seed()) + ".svg");
        try {
            startActivityForResult(intent, REQUEST_EXPORT);
        } catch (ActivityNotFoundException e) {
            toast(getString(R.string.export_failed));
        }
    }

    /** Shows a dialog; the computer waits until it is closed. */
    private void showPausing(AlertDialog next) {
        if (dialog != null) {
            dialog.dismiss();
        }
        dialog = next;
        controller.setHeld(true);
        next.setOnDismissListener(closed -> {
            if (dialog == next) {
                dialog = null;
                controller.setHeld(false);
            }
        });
        next.show();
    }

    private void save() {
        getSharedPreferences(PREFERENCES, MODE_PRIVATE).edit()
                .putString(KEY_GAME, controller.save().encode())
                .putBoolean(KEY_CONFIRM, confirmTaps)
                .apply();
    }

    private void toast(String message) {
        Toast.makeText(this, message, Toast.LENGTH_LONG).show();
    }
}
