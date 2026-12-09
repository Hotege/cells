package io.github.hotege.cells.engine;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class OpponentSettingsTest {
    @Test
    public void theDefaultIsToPlayFirstAgainstTheComputer() {
        OpponentSettings settings = OpponentSettings.defaults();
        assertEquals(OpponentSettings.MODE_HUMAN_FIRST, settings.mode());
        assertFalse(settings.plays(1));
        assertTrue(settings.plays(2));
    }

    @Test
    public void everyModeHasItsSeats() {
        OpponentSettings twoPlayers = OpponentSettings.of(
                OpponentSettings.MODE_TWO_PLAYERS, OpponentSettings.GREEDY, 1);
        assertFalse(twoPlayers.plays(1) || twoPlayers.plays(2));
        OpponentSettings first = OpponentSettings.of(
                OpponentSettings.MODE_COMPUTER_FIRST, OpponentSettings.GREEDY, 1);
        assertTrue(first.plays(1) && !first.plays(2));
        OpponentSettings watch = OpponentSettings.of(
                OpponentSettings.MODE_WATCH, OpponentSettings.GREEDY, 1);
        assertTrue(watch.plays(1) && watch.plays(2));
    }

    @Test
    public void aModeSurvivesTheRoundTripAndKeepsTheLevel() {
        for (int mode = OpponentSettings.MODE_HUMAN_FIRST; mode <= OpponentSettings.MODE_WATCH;
                mode++) {
            OpponentSettings settings = OpponentSettings.of(mode, OpponentSettings.RANDOM, 3.0);
            assertEquals(mode, settings.mode());
            assertEquals(OpponentSettings.RANDOM, settings.level);
            assertEquals(3.0, settings.thinkSeconds, 0);
        }
    }

    @Test
    public void togglingASeatMovesBetweenModes() {
        OpponentSettings settings = OpponentSettings.defaults().withSeatToggled(2);
        assertEquals(OpponentSettings.MODE_TWO_PLAYERS, settings.mode());
        assertEquals(OpponentSettings.MODE_COMPUTER_FIRST, settings.withSeatToggled(1).mode());
        assertEquals(OpponentSettings.MODE_WATCH,
                OpponentSettings.defaults().withSeatToggled(1).mode());
    }

    @Test(expected = IllegalArgumentException.class)
    public void anUnknownModeIsRefused() {
        OpponentSettings.of(4, OpponentSettings.SEARCH, 1);
    }
}
