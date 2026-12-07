package io.github.hotege.cells.engine;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;

import org.junit.Test;

public class SavedGameTest {
    private static SavedGame sample(int... moves) {
        return new SavedGame(new BoardParams(700, 1000, 47.5, 30, 9), -1234567890123L,
                new OpponentSettings(true, false, OpponentSettings.GREEDY, 0.3), 240, 480, moves);
    }

    @Test
    public void roundTrips() {
        for (SavedGame game : new SavedGame[] {sample(), sample(5), sample(5, 0, 239)}) {
            SavedGame back = SavedGame.decode(game.encode());
            assertNotNull(back);
            assertEquals(game.params, back.params);
            assertEquals(game.seed, back.seed);
            assertEquals(game.opponent.seat1, back.opponent.seat1);
            assertEquals(game.opponent.seat2, back.opponent.seat2);
            assertEquals(game.opponent.level, back.opponent.level);
            assertEquals(game.opponent.thinkSeconds, back.opponent.thinkSeconds, 0);
            assertEquals(game.edgeCount, back.edgeCount);
            assertEquals(game.totalScore, back.totalScore);
            assertArrayEquals(game.moves(), back.moves());
        }
    }

    @Test
    public void damagedTextIsRefused() {
        String good = sample(1, 2).encode();
        assertNull(SavedGame.decode(null));
        assertNull(SavedGame.decode(""));
        assertNull(SavedGame.decode("2" + good.substring(1)));
        assertNull(SavedGame.decode(good + ";extra"));
        assertNull(SavedGame.decode(good + ",x"));
        assertNull(SavedGame.decode(good + ","));
        assertNull(SavedGame.decode(good.replace(";700.0;", ";7.0;")));
        assertNull(SavedGame.decode(good.replace(";0.3;", ";-1;")));
        assertNull(SavedGame.decode(good.replace(";false;1;", ";false;7;")));
    }
}
